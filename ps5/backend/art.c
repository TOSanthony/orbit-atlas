/* Catalogue artwork for the native TV app.
 *
 * The browser storefront loads covers straight from the catalogue's HTTPS
 * URLs. The TV app has no TLS stack of its own, so it asks Orbit instead:
 * GET /api/v1/art/<gameId>/<cover|hero>. Orbit fetches the catalogue's own
 * URL for that game (never a URL supplied by a client) on two workers, off
 * the single HTTP thread, and keeps the bytes in a bounded memory cache. The
 * first request for an image answers 202; the app asks again shortly. */
#include "ca.h"
#include "orbit.h"
#include "provider_network.h"
#include <curl/curl.h>
#include <dirent.h>
#include <fcntl.h>
#include <strings.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define ART_ENTRIES 256
#define ART_WORKERS 8 /* Fetches wait on the server, not on CPU or bandwidth: more run at once. */
#define ART_NAS_CONCURRENT 16 /* A home NAS gets far fewer at a time than a CDN. */
#define ART_QUEUE 64
#define ART_MAX_BYTES (12 * 1024 * 1024)
#define ART_BUDGET (32 * 1024 * 1024)
#define ART_RETRY_FAILED 120 /* Seconds before a failed image is fetched again. */
#define ART_KEY 80

typedef enum { ART_EMPTY, ART_PENDING, ART_READY, ART_FAILED } ArtState;
typedef struct {
    char key[ART_KEY];
    ArtState state;
    unsigned char *data;
    size_t size;
    char mime[16];
    char why[96]; /* Why the last fetch failed, shown in the 502 answer. */
    time_t used, failed_at;
    double queued_at; /* Monotonic seconds, for the timing log. */
} ArtEntry;
static struct {
    pthread_mutex_t mutex;
    pthread_cond_t changed;
    pthread_t threads[ART_WORKERS];
    pthread_t prefetch;
    bool prefetching;
    size_t started;
    bool stop;
    ArtEntry entries[ART_ENTRIES];
    char queue[ART_QUEUE][ART_KEY];
    size_t queued;
    size_t bytes;
} art = {.mutex = PTHREAD_MUTEX_INITIALIZER, .changed = PTHREAD_COND_INITIALIZER};

typedef struct {
    unsigned char *data;
    size_t size;
} Buffer;

static double art_now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

/* The timing line also goes to <state dir>/art.log (read it over FTP at
 * /data/orbit-store/art.log): the payload's standard output is not kept
 * anywhere a person can fetch it. Capped; the old file becomes art.prev.log. */
static void art_log_file(const char *line) {
    static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    char path[300], old[300];
    snprintf(path, sizeof path, "%s/art.log", orbit.state_dir);
    snprintf(old, sizeof old, "%s/art.prev.log", orbit.state_dir);
    pthread_mutex_lock(&lock);
    FILE *f = fopen(path, "a");
    if (f) {
        fputs(line, f);
        long size = ftell(f);
        fclose(f);
        if (size > 256 * 1024)
            rename(path, old);
    }
    pthread_mutex_unlock(&lock);
}

/* Timing of the last fetch on this thread, for the log. */
typedef struct {
    double dns, connect, tls, first_byte, total;
    long status, new_connections;
} FetchTiming;
static __thread FetchTiming art_timing;

/* One curl handle per worker and kind of source, kept between images. A new
 * handle meant a new DNS lookup, TCP and TLS handshake for every image (2-4 s
 * on the console, measured); curl_easy_reset keeps the open connections and
 * the DNS cache, so each worker pays that once per host. The NAS gets its own
 * handles so a connection opened without the private-address filter is never
 * reused for it. */
static __thread CURL *art_handle[2];

static struct {
    pthread_mutex_t mutex;
    pthread_cond_t freed;
    int active;
} art_nas = {.mutex = PTHREAD_MUTEX_INITIALIZER, .freed = PTHREAD_COND_INITIALIZER};

static void art_nas_enter(void) {
    pthread_mutex_lock(&art_nas.mutex);
    while (art_nas.active >= ART_NAS_CONCURRENT)
        pthread_cond_wait(&art_nas.freed, &art_nas.mutex);
    art_nas.active++;
    pthread_mutex_unlock(&art_nas.mutex);
}

static void art_nas_leave(void) {
    pthread_mutex_lock(&art_nas.mutex);
    art_nas.active--;
    pthread_cond_signal(&art_nas.freed);
    pthread_mutex_unlock(&art_nas.mutex);
}

static void art_handles_free(void) {
    for (int i = 0; i < 2; i++) {
        if (art_handle[i])
            curl_easy_cleanup(art_handle[i]);
        art_handle[i] = NULL;
    }
}

/* "shot1".."shot24" -> 1..24 (screenshots), "shot25".."shot48" -> 25..48 (video thumbnails), anything else 0. */
#define ART_MEDIA 24
static int shot_number(const char *kind) {
    if (strncmp(kind, "shot", 4) || kind[4] < '1' || kind[4] > '9')
        return 0;
    int n = kind[4] - '0', digits = 1;
    for (const char *p = kind + 5; *p; p++, digits++) {
        if (*p < '0' || *p > '9' || digits >= 2)
            return 0;
        n = n * 10 + (*p - '0');
    }
    return n <= 2 * ART_MEDIA ? n : 0;
}

static bool art_identifier(const char *id) {
    size_t n = strlen(id);
    if (!n || n > 63)
        return false;
    for (const char *p = id; *p; p++)
        if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') ||
              *p == '-' || *p == '_' || *p == '.'))
            return false;
    return strcmp(id, ".") && strcmp(id, "..");
}

/* The image format from its first bytes; the server's Content-Type is not trusted. */
static const char *sniff(const unsigned char *d, size_t n) {
    if (n >= 12 && !memcmp(d, "RIFF", 4) && !memcmp(d + 8, "WEBP", 4))
        return "image/webp";
    if (n >= 8 && !memcmp(d, "\x89PNG\r\n\x1a\n", 8))
        return "image/png";
    if (n >= 3 && d[0] == 0xFF && d[1] == 0xD8 && d[2] == 0xFF)
        return "image/jpeg";
    return NULL;
}

/* Up to two catalogue URLs for a visible game, in preference order. Returns
 * the count; 0 when the game is unknown, hidden or has no such artwork. */
static size_t urls_for(const char *game_id, bool hero, int shot, char out[2][2048]) {
    size_t count = 0;
    pthread_mutex_lock(&orbit.mutex);
    const cJSON *entry;
    const cJSON *lists[3] = {orbit.catalog, orbit.addons, orbit.nas_catalog};
    /* "base-<title ID>": a game known only by its DLC on the NAS, shown with the game's own image
     * (then a DLC's). */
    if (!strncmp(game_id, "base-", 5) && !hero)
        cJSON_ArrayForEach(entry, orbit.nas_catalog) {
            const char *base = json_text(entry, "baseCover"), *own = json_text(entry, "cover");
            if (strcmp(json_text(entry, "titleId"), game_id + 5) || !*base ||
                !source_enabled_locked(release_find(json_text(entry, "id"))))
                continue;
            if (nas_scheme_ok(base) && strlen(base) < 2048 && nas_url_allowed(base))
                copy_text(out[count++], 2048, base);
            if (nas_scheme_ok(own) && strlen(own) < 2048 && nas_url_allowed(own))
                copy_text(out[count++], 2048, own);
            break;
        }
    /* Une capture d'écran (shot1..shot4) : seulement celles que le serveur de l'utilisateur publie. */
    if (shot > 0)
        cJSON_ArrayForEach(entry, orbit.nas_catalog) {
            if (strcmp(json_text(entry, "gameId"), game_id) ||
                !source_enabled_locked(release_find(json_text(entry, "id"))))
                continue;
            const cJSON *list = cJSON_GetObjectItemCaseSensitive(entry, shot > ART_MEDIA ? "videoThumbs" : "screenshots");
            const cJSON *item = cJSON_IsArray(list) ? cJSON_GetArrayItem(list, (shot - 1) % ART_MEDIA) : NULL;
            if (cJSON_IsString(item) && nas_scheme_ok(item->valuestring) && strlen(item->valuestring) < 2048 &&
                nas_url_allowed(item->valuestring)) {
                copy_text(out[count++], 2048, item->valuestring);
                break;
            }
        }
    for (size_t l = 0; l < 3 && !count && shot <= 0; l++)
    cJSON_ArrayForEach(entry, lists[l]) {
        if (strcmp(json_text(entry, "gameId"), game_id) ||
            !source_enabled_locked(release_find(json_text(entry, "id"))))
            continue;
        /* Wide layouts have a publisher banner as hero; ambient ones may have a
         * banner only as heroFallback (docs/api.md). */
        const char *keys[2] = {"cover", "coverFallback"};
        if (hero) {
            /* My NAS publishes the game's own background as "hero" (its pic0 or pic1), whatever the layout. */
            bool wide = l == 2 || !strcmp(json_text(entry, "artworkLayout"), "wide");
            keys[0] = wide ? "hero" : "heroFallback";
            keys[1] = wide ? "heroFallback" : NULL;
        }
        for (size_t k = 0; k < 2; k++) {
            const char *url = keys[k] ? json_text(entry, keys[k]) : "";
            /* My NAS artwork is only fetched from the NAS's own address. */
            if (((l == 2 && nas_scheme_ok(url)) || (l != 2 && !strncmp(url, "https://", 8))) && strlen(url) < 2048 &&
                (l != 2 || nas_url_allowed(url)))
                copy_text(out[count++], 2048, url);
        }
        break;
    }
    pthread_mutex_unlock(&orbit.mutex);
    return count;
}

/* "trendingHero" / "trendingLogo" / "trendingButton": one curated image per field,
 * set by whoever curates Trending on up to 3 games — the main catalogue's owner,
 * or the player's own My NAS server (its "Tendances" admin section) — but never
 * add-ons, and never the game's own cover/hero art. The main catalogue is tried
 * first; My NAS artwork is only fetched from the NAS's own address, like the
 * rest of its art (see urls_for). Returns 1 when that game has such a field, 0
 * otherwise. */
static size_t trending_url_for(const char *game_id, const char *field, char out[2048]) {
    size_t count = 0;
    pthread_mutex_lock(&orbit.mutex);
    const cJSON *entry;
    const cJSON *lists[2] = {orbit.catalog, orbit.nas_catalog};
    for (size_t l = 0; l < 2 && !count; l++)
    cJSON_ArrayForEach(entry, lists[l]) {
        if (strcmp(json_text(entry, "gameId"), game_id) ||
            !source_enabled_locked(release_find(json_text(entry, "id"))))
            continue;
        const char *url = json_text(entry, field);
        if (((l == 1 && nas_scheme_ok(url) && nas_url_allowed(url)) || (l == 0 && !strncmp(url, "https://", 8))) &&
            strlen(url) < 2048) {
            copy_text(out, 2048, url);
            count = 1;
        }
        break;
    }
    pthread_mutex_unlock(&orbit.mutex);
    return count;
}

static size_t collect(char *data, size_t a, size_t b, void *context) {
    Buffer *buf = context;
    if (a && b > SIZE_MAX / a)
        return 0;
    size_t n = a * b;
    if (n > ART_MAX_BYTES - buf->size)
        return 0;
    unsigned char *next = realloc(buf->data, buf->size + n);
    if (!next)
        return 0;
    buf->data = next;
    memcpy(next + buf->size, data, n);
    buf->size += n;
    return n;
}

static int stopping(void *ctx, curl_off_t a, curl_off_t b, curl_off_t c, curl_off_t d) {
    (void)ctx;
    (void)a;
    (void)b;
    (void)c;
    (void)d;
    pthread_mutex_lock(&art.mutex);
    bool stop = art.stop;
    pthread_mutex_unlock(&art.mutex);
    return stop;
}

/* Fetches one URL. In test builds ORBIT_TEST_ART_ORIGIN replaces the scheme
 * and host with a loopback fixture, keeping the path. */
static bool fetch(const char *source, Buffer *buf, const char **mime, char *why, size_t why_cap) {
    char url[2300];
    const char *protocols = "https";
    copy_text(url, sizeof url, source);
#ifdef ORBIT_TEST
    const char *origin = getenv("ORBIT_TEST_ART_ORIGIN");
    if (origin && *origin) {
        const char *path = strchr(source + 8, '/');
        snprintf(url, sizeof url, "%s%s", origin, path ? path : "/");
        protocols = "http";
    }
#endif
    bool nas = nas_url_allowed(source);
#ifndef ORBIT_TEST
    if (nas) protocols = nas_protocols();
#endif
    CURL *curl = art_handle[nas ? 1 : 0];
    if (curl)
        curl_easy_reset(curl);
    else
        curl = art_handle[nas ? 1 : 0] = curl_easy_init();
    if (!curl)
        return false;
    struct curl_blob ca = {(void *)orbit_ca, sizeof orbit_ca - 1, CURL_BLOB_COPY};
    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_CAINFO_BLOB, &ca);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, protocols);
    curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, protocols);
    /* Catalogue artwork may redirect; the user's NAS never does and never bypasses the
     * private-address filter. */
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, nas ? 0L : 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 3L);
    if (nas) {
        curl_easy_setopt(curl, CURLOPT_PROXY, "");
        curl_easy_setopt(curl, CURLOPT_OPENSOCKETFUNCTION, provider_open_socket);
    }
    curl_easy_setopt(curl, CURLOPT_MAXFILESIZE_LARGE, (curl_off_t)ART_MAX_BYTES);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 8L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 25L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "Orbit-Store/" ORBIT_VERSION);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, collect);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, buf);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, stopping);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    if (nas)
        art_nas_enter();
    CURLcode code = curl_easy_perform(curl);
    if (nas)
        art_nas_leave();
    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    double t_dns = 0, t_connect = 0, t_tls = 0, t_first = 0, t_total = 0;
    long fresh = 0;
    curl_easy_getinfo(curl, CURLINFO_NAMELOOKUP_TIME, &t_dns);
    curl_easy_getinfo(curl, CURLINFO_CONNECT_TIME, &t_connect);
    curl_easy_getinfo(curl, CURLINFO_APPCONNECT_TIME, &t_tls);
    curl_easy_getinfo(curl, CURLINFO_STARTTRANSFER_TIME, &t_first);
    curl_easy_getinfo(curl, CURLINFO_TOTAL_TIME, &t_total);
    curl_easy_getinfo(curl, CURLINFO_NUM_CONNECTS, &fresh);
    art_timing = (FetchTiming){t_dns, t_connect, t_tls, t_first, t_total, status, fresh};
    *mime = code == CURLE_OK && status == 200 ? sniff(buf->data, buf->size) : NULL;
    if (!*mime && why_cap) {
        /* Host only, never the secret folder of a NAS address. */
        const char *host = source + 8;
        size_t hl = strcspn(host, "/");
        if (code != CURLE_OK)
            snprintf(why, why_cap, "%.*s: %s", (int)(hl > 40 ? 40 : hl), host, curl_easy_strerror(code));
        else if (status != 200)
            snprintf(why, why_cap, "%.*s: HTTP %ld", (int)(hl > 40 ? 40 : hl), host, status);
        else
            snprintf(why, why_cap, "%.*s: not a PNG, JPEG or WebP image (%zu bytes)",
                     (int)(hl > 40 ? 40 : hl), host, buf->size);
    }
    return *mime != NULL;
}

/* ---- the images kept on the console ----
 * Each image that was fetched is also written to <state dir>/art/, so after the first time it comes
 * from the console's own storage: no wait on the catalogue's server or the NAS, and it survives a
 * restart of the service. */
/* The pictures keep their type as a file extension ("<game>_cover.png", "<game>_hero.jpg"), so any viewer opens them. */
static const char *const disk_exts[] = {"png", "jpg", "webp"};
static const char *ext_of_mime(const char *mime) {
    return !strcmp(mime, "image/png") ? "png" : !strcmp(mime, "image/jpeg") ? "jpg" : !strcmp(mime, "image/webp") ? "webp" : NULL;
}
/* A game's cover and background are kept once per title, whichever entry (the game, an update, a DLC) asks:
 * "PPSA24913-atlas-<file>#hero" is kept as "PPSA24913#hero". */
static bool title_prefix(const char *id) {
    if (strlen(id) < 9 || (id[9] && id[9] != '-'))
        return false;
    for (int i = 0; i < 4; i++)
        if (id[i] < 'A' || id[i] > 'Z')
            return false;
    for (int i = 4; i < 9; i++)
        if (id[i] < '0' || id[i] > '9')
            return false;
    return true;
}
static void disk_key_short(const char *key, char *out, size_t cap) {
    const char *hash = strrchr(key, '#');
    if (hash && (!strcmp(hash, "#cover") || !strcmp(hash, "#hero")) && title_prefix(key)) {
        snprintf(out, cap, "%.9s%s", key, hash);
        return;
    }
    copy_text(out, cap, key);
}
static void disk_name(const char *long_key, const char *ext, char *name, size_t cap) {
    char key[ART_KEY];
    disk_key_short(long_key, key, sizeof key);
    snprintf(name, cap, "art/");
    size_t n = strlen(name);
    for (const char *c = key; *c && n + 1 < cap; c++)
        name[n++] = (*c >= '0' && *c <= '9') || (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || *c == '-' || *c == '.' ? *c : '_';
    name[n] = 0;
    if (n + 6 < cap)
        snprintf(name + n, cap - n, ".%s", ext);
}
/* Pictures saved by older services have no extension: they get theirs from their content (a background saved
 * before the server chose them by shape is dropped, and so is an unreadable file). */
static void disk_migrate(void) {
    int dir = openat(orbit.state_fd, "art", O_RDONLY | O_DIRECTORY);
    if (dir < 0)
        return;
    DIR *d = fdopendir(dir);
    if (!d) {
        close(dir);
        return;
    }
    enum { MIGRATE_MAX = 16384, MIGRATE_NAME = 96 };
    char(*names)[MIGRATE_NAME] = malloc((size_t)MIGRATE_MAX * MIGRATE_NAME);
    if (!names) {
        closedir(d);
        return;
    }
    size_t count = 0;
    struct dirent *e;
    while ((e = readdir(d)) && count < MIGRATE_MAX) {
        if (e->d_name[0] == '.' || strchr(e->d_name, '.') || strlen(e->d_name) >= MIGRATE_NAME)
            continue;
        copy_text(names[count++], MIGRATE_NAME, e->d_name);
    }
    for (size_t i = 0; i < count; i++) {
        const size_t len = strlen(names[i]);
        const bool old_hero = len >= 5 && !strcmp(names[i] + len - 5, "_hero");
        const bool new_hero = len >= 8 && !strcmp(names[i] + len - 8, "_hero-w2");
        char from[120], to[130];
        snprintf(from, sizeof from, "art/%s", names[i]);
        unsigned char head[16];
        int fd = old_hero ? -1 : openat(orbit.state_fd, from, O_RDONLY | O_NOFOLLOW);
        ssize_t got = fd >= 0 ? read(fd, head, sizeof head) : -1;
        if (fd >= 0)
            close(fd);
        const char *ext = got > 0 ? ext_of_mime(sniff(head, (size_t)got) ? sniff(head, (size_t)got) : "") : NULL;
        if (!ext) {
            unlinkat(orbit.state_fd, from, 0);
            continue;
        }
        if (new_hero)
            names[i][len - 3] = 0;
        snprintf(to, sizeof to, "art/%s.%s", names[i], ext);
        renameat(orbit.state_fd, from, orbit.state_fd, to);
    }
    free(names);
    rewinddir(d);
    /* "PPSA24913-atlas-<file>_hero.jpg" -> "PPSA24913_hero.jpg": the first of a title's copies is kept, the others go. */
    char(*longs)[MIGRATE_NAME] = malloc((size_t)MIGRATE_MAX * MIGRATE_NAME);
    size_t n_long = 0;
    if (longs) {
        while ((e = readdir(d)) && n_long < MIGRATE_MAX) {
            const char *dash = strchr(e->d_name, '-');
            if (e->d_name[0] == '.' || !dash || dash - e->d_name != 9 || !title_prefix(e->d_name) || strlen(e->d_name) >= MIGRATE_NAME)
                continue;
            const char *kind = strrchr(e->d_name, '_');
            if (kind && (!strncmp(kind, "_cover.", 7) || !strncmp(kind, "_hero.", 6)))
                copy_text(longs[n_long++], MIGRATE_NAME, e->d_name);
        }
        for (size_t i = 0; i < n_long; i++) {
            char from[120], to[130];
            snprintf(from, sizeof from, "art/%s", longs[i]);
            snprintf(to, sizeof to, "art/%.9s%s", longs[i], strrchr(longs[i], '_'));
            if (!faccessat(orbit.state_fd, to, F_OK, 0) || renameat(orbit.state_fd, from, orbit.state_fd, to))
                unlinkat(orbit.state_fd, from, 0);
        }
        free(longs);
    }
    closedir(d);
}
static bool disk_read(const char *key, Buffer *buf, const char **mime) {
    for (size_t x = 0; x < 3; x++) {
        char name[160];
        disk_name(key, disk_exts[x], name, sizeof name);
        int fd = openat(orbit.state_fd, name, O_RDONLY | O_NOFOLLOW);
        if (fd < 0)
            continue;
        struct stat st;
        bool ok = false;
        if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 0 && st.st_size <= ART_MAX_BYTES) {
            unsigned char *data = malloc((size_t)st.st_size);
            if (data && read(fd, data, (size_t)st.st_size) == st.st_size && (*mime = sniff(data, (size_t)st.st_size))) {
                buf->data = data;
                buf->size = (size_t)st.st_size;
                ok = true;
            } else
                free(data);
        }
        close(fd);
        if (ok)
            return true;
    }
    return false;
}
static void disk_write(const char *key, const unsigned char *data, size_t size) {
    const char *mime = sniff(data, size);
    const char *ext = mime ? ext_of_mime(mime) : NULL;
    if (!ext)
        return;
    mkdirat(orbit.state_fd, "art", 0755);
    char name[160], tmp[176];
    disk_name(key, ext, name, sizeof name);
    snprintf(tmp, sizeof tmp, "%s.tmp", name);
    int fd = openat(orbit.state_fd, tmp, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0644);
    if (fd < 0)
        return;
    bool ok = write(fd, data, size) == (ssize_t)size;
    close(fd);
    if (!ok || renameat(orbit.state_fd, tmp, orbit.state_fd, name))
        unlinkat(orbit.state_fd, tmp, 0);
}

static ArtEntry *find(const char *key) {
    for (size_t i = 0; i < ART_ENTRIES; i++)
        if (art.entries[i].state != ART_EMPTY && !strcmp(art.entries[i].key, key))
            return &art.entries[i];
    return NULL;
}

/* Drops the least recently served images until the cache fits its budget. */
static void trim_locked(const ArtEntry *keep) {
    while (art.bytes > ART_BUDGET) {
        ArtEntry *oldest = NULL;
        for (size_t i = 0; i < ART_ENTRIES; i++) {
            ArtEntry *e = &art.entries[i];
            if (e->state == ART_READY && e != keep && (!oldest || e->used < oldest->used))
                oldest = e;
        }
        if (!oldest)
            return;
        art.bytes -= oldest->size;
        free(oldest->data);
        memset(oldest, 0, sizeof *oldest);
    }
}

/* ---- fetching every image ahead of time ----
 * One thread, started with the service (which the app restarts at every launch): it waits for the
 * catalogues, then walks them and keeps each image in <state dir>/art/ under the same key the app
 * asks with ("<id>#cover", "#hero", "#shotN"). art_get() reads that folder first, so a screen gets its
 * image straight from the console's storage, without a wait on a server. My NAS games come first with
 * everything they publish (cover, background, screenshots, video thumbnails); the public catalogue's
 * pictures are not kept. It skips what is already stored, stops at ART_DISK_BUDGET and
 * runs again when the catalogues change and every few hours. */
#define ART_DISK_BUDGET (1500LL * 1024 * 1024)
#define ART_PREFETCH_MAX 20000
#define ART_PREFETCH_START 3
#define ART_PREFETCH_AGAIN (6 * 3600)

static bool art_stopping(void) {
    pthread_mutex_lock(&art.mutex);
    bool stop = art.stop;
    pthread_mutex_unlock(&art.mutex);
    return stop;
}
static bool art_sleep(unsigned seconds) { /* false when the service is stopping */
    for (unsigned i = 0; i < seconds; i++) {
        if (art_stopping())
            return false;
        sleep(1);
    }
    return !art_stopping();
}
static long long disk_bytes(void) {
    int dir = openat(orbit.state_fd, "art", O_RDONLY | O_DIRECTORY);
    if (dir < 0)
        return 0;
    DIR *d = fdopendir(dir);
    if (!d) {
        close(dir);
        return 0;
    }
    long long total = 0;
    struct dirent *e;
    while ((e = readdir(d))) {
        struct stat st;
        if (e->d_name[0] != '.' && !fstatat(dirfd(d), e->d_name, &st, AT_SYMLINK_NOFOLLOW) && S_ISREG(st.st_mode))
            total += st.st_size;
    }
    closedir(d);
    return total;
}
static bool disk_has(const char *key) {
    for (size_t x = 0; x < 3; x++) {
        char name[160];
        disk_name(key, disk_exts[x], name, sizeof name);
        if (!faccessat(orbit.state_fd, name, F_OK, 0))
            return true;
    }
    return false;
}

typedef enum { PREFETCH_KEPT, PREFETCH_STORED, PREFETCH_FAILED, PREFETCH_NONE } PrefetchResult;
/* Stores one image of a game: already kept, stored now, failed, or the catalogue has no such image. */
static PrefetchResult prefetch_one(const char *id, const char *kind, long long *used) {
    char key[ART_KEY];
    snprintf(key, sizeof key, "%s#%s", id, kind);
    if (disk_has(key))
        return PREFETCH_KEPT;
    char urls[2][2048];
    size_t count = urls_for(id, !strcmp(kind, "hero"), shot_number(kind), urls); /* takes orbit.mutex itself */
    if (!count)
        return PREFETCH_NONE;
    Buffer buf = {0};
    const char *mime = NULL;
    char why[96] = {0};
    for (size_t u = 0; u < count && !mime; u++) {
        free(buf.data);
        buf = (Buffer){0};
        fetch(urls[u], &buf, &mime, why, sizeof why);
    }
    PrefetchResult result = PREFETCH_FAILED;
    if (mime && buf.size <= ART_MAX_BYTES) {
        disk_write(key, buf.data, buf.size);
        *used += (long long)buf.size;
        result = PREFETCH_STORED;
    }
    free(buf.data);
    return result;
}

/* How far the first pictures (covers and backgrounds) of every game on My NAS are saved, for the TV app's start-up
 * screen. Ready when a pass over the whole list has ended and the list has not grown since. */
static struct {
    pthread_mutex_t mutex;
    unsigned total, done;
    bool pass_done;
    size_t seen_entries; /* the catalogue's length when that pass began */
} art_progress_state = {.mutex = PTHREAD_MUTEX_INITIALIZER};

void art_progress(unsigned *total, unsigned *done, bool *ready) {
    size_t entries = 0;
    pthread_mutex_lock(&orbit.mutex);
    if (cJSON_IsArray(orbit.nas_catalog))
        entries = (size_t)cJSON_GetArraySize(orbit.nas_catalog);
    pthread_mutex_unlock(&orbit.mutex);
    pthread_mutex_lock(&art_progress_state.mutex);
    *total = art_progress_state.total;
    *done = art_progress_state.done;
    /* An empty catalogue has nothing to wait for. */
    *ready = entries == 0 || (art_progress_state.pass_done && art_progress_state.seen_entries == entries);
    pthread_mutex_unlock(&art_progress_state.mutex);
}
static void art_progress_set(unsigned total, unsigned done, bool pass_done, size_t entries) {
    pthread_mutex_lock(&art_progress_state.mutex);
    art_progress_state.total = total;
    art_progress_state.done = done;
    art_progress_state.pass_done = pass_done;
    art_progress_state.seen_entries = entries;
    pthread_mutex_unlock(&art_progress_state.mutex);
}

static volatile int art_rescan; /* set when the saved pictures were cleared: fetch them all again */

/* Size of the saved pictures, for Settings > Storage. */
long long art_cache_bytes(void) { return disk_bytes(); }

/* Deletes every saved picture; the prefetch thread then downloads them again. */
void art_cache_clear(void) {
    int dir = openat(orbit.state_fd, "art", O_RDONLY | O_DIRECTORY);
    if (dir >= 0) {
        DIR *d = fdopendir(dir);
        if (d) {
            struct dirent *e;
            while ((e = readdir(d)))
                if (e->d_name[0] != '.')
                    unlinkat(dirfd(d), e->d_name, 0);
            closedir(d);
        } else
            close(dir);
    }
    pthread_mutex_lock(&art.mutex);
    for (size_t i = 0; i < ART_ENTRIES; i++) {
        if (art.entries[i].state == ART_READY) {
            art.bytes -= art.entries[i].size;
            free(art.entries[i].data);
            memset(&art.entries[i], 0, sizeof art.entries[i]);
        }
    }
    pthread_mutex_unlock(&art.mutex);
    art_rescan = 1;
}

#define ART_PREFETCH_THREADS 16
typedef struct {
    char (*ids)[ART_KEY];
    size_t count, next, done, entries;
    long long used;
    size_t fetched, failed;
    pthread_mutex_t mutex;
} PrefetchPool;

static void *prefetch_pool_worker(void *arg) {
    PrefetchPool *pool = arg;
    for (;;) {
        pthread_mutex_lock(&pool->mutex);
        size_t i = pool->next++;
        bool over = i >= pool->count || pool->used >= ART_DISK_BUDGET || art_rescan;
        pthread_mutex_unlock(&pool->mutex);
        if (over || art_stopping()) {
            art_handles_free(); /* the connections are kept per thread */
            return NULL;
        }
        long long used = 0;
        size_t fetched = 0, failed = 0;
        const char *const kinds[2] = {"cover", "hero"};
        for (int k = 0; k < 2; k++) {
            PrefetchResult r = prefetch_one(pool->ids[i], kinds[k], &used);
            if (r == PREFETCH_STORED)
                fetched++;
            else if (r == PREFETCH_FAILED)
                failed++;
        }
        pthread_mutex_lock(&pool->mutex);
        pool->used += used;
        pool->fetched += fetched;
        pool->failed += failed;
        pool->done += 2;
        art_progress_set((unsigned)(pool->count * 2), (unsigned)pool->done, false, pool->entries);
        pthread_mutex_unlock(&pool->mutex);
    }
}

static void *prefetch_worker(void *unused) {
    (void)unused;
    char (*ids)[ART_KEY] = malloc((size_t)ART_PREFETCH_MAX * ART_KEY);
    if (!ids)
        return NULL;
    size_t last_count = 0;
    time_t last_pass = 0;
    disk_migrate();
    bool alive = art_sleep(ART_PREFETCH_START);
    while (alive) {
        if (art_rescan) {
            art_rescan = 0;
            last_count = 0;
        }
        size_t count = 0, entries = 0;
        pthread_mutex_lock(&orbit.mutex);
        if (cJSON_IsArray(orbit.nas_catalog))
            entries = (size_t)cJSON_GetArraySize(orbit.nas_catalog);
        /* Only My NAS: its games are the ones shown, so the public catalogue's pictures are not kept. */
        const cJSON *entry;
        cJSON_ArrayForEach(entry, orbit.nas_catalog) {
            const char *id = json_text(entry, "gameId");
            /* The TV shows pictures for games and applications only: not for updates and DLC (their rows
             * are "<title>-<file>"), which show their game's. */
            const char *tag = json_text(entry, "tagline");
            if (!strcasecmp(tag, "DLC") || !strcasecmp(tag, "Update") || !strcasecmp(tag, "Patch") || *json_text(entry, "addonId") ||
                (title_prefix(id) && id[9] == '-'))
                continue;
            if (count < ART_PREFETCH_MAX && *id && strlen(id) < 64 && art_identifier(id) && strncmp(id, "local-", 6)) {
                /* One cover and background per title: an update or a DLC of a game already listed adds nothing. */
                bool seen = false;
                if (title_prefix(id))
                    for (size_t j = 0; j < count && !seen; j++)
                        seen = title_prefix(ids[j]) && !strncmp(ids[j], id, 9);
                if (!seen)
                    copy_text(ids[count++], ART_KEY, id);
            }
        }
        pthread_mutex_unlock(&orbit.mutex);
        /* Nothing to fetch yet (the catalogue is still loading), or nothing new since the last pass. */
        if (!count || (count == last_count && time(NULL) - last_pass < ART_PREFETCH_AGAIN)) {
            if (!count && entries > 0)
                art_progress_set(0, 0, true, entries); /* only pictures that are not fetched: nothing to wait for */
            else if (count) { /* a catalogue change without new games: nothing more to fetch */
                pthread_mutex_lock(&art_progress_state.mutex);
                if (art_progress_state.pass_done)
                    art_progress_state.seen_entries = entries;
                pthread_mutex_unlock(&art_progress_state.mutex);
            }
            alive = art_sleep(3);
            continue;
        }
        long long used = disk_bytes();
        size_t fetched = 0, failed = 0;
        char line[160];
        snprintf(line, sizeof line, "Orbit art: prefetch pass starts: %zu games on My NAS, %lld KB on disk\n", count, used / 1024);
        art_log_file(line);
        /* Every cover and background, which the start-up screen waits for, several at a time. Screenshots and video
         * thumbnails are not kept: the app shows them from the internet as they are asked for. */
        art_progress_set((unsigned)(count * 2), 0, false, entries);
        {
            PrefetchPool pool = {.ids = ids, .count = count, .next = 0, .done = 0, .entries = entries, .used = used, .fetched = 0, .failed = 0};
            pthread_mutex_init(&pool.mutex, NULL);
            pthread_t workers[ART_PREFETCH_THREADS];
            size_t started = 0;
            for (; started < ART_PREFETCH_THREADS; started++)
                if (pthread_create(&workers[started], NULL, prefetch_pool_worker, &pool))
                    break;
            if (!started)
                prefetch_pool_worker(&pool);
            for (size_t w = 0; w < started; w++)
                pthread_join(workers[w], NULL);
            used = pool.used;
            fetched = pool.fetched;
            failed = pool.failed;
            alive = alive && !art_stopping();
            pthread_mutex_destroy(&pool.mutex);
        }
        /* The disk budget or a rescan can end the pass early: the screen has waited long enough. */
        art_progress_set((unsigned)(count * 2), (unsigned)(count * 2), true, entries);
        snprintf(line, sizeof line, "Orbit art: prefetch pass: %zu games, %zu stored, %zu failed, %lld KB on disk\n", count, fetched,
                 failed, used / 1024);
        fputs(line, stdout);
        art_log_file(line);
        last_count = count;
        last_pass = time(NULL);
        if (alive)
            alive = art_sleep(3);
    }
    art_handles_free();
    free(ids);
    return NULL;
}

static void *worker(void *unused) {
    (void)unused;
    pthread_mutex_lock(&art.mutex);
    while (!art.stop) {
        if (!art.queued) {
            pthread_cond_wait(&art.changed, &art.mutex);
            continue;
        }
        /* Newest first, like the app: what is on screen now was asked for last,
         * and what the player scrolled past is served when there is time. */
        char key[ART_KEY];
        copy_text(key, sizeof key, art.queue[art.queued - 1]);
        ArtEntry *queued = find(key);
        double waited = queued ? art_now() - queued->queued_at : 0;
        art.queued--;
        pthread_mutex_unlock(&art.mutex);

        char game[ART_KEY], urls[2][2048];
        copy_text(game, sizeof game, key);
        char *hash = strchr(game, '#');
        bool hero = hash && !strcmp(hash + 1, "hero");
        int shot = hash ? shot_number(hash + 1) : 0;
        const char *trending_field = !hash                                 ? NULL
                                     : !strcmp(hash + 1, "trendingHero")    ? "trendingHero"
                                     : !strcmp(hash + 1, "trendingLogo")    ? "trendingLogo"
                                     : !strcmp(hash + 1, "trendingButton") ? "trendingButton"
                                                                            : NULL;
        if (hash)
            *hash = 0;
        size_t count = trending_field ? trending_url_for(game, trending_field, urls[0])
                                       : urls_for(game, hero, shot, urls);
        Buffer buf = {0};
        const char *mime = NULL;
        char why[96] = {0};
        double fetch_start = art_now();
        FetchTiming timing = {0};
        bool kept = disk_read(key, &buf, &mime);
        for (size_t i = 0; i < count && !mime; i++) {
            free(buf.data);
            buf = (Buffer){0};
            fetch(urls[i], &buf, &mime, why, sizeof why);
            timing = art_timing;
        }
        if (mime && !kept)
            disk_write(key, buf.data, buf.size);
        /* One line per fetch: queue wait, TLS done, first byte, whole transfer. */
        char line[400];
        snprintf(line, sizeof line,
                 "Orbit art: %s wait=%.0fms %s dns=%.0fms tcp=%.0fms tls=%.0fms first-byte=%.0fms "
                 "transfer=%.0fms fetch=%.0fms %zuB %s\n",
                 key, waited * 1000, timing.new_connections ? "new-conn" : "reused",
                 timing.dns * 1000, timing.connect * 1000, timing.tls * 1000,
                 timing.first_byte * 1000, timing.total * 1000, (art_now() - fetch_start) * 1000, buf.size,
                 mime ? "ok" : (count ? why : "no url"));
        fputs(line, stdout);
        art_log_file(line);
        if (!count)
            copy_text(why, sizeof why, "no usable image address in the catalogue row");

        pthread_mutex_lock(&art.mutex);
        ArtEntry *e = find(key);
        if (!e || e->state != ART_PENDING) {
            free(buf.data);
            continue;
        }
        e->used = time(NULL);
        if (mime) {
            e->state = ART_READY;
            e->data = buf.data;
            e->size = buf.size;
            copy_text(e->mime, sizeof e->mime, mime);
            art.bytes += buf.size;
            trim_locked(e);
        } else {
            free(buf.data);
            e->state = ART_FAILED;
            e->failed_at = time(NULL);
            copy_text(e->why, sizeof e->why, why);
        }
    }
    pthread_mutex_unlock(&art.mutex);
    art_handles_free();
    return NULL;
}

/* The catalogue row that best stands for a title ID, across the public catalogue and My NAS: the
 * game itself before an app, an app before DLC, DLC before updates (all of them carry the game's
 * title ID, and only the game has the game's own cover). Only rows of enabled sources count.
 * orbit.mutex must be held. */
const cJSON *catalog_best_row_locked(const char *title_id) {
    const cJSON *best = NULL, *entry;
    int best_rank = 99;
    const cJSON *lists[2] = {orbit.catalog, orbit.nas_catalog};
    for (size_t l = 0; l < 2; l++)
        cJSON_ArrayForEach(entry, lists[l]) {
            if (strcasecmp(json_text(entry, "titleId"), title_id) ||
                !source_enabled_locked(release_find(json_text(entry, "id"))))
                continue;
            const char *tag = json_text(entry, "tagline");
            int rank = !strcmp(tag, "UPDATES") ? 3 : !strcmp(tag, "DLC") ? 2 : !strcmp(tag, "APPS") ? 1 : 0;
            if (rank < best_rank) {
                best = entry;
                best_rank = rank;
            }
        }
    return best;
}

/* The icon the console keeps for an installed game ("local-<title id>"): the cover for games the
 * catalogue does not list. Read from the console's own files, never from the network. */
static int art_local(const char *title_id, bool hero, unsigned char **data, size_t *size, char *mime,
                     size_t mime_cap, char *why, size_t why_cap) {
    /* "dlc-<game id>-<label>": the icon inside that DLC's package, which Orbit read from the NAS when it
     * listed it; a DLC without one shows its game's icon. */
    if (!strncmp(title_id, "dlc-", 4) && strlen(title_id) > 14 && title_id[13] == '-') {
        char game[10];
        memcpy(game, title_id + 4, 9);
        game[9] = 0;
        if (!hero && gameupdates_dlc_icon(game, title_id + 14, data, size)) {
            copy_text(mime, mime_cap, "image/png");
            return 200;
        }
        return art_local(game, hero, data, size, mime, mime_cap, why, why_cap);
    }
    bool shaped = strlen(title_id) == 9 && (!strncmp(title_id, "PPSA", 4) || !strncmp(title_id, "CUSA", 4));
    for (int i = 4; shaped && i < 9; i++)
        shaped = title_id[i] >= '0' && title_id[i] <= '9';
    if (!shaped || hero) {
        if (why_cap)
            copy_text(why, why_cap, "not an installed game's icon");
        return 404;
    }
    /* Where the game's folder can be: the console's own app folder, homebrew on the internal drive or
     * on a USB drive (with or without a homebrew folder), then the console's metadata copy. */
    static const char *const folders[] = {"/user/app/%s", "/data/homebrew/%s", "/mnt/usb%d/%s", "/mnt/usb%d/homebrew/%s",
                                          "/user/appmeta/%s", "/user/appmeta/%s_00"};
    static const char *const files[] = {"/sce_sys/icon0.png", "/icon0.png"};
    for (size_t i = 0; i < 2 + 2 * 8 + 2; i++) {
        size_t f = i < 2 ? i : i < 18 ? 2 + (i - 2) / 8 : i - 18 + 4;
        int usb = i >= 2 && i < 18 ? (int)((i - 2) % 8) : 0;
        bool by_usb = f == 2 || f == 3;
        for (size_t k = 0; k < 2; k++) {
            if (f >= 4 && k == 1) continue; /* the metadata folders only hold icon0.png itself */
            char folder[160], path[1100];
            if (by_usb) snprintf(folder, sizeof folder, folders[f], usb, title_id);
            else snprintf(folder, sizeof folder, folders[f], title_id);
            snprintf(path, sizeof path, "%s%s%s", orbit.system_root, folder, files[f >= 4 ? 1 : k]);
            unsigned char *bytes = NULL;
            size_t length = 0;
            if (read_regular_file(path, 4u * 1024 * 1024, &bytes, &length))
                continue;
            if (length < 8 || memcmp(bytes, "\x89PNG\r\n\x1a\n", 8)) {
                free(bytes);
                continue;
            }
            *data = bytes;
            *size = length;
            copy_text(mime, mime_cap, "image/png");
            return 200;
        }
    }
    /* No icon file on the console (the game is not installed, or is only listed): the catalogue's cover. */
    char catalogue_id[64] = "";
    pthread_mutex_lock(&orbit.mutex);
    const cJSON *row = catalog_best_row_locked(title_id);
    if (row)
        copy_text(catalogue_id, sizeof catalogue_id, json_text(row, "gameId"));
    pthread_mutex_unlock(&orbit.mutex);
    if (*catalogue_id && art_identifier(catalogue_id))
        return art_get(catalogue_id, "cover", data, size, mime, mime_cap, why, why_cap);
    if (why_cap)
        copy_text(why, why_cap, "neither the console nor the catalogue has an image for this game");
    return 404;
}

/* A best-effort, synchronous copy of a game's cover to a file under Orbit's own
 * state directory, for the one case that needs actual bytes on disk: the PS5's
 * own install notification, unlike the title it is given directly, can only
 * show an icon it reads from local storage itself. Bypasses the worker/cache
 * in art_get() (pending-result semantics do not fit a one-shot need here) and
 * never blocks long: on any failure the file is left absent and the caller
 * proceeds without an icon rather than delaying or failing the install. */
bool art_save_install_icon(const char *game_id, const char *filename) {
    if (!art_identifier(game_id) || !strncmp(game_id, "local-", 6))
        return false;
    char urls[2][2048];
    size_t count = urls_for(game_id, false, 0, urls);
    bool ok = false;
    for (size_t i = 0; i < count && !ok; i++) {
        Buffer buf = {0};
        const char *mime;
        char why[128];
        if (fetch(urls[i], &buf, &mime, why, sizeof why) && buf.size) {
            int fd = openat(orbit.state_fd, filename, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0644);
            if (fd >= 0) {
                ok = write(fd, buf.data, buf.size) == (ssize_t)buf.size;
                close(fd);
                if (!ok)
                    unlinkat(orbit.state_fd, filename, 0);
            }
        }
        free(buf.data);
    }
    return ok;
}

int art_get(const char *game_id, const char *kind, unsigned char **data, size_t *size, char *mime,
            size_t mime_cap, char *why, size_t why_cap) {
    *data = NULL;
    if (why_cap)
        why[0] = 0;
    *size = 0;
    bool hero = !strcmp(kind, "hero");
    int shot = shot_number(kind);
    const char *trending_field = !strcmp(kind, "trendingHero")   ? "trendingHero"
                                 : !strcmp(kind, "trendingLogo") ? "trendingLogo"
                                 : !strcmp(kind, "trendingButton") ? "trendingButton"
                                                                   : NULL;
    if (!art_identifier(game_id) || (!hero && !shot && !trending_field && strcmp(kind, "cover")))
        return 404;
    if (!strncmp(game_id, "local-", 6)) {
        /* Trending's curated images are editorial-only: a console-local game (not
         * in the catalogue) never has them. */
        if (trending_field)
            return 404;
        return art_local(game_id + 6, hero, data, size, mime, mime_cap, why, why_cap);
    }
    char urls[2][2048];
    size_t url_count = trending_field ? trending_url_for(game_id, trending_field, urls[0])
                                       : urls_for(game_id, hero, shot, urls);
    if (!url_count) {
        if (why_cap)
            copy_text(why, why_cap, "no such game, source off, or no image address for it");
        return 404;
    }
    char key[ART_KEY];
    snprintf(key, sizeof key, "%s#%s", game_id, kind);
    /* Kept on the console already (the prefetch above, or an earlier visit): served at once. */
    {
        Buffer kept = {0};
        const char *kept_mime = NULL;
        if (disk_read(key, &kept, &kept_mime)) {
            *data = kept.data;
            *size = kept.size;
            copy_text(mime, mime_cap, kept_mime);
            return 200;
        }
    }
    time_t now = time(NULL);
    int code = 202;
    pthread_mutex_lock(&art.mutex);
    ArtEntry *e = find(key);
    if (e && e->state == ART_READY) {
        *data = malloc(e->size);
        if (*data) {
            memcpy(*data, e->data, e->size);
            *size = e->size;
            copy_text(mime, mime_cap, e->mime);
            e->used = now;
            code = 200;
        } else {
            code = 503;
        }
    } else if (e && e->state == ART_PENDING) {
        code = 202;
    } else if (e && e->state == ART_FAILED && now - e->failed_at < ART_RETRY_FAILED) {
        code = 502;
        if (why_cap)
            copy_text(why, why_cap, e->why);
    } else if (!art.started) {
        code = 503;
    } else {
        /* A full queue gives up its oldest request (long since scrolled past)
         * instead of refusing the one the player is looking at. */
        if (art.queued == ART_QUEUE) {
            ArtEntry *old = find(art.queue[0]);
            if (old && old->state == ART_PENDING)
                memset(old, 0, sizeof *old);
            memmove(art.queue[0], art.queue[1], (art.queued - 1) * ART_KEY);
            art.queued--;
        }
        /* A free slot, else the least recently used finished one. */
        for (size_t i = 0; i < ART_ENTRIES && !e; i++)
            if (art.entries[i].state == ART_EMPTY)
                e = &art.entries[i];
        for (size_t i = 0; i < ART_ENTRIES && (!e || e->state != ART_EMPTY); i++) {
            ArtEntry *c = &art.entries[i];
            if (c->state != ART_PENDING && (!e || c->used < e->used))
                e = c;
        }
        if (!e) {
            code = 503;
        } else {
            if (e->state == ART_READY)
                art.bytes -= e->size;
            free(e->data);
            memset(e, 0, sizeof *e);
            copy_text(e->key, sizeof e->key, key);
            e->state = ART_PENDING;
            e->used = now;
            e->queued_at = art_now();
            copy_text(art.queue[art.queued++], ART_KEY, key);
            pthread_cond_signal(&art.changed);
        }
    }
    pthread_mutex_unlock(&art.mutex);
    return code;
}

int art_start(void) {
    pthread_attr_t attr;
    if (pthread_attr_init(&attr))
        return -1;
    int rc = pthread_attr_setstacksize(&attr, ORBIT_THREAD_STACK);
    pthread_mutex_lock(&art.mutex);
    for (size_t i = 0; !rc && i < ART_WORKERS; i++) {
        rc = pthread_create(&art.threads[i], &attr, worker, NULL);
        if (!rc)
            art.started++;
    }
    if (!rc && !pthread_create(&art.prefetch, &attr, prefetch_worker, NULL))
        art.prefetching = true; /* the covers are a convenience: a failure to start it is not one for the service */
    pthread_mutex_unlock(&art.mutex);
    pthread_attr_destroy(&attr);
    return rc ? -1 : 0;
}

void art_stop(void) {
    pthread_mutex_lock(&art.mutex);
    size_t started = art.started;
    art.stop = true;
    pthread_cond_broadcast(&art.changed);
    pthread_mutex_unlock(&art.mutex);
    for (size_t i = 0; i < started; i++)
        pthread_join(art.threads[i], NULL);
    if (art.prefetching)
        pthread_join(art.prefetch, NULL);
    art.prefetching = false;
    for (size_t i = 0; i < ART_ENTRIES; i++)
        free(art.entries[i].data);
    memset(art.entries, 0, sizeof art.entries);
    art.bytes = 0;
}
