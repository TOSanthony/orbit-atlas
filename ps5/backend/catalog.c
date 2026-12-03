/* A fixed metadata feed updates the catalogue independently of the application ELF. */
#include "orbit.h"
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* v8 keeps add-ons separate from the unchanged base-game catalogue response. */
#define CATALOG_URL "https://raw.githubusercontent.com/saawant12/orbit-store-ps5/main/catalogue-v8.enc"
#define CATALOG_FEED_VERSION 8
#define CATALOG_LIMIT (CATALOG_SEAL_LIMIT + CATALOG_SEAL_OVERHEAD)
#define CHECK_INTERVAL (6 * 60 * 60)
static bool text_field(const cJSON *o, const char *key, char *out, size_t cap, bool required) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    if (!required && (!v || cJSON_IsNull(v))) {
        out[0] = 0;
        return true;
    }
    if (!cJSON_IsString(v) || strlen(v->valuestring) >= cap || (required && !*v->valuestring))
        return false;
    for (const unsigned char *p = (const void *)v->valuestring; *p; p++)
        if (*p < 32 || *p == 127)
            return false;
    copy_text(out, cap, v->valuestring);
    return true;
}
static bool identifier(const char *id) {
    if (!*id)
        return false;
    for (; *id; id++)
        if (!isalnum((unsigned char)*id) && *id != '-' && *id != '_' && *id != '.')
            return false;
    return true;
}
/* Display and installation context is never a transfer path or proof of compatibility. */
int release_context_parse(const cJSON *x, Release *r) {
    if (!x || cJSON_IsNull(x)) return 0;
    if (!cJSON_IsObject(x)) return -1;
#define FIELD(k, f) if (!text_field(x, k, r->f, sizeof r->f, false)) return -1
    FIELD("title", title); FIELD("titleId", title_id); FIELD("platform", platform);
    FIELD("gameId", game_id); FIELD("format", format);
    FIELD("addonId", addon_id); FIELD("baseGameId", base_game_id);
    FIELD("baseGameTitle", base_title); FIELD("addonType", addon_type); FIELD("contentId", content_id);
#undef FIELD
    const cJSON *requirements = cJSON_GetObjectItemCaseSensitive(x, "requirements");
    if (r->addon_id[0]) {
        if (!identifier(r->addon_id) || strcmp(r->addon_id, r->game_id) ||
            !identifier(r->base_game_id) || !strcmp(r->base_game_id, r->game_id) || !r->base_title[0] ||
            (strcmp(r->addon_type, "expansion") && strcmp(r->addon_type, "content-pack") &&
             strcmp(r->addon_type, "activation") && strcmp(r->addon_type, "bundle")) ||
            (strcmp(r->format, "PKG") && strcmp(r->format, "FPKG") && strcmp(r->format, "Unknown")) ||
            !cJSON_IsObject(requirements)) return -1;
        if (r->content_id[0]) {
            if ((strlen(r->content_id) < 21 || strlen(r->content_id) > 36) || r->content_id[6] != '-' || r->content_id[16] != '_' ||
                r->content_id[19] != '-' || strncmp(r->content_id + 7, r->title_id, 9)) return -1;
            for (const char *p = r->content_id; *p; p++)
                if (!(*p >= 'A' && *p <= 'Z') && !isdigit((unsigned char)*p) && *p != '_' && *p != '-') return -1;
        }
        const cJSON *tids = cJSON_GetObjectItemCaseSensitive(requirements, "titleIds");
        const cJSON *tid = cJSON_GetArrayItem(tids, 0);
        char edition[256], minimum[32], notes[1024];
        if (!cJSON_IsArray(tids) || cJSON_GetArraySize(tids) != 1 || !cJSON_IsString(tid) ||
            strcmp(tid->valuestring, r->title_id) ||
            !text_field(requirements, "edition", edition, sizeof edition, false) ||
            !text_field(requirements, "minimumVersion", minimum, sizeof minimum, false) ||
            !text_field(requirements, "notes", notes, sizeof notes, false)) return -1;
        char *encoded = cJSON_PrintUnformatted(requirements);
        if (!encoded) return -1;
        bool fits = strlen(encoded) < sizeof r->requirements;
        if (fits) copy_text(r->requirements, sizeof r->requirements, encoded);
        free(encoded);
        if (!fits) return -1;
    } else if (r->base_game_id[0] || r->base_title[0] || r->addon_type[0] || r->content_id[0] || requirements) return -1;
    return 0;
}
cJSON *release_context_json(const Release *r) {
    cJSON *o = cJSON_CreateObject();
#define FIELD(k, f) cJSON_AddStringToObject(o, k, r->f)
    FIELD("title", title); FIELD("titleId", title_id); FIELD("platform", platform);
    FIELD("gameId", game_id); FIELD("format", format);
    if (r->addon_id[0]) {
        FIELD("addonId", addon_id); FIELD("baseGameId", base_game_id); FIELD("baseGameTitle", base_title);
        FIELD("addonType", addon_type); FIELD("contentId", content_id);
        cJSON_AddItemToObject(o, "requirements", cJSON_Parse(r->requirements));
    }
#undef FIELD
    return o;
}
int release_parse(const cJSON *x, Release *r, bool diagnostic) {
    memset(r, 0, sizeof *r);
    if (!cJSON_IsObject(x))
        return -1;
#define FIELD(k, f, required) if (!text_field(x, k, r->f, sizeof r->f, required)) return -1
    FIELD("id", id, true);
    FIELD("title", title, true);
    FIELD("titleId", title_id, false);
    FIELD("platform", platform, false);
    FIELD("gameId", game_id, false);
    FIELD("filename", filename, true);
    FIELD("url", url, true);
    FIELD("sha256", sha256, false);
    FIELD("sourceId", source, false);
    FIELD("format", format, false);
    FIELD("browserUrl", browser_url, false);
    FIELD("addonId", addon_id, false);
    FIELD("baseGameId", base_game_id, false);
    FIELD("baseGameTitle", base_title, false);
    FIELD("addonType", addon_type, false);
    FIELD("contentId", content_id, false);
#undef FIELD
    const cJSON *size = cJSON_GetObjectItemCaseSensitive(x, "sizeBytes");
    if (!identifier(r->id) || !cJSON_IsNumber(size) || !isfinite(size->valuedouble) ||
        size->valuedouble < 1 || size->valuedouble > 9007199254740991.0 ||
        floor(size->valuedouble) != size->valuedouble || strchr(r->filename, '/') ||
        strchr(r->filename, '\\') || strstr(r->filename, ".."))
        return -1;
    r->size = (int64_t)size->valuedouble;
    if (*r->sha256) {
        if (strlen(r->sha256) != 64)
            return -1;
        for (const char *p = r->sha256; *p; p++)
            if (!isxdigit((unsigned char)*p))
                return -1;
    }
    /* Pkg-only: a catalogue entry for an archive or an exFAT/compressed image
     * (any older v3-v8 entry carrying "compression" or "archiveContents") is
     * valid catalogue data but unsupported here, so it is rejected rather
     * than parsed, instead of being stored and filtered later. */
    if (cJSON_GetObjectItemCaseSensitive(x, "compression") ||
        cJSON_GetObjectItemCaseSensitive(x, "archiveContents") ||
        cJSON_GetObjectItemCaseSensitive(x, "archivePassword"))
        return -1;
    if (!strcmp(r->id, "orbit-network-check"))
        return diagnostic && r->size == 1084 &&
            !strcmp(r->filename, "Orbit-connection-test.txt") &&
            !strcmp(r->url, "https://raw.githubusercontent.com/DaveGamble/cJSON/v1.7.19/LICENSE") &&
            !strcmp(r->sha256, "a36dda207c36db5818729c54e7ad4e8b0c6fba847491ba64f372c1a2037b6d5c") ? 0 : -1;
    if (!identifier(r->game_id) || !*r->title_id ||
        (strcmp(r->format, "FPKG") && strcmp(r->format, "PKG")))
        return -1;
    if (strlen(r->title_id) != 9 ||
        (strncmp(r->title_id, "PPSA", 4) && strncmp(r->title_id, "CUSA", 4))) return -1;
    for (int k = 4; k < 9; k++) if (!isdigit((unsigned char)r->title_id[k])) return -1;
    const char *platform = !strncmp(r->title_id, "CUSA", 4) ? "ps4" : "ps5";
    if ((*r->platform && strcmp(r->platform, platform)) ||
        (!strcmp(platform, "ps5") && !strcmp(r->format, "PKG") && !r->addon_id[0])) return -1;
    copy_text(r->platform, sizeof r->platform, platform);
    if (release_context_parse(x, r)) return -1;
    const char *prefixes[] = {"PPSA", "CUSA"};
    for (size_t k = 0; k < 2; k++)
        for (const char *p = strstr(r->filename, prefixes[k]); p; p = strstr(p + 4, prefixes[k]))
            if (strncmp(p, r->title_id, 9) || isdigit((unsigned char)p[9])) return -1;
#ifdef ORBIT_TEST
    if (provider_supported(r)) return 0;
#endif
    return provider_url_supported(r) ? 0 : -1;
}
cJSON *release_json(const Release *r) {
    cJSON *o = cJSON_CreateObject();
#define FIELD(k, f) cJSON_AddStringToObject(o, k, r->f)
    FIELD("id", id); FIELD("title", title); FIELD("titleId", title_id);
    FIELD("gameId", game_id); FIELD("filename", filename); FIELD("url", url);
    FIELD("platform", platform);
    FIELD("sha256", sha256); FIELD("sourceId", source); FIELD("format", format);
    if (r->addon_id[0]) {
        FIELD("addonId", addon_id); FIELD("baseGameId", base_game_id);
        FIELD("baseGameTitle", base_title); FIELD("addonType", addon_type);
        if (r->content_id[0]) { FIELD("contentId", content_id); }
        cJSON_AddItemToObject(o, "requirements", cJSON_Parse(r->requirements));
    }
    if (r->browser_url[0]) { FIELD("browserUrl", browser_url); }
#undef FIELD
    cJSON_AddNumberToObject(o, "sizeBytes", (double)r->size);
    return o;
}
void release_download_title(const Release *r, char *out, size_t cap) {
    if (r->addon_id[0]) snprintf(out, cap, "%s · %s · DLC", r->base_title, r->title);
    else copy_text(out, cap, r->title);
}
/* Orbit's public catalogue is gone: only My NAS lists games (nas.c). The two arrays stay, empty,
 * because the list routes, the Library matching and the art code still read them. */
int catalog_init(void) {
    orbit.catalog = cJSON_CreateArray();
    orbit.addons = cJSON_CreateArray();
    return orbit.catalog && orbit.addons ? 0 : -1;
}
void catalog_load_cache(void) {}
int catalog_start(void) { return 0; }
void catalog_stop(void) {}
/* The state of the game list, for Settings > Game catalogue: My NAS is the only source. */
cJSON *catalog_status(void) {
    cJSON *o = cJSON_CreateObject();
    pthread_mutex_lock(&orbit.mutex);
    size_t games = 0, addons = 0;
    for (size_t i = 0; i < orbit.release_count; i++) {
        if (!*orbit.releases[i].game_id) continue;
        bool seen = false;
        for (size_t j = 0; j < i; j++)
            if (!strcmp(orbit.releases[i].game_id, orbit.releases[j].game_id)) { seen = true; break; }
        if (!seen) { if (orbit.releases[i].addon_id[0]) addons++; else games++; }
    }
    cJSON_AddBoolToObject(o, "available", true);
    cJSON_AddBoolToObject(o, "busy", nas_busy_locked());
    cJSON_AddBoolToObject(o, "cached", false);
    cJSON_AddNumberToObject(o, "revision", orbit.catalog_revision);
    cJSON_AddNumberToObject(o, "feedVersion", 0);
    cJSON_AddNumberToObject(o, "gameCount", (double)games);
    cJSON_AddNumberToObject(o, "addonCount", (double)addons);
    cJSON_AddNumberToObject(o, "checkedAt", 0);
    cJSON_AddNumberToObject(o, "updatedAt", 0);
    cJSON_AddNumberToObject(o, "checkAfter", 0);
    cJSON_AddNumberToObject(o, "nextCheck", 0);
    cJSON_AddStringToObject(o, "error", "");
    pthread_mutex_unlock(&orbit.mutex);
    return o;
}
/* The refresh button re-reads the My NAS index. */
int catalog_refresh(char *error, size_t cap) {
    pthread_mutex_lock(&orbit.mutex);
    const bool started = nas_refresh_locked();
    pthread_mutex_unlock(&orbit.mutex);
    if (started) return 202;
    copy_text(error, cap, "Catalogue refresh is available while the service is running on your PS5.");
    return 409;
}
