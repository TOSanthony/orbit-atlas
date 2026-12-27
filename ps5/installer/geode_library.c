/* Géode - the persistent installed-games service.
 *
 * The TV app (src/orbit/direct.cpp, Transport::library_report()) cannot read the console's own
 * installed-game record itself: /system_data/priv/mms/app.db and /user/app are both outside its
 * sandbox (confirmed on real hardware: opendir()/open() on either gives errno 2, even though the
 * same paths are real and visible over FTP). This service is the same fix the self-update service
 * (geode_updated.c) already uses for a different privileged operation: take root once at startup,
 * stay resident, and exchange plain files with the sandboxed app instead of a socket (a Unix socket
 * was tried first for the update service and never carried any bytes across this same boundary -
 * see its own history note - so this one goes straight to files).
 *
 * Protocol, all in the app's own download0 folder (the one place both sides can reach):
 *   - geode-library-request.txt: any content (or none) - its mere presence is the ask. Deleted
 *     once read, so a request is never answered twice.
 *   - geode-library-response.txt: the full JSON body Transport::library_report() hands back to the
 *     app as-is - {"status":"ready","message":...,"busy":false,...,"games":[...],"action":null} -
 *     written whole (temp file then rename) so the app never reads a half-written one.
 *
 * Detection, in order:
 *   1. /system_data/priv/mms/app.db, table tbl_contentinfo (Sony's own installed-content record):
 *      read without linking SQLite, the same hand-rolled reader as backend/appdb.c (read-only
 *      reference; this is its own copy, extended to also pull appType and size - appdb_read()
 *      there only exposes title_id/title_name/content_version/version_file_uri, built for update
 *      checking, not install detection). appType tells a real game (1) apart from a system tile or
 *      store icon (0) and a streaming app such as Netflix or Spotify (5).
 *   2. If that can't be read (or finds no real game), a folder scan: a game's own folder under
 *      /user/app or a drive's, holding either app.pkg (most installs) or, failing that, a PlayGo
 *      chunk-status manifest (app.xml) showing every chunk fully fetched - this console's own
 *      remote package sender leaves no app.pkg at all, only app.xml/app.json/app.pbm. */
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <ps5/kernel.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static const char version_tag[] = "Geode-Library/1.0.0";

static const char *const dirs[] = {
    "/mnt/sandbox/PPSA99178_000/download0/orbit-store",
    "/download0/orbit-store",
    "/data/orbit-store",
};
static char dir[256];
static const char *const log_dir = "/data/orbit-store";

static void say(const char *format, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *format, ...) {
    char path[320];
    mkdir("/data/orbit-store", 0777);
    snprintf(path, sizeof path, "%s/library-payload.log", log_dir);
    FILE *f = fopen(path, "a");
    if (!f) return;
    va_list args;
    va_start(args, format);
    fprintf(f, "%ld library: ", (long)time(NULL));
    vfprintf(f, format, args);
    fputc('\n', f);
    va_end(args);
    fclose(f);
}

/* Taken once, here, and never given back for as long as this service runs - identical to
 * geode_updated.c's own escalate(), copied rather than shared: each installer payload here is one
 * self-contained translation unit, built and sent on its own. */
static int escalate(void) {
    const pid_t pid = getpid();
    int rc = 0;
    if (!kernel_get_proc(pid)) return -1;
    if (kernel_set_ucred_uid(pid, 0) != 0) rc = -1;
    if (kernel_set_ucred_ruid(pid, 0) != 0) rc = -1;
    if (kernel_set_ucred_svuid(pid, 0) != 0) rc = -1;
    if (kernel_set_ucred_rgid(pid, 0) != 0) rc = -1;
    if (kernel_set_ucred_svgid(pid, 0) != 0) rc = -1;
    intptr_t root = kernel_get_root_vnode();
    if (root) {
        if (kernel_set_proc_rootdir(pid, root) != 0) rc = -1;
        if (kernel_set_proc_jaildir(pid, root) != 0) rc = -1;
    }
    if (kernel_set_ucred_authid(pid, 0x4801000000000013ULL) != 0) rc = -1;
    uint8_t caps[16];
    memset(caps, 0xff, sizeof caps);
    if (kernel_set_ucred_caps(pid, caps) != 0) rc = -1;
    uint8_t attrs[32];
    memset(attrs, 0, sizeof attrs);
    attrs[0] = 0x80;
    if (kernel_set_ucred_attrs(pid, attrs) != 0) rc = -1;
    return rc;
}

static int resolve_dir(void) {
    for (size_t i = 0; i < sizeof dirs / sizeof *dirs; i++) {
        struct stat st;
        if (stat(dirs[i], &st) == 0 && S_ISDIR(st.st_mode)) {
            snprintf(dir, sizeof dir, "%s", dirs[i]);
            return 0;
        }
    }
    return -1;
}

/* ================================================================================================
 * A minimal SQLite reader, extended from backend/appdb.c (read-only reference, copied rather than
 * edited: this is its own translation unit, built on its own). The only change from that file is
 * what game_row()/collect pull out of each row - appType and size, on top of title id/name - and
 * the renamed, local-only symbols below (no header, single file, like every other installer here).
 * ================================================================================================ */
#define GL_MAX_ROW_PAYLOAD (256u * 1024u)
#define GL_MAX_PAGES_VISITED 4000000u
#define GL_MAX_DEPTH 24
#define GL_MAX_COLUMNS 256
#define GL_SCHEMA_SQL_MAX 4096
#define GL_MAX_GAMES 512

typedef struct {
    int fd;
    uint32_t page_size, usable, page_count, visited;
    char error[96];
} gl_db;

typedef enum { GL_NULL, GL_INT, GL_TEXT, GL_OTHER } gl_kind;

typedef struct {
    gl_kind kind;
    int64_t integer;
    const unsigned char *text;
    size_t length;
} gl_column;

static int gl_fail(gl_db *d, const char *message) {
    if (!d->error[0]) snprintf(d->error, sizeof d->error, "%s", message);
    return -1;
}

static uint32_t gl_be16(const unsigned char *p) { return (uint32_t)p[0] << 8 | p[1]; }
static uint32_t gl_be32(const unsigned char *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static size_t gl_varint(const unsigned char *p, const unsigned char *end, uint64_t *value) {
    uint64_t v = 0;
    for (size_t i = 0; i < 9; i++) {
        if (p + i >= end) return 0;
        if (i == 8) { *value = (v << 8) | p[i]; return 9; }
        v = (v << 7) | (p[i] & 0x7f);
        if (!(p[i] & 0x80)) { *value = v; return i + 1; }
    }
    return 0;
}

static int gl_read_page(gl_db *d, uint32_t number, unsigned char *buffer) {
    if (number == 0 || number > d->page_count) return gl_fail(d, "page number outside the file");
    if (++d->visited > GL_MAX_PAGES_VISITED) return gl_fail(d, "too many pages");
    off_t offset = (off_t)(number - 1) * (off_t)d->page_size;
    size_t done = 0;
    while (done < d->page_size) {
        ssize_t n = pread(d->fd, buffer + done, d->page_size - done, offset + (off_t)done);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return gl_fail(d, "short read");
        done += (size_t)n;
    }
    return 0;
}

static unsigned char *gl_cell_payload(gl_db *d, const unsigned char *cell, const unsigned char *limit, uint64_t *size_out) {
    uint64_t size, key;
    size_t a = gl_varint(cell, limit, &size);
    if (!a) { gl_fail(d, "cell out of page"); return NULL; }
    size_t b = gl_varint(cell + a, limit, &key);
    if (!b) { gl_fail(d, "cell out of page"); return NULL; }
    const unsigned char *body = cell + a + b;
    if (size > GL_MAX_ROW_PAYLOAD) return NULL;
    uint32_t u = d->usable, x = u - 35, local = (uint32_t)size;
    bool overflow = false;
    if (size > x) {
        uint32_t m = ((u - 12) * 32 / 255) - 23;
        uint32_t k = m + (uint32_t)((size - m) % (u - 4));
        local = k <= x ? k : m;
        overflow = true;
    }
    if (body + local + (overflow ? 4 : 0) > limit) { gl_fail(d, "cell out of page"); return NULL; }
    unsigned char *out = malloc((size_t)size + 1);
    if (!out) { gl_fail(d, "out of memory"); return NULL; }
    memcpy(out, body, local);
    if (overflow) {
        uint32_t next = gl_be32(body + local);
        uint64_t have = local;
        unsigned char *page = malloc(d->page_size);
        if (!page) { free(out); gl_fail(d, "out of memory"); return NULL; }
        uint32_t hops = 0, limit_hops = (uint32_t)(GL_MAX_ROW_PAYLOAD / (u - 4)) + 2;
        while (have < size) {
            if (!next || ++hops > limit_hops || gl_read_page(d, next, page)) {
                free(out); free(page); gl_fail(d, "bad overflow chain"); return NULL;
            }
            uint64_t take = size - have < u - 4 ? size - have : u - 4;
            memcpy(out + have, page + 4, (size_t)take);
            have += take;
            next = gl_be32(page);
        }
        free(page);
    }
    out[size] = 0;
    *size_out = size;
    return out;
}

static int gl_decode(const unsigned char *payload, uint64_t size, gl_column *cols, size_t *count) {
    static const unsigned char widths[10] = {0, 1, 2, 3, 4, 6, 8, 8, 0, 0};
    const unsigned char *end = payload + size;
    uint64_t header;
    size_t n = gl_varint(payload, end, &header);
    if (!n || header > size || header < n) return -1;
    const unsigned char *types = payload + n, *types_end = payload + header, *data = payload + header;
    size_t c = 0;
    while (types < types_end) {
        uint64_t t;
        size_t used = gl_varint(types, types_end, &t);
        if (!used || c >= GL_MAX_COLUMNS || t == 10 || t == 11) return -1;
        types += used;
        gl_column *col = &cols[c++];
        col->kind = GL_OTHER;
        col->integer = 0;
        col->text = NULL;
        col->length = 0;
        uint64_t length;
        if (t >= 12) {
            length = (t - 12) / 2;
            if (length > (uint64_t)(end - data)) return -1;
            if (t & 1) { col->kind = GL_TEXT; col->text = data; col->length = (size_t)length; }
        } else {
            length = widths[t];
            if (length > (uint64_t)(end - data)) return -1;
            if (t == 0) col->kind = GL_NULL;
            else if (t == 8 || t == 9) { col->kind = GL_INT; col->integer = t - 8; }
            else if (t >= 1 && t <= 6) {
                int64_t v = (int8_t)data[0];
                for (uint64_t i = 1; i < length; i++) v = (int64_t)(((uint64_t)v << 8) | data[i]);
                col->kind = GL_INT;
                col->integer = v;
            }
        }
        data += length;
    }
    *count = c;
    return 0;
}

typedef int (*gl_row_fn)(gl_db *d, const gl_column *cols, size_t count, void *context);

static int gl_walk(gl_db *d, uint32_t root, int depth, gl_row_fn visit, void *context) {
    if (depth > GL_MAX_DEPTH) return gl_fail(d, "b-tree too deep");
    unsigned char *page = malloc(d->page_size);
    if (!page) return gl_fail(d, "out of memory");
    int result = 0;
    if (gl_read_page(d, root, page)) { free(page); return -1; }
    size_t at0 = root == 1 ? 100 : 0;
    unsigned type = page[at0];
    uint32_t cells = gl_be16(page + at0 + 3);
    size_t header_size = type == 0x05 ? 12 : 8;
    if (type != 0x0d && type != 0x05) { free(page); return gl_fail(d, "not a table page"); }
    if (at0 + header_size + (size_t)cells * 2 > d->usable) { free(page); return gl_fail(d, "bad cell count"); }
    for (uint32_t i = 0; i < cells && result == 0; i++) {
        uint32_t at = gl_be16(page + at0 + header_size + (size_t)i * 2);
        if (at < at0 + header_size + (size_t)cells * 2 || at >= d->usable) { result = gl_fail(d, "bad cell pointer"); break; }
        const unsigned char *cell = page + at, *limit = page + d->usable;
        if (type == 0x05) {
            if (cell + 4 > limit) { result = gl_fail(d, "cell out of page"); break; }
            result = gl_walk(d, gl_be32(cell), depth + 1, visit, context);
        } else {
            uint64_t size = 0;
            unsigned char *payload = gl_cell_payload(d, cell, limit, &size);
            if (!payload) { if (d->error[0]) result = -1; continue; }
            gl_column cols[GL_MAX_COLUMNS];
            size_t count = 0;
            if (gl_decode(payload, size, cols, &count) == 0) result = visit(d, cols, count, context);
            free(payload);
        }
    }
    if (result == 0 && type == 0x05) result = gl_walk(d, gl_be32(page + at0 + 8), depth + 1, visit, context);
    free(page);
    return result;
}

typedef struct {
    const char *table;
    uint32_t root;
    char sql[GL_SCHEMA_SQL_MAX];
    bool found;
} gl_master_lookup;

static int gl_master_row(gl_db *d, const gl_column *cols, size_t count, void *context) {
    (void)d;
    gl_master_lookup *m = context;
    if (count < 5 || cols[0].kind != GL_TEXT || cols[1].kind != GL_TEXT || cols[3].kind != GL_INT || cols[4].kind != GL_TEXT) return 0;
    if (cols[0].length != 5 || memcmp(cols[0].text, "table", 5)) return 0;
    if (cols[1].length != strlen(m->table) || memcmp(cols[1].text, m->table, cols[1].length)) return 0;
    if (cols[3].integer <= 0 || cols[3].integer > 0x7fffffff || cols[4].length >= sizeof m->sql) return 0;
    m->root = (uint32_t)cols[3].integer;
    memcpy(m->sql, cols[4].text, cols[4].length);
    m->sql[cols[4].length] = 0;
    m->found = true;
    return 1;
}

static int gl_column_index(const char *sql, const char *name) {
    const char *p = strchr(sql, '(');
    if (!p) return -1;
    p++;
    size_t want = strlen(name);
    int index = 0;
    while (*p) {
        while (isspace((unsigned char)*p)) p++;
        const char *start = p;
        char quote = (*p == '"' || *p == '`' || *p == '\'') ? *p : *p == '[' ? ']' : 0;
        if (quote) start = ++p;
        const char *stop = start;
        if (quote) { while (*stop && *stop != quote) stop++; }
        else { while (*stop && !isspace((unsigned char)*stop) && *stop != ',' && *stop != ')') stop++; }
        size_t n = (size_t)(stop - start);
        static const char *const keywords[] = {"PRIMARY", "UNIQUE", "CHECK", "FOREIGN", "CONSTRAINT"};
        bool constraint = false;
        for (size_t k = 0; k < sizeof keywords / sizeof *keywords; k++)
            if (!quote && n == strlen(keywords[k]) && !strncasecmp(start, keywords[k], n)) constraint = true;
        if (!constraint) {
            if (n == want && !strncasecmp(start, name, n)) return index;
            index++;
        }
        int depth = 0;
        for (p = stop; *p; p++) {
            if (*p == '(') depth++;
            else if (*p == ')') { if (depth == 0) return -1; depth--; }
            else if (*p == ',' && depth == 0) { p++; break; }
            else if (*p == '\'' || *p == '"') { char q = *p; for (p++; *p && *p != q; p++) {} if (!*p) return -1; }
        }
    }
    return -1;
}

/* One row of tbl_contentinfo, the fields install detection needs (more than backend/appdb.c's own
 * appdb_game: that one was built only for update-version checking). */
typedef struct {
    char title_id[16];
    char title_name[96];
    long long app_type; /* 1: a real game; 0: a system tile or the store; 5: a streaming app. -1: absent */
    long long size_bytes;
} gl_game;

typedef struct {
    int id_col, name_col, type_col, size_col;
    gl_game *out;
    size_t cap, count;
} gl_collect;

static bool gl_plausible_title(const char *id) {
    if (strlen(id) != 9) return false;
    if (strncmp(id, "PPSA", 4) && strncmp(id, "CUSA", 4)) return false;
    for (int i = 4; i < 9; i++) if (!isdigit((unsigned char)id[i])) return false;
    return true;
}

static int gl_game_row(gl_db *d, const gl_column *cols, size_t count, void *context) {
    (void)d;
    gl_collect *c = context;
    if (c->count >= c->cap) return 1;
    if ((size_t)c->id_col >= count) return 0;
    const gl_column *id = &cols[c->id_col];
    if (id->kind != GL_TEXT || id->length != 9) return 0;
    gl_game g;
    memset(&g, 0, sizeof g);
    memcpy(g.title_id, id->text, 9);
    g.title_id[9] = 0;
    if (!gl_plausible_title(g.title_id)) return 0;
    g.app_type = -1;
    if (c->name_col >= 0 && (size_t)c->name_col < count && cols[c->name_col].kind == GL_TEXT) {
        size_t n = cols[c->name_col].length < sizeof g.title_name - 1 ? cols[c->name_col].length : sizeof g.title_name - 1;
        memcpy(g.title_name, cols[c->name_col].text, n);
    }
    if (c->type_col >= 0 && (size_t)c->type_col < count && cols[c->type_col].kind == GL_INT)
        g.app_type = cols[c->type_col].integer;
    if (c->size_col >= 0 && (size_t)c->size_col < count && cols[c->size_col].kind == GL_INT)
        g.size_bytes = cols[c->size_col].integer;
    c->out[c->count++] = g;
    return 0;
}

/* Reads tbl_contentinfo from app.db into `out` (up to `cap` rows); *count gets how many. Returns 0,
 * or a negative error with a short reason in `error`. */
static int gl_read_app_db(const char *path, gl_game *out, size_t cap, size_t *count, char *error, size_t error_cap) {
    gl_db d;
    memset(&d, 0, sizeof d);
    *count = 0;
    int rc = -1;
    unsigned char header[100];
    d.fd = open(path, O_RDONLY | O_CLOEXEC);
    if (d.fd < 0) { snprintf(d.error, sizeof d.error, "cannot open the file (errno %d)", errno); goto done; }
    ssize_t n = pread(d.fd, header, sizeof header, 0);
    if (n != (ssize_t)sizeof header || memcmp(header, "SQLite format 3", 16)) { gl_fail(&d, "not an SQLite file"); goto done; }
    d.page_size = gl_be16(header + 16);
    if (d.page_size == 1) d.page_size = 65536;
    if (d.page_size < 512 || (d.page_size & (d.page_size - 1))) { gl_fail(&d, "bad page size"); goto done; }
    d.usable = d.page_size - header[20];
    if (d.usable < 480) { gl_fail(&d, "bad reserved space"); goto done; }
    if (gl_be32(header + 56) != 1) { gl_fail(&d, "unsupported text encoding"); goto done; }
    off_t size = lseek(d.fd, 0, SEEK_END);
    if (size < (off_t)d.page_size) { gl_fail(&d, "file too small"); goto done; }
    d.page_count = (uint32_t)(size / d.page_size);
    gl_master_lookup m;
    memset(&m, 0, sizeof m);
    m.table = "tbl_contentinfo";
    if (gl_walk(&d, 1, 0, gl_master_row, &m) < 0) goto done;
    if (!m.found) { gl_fail(&d, "tbl_contentinfo not found"); goto done; }
    gl_collect c = {gl_column_index(m.sql, "titleId"), gl_column_index(m.sql, "titleName"),
                    gl_column_index(m.sql, "appType"), gl_column_index(m.sql, "size"), out, cap, 0};
    if (c.id_col < 0) { gl_fail(&d, "unexpected table layout"); goto done; }
    if (gl_walk(&d, m.root, 0, gl_game_row, &c) < 0) goto done;
    *count = c.count;
    rc = 0;
done:
    if (rc && error && error_cap) snprintf(error, error_cap, "%s", d.error[0] ? d.error : "read failed");
    if (d.fd >= 0) close(d.fd);
    return rc;
}

/* ================================================================================================
 * Folder scan fallback (mirrors direct.cpp's own, which cannot run from the app's own sandboxed
 * process - that is the whole reason this service exists): a game's own folder under /user/app or a
 * drive's, holding app.pkg (most installs) or, failing that, a PlayGo manifest (app.xml) with every
 * chunk fully fetched.
 * ================================================================================================ */
/* The PS5 payload SDK's libc doesn't have memmem() (confirmed by the real cross-build - this is a
 * GNU/BSD extension, not standard C); this is the plain byte-by-byte search it would have done. */
static const char *gl_find(const char *haystack, size_t haystack_len, const char *needle, size_t needle_len) {
    if (needle_len == 0 || needle_len > haystack_len) return NULL;
    for (size_t i = 0; i + needle_len <= haystack_len; i++)
        if (memcmp(haystack + i, needle, needle_len) == 0) return haystack + i;
    return NULL;
}

static bool gl_playgo_fully_installed(const char *xml, size_t length) {
    size_t at = 0, chunks = 0;
    bool all_done = true;
    for (;;) {
        const char *tag = gl_find(xml + at, length - at, "<chunk ", 7);
        if (!tag) break;
        size_t tag_at = (size_t)(tag - xml);
        const char *end = memchr(xml + tag_at, '>', length - tag_at);
        if (!end) break;
        size_t end_at = (size_t)(end - xml);
        char piece[256];
        size_t piece_len = end_at - tag_at < sizeof piece - 1 ? end_at - tag_at : sizeof piece - 1;
        memcpy(piece, xml + tag_at, piece_len);
        piece[piece_len] = 0;
        long locus = -1, req = -1;
        const char *at_locus = strstr(piece, "locus=\"");
        if (at_locus) locus = strtol(at_locus + 7, NULL, 10);
        const char *at_req = strstr(piece, "req_locus=\"");
        if (at_req) req = strtol(at_req + 11, NULL, 10);
        chunks++;
        if (locus < 0 || req < 0 || locus < req) all_done = false;
        at = end_at + 1;
    }
    return chunks > 0 && all_done;
}

static bool gl_read_whole(const char *path, char *buf, size_t cap, size_t *length) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    *length = fread(buf, 1, cap - 1, f);
    fclose(f);
    buf[*length] = 0;
    return true;
}

/* Appends one JSON string member, quoted and escaped, to a growing buffer. */
static void gl_json_member(char **out, size_t *used, size_t *cap, const char *key, const char *value) {
    while (*used + strlen(value) * 2 + strlen(key) + 16 > *cap) {
        *cap *= 2;
        *out = realloc(*out, *cap);
    }
    *used += (size_t)sprintf(*out + *used, "\"%s\":\"", key);
    for (const unsigned char *p = (const unsigned char *)value; *p; p++) {
        if (*p == '"' || *p == '\\') (*out)[(*used)++] = '\\';
        if (*p == '\n') { (*out)[(*used)++] = '\\'; (*out)[(*used)++] = 'n'; continue; }
        if (*p < 0x20) continue; /* other control characters: dropped rather than mis-encoded */
        (*out)[(*used)++] = (char)*p;
    }
    (*used) += (size_t)sprintf(*out + *used, "\",");
}

static const char *gl_platform_of(const char *title_id) {
    if (!strncmp(title_id, "CUSA", 4)) return "ps4";
    if (!strncmp(title_id, "PPSA", 4)) return "ps5";
    return "unknown";
}

static void gl_scan_folders(char **out, size_t *used, size_t *cap, bool *first) {
    static const char *const roots[] = {"/user/app", "/mnt/ext0/user/app", "/mnt/ext0/ps5/user/app",
                                        "/mnt/ext1/user/app", "/mnt/ext1/ps5/user/app"};
    char seen[GL_MAX_GAMES][16];
    size_t seen_count = 0;
    for (size_t r = 0; r < sizeof roots / sizeof *roots; r++) {
        DIR *d = opendir(roots[r]);
        if (!d) continue;
        struct dirent *entry;
        while ((entry = readdir(d)) != NULL && seen_count < GL_MAX_GAMES) {
            const char *id = entry->d_name;
            if (!strcmp(id, ".") || !strcmp(id, "..") || !gl_plausible_title(id)) continue;
            bool already = false;
            for (size_t i = 0; i < seen_count && !already; i++) already = !strcmp(seen[i], id);
            if (already) continue;
            char folder[300], path[320];
            snprintf(folder, sizeof folder, "%s/%s", roots[r], id);
            snprintf(path, sizeof path, "%s/app.pkg", folder);
            struct stat st;
            long long size_bytes = 0;
            bool have = false;
            if (stat(path, &st) == 0 && S_ISREG(st.st_mode)) { size_bytes = (long long)st.st_size; have = true; }
            else {
                char xml_path[320], xml[65536];
                size_t xml_len = 0;
                snprintf(xml_path, sizeof xml_path, "%s/app.xml", folder);
                if (gl_read_whole(xml_path, xml, sizeof xml, &xml_len) && gl_playgo_fully_installed(xml, xml_len)) {
                    snprintf(path, sizeof path, "%s", folder); /* no single file to point at */
                    size_bytes = stat(folder, &st) == 0 ? (long long)st.st_size : 0;
                    have = true;
                }
            }
            if (!have) continue;
            memcpy(seen[seen_count++], id, strlen(id) + 1);
            *out = *out; /* (kept for clarity: gl_json_member reallocates *out itself) */
            *used += (size_t)sprintf(*out + *used, "%s{", *first ? "" : ",");
            *first = false;
            gl_json_member(out, used, cap, "titleId", id);
            gl_json_member(out, used, cap, "title", id); /* no param.json read here: the id stands in */
            gl_json_member(out, used, cap, "platform", gl_platform_of(id));
            gl_json_member(out, used, cap, "format", "PKG");
            gl_json_member(out, used, cap, "path", path);
            gl_json_member(out, used, cap, "sourceKey", id);
            while (*used + 64 > *cap) { *cap *= 2; *out = realloc(*out, *cap); }
            *used += (size_t)sprintf(*out + *used, "\"sizeBytes\":%lld,", size_bytes);
            gl_json_member(out, used, cap, "location", "Console storage");
            (*used)--; /* drop the trailing comma gl_json_member always leaves */
            *used += (size_t)sprintf(*out + *used, "}");
        }
        closedir(d);
    }
}

/* Builds the full JSON body Transport::library_report() hands back to the app verbatim. */
static char *gl_build_response(void) {
    size_t cap = 16384, used = 0;
    char *out = malloc(cap);
    used += (size_t)sprintf(out, "{\"status\":\"ready\",\"message\":\"\",\"busy\":false,\"stale\":false,"
                                 "\"checkedAt\":0,\"updatedAt\":0,\"refreshAfter\":0,\"games\":[");
    bool first = true;
    int real_games = 0;
    static gl_game games[GL_MAX_GAMES];
    size_t count = 0;
    char db_error[96] = "";
    const int db_ok = gl_read_app_db("/system_data/priv/mms/app.db", games, GL_MAX_GAMES, &count, db_error, sizeof db_error) == 0;
    if (db_ok) {
        for (size_t i = 0; i < count; i++) {
            if (games[i].app_type != 1) continue;
            real_games++;
            while (used + 64 > cap) { cap *= 2; out = realloc(out, cap); }
            used += (size_t)sprintf(out + used, "%s{", first ? "" : ",");
            first = false;
            const char *title = games[i].title_name[0] ? games[i].title_name : games[i].title_id;
            char path[64];
            snprintf(path, sizeof path, "/user/app/%s/app.pkg", games[i].title_id);
            gl_json_member(&out, &used, &cap, "titleId", games[i].title_id);
            gl_json_member(&out, &used, &cap, "title", title);
            gl_json_member(&out, &used, &cap, "platform", gl_platform_of(games[i].title_id));
            gl_json_member(&out, &used, &cap, "format", "PKG");
            gl_json_member(&out, &used, &cap, "path", path);
            gl_json_member(&out, &used, &cap, "sourceKey", games[i].title_id);
            while (used + 64 > cap) { cap *= 2; out = realloc(out, cap); }
            used += (size_t)sprintf(out + used, "\"sizeBytes\":%lld,", games[i].size_bytes);
            gl_json_member(&out, &used, &cap, "location", "Console storage");
            used--;
            used += (size_t)sprintf(out + used, "}");
        }
        say("app.db: %zu rows, %d real games (appType 1)", count, real_games);
    } else
        say("app.db unreadable (%s), falling back to a folder scan", db_error);
    if (!db_ok || real_games == 0) gl_scan_folders(&out, &used, &cap, &first);
    while (used + 64 > cap) { cap *= 2; out = realloc(out, cap); }
    used += (size_t)sprintf(out + used, "],\"action\":null}");
    return out;
}

static void gl_write_whole(const char *path, const char *text, size_t length) {
    char tmp[320];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    if (!f) return;
    fwrite(text, 1, length, f);
    fclose(f);
    rename(tmp, path);
}

int main(void) {
    if (resolve_dir()) {
        say("start %s: no known directory found", version_tag);
        return 1;
    }
    char lock_path[300], request_path[300], response_path[300];
    snprintf(lock_path, sizeof lock_path, "%s/geode-library.lock", dir);
    snprintf(request_path, sizeof request_path, "%s/geode-library-request.txt", dir);
    snprintf(response_path, sizeof response_path, "%s/geode-library-response.txt", dir);

    const int lock_fd = open(lock_path, O_CREAT | O_RDWR, 0666);
    if (lock_fd < 0) {
        say("start %s: could not open %s (%d)", version_tag, lock_path, errno);
        return 1;
    }
    if (flock(lock_fd, LOCK_EX | LOCK_NB) != 0) {
        say("start %s: already running, exiting", version_tag);
        close(lock_fd);
        return 0;
    }
    unlink(request_path); /* a stale request left over from before this service was last up */

    const int escalated = escalate();
    say("start %s: ready at %s, rights %s", version_tag, dir, escalated == 0 ? "taken" : "refused");

    for (;;) {
        struct stat st;
        if (stat(request_path, &st) == 0) {
            unlink(request_path); /* read once; never answered twice even if building the reply takes a while */
            char *response = gl_build_response();
            gl_write_whole(response_path, response, strlen(response));
            free(response);
        }
        usleep(300000);
    }
}
