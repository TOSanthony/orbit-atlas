/* Géode - the persistent self-update service.
 *
 * Unlike geode_install.c (the one-shot installer used for ordinary game installs, which keeps
 * nothing and exits after each request), this one stays running: it takes root once when it starts
 * and never gives it back - the same thing etaHEN's own package installer does - and then serves
 * every self-update request for as long as the console stays on, instead of a fresh
 * escalate()/install()/exit() cycle per update.
 *
 * That one-shot cycle (see geode_install.c's history) reliably powered the console off a few seconds
 * to a couple of minutes after installing, on real hardware, in every variant tried: a blind wait
 * before replacing, an active wait for the title id to actually clear first, with the escalated
 * rights restored before exiting, and with them deliberately left in place instead. All four crashed
 * the same way. Staying resident and escalating only once, at startup, long before any install is
 * ever asked for, is the one thing this payload does differently from every one of those attempts -
 * modelled directly on etaHEN's own package installer, which empirically does not have this problem.
 *
 * The TV app talks to this service through plain files in the app's own download0 folder, the one
 * place both the app's sandbox and this unsandboxed process can reach - the same mechanism every
 * other exchange in this project already uses (the one-shot installer's own install-request.txt,
 * the downloaded package itself). A first attempt used a Unix socket instead: the service itself
 * started and escalated correctly, but every connection the app made to it arrived with zero bytes
 * of data, request after request - a Unix-domain-socket connection evidently does not cross this
 * sandbox boundary the way a plain file read or write does, even though both ends resolve to the
 * same directory. Files are what is actually proven to work here, so that is what this uses:
 *   - geode-update-request.txt: uri \t content_id \t name \n, written by the app, read once and
 *     deleted by this service.
 *   - geode-update-ack.txt: '1' (accepted) or '0' (refused), written right away so the app knows
 *     before it closes itself - the actual install happens after that, same as the one-shot payload
 *     did.
 * A lock file (geode-updated.lock, held with flock() for as long as this process runs) is the
 * single-instance check: if another copy already holds it, a new one sent by the app lets it be and
 * exits immediately, the same as the socket version did - the app resends this payload whenever it
 * sees no service running, not knowing whether one already is. */
#include <dlfcn.h>
#include <stdarg.h>
#include <stdbool.h>
#include <errno.h>
#include <fcntl.h>
#include <ps5/kernel.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static const char version_tag[] = "Orbit-Updater/1.0.0";

extern int sceKernelLoadStartModule(const char *, size_t, const void *, unsigned, void *, int *);
/* Resolvable directly in the ELF loader's process, like the one-shot payload also relies on. */
extern int sceLncUtilGetAppId(const char *title_id);

#define APP_CLOSE_TIMEOUT_MS 30000
#define APP_CLOSE_POLL_MS 200
#define GEODE_TITLE_ID "PPSA99178"
#define GEODE_CONTENT_ID "UP9000-PPSA99178_00-GEODETV000000001"

typedef struct {
    const char *uri, *extra_uri, *scenario, *content_id, *name, *icon;
    uint64_t reserved[8];
} PackageMetadata;
typedef struct { char content_id[48]; int type, platform; } PackageInfo;
typedef struct { char languages[30][8], scenarios[64][3], contents[64][48], reserved[6480]; } PlayGo;
typedef struct { int32_t code, version; char description[512], type[9]; } InstallError;
typedef struct {
    char state[16], source[8]; uint32_t remaining;
    uint64_t received, initial_chunk, total; uint32_t promote;
    InstallError error; int32_t local_percent; bool copy_only;
    char reserved[256];
} InstallStatus;

static int (*initialize)(void), (*terminate)(void);
static int (*install_package)(const PackageMetadata *, PackageInfo *, PlayGo *);
static int (*install_status)(const char *, InstallStatus *);

/* Where the TV app keeps its files: its own download0, seen from outside its sandbox. The same
 * directory the one-shot payload uses, and the only one both it and this unsandboxed process can
 * both reach - which is also where the request/ack/lock files go. */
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
    snprintf(path, sizeof path, "%s/install-payload.log", log_dir);
    FILE *f = fopen(path, "a");
    if (!f) return;
    va_list args;
    va_start(args, format);
    fprintf(f, "%ld updater: ", (long)time(NULL));
    vfprintf(f, format, args);
    fputc('\n', f);
    va_end(args);
    fclose(f);
}

static void *symbol(const char *name, uint32_t handle) {
    void *value = dlsym(RTLD_DEFAULT, name);
    return value ? value : (void *)kernel_dynlib_dlsym(getpid(), handle, name);
}

static int prepare(void) {
    int module = sceKernelLoadStartModule("/system/common/lib/libSceAppInstUtil.sprx", 0, NULL, 0, NULL, NULL);
    uint32_t handle = 0;
    if (kernel_dynlib_handle(-1, "libSceAppInstUtil.sprx", &handle) && module >= 0) handle = (uint32_t)module;
    initialize = symbol("sceAppInstUtilInitialize", handle);
    terminate = symbol("sceAppInstUtilTerminate", handle);
    install_package = symbol("sceAppInstUtilInstallByPackage", handle);
    install_status = symbol("sceAppInstUtilGetInstallStatus", handle);
    say("module 0x%08x symbols init=%d install=%d status=%d", (unsigned)module, initialize != NULL, install_package != NULL,
        install_status != NULL);
    if (!initialize || !install_package || !install_status) return -1;
    return initialize();
}

/* Taken once, here, and never given back for as long as this service runs - see the file header. */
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

static void request_paths(char *request, size_t rsize, char *ack, size_t asize) {
    snprintf(request, rsize, "%s/geode-update-request.txt", dir);
    snprintf(ack, asize, "%s/geode-update-ack.txt", dir);
}

/* Writes `text` to `path` as a whole: a temporary file first, then renamed into place, so whichever
 * side reads it never sees a half-written one. */
static void write_whole(const char *path, const char *text, size_t length) {
    char tmp[320];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    if (!f) return;
    fwrite(text, 1, length, f);
    fclose(f);
    rename(tmp, path);
}

/* Reads one line's worth of a small request file; returns the byte count read, 0 if it is not there
 * yet or empty. */
static size_t read_request(const char *path, char *buf, size_t size) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    size_t got = fread(buf, 1, size - 1, f);
    fclose(f);
    buf[got] = 0;
    return got;
}

/* Handles one request file to completion: parses it, acknowledges it, waits for Géode to actually
 * be gone, then asks the console to install the update. Never restores anything - this process
 * stays escalated for its whole life, taken once at startup. */
static void handle_request(char *buf, size_t got, const char *ack_path, int ready) {
    char *nl = strchr(buf, '\n');
    if (nl) *nl = 0;
    char *uri = buf, *cid = strchr(uri, '\t');
    char *name = NULL;
    if (cid) {
        *cid++ = 0;
        name = strchr(cid, '\t');
        if (name) *name++ = 0;
    }
    const char ack = (ready && cid && *uri) ? '1' : '0';
    write_whole(ack_path, &ack, 1);
    if (ack != '1') {
        say("request refused: ready=%d cid=%s uri=%s got=%zu", ready, cid ? "yes" : "no", *uri ? "yes" : "no", got);
        return;
    }

    say("waiting for the app to close");
    int waited = 0;
    while (sceLncUtilGetAppId(GEODE_TITLE_ID) >= 0 && waited < APP_CLOSE_TIMEOUT_MS) {
        usleep(APP_CLOSE_POLL_MS * 1000);
        waited += APP_CLOSE_POLL_MS;
    }
    usleep(500000);
    say("app closed after %d ms%s", waited, waited >= APP_CLOSE_TIMEOUT_MS ? " (timed out, continuing anyway)" : "");

    static char local_uri[320];
    snprintf(local_uri, sizeof local_uri, "%s/%s", dir, uri);
    PackageMetadata meta = {0};
    static PackageInfo info;
    static PlayGo playgo;
    memset(&info, 0, sizeof info);
    memset(&playgo, 0, sizeof playgo);
    meta.uri = local_uri; meta.extra_uri = ""; meta.scenario = "";
    meta.content_id = cid; meta.name = name && *name ? name : "G\xC3\xA9ode"; meta.icon = "";
    say("install geode-app: %s (content '%s')", local_uri, cid);
    int rc = install_package(&meta, &info, &playgo);
    say("install geode-app -> 0x%08x", (unsigned)rc);
    if (rc == 0) {
        for (int round = 0; round < 6; round++) {
            sleep(1);
            InstallStatus value;
            memset(&value, 0, sizeof value);
            if (install_status(GEODE_CONTENT_ID, &value)) break;
            value.state[sizeof value.state - 1] = 0;
            say("status %s: %s %llu/%llu error %d", GEODE_CONTENT_ID, value.state,
                (unsigned long long)value.received, (unsigned long long)value.total, value.error.code);
            if (strcmp(value.state, "error") == 0 || strcmp(value.state, "done") == 0) break;
        }
    }
}

int main(void) {
    if (resolve_dir()) {
        say("start %s: no known directory found", version_tag);
        return 1;
    }
    char lock_path[300], request_path[300], ack_path[300];
    snprintf(lock_path, sizeof lock_path, "%s/geode-updated.lock", dir);
    request_paths(request_path, sizeof request_path, ack_path, sizeof ack_path);

    // Single instance: held for as long as this process runs, released automatically if it ever
    // dies. A new one sent by the app while this is still up fails to lock and exits quietly - the
    // app resends this payload whenever it sees no service running, not knowing whether one already
    // is.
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
    unlink(request_path); // a stale request left over from before this service was last up
    unlink(ack_path);

    const int code = prepare();
    const int escalated = code ? -1 : escalate();
    say("start %s: ready at %s, module 0x%08x, rights %s", version_tag, dir, (unsigned)code,
        code ? "not needed yet" : (escalated == 0 ? "taken" : "refused"));

    for (;;) {
        char buf[700];
        const size_t got = read_request(request_path, buf, sizeof buf);
        if (got > 0) {
            unlink(request_path); // read once; never processed twice even if handling takes a while
            handle_request(buf, got, ack_path, !code && escalated == 0);
        }
        usleep(300000);
    }
}
