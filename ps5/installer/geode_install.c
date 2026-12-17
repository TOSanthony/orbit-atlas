/* Géode - the one-shot installer payload.
 *
 * It has no server and no state. The TV app writes install-request.txt (one package per line:
 * id, address, content id, name, separated by tabs), sends this program to the console's ELF loader, and
 * this program hands each package to the console's own installer, which downloads and installs it and shows
 * its progress itself. The answer goes to install-result.txt, then the program ends.
 *
 * The installer's ABI is the one documented by ps5-payload-dev/websrv (PKGInstall). */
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
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* The release version: the TV app reads it from this string (its HTTP user agent in the old payload) to
 * choose between this copy and another saved on the console. */
static const char version_tag[] = "Orbit-Store/3.0.0";

extern int sceKernelLoadStartModule(const char *, size_t, const void *, unsigned, void *, int *);
/* Resolvable directly in the ELF loader's process, unlike libSceAppInstUtil.sprx below, which this
 * program loads itself: the same declaration other PS5 homebrew payloads (e.g. a relauncher sent to the
 * same loader) use to find out whether a title has actually finished closing. */
extern int sceLncUtilGetAppId(const char *title_id);

/* How long to wait for Géode to be fully gone before giving up and asking the console anyway. */
#define APP_CLOSE_TIMEOUT_MS 30000
#define APP_CLOSE_POLL_MS 200
#define GEODE_TITLE_ID "PPSA99178"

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

/* Where the TV app keeps its files: its own download0, seen from outside its sandbox. */
static const char *const dirs[] = {
    "/mnt/sandbox/PPSA99178_000/download0/orbit-store",
    "/download0/orbit-store",
    "/data/orbit-store",
};
static char dir[256];
/* The journal goes where it outlives the app: Géode's own sandbox vanishes when it quits. */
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
    fprintf(f, "%ld ", (long)time(NULL));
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

/* What escalate() overwrites, so it can be put back before this program exits: a process is not meant to
 * end its life with a forged root/jaildir and a system authid, and nothing here ever restored the ones it
 * started with. */
typedef struct {
    uid_t uid, ruid, svuid;
    gid_t rgid, svgid;
    intptr_t rootdir, jaildir;
    uint64_t authid;
    uint8_t caps[16], attrs[32];
} Credentials;

static void save_credentials(Credentials *saved) {
    const pid_t pid = getpid();
    saved->uid = kernel_get_ucred_uid(pid);
    saved->ruid = kernel_get_ucred_ruid(pid);
    saved->svuid = kernel_get_ucred_svuid(pid);
    saved->rgid = kernel_get_ucred_rgid(pid);
    saved->svgid = kernel_get_ucred_svgid(pid);
    saved->rootdir = kernel_get_proc_rootdir(pid);
    saved->jaildir = kernel_get_proc_jaildir(pid);
    saved->authid = kernel_get_ucred_authid(pid);
    kernel_get_ucred_caps(pid, saved->caps);
    kernel_get_ucred_attrs(pid, saved->attrs);
}

static void restore_credentials(const Credentials *saved) {
    const pid_t pid = getpid();
    kernel_set_ucred_uid(pid, saved->uid);
    kernel_set_ucred_ruid(pid, saved->ruid);
    kernel_set_ucred_svuid(pid, saved->svuid);
    kernel_set_ucred_rgid(pid, saved->rgid);
    kernel_set_ucred_svgid(pid, saved->svgid);
    if (saved->rootdir) kernel_set_proc_rootdir(pid, saved->rootdir);
    if (saved->jaildir) kernel_set_proc_jaildir(pid, saved->jaildir);
    kernel_set_ucred_authid(pid, saved->authid);
    kernel_set_ucred_caps(pid, saved->caps);
    kernel_set_ucred_attrs(pid, saved->attrs);
}

/* Replacing an installed app needs the installer's own rights (what the package installer of etaHEN runs with):
 * root, out of the sandbox, the system install authid. The payload takes them for this one installation, and
 * restore_credentials() puts its own rights back once that install call returns, before it exits. */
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

static void clean(char *s) {
    for (; *s; s++)
        if (*s == '\t' || *s == '\r' || *s == '\n') *s = ' ';
}

int main(void) {
    char request[400];
    FILE *in = NULL;
    for (size_t i = 0; i < sizeof dirs / sizeof *dirs && !in; i++) {
        snprintf(dir, sizeof dir, "%s", dirs[i]);
        snprintf(request, sizeof request, "%s/install-request.txt", dir);
        in = fopen(request, "r");
    }
    if (!in) {
        dir[0] = 0;
        say("start %s: no install-request.txt found", version_tag);
        return 1;
    }
    /* Everything is read into memory right now: the app may quit (and take its folder with it) at any moment. */
    static char text[18000];
    size_t used = fread(text, 1, sizeof text - 1, in);
    text[used] = 0;
    fclose(in);
    unlink(request);
    char result[400];
    snprintf(result, sizeof result, "%s/install-result.txt", dir);
    FILE *out = fopen(result, "w");
    say("start %s: request of %zu bytes read from %s (result file %s)", version_tag, used, dir, out ? "open" : "unavailable");
    int code = prepare();
    say("initialize 0x%08x", (unsigned)code);

    char line[4600];
    char started[16][64];
    int count = 0;
    char *cursor = text;
    while (*cursor) {
        char *eol = strchr(cursor, '\n');
        size_t len = eol ? (size_t)(eol - cursor) : strlen(cursor);
        if (len >= sizeof line) len = sizeof line - 1;
        memcpy(line, cursor, len);
        line[len] = 0;
        cursor += eol ? (size_t)(eol - cursor) + 1 : strlen(cursor);
        char *id = line, *uri = strchr(id, '\t');
        if (!uri) continue;
        *uri++ = 0;
        char *cid = strchr(uri, '\t');
        if (!cid) continue;
        *cid++ = 0;
        char *name = strchr(cid, '\t');
        if (!name) continue;
        *name++ = 0;
        char *icon = strchr(name, '\t');
        if (icon) *icon++ = 0;
        else icon = name + strlen(name);
        icon[strcspn(icon, "\r\n")] = 0;
        name[strcspn(name, "\r\n")] = 0;
        char message[300] = "";
        if (code) {
            snprintf(message, sizeof message, "The PS5 package installer is unavailable (0x%08x).", (unsigned)code);
            if (out) fprintf(out, "%s\trefused\t%d\t%s\n", id, code, message);
            continue;
        }
        PackageMetadata meta = {0};
        static PackageInfo info;
        static PlayGo playgo;
        memset(&info, 0, sizeof info);
        memset(&playgo, 0, sizeof playgo);
        meta.uri = uri; meta.extra_uri = ""; meta.scenario = ""; meta.content_id = cid; meta.name = name; meta.icon = icon;
        /* Géode's own update: the app closes itself right after sending it. Earlier, this waited a flat 10s
         * and then asked the console to replace the title with its content id blanked out, so the console
         * would not recognize it as the installed/still-running title and refuse (0x80b22404) - but that
         * also meant the real replace could start before the title had actually finished closing, which is
         * exactly the state sceAppInstUtilInstallByPackage is not meant to be called in. Now this actively
         * waits for Géode's process to be gone (like a relauncher payload would, before relaunching it) and
         * keeps the real content id, so the console's own "is this already installed" check applies as
         * normal instead of being defeated. The app can only name its package by a bare file name (its own
         * view of its sandbox does not match this program's, once escalated): this rebuilds the full path
         * from the directory the request itself was found in, which this program already resolved correctly
         * from outside that sandbox. */
        static char local_uri[320];
        Credentials saved_creds;
        int escalated = 0;
        if (!strcmp(id, "geode-app")) {
            say("waiting for the app to close");
            int waited = 0;
            while (sceLncUtilGetAppId(GEODE_TITLE_ID) >= 0 && waited < APP_CLOSE_TIMEOUT_MS) {
                usleep(APP_CLOSE_POLL_MS * 1000);
                waited += APP_CLOSE_POLL_MS;
            }
            usleep(500000);
            say("app closed after %d ms%s", waited, waited >= APP_CLOSE_TIMEOUT_MS ? " (timed out, continuing anyway)" : "");
            save_credentials(&saved_creds);
            escalated = 1;
            say("rights for the installation: %s", escalate() == 0 ? "taken" : "refused");
            snprintf(local_uri, sizeof local_uri, "%s/%s", dir, uri);
            uri = local_uri;
            meta.uri = uri;
        }
        say("install %s: %s (content '%s')", id, uri, cid);
        int rc = install_package(&meta, &info, &playgo);
        if (escalated) {
            restore_credentials(&saved_creds);
            say("rights restored");
        }
        say("install %s -> 0x%08x", id, (unsigned)rc);
        if (rc) {
            snprintf(message, sizeof message, "The console refused it (0x%08x).", (unsigned)rc);
            if (out) fprintf(out, "%s\trefused\t%d\t%s\n", id, rc, message);
            continue;
        }
        info.content_id[sizeof info.content_id - 1] = 0;
        const char *given = *info.content_id ? info.content_id : cid;
        if (out) fprintf(out, "%s\taccepted\t0\t%s\n", id, given);
        if (count < 16) { snprintf(started[count], sizeof started[count], "%s", given); count++; }
        if (out) fflush(out);
    }

    /* A few seconds of watching, to report a refusal the console only gives after taking the package. */
    for (int round = 0; round < 6 && count > 0 && !code; round++) {
        sleep(1);
        for (int i = 0; i < count; i++) {
            InstallStatus value;
            memset(&value, 0, sizeof value);
            if (!started[i][0] || install_status(started[i], &value)) continue;
            value.state[sizeof value.state - 1] = 0;
            say("status %s: %s %llu/%llu error %d", started[i], value.state, (unsigned long long)value.received,
                (unsigned long long)value.total, value.error.code);
            if (!strcmp(value.state, "error")) {
                value.error.description[sizeof value.error.description - 1] = 0;
                clean(value.error.description);
                if (out) fprintf(out, "%s\terror\t%d\t%s\n", started[i], value.error.code, value.error.description);
                started[i][0] = 0;
            }
        }
        if (out) fflush(out);
    }
    if (out) fclose(out);
    if (!code && terminate) terminate();
    say("done");
    return 0;
}
