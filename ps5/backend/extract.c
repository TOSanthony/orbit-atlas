/* Safe exFAT-storable names, shared by package installation and the download
 * worker. Orbit no longer extracts archives (zip/7z/rar) or builds exFAT
 * images itself; every download is a real .pkg. */
#ifdef ORBIT_DESKTOP
#define _POSIX_C_SOURCE 200809L
#endif
#include "extract.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define MAX_PATH_BYTES 512
#define MAX_DEPTH 32

static bool utf8(const unsigned char *p) {
    while (*p) {
        if (*p < 0x80) { p++; continue; }
        int n = *p >= 0xc2 && *p <= 0xdf ? 1 : *p >= 0xe0 && *p <= 0xef ? 2 : *p >= 0xf0 && *p <= 0xf4 ? 3 : 0;
        if (!n) return false;
        /* Reject overlong forms, UTF-16 surrogates and values above U+10FFFF. */
        if ((*p == 0xe0 && p[1] < 0xa0) || (*p == 0xed && p[1] >= 0xa0) ||
            (*p == 0xf0 && p[1] < 0x90) || (*p == 0xf4 && p[1] >= 0x90)) return false;
        for (int i = 1; i <= n; i++)
            if ((p[i] & 0xc0) != 0x80) return false;
        p += n + 1;
    }
    return true;
}
/* Canonicalise in place to a relative path of plain names. '\\' is a Windows
 * separator in some archives and can't be part of an exFAT name. */
static bool safe_path(char *path) {
    for (char *p = path; *p; p++)
        if (*p == '\\') *p = '/';
    while (!strncmp(path, "./", 2)) memmove(path, path + 2, strlen(path + 2) + 1);
    size_t n = strlen(path);
    while (n && path[n - 1] == '/') path[--n] = 0;
    if (!n || n > MAX_PATH_BYTES || path[0] == '/' || !utf8((const unsigned char *)path))
        return false;
    unsigned depth = 0;
    for (const char *part = path;;) {
        const char *end = strchr(part, '/');
        size_t length = end ? (size_t)(end - part) : strlen(part);
        if (!length || length > 255 || (length == 1 && part[0] == '.') ||
            (length == 2 && part[0] == '.' && part[1] == '.') || ++depth > MAX_DEPTH)
            return false;
        for (size_t i = 0; i < length; i++) {
            unsigned char c = (unsigned char)part[i];
            if (c < 32 || c == 127 || strchr("\"*:<>?|", c)) return false;
        }
        if (length >= 7 && !strncmp(part, ".orbit-", 7)) return false; /* Orbit's own names. */
        if (!end) return true;
        part = end + 1;
    }
}
#define PATH_BYTES 1200
bool extract_name_ok(const char *name) {
    char copy[256];
    if (strlen(name) >= sizeof copy || strchr(name, '/') || strchr(name, '\\')) return false;
    snprintf(copy, sizeof copy, "%s", name);
    return safe_path(copy) && !strcmp(copy, name);
}
