/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "azure.h"
#include "../path/path_utils.h"
#include <windows.h>
#include <wininet.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

static bool get_azure_profile_path(char *out, size_t out_sz) {
    if (!out || out_sz == 0) return false;
    out[0] = '\0';
    char cfg_dir[MAX_PATH] = {0};
    if (GetEnvironmentVariableA("AZURE_CONFIG_DIR", cfg_dir, sizeof(cfg_dir)) > 0 && cfg_dir[0]) {
        char win_dir[MAX_PATH];
        path_to_win32(cfg_dir, win_dir, sizeof(win_dir));
        snprintf(out, out_sz, "%s\\azureProfile.json", win_dir);
        return true;
    }
    char user_prof[MAX_PATH] = {0};
    if (GetEnvironmentVariableA("USERPROFILE", user_prof, sizeof(user_prof)) > 0 && user_prof[0]) {
        snprintf(out, out_sz, "%s\\.azure\\azureProfile.json", user_prof);
        return true;
    }
    return false;
}

static char *read_entire_file(const char *path, size_t *len_out) {
    wchar_t wpath[MAX_PATH];
    if (!path_utf8_to_wide(path, wpath, MAX_PATH)) return NULL;
    FILE *fp = _wfopen(wpath, L"rb");
    if (!fp) return NULL;
    if (fseek(fp, 0, SEEK_END) != 0) { fclose(fp); return NULL; }
    long sz = ftell(fp);
    if (sz < 0 || sz > 4 * 1024 * 1024) { fclose(fp); return NULL; }
    rewind(fp);
    char *buf = (char *)malloc((size_t)sz + 1);
    if (!buf) { fclose(fp); return NULL; }
    size_t rd = fread(buf, 1, (size_t)sz, fp);
    fclose(fp);
    buf[rd] = '\0';
    if (len_out) *len_out = rd;
    return buf;
}

typedef struct AzSubEntry {
    char id[64];
    char name[128];
    char tenant[64];
    char user[128];
    bool is_default;
    size_t obj_start;
    size_t obj_end;
} AzSubEntry;

static const char *skip_ws(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    return p;
}

static bool extract_json_str_field(const char *obj_start, const char *obj_end,
                                   const char *key, char *out, size_t out_sz) {
    if (!obj_start || !obj_end || !key || !out || out_sz == 0) return false;
    out[0] = '\0';
    char pat[96];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    size_t pat_len = strlen(pat);

    const char *p = obj_start;
    while (p < obj_end) {
        if (*p == '"') {
            if ((size_t)(obj_end - p) > pat_len && strncmp(p, pat, pat_len) == 0) {
                const char *q = skip_ws(p + pat_len);
                if (*q == ':') {
                    q = skip_ws(q + 1);
                    if (*q == '"') {
                        q++;
                        size_t i = 0;
                        while (q < obj_end && *q != '"' && i + 1 < out_sz) {
                            if (*q == '\\' && q + 1 < obj_end) q++;
                            out[i++] = *q++;
                        }
                        out[i] = '\0';
                        return true;
                    }
                }
            }
            /* Skip string literal */
            p++;
            while (p < obj_end && *p != '"') {
                if (*p == '\\' && p + 1 < obj_end) p++;
                p++;
            }
        }
        if (p < obj_end) p++;
    }
    return false;
}

static bool extract_json_bool_field(const char *obj_start, const char *obj_end,
                                    const char *key, bool *val_out) {
    char pat[96];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    size_t pat_len = strlen(pat);

    const char *p = obj_start;
    while (p < obj_end) {
        if (*p == '"') {
            if ((size_t)(obj_end - p) > pat_len && strncmp(p, pat, pat_len) == 0) {
                const char *q = skip_ws(p + pat_len);
                if (*q == ':') {
                    q = skip_ws(q + 1);
                    if (strncmp(q, "true", 4) == 0) { *val_out = true; return true; }
                    if (strncmp(q, "false", 5) == 0) { *val_out = false; return true; }
                }
            }
            p++;
            while (p < obj_end && *p != '"') {
                if (*p == '\\' && p + 1 < obj_end) p++;
                p++;
            }
        }
        if (p < obj_end) p++;
    }
    return false;
}

static int parse_azure_subscriptions(const char *json, AzSubEntry *subs, int max_subs) {
    if (!json || !subs || max_subs <= 0) return 0;
    const char *p = json;
    if ((unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF) {
        p += 3;
    }
    const char *arr = strstr(p, "\"subscriptions\"");
    if (!arr) return 0;
    arr = strchr(arr + 15, '[');
    if (!arr) return 0;
    arr++;

    int count = 0;
    const char *cur = arr;
    while (*cur && *cur != ']' && count < max_subs) {
        cur = skip_ws(cur);
        if (*cur == ',') { cur++; continue; }
        if (*cur != '{') {
            if (*cur == ']') break;
            cur++;
            continue;
        }
        const char *obj_start = cur;
        int depth = 0;
        bool in_str = false;
        while (*cur) {
            if (*cur == '\\' && in_str && cur[1]) { cur += 2; continue; }
            if (*cur == '"') in_str = !in_str;
            else if (!in_str) {
                if (*cur == '{') depth++;
                else if (*cur == '}') {
                    depth--;
                    if (depth == 0) { cur++; break; }
                }
            }
            cur++;
        }
        const char *obj_end = cur;
        AzSubEntry *e = &subs[count];
        memset(e, 0, sizeof(*e));
        e->obj_start = (size_t)(obj_start - json);
        e->obj_end = (size_t)(obj_end - json);
        extract_json_str_field(obj_start, obj_end, "id", e->id, sizeof(e->id));
        extract_json_str_field(obj_start, obj_end, "name", e->name, sizeof(e->name));
        extract_json_str_field(obj_start, obj_end, "tenantId", e->tenant, sizeof(e->tenant));
        const char *uobj = strstr(obj_start, "\"user\"");
        if (uobj && uobj < obj_end) {
            extract_json_str_field(uobj, obj_end, "name", e->user, sizeof(e->user));
        }
        extract_json_bool_field(obj_start, obj_end, "isDefault", &e->is_default);
        if (e->id[0] || e->name[0]) count++;
    }
    return count;
}

bool get_azure_badge(char *badge_out, size_t max_len) {
    if (!badge_out || max_len == 0) return false;
    badge_out[0] = '\0';

    char env_sub[128] = {0};
    if (GetEnvironmentVariableA("AZURE_SUBSCRIPTION_ID", env_sub, sizeof(env_sub)) > 0 && env_sub[0]) {
        snprintf(badge_out, max_len, "az:%.16s", env_sub);
        return true;
    }

    char prof_path[MAX_PATH];
    if (!get_azure_profile_path(prof_path, sizeof(prof_path))) return false;

    static char s_cached_path[MAX_PATH] = {0};
    static FILETIME s_cached_mtime = {0};
    static char s_cached_badge[128] = {0};
    static bool s_cached_ok = false;

    WIN32_FILE_ATTRIBUTE_DATA fad;
    wchar_t wprof[MAX_PATH];
    if (!path_utf8_to_wide(prof_path, wprof, MAX_PATH) ||
        !GetFileAttributesExW(wprof, GetFileExInfoStandard, &fad)) {
        return false;
    }

    if (strcmp(s_cached_path, prof_path) == 0 &&
        fad.ftLastWriteTime.dwLowDateTime == s_cached_mtime.dwLowDateTime &&
        fad.ftLastWriteTime.dwHighDateTime == s_cached_mtime.dwHighDateTime) {
        if (!s_cached_ok) return false;
        snprintf(badge_out, max_len, "%s", s_cached_badge);
        return true;
    }

    char *json = read_entire_file(prof_path, NULL);
    s_cached_ok = false;
    s_cached_badge[0] = '\0';
    strncpy(s_cached_path, prof_path, sizeof(s_cached_path) - 1);
    s_cached_mtime = fad.ftLastWriteTime;

    if (!json) return false;
    AzSubEntry subs[64];
    int n = parse_azure_subscriptions(json, subs, 64);
    free(json);

    for (int i = 0; i < n; i++) {
        if (subs[i].is_default) {
            const char *label = subs[i].name[0] ? subs[i].name : subs[i].id;
            snprintf(s_cached_badge, sizeof(s_cached_badge), "az:%s", label);
            s_cached_ok = true;
            snprintf(badge_out, max_len, "%s", s_cached_badge);
            return true;
        }
    }
    return false;
}

void azure_register_completions(Shell *self) {
    if (!self) return;
    shell_set_compdef(self, "az",
        "login logout account group vm aks acr storage keyvault webapp functionapp "
        "network monitor ad role bicep rest find version upgrade "
        "--resource-group --subscription --output --query --yes --help");
}

int builtin_azsub(Shell *self, int argc, char **argv) {
    (void)self;
    char prof_path[MAX_PATH];
    if (!get_azure_profile_path(prof_path, sizeof(prof_path))) {
        fprintf(stderr, "azsub: could not locate Azure profile directory\n");
        return 1;
    }

    size_t json_len = 0;
    char *json = read_entire_file(prof_path, &json_len);
    if (!json) {
        fprintf(stderr, "azsub: %s not found (run 'az login' or set AZURE_CONFIG_DIR)\n", prof_path);
        return 1;
    }

    AzSubEntry subs[64];
    int n = parse_azure_subscriptions(json, subs, 64);
    if (n == 0) {
        free(json);
        fprintf(stderr, "azsub: no subscriptions found in %s\n", prof_path);
        return 1;
    }

    if (argc == 1) {
        for (int i = 0; i < n; i++) {
            printf("%c %-32s %s%s%s%s\n",
                   subs[i].is_default ? '*' : ' ',
                   subs[i].name[0] ? subs[i].name : "(unnamed)",
                   subs[i].id,
                   subs[i].user[0] ? "  [" : "",
                   subs[i].user[0] ? subs[i].user : "",
                   subs[i].user[0] ? "]" : "");
        }
        free(json);
        fflush(stdout);
        return 0;
    }

    const char *target = argv[1];
    int match_idx = -1;
    for (int i = 0; i < n; i++) {
        if (_stricmp(subs[i].id, target) == 0 || _stricmp(subs[i].name, target) == 0) {
            match_idx = i;
            break;
        }
    }
    if (match_idx < 0) {
        free(json);
        fprintf(stderr, "azsub: subscription '%s' not found\n", target);
        return 1;
    }

    /* Rebuild azureProfile.json with updated isDefault flags */
    size_t out_cap = json_len + 256;
    char *out = (char *)malloc(out_cap);
    if (!out) {
        free(json);
        return 1;
    }
    size_t out_len = 0;
    size_t cursor = 0;

    for (int i = 0; i < n; i++) {
        const char *obj = json + subs[i].obj_start;
        size_t obj_sz = subs[i].obj_end - subs[i].obj_start;

        /* Copy everything before this object */
        size_t pre = subs[i].obj_start - cursor;
        if (out_len + pre + obj_sz + 32 >= out_cap) {
            out_cap = (out_len + pre + obj_sz + 64) * 2;
            char *grown = (char *)realloc(out, out_cap);
            if (!grown) { free(out); free(json); return 1; }
            out = grown;
        }
        memcpy(out + out_len, json + cursor, pre);
        out_len += pre;

        /* Rewrite isDefault inside object */
        const char *key = NULL;
        for (size_t k = 0; k + 11 < obj_sz; k++) {
            if (strncmp(obj + k, "\"isDefault\"", 11) == 0) {
                key = obj + k;
                break;
            }
        }
        if (key) {
            const char *colon = strchr(key + 11, ':');
            if (colon && colon < obj + obj_sz) {
                const char *val = skip_ws(colon + 1);
                size_t val_len = 0;
                if (strncmp(val, "true", 4) == 0) val_len = 4;
                else if (strncmp(val, "false", 5) == 0) val_len = 5;
                if (val_len > 0) {
                    size_t before_val = (size_t)(val - obj);
                    memcpy(out + out_len, obj, before_val);
                    out_len += before_val;
                    const char *rep = (i == match_idx) ? "true" : "false";
                    size_t rep_len = strlen(rep);
                    memcpy(out + out_len, rep, rep_len);
                    out_len += rep_len;
                    size_t after_val = obj_sz - (before_val + val_len);
                    memcpy(out + out_len, val + val_len, after_val);
                    out_len += after_val;
                    cursor = subs[i].obj_end;
                    continue;
                }
            }
        }
        memcpy(out + out_len, obj, obj_sz);
        out_len += obj_sz;
        cursor = subs[i].obj_end;
    }

    size_t tail = json_len - cursor;
    if (out_len + tail + 1 > out_cap) {
        char *grown = (char *)realloc(out, out_len + tail + 1);
        if (!grown) { free(out); free(json); return 1; }
        out = grown;
    }
    memcpy(out + out_len, json + cursor, tail);
    out_len += tail;
    out[out_len] = '\0';

    wchar_t wprof[MAX_PATH];
    bool wrote = false;
    if (path_utf8_to_wide(prof_path, wprof, MAX_PATH)) {
        FILE *wf = _wfopen(wprof, L"wb");
        if (wf) {
            wrote = (fwrite(out, 1, out_len, wf) == out_len);
            if (fclose(wf) != 0) wrote = false;
        }
    }

    if (subs[match_idx].id[0]) {
        SetEnvironmentVariableA("AZURE_SUBSCRIPTION_ID", subs[match_idx].id);
    }
    printf("Switched Azure subscription to: %s (%s)\n",
           subs[match_idx].name[0] ? subs[match_idx].name : "(unnamed)",
           subs[match_idx].id);
    fflush(stdout);

    free(out);
    free(json);
    return wrote ? 0 : 1;
}

static bool http_request(const char *host, INTERNET_PORT port, bool use_tls,
                         const char *method, const char *path,
                         const char *headers, const char *body,
                         DWORD timeout_ms) {
    HINTERNET hInet = InternetOpenA("ntzsh/5.9", INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
    if (!hInet) return false;

    InternetSetOptionA(hInet, INTERNET_OPTION_CONNECT_TIMEOUT, &timeout_ms, sizeof(timeout_ms));
    InternetSetOptionA(hInet, INTERNET_OPTION_RECEIVE_TIMEOUT, &timeout_ms, sizeof(timeout_ms));

    HINTERNET hConn = InternetConnectA(hInet, host, port, NULL, NULL, INTERNET_SERVICE_HTTP, 0, 0);
    if (!hConn) {
        InternetCloseHandle(hInet);
        return false;
    }

    DWORD flags = INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE;
    if (use_tls) flags |= INTERNET_FLAG_SECURE;

    HINTERNET hReq = HttpOpenRequestA(hConn, method, path, NULL, NULL, NULL, flags, 0);
    if (!hReq) {
        InternetCloseHandle(hConn);
        InternetCloseHandle(hInet);
        return false;
    }

    DWORD body_len = body ? (DWORD)strlen(body) : 0;
    DWORD hdr_len = headers ? (DWORD)strlen(headers) : 0;
    BOOL sent = HttpSendRequestA(hReq, headers, hdr_len, (LPVOID)body, body_len);
    if (!sent) {
        InternetCloseHandle(hReq);
        InternetCloseHandle(hConn);
        InternetCloseHandle(hInet);
        return false;
    }

    DWORD status = 0;
    DWORD status_sz = sizeof(status);
    HttpQueryInfoA(hReq, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status, &status_sz, NULL);

    char buf[4096];
    DWORD bytes_read = 0;
    while (InternetReadFile(hReq, buf, sizeof(buf), &bytes_read) && bytes_read > 0) {
        fwrite(buf, 1, bytes_read, stdout);
    }
    printf("\n");
    fflush(stdout);

    InternetCloseHandle(hReq);
    InternetCloseHandle(hConn);
    InternetCloseHandle(hInet);
    return (status >= 200 && status < 300);
}

int builtin_azimds(Shell *self, int argc, char **argv) {
    (void)self;
    bool get_token = (argc >= 2 && _stricmp(argv[1], "token") == 0);
    char path[512];
    if (get_token) {
        const char *resource = (argc >= 3) ? argv[2] : "https://management.azure.com/";
        if (strpbrk(resource, "\r\n") != NULL) {
            fprintf(stderr, "azimds: invalid character in resource\n");
            return 1;
        }
        char enc_res[384];
        size_t ei = 0;
        for (const char *rp = resource; *rp && ei + 4 < sizeof(enc_res); rp++) {
            unsigned char c = (unsigned char)*rp;
            if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
                enc_res[ei++] = (char)c;
            } else {
                ei += (size_t)snprintf(enc_res + ei, sizeof(enc_res) - ei, "%%%02X", c);
            }
        }
        enc_res[ei] = '\0';
        snprintf(path, sizeof(path),
                 "/metadata/identity/oauth2/token?api-version=2018-02-01&resource=%s",
                 enc_res);
    } else {
        snprintf(path, sizeof(path), "/metadata/instance?api-version=2021-02-01");
    }

    if (!http_request("169.254.169.254", 80, false, "GET", path, "Metadata: true\r\n", NULL, 1500)) {
        fprintf(stderr, "azimds: Azure IMDS unreachable (169.254.169.254)\n");
        return 1;
    }
    return 0;
}

int builtin_azrest(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 3) {
        fprintf(stderr, "usage: azrest <GET|POST|PUT|PATCH|DELETE> <path-or-url> [json-body]\n");
        return 1;
    }
    const char *method = argv[1];
    const char *target = argv[2];
    const char *body = (argc >= 4) ? argv[3] : NULL;

    char token[3072] = {0};
    DWORD tok_len = GetEnvironmentVariableA("AZURE_ACCESS_TOKEN", token, sizeof(token));
    if (tok_len == 0 || tok_len >= sizeof(token) || !token[0]) {
        fprintf(stderr, "azrest: AZURE_ACCESS_TOKEN environment variable is not set or too long\n");
        return 1;
    }
    if (strpbrk(token, "\r\n") || strpbrk(method, "\r\n") || strpbrk(target, "\r\n")) {
        fprintf(stderr, "azrest: invalid control characters in request parameters\n");
        return 1;
    }

    char host[256] = "management.azure.com";
    char path[2048] = {0};
    if (_strnicmp(target, "https://", 8) == 0) {
        const char *hstart = target + 8;
        const char *slash = strchr(hstart, '/');
        if (slash) {
            size_t hlen = (size_t)(slash - hstart);
            if (hlen >= sizeof(host)) hlen = sizeof(host) - 1;
            memcpy(host, hstart, hlen);
            host[hlen] = '\0';
            snprintf(path, sizeof(path), "%s", slash);
        } else {
            snprintf(host, sizeof(host), "%s", hstart);
            strcpy(path, "/");
        }
    } else {
        snprintf(path, sizeof(path), "%s%s", (target[0] == '/') ? "" : "/", target);
    }

    char headers[4096];
    snprintf(headers, sizeof(headers),
             "Authorization: Bearer %s\r\nContent-Type: application/json\r\n",
             token);

    if (!http_request(host, 443, true, method, path, headers, body, 15000)) {
        fprintf(stderr, "azrest: request failed (%s https://%s%s)\n", method, host, path);
        return 1;
    }
    return 0;
}
