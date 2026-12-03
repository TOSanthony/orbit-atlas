#include "orbit.h"
#include <ctype.h>
#include <string.h>
#include <strings.h>
/* My NAS is the only source of games. A release is a download only when its file is an exact,
 * filename-bound .pkg on the one origin the person saved (nas.c checks the origin). */
static bool nas_file(const Release *r) {
    if (!provider_nas_source(r->source) || strlen(r->title_id) != 9 ||
        (strncmp(r->title_id, "PPSA", 4) && strncmp(r->title_id, "CUSA", 4)) || !r->filename[0] ||
        strchr(r->filename, '/') || strchr(r->filename, '\\') || strstr(r->filename, ".."))
        return false;
    for (size_t i = 4; i < 9; i++)
        if (!isdigit((unsigned char)r->title_id[i])) return false;
    for (const unsigned char *p = (const void *)r->filename; *p; p++)
        if (*p < 32 || *p == 127) return false;
    const char *suffix = (!strcmp(r->format, "FPKG") || !strcmp(r->format, "PKG")) ? ".pkg" : NULL;
    size_t n = strlen(r->filename);
    if (!suffix || n <= strlen(suffix) || strcasecmp(r->filename + n - strlen(suffix), suffix))
        return false;
    /* A source may use a descriptive filename without its title ID. If an ID
     * is present it must agree with the catalogue; matching remains exact. */
    const char *prefixes[] = {"PPSA", "CUSA"};
    for (size_t i = 0; i < 2; i++)
        for (const char *p = strstr(r->filename, prefixes[i]); p; p = strstr(p + 4, prefixes[i]))
            if (strncmp(p, r->title_id, 9) || isdigit((unsigned char)p[9])) return false;
    return true;
}
/* Provider boundary: never turn metadata/page URLs into unverified downloads. */
bool provider_url_supported(const Release *release) {
    if (!strcmp(release->id, "orbit-network-check"))
        return !strcmp(release->url,
                       "https://raw.githubusercontent.com/DaveGamble/cJSON/v1.7.19/LICENSE");
    if (!nas_file(release)) return false;
    /* The person's own server: any file address on the one origin they saved. */
    return nas_url_allowed(release->url);
}

bool provider_supported(const Release *release) {
#ifdef ORBIT_TEST
    /* Test binaries may parse the catalogue, but may only transfer fixtures. */
    return !strncmp(release->url, "http://127.0.0.1:", 17) && provider_nas_source(release->source);
#else
    return provider_url_supported(release);
#endif
}
