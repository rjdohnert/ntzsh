/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "prompt.h"
#include "azure.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char s_cached_git_cwd[MAX_PATH] = {0};
static char s_cached_git_branch[64] = {0};
static bool s_cached_git_found = false;
static DWORD s_cached_git_time = 0;

bool get_git_branch(const char *cwd, char *branch_out, size_t max_len) {
    if (!cwd || !*cwd || !branch_out || max_len == 0) return false;
    DWORD now = GetTickCount();
    if (s_cached_git_time != 0 && (now - s_cached_git_time < 2000) && strcmp(cwd, s_cached_git_cwd) == 0) {
        if (!s_cached_git_found) return false;
        strncpy(branch_out, s_cached_git_branch, max_len - 1);
        branch_out[max_len - 1] = '\0';
        return true;
    }

    char check_dir[MAX_PATH];
    strncpy(check_dir, cwd, sizeof(check_dir) - 1);
    check_dir[sizeof(check_dir) - 1] = '\0';

    while (true) {
        char git_path[MAX_PATH];
        snprintf(git_path, sizeof(git_path), "%s\\.git", check_dir);
        DWORD attr = GetFileAttributesA(git_path);
        if (attr != INVALID_FILE_ATTRIBUTES) {
            char head_path[MAX_PATH];
            if (attr & FILE_ATTRIBUTE_DIRECTORY) {
                snprintf(head_path, sizeof(head_path), "%s\\.git\\HEAD", check_dir);
            } else {
                FILE *gf = fopen(git_path, "r");
                head_path[0] = '\0';
                if (gf) {
                    char line[MAX_PATH];
                    if (fgets(line, sizeof(line), gf)) {
                        char *gd = strstr(line, "gitdir:");
                        if (gd) {
                            gd += 7;
                            while (*gd == ' ' || *gd == '\t') gd++;
                            char *nl = strpbrk(gd, "\r\n");
                            if (nl) *nl = '\0';
                            if (gd[0] != '\0' && (gd[1] == ':' || (gd[0] == '\\' && gd[1] == '\\'))) {
                                snprintf(head_path, sizeof(head_path), "%s\\HEAD", gd);
                            } else {
                                snprintf(head_path, sizeof(head_path), "%s\\%s\\HEAD", check_dir, gd);
                            }
                        }
                    }
                    fclose(gf);
                }
            }

            if (head_path[0] != '\0') {
                FILE *hf = fopen(head_path, "r");
                if (hf) {
                    char hline[256];
                    if (fgets(hline, sizeof(hline), hf)) {
                        fclose(hf);
                        char *nl = strpbrk(hline, "\r\n");
                        if (nl) *nl = '\0';
                        char base_branch[64] = {0};
                        const char *ref_prefix = "ref: refs/heads/";
                        if (strncmp(hline, ref_prefix, strlen(ref_prefix)) == 0) {
                            strncpy(base_branch, hline + strlen(ref_prefix), sizeof(base_branch) - 1);
                        } else if (strlen(hline) >= 7) {
                            strncpy(base_branch, hline, 7);
                            base_branch[7] = '\0';
                        }
                        if (base_branch[0]) {
                            char index_path[MAX_PATH];
                            snprintf(index_path, sizeof(index_path), "%s\\.git\\index", check_dir);
                            char status_flags[8] = {0};
                            int sfi = 0;
                            WIN32_FILE_ATTRIBUTE_DATA head_attr, idx_attr;
                            if (GetFileAttributesExA(head_path, GetFileExInfoStandard, &head_attr) &&
                                GetFileAttributesExA(index_path, GetFileExInfoStandard, &idx_attr)) {
                                if (CompareFileTime(&idx_attr.ftLastWriteTime, &head_attr.ftLastWriteTime) > 0) {
                                    status_flags[sfi++] = '*';
                                }
                            }
                            status_flags[sfi] = '\0';
                            if (status_flags[0]) {
                                snprintf(branch_out, max_len, "%s %s", base_branch, status_flags);
                            } else {
                                snprintf(branch_out, max_len, "%s", base_branch);
                            }
                            strncpy(s_cached_git_cwd, cwd, sizeof(s_cached_git_cwd) - 1);
                            strncpy(s_cached_git_branch, branch_out, sizeof(s_cached_git_branch) - 1);
                            s_cached_git_found = true;
                            s_cached_git_time = now;
                            return true;
                        }
                    } else {
                        fclose(hf);
                    }
                }
            }
            strncpy(s_cached_git_cwd, cwd, sizeof(s_cached_git_cwd) - 1);
            s_cached_git_branch[0] = '\0';
            s_cached_git_found = false;
            s_cached_git_time = now;
            return false;
        }

        char *last_sep = strrchr(check_dir, '\\');
        char *last_fwd = strrchr(check_dir, '/');
        if (last_fwd && (!last_sep || last_fwd > last_sep)) last_sep = last_fwd;
        if (!last_sep || last_sep == check_dir || (last_sep == check_dir + 2 && check_dir[1] == ':')) {
            break;
        }
        *last_sep = '\0';
    }
    strncpy(s_cached_git_cwd, cwd, sizeof(s_cached_git_cwd) - 1);
    s_cached_git_branch[0] = '\0';
    s_cached_git_found = false;
    s_cached_git_time = now;
    return false;
}

bool get_virtualenv_badge(char *badge_out, size_t max_len) {
    if (!badge_out || max_len == 0) return false;
    badge_out[0] = '\0';
    const char *venv = getenv("VIRTUAL_ENV");
    if (!venv || !*venv) venv = getenv("CONDA_DEFAULT_ENV");
    if (venv && *venv) {
        const char *slash = strrchr(venv, '\\');
        const char *fwd = strrchr(venv, '/');
        if (fwd && (!slash || fwd > slash)) slash = fwd;
        const char *base = slash ? slash + 1 : venv;
        snprintf(badge_out, max_len, "(%s)", base);
        return true;
    }
    return false;
}

bool get_kube_badge(char *badge_out, size_t max_len) {
    if (!badge_out || max_len == 0) return false;
    badge_out[0] = '\0';

    char kubeconfig_path[MAX_PATH] = {0};
    const char *k_env = getenv("KUBECONFIG");
    if (k_env && *k_env) {
        strncpy(kubeconfig_path, k_env, sizeof(kubeconfig_path) - 1);
    } else {
        const char *user_prof = getenv("USERPROFILE");
        if (user_prof && *user_prof) {
            snprintf(kubeconfig_path, sizeof(kubeconfig_path), "%s\\.kube\\config", user_prof);
        }
    }

    if (kubeconfig_path[0] == '\0') return false;

    FILE *fp = fopen(kubeconfig_path, "r");
    if (!fp) return false;

    char line[512];
    char current_context[128] = {0};
    while (fgets(line, sizeof(line), fp)) {
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (strncmp(p, "current-context:", 16) == 0) {
            p += 16;
            while (*p == ' ' || *p == '\t' || *p == '"' || *p == '\'') p++;
            char *nl = strpbrk(p, "\r\n\"'");
            if (nl) *nl = '\0';
            strncpy(current_context, p, sizeof(current_context) - 1);
            break;
        }
    }
    fclose(fp);

    if (current_context[0]) {
        snprintf(badge_out, max_len, "k8s:%s", current_context);
        return true;
    }
    return false;
}

bool get_aws_badge(char *badge_out, size_t max_len) {
    if (!badge_out || max_len == 0) return false;
    badge_out[0] = '\0';

    const char *profile = getenv("AWS_PROFILE");
    const char *region = getenv("AWS_DEFAULT_REGION");
    if (!region) region = getenv("AWS_REGION");

    if (!profile && !region) {
        const char *user_prof = getenv("USERPROFILE");
        if (user_prof && *user_prof) {
            char cfg_path[MAX_PATH];
            snprintf(cfg_path, sizeof(cfg_path), "%s\\.aws\\config", user_prof);
            FILE *fp = fopen(cfg_path, "r");
            if (fp) {
                char line[256];
                while (fgets(line, sizeof(line), fp)) {
                    char *p = line;
                    while (*p == ' ' || *p == '\t') p++;
                    if (strncmp(p, "region", 6) == 0) {
                        char *eq = strchr(p, '=');
                        if (eq) {
                            eq++;
                            while (*eq == ' ' || *eq == '\t') eq++;
                            char *nl = strpbrk(eq, "\r\n ");
                            if (nl) *nl = '\0';
                            if (*eq) {
                                snprintf(badge_out, max_len, "aws:default/%s", eq);
                                fclose(fp);
                                return true;
                            }
                        }
                    }
                }
                fclose(fp);
                snprintf(badge_out, max_len, "aws:default");
                return true;
            }
        }
        return false;
    }

    if (profile && region) snprintf(badge_out, max_len, "aws:%s/%s", profile, region);
    else if (profile) snprintf(badge_out, max_len, "aws:%s", profile);
    else snprintf(badge_out, max_len, "aws:%s", region);
    return true;
}

bool shell_detect_light_background(void) {
    char theme_env[32] = {0};
    DWORD tn = GetEnvironmentVariableA("NTZSH_THEME", theme_env, sizeof(theme_env));
    if (tn > 0 && tn < sizeof(theme_env)) {
        if (_stricmp(theme_env, "light") == 0) return true;
        if (_stricmp(theme_env, "dark") == 0) return false;
    }

    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    HANDLE hIn = GetStdHandle(STD_INPUT_HANDLE);
    DWORD out_mode = 0, in_mode = 0;
    if (hOut != INVALID_HANDLE_VALUE && hIn != INVALID_HANDLE_VALUE &&
        GetConsoleMode(hOut, &out_mode) && GetConsoleMode(hIn, &in_mode)) {
        /* 1. Try OSC 11 background color query on VT-enabled consoles (e.g. Windows Terminal) */
        char wt_buf[16] = {0};
        if ((out_mode & ENABLE_VIRTUAL_TERMINAL_PROCESSING) &&
            GetEnvironmentVariableA("WT_SESSION", wt_buf, sizeof(wt_buf)) > 0) {
            DWORD raw_in = in_mode & ~(ENABLE_ECHO_INPUT | ENABLE_LINE_INPUT);
            raw_in |= ENABLE_VIRTUAL_TERMINAL_INPUT;
            if (SetConsoleMode(hIn, raw_in)) {
                DWORD written = 0;
                const char *query = "\x1b]11;?\x1b\\";
                WriteConsoleA(hOut, query, (DWORD)strlen(query), &written, NULL);

                char resp[128] = {0};
                size_t rlen = 0;
                ULONGLONG start_t = GetTickCount64();
                while (rlen + 1 < sizeof(resp) && (GetTickCount64() - start_t) < 40) {
                    if (WaitForSingleObject(hIn, 15) != WAIT_OBJECT_0) break;
                    DWORD avail = 0;
                    if (!GetNumberOfConsoleInputEvents(hIn, &avail) || avail == 0) break;
                    DWORD nread = 0;
                    char ch = 0;
                    if (!ReadFile(hIn, &ch, 1, &nread, NULL) || nread == 0) break;
                    resp[rlen++] = ch;
                    if (ch == '\x07' || (rlen >= 2 && resp[rlen - 2] == '\x1b' && ch == '\\')) break;
                }
                resp[rlen] = '\0';
                SetConsoleMode(hIn, in_mode);

                const char *rgb = strstr(resp, "rgb:");
                if (rgb) {
                    unsigned int r = 0, g = 0, b = 0;
                    if (sscanf(rgb + 4, "%x/%x/%x", &r, &g, &b) == 3) {
                        double nr = (r > 255) ? ((double)r / 65535.0) : ((double)r / 255.0);
                        double ng = (g > 255) ? ((double)g / 65535.0) : ((double)g / 255.0);
                        double nb = (b > 255) ? ((double)b / 65535.0) : ((double)b / 255.0);
                        double lum = 0.2126 * nr + 0.7152 * ng + 0.0722 * nb;
                        return lum > 0.5;
                    }
                }
            }
        }

        /* 2. Fallback: inspect Win32 console screen buffer background attribute nibble */
        CONSOLE_SCREEN_BUFFER_INFO csbi;
        if (GetConsoleScreenBufferInfo(hOut, &csbi)) {
            WORD bg = (csbi.wAttributes >> 4) & 0x0F;
            int rgb_bits = ((bg & 1) ? 1 : 0) + ((bg & 2) ? 1 : 0) + ((bg & 4) ? 1 : 0);
            if (rgb_bits >= 2 && ((bg & 8) || bg == 7)) return true;
        }
    }
    return false;
}

void shell_apply_adaptive_palette(Shell *self, bool force_defaults) {
    if (!self) return;
    if (self->prompt_light_bg) {
        if (force_defaults || strcmp(self->color_user, "130;170;255") == 0) strcpy(self->color_user, "24;90;180");
        if (force_defaults || strcmp(self->color_host, "255;203;107") == 0) strcpy(self->color_host, "175;95;0");
        if (force_defaults || strcmp(self->color_cwd, "199;146;234") == 0) strcpy(self->color_cwd, "115;40;160");
        if (force_defaults || strcmp(self->color_symbol, "195;232;141") == 0) strcpy(self->color_symbol, "25;125;50");
    } else if (force_defaults) {
        strcpy(self->color_user, "130;170;255");
        strcpy(self->color_host, "255;203;107");
        strcpy(self->color_cwd, "199;146;234");
        strcpy(self->color_symbol, "195;232;141");
    }
}

int shell_format_prompt_str(Shell *self, const char *override_fmt, char *dest, size_t dest_size) {
    static char cached_user[128] = {0};
    static char cached_host[MAX_COMPUTERNAME_LENGTH + 1] = {0};
    static char cached_home[MAX_PATH] = {0};

    if (cached_user[0] == '\0') {
        DWORD uLen = sizeof(cached_user);
        if (!GetUserNameA(cached_user, &uLen)) strcpy(cached_user, "user");
    }
    if (cached_host[0] == '\0') {
        DWORD hLen = sizeof(cached_host);
        if (!GetComputerNameA(cached_host, &hLen)) strcpy(cached_host, "localhost");
    }
    if (cached_home[0] == '\0') {
        const char *userprofile = getenv("USERPROFILE");
        if (userprofile) strncpy(cached_home, userprofile, sizeof(cached_home) - 1);
    }

    char display_cwd[MAX_PATH];
    size_t home_len = strlen(cached_home);
    if (cached_home[0] && _strnicmp(self->cwd, cached_home, home_len) == 0 &&
        (self->cwd[home_len] == '\0' || self->cwd[home_len] == '\\' || self->cwd[home_len] == '/')) {
        snprintf(display_cwd, sizeof(display_cwd), "~%s", self->cwd + home_len);
    } else {
        strncpy(display_cwd, self->cwd, sizeof(display_cwd) - 1);
        display_cwd[sizeof(display_cwd) - 1] = '\0';
    }

    char git_branch[64] = {0};
    get_git_branch(self->cwd, git_branch, sizeof(git_branch));
    char venv_badge[64] = {0};
    get_virtualenv_badge(venv_badge, sizeof(venv_badge));

    char env_prompt_buf[1024] = {0};
    const char *fmt = override_fmt ? override_fmt : self->prompt_format;
    if (!override_fmt) {
        if (GetEnvironmentVariableA("PS1", env_prompt_buf, sizeof(env_prompt_buf)) > 0 && env_prompt_buf[0]) {
            fmt = env_prompt_buf;
        } else if (GetEnvironmentVariableA("PROMPT", env_prompt_buf, sizeof(env_prompt_buf)) > 0 &&
                   env_prompt_buf[0] &&
                   strcmp(env_prompt_buf, "$P$G") != 0 &&
                   strcmp(env_prompt_buf, "$p$g") != 0) {
            fmt = env_prompt_buf;
        }
        if (self->prompt_twoline) {
            if (self->last_exit_code != 0) {
                fmt = "%v%n@%m %~%b \x1b[31m[%?]\x1b[0m\n%#";
            } else {
                fmt = "%v%n@%m %~%b\n%#";
            }
        }
    }

    char subst_buf[2048];
    if (self->opt_prompt_subst && strchr(fmt, '$')) {
        shell_expand_variables(self, fmt, subst_buf, sizeof(subst_buf));
        fmt = subst_buf;
    }

    bool has_b_token = (strstr(fmt, "%b") != NULL);
    bool in_bold = false;

    SYSTEMTIME st;
    GetLocalTime(&st);

    if (!dest || dest_size == 0) return 0;
    char *out = dest;
    char *out_end = dest + dest_size - 1;
    const char *p = fmt;
#define PROMPT_APPEND(...) do { \
    int written = snprintf(out, (size_t)(out_end - out), __VA_ARGS__); \
    if (written > 0) { \
        size_t available = (size_t)(out_end - out); \
        out += ((size_t)written >= available) ? available : (size_t)written; \
    } \
} while (0)

    while (*p && out < out_end) {
        if (*p == '%' && *(p + 1)) {
            if (*p) p++;
            switch (*p) {
                case 'n': PROMPT_APPEND("\x1b[38;2;%sm%s\x1b[0m", self->color_user, cached_user); break;
                case 'm': PROMPT_APPEND("\x1b[38;2;%sm%s\x1b[0m", self->color_host, cached_host); break;
                case '~':
                    PROMPT_APPEND("\x1b[38;2;%sm%s\x1b[0m", self->color_cwd, display_cwd);
                    if (!has_b_token && git_branch[0]) {
                        if (self->prompt_light_bg) PROMPT_APPEND(" \x1b[38;2;165;90;0mgit:(%s)\x1b[0m", git_branch);
                        else PROMPT_APPEND(" \x1b[33mgit:(%s)\x1b[0m", git_branch);
                    }
                    break;
                case 'B':
                    in_bold = true;
                    PROMPT_APPEND("\x1b[1m");
                    break;
                case 'b':
                    if (in_bold) {
                        in_bold = false;
                        PROMPT_APPEND("\x1b[22m");
                    } else if (git_branch[0]) {
                        if (self->prompt_light_bg) PROMPT_APPEND("\x1b[38;2;165;90;0m(%s)\x1b[0m", git_branch);
                        else PROMPT_APPEND("\x1b[33m(%s)\x1b[0m", git_branch);
                    }
                    break;
                case 'F':
                case 'K': {
                    bool is_bg = (*p == 'K');
                    if (*(p + 1) == '{') {
                        p += 2;
                        char cname[32] = {0};
                        size_t ci = 0;
                        while (*p && *p != '}' && ci + 1 < sizeof(cname)) cname[ci++] = *p++;
                        if (*p != '}') { while (*p && *p != '}') p++; }
                        if (cname[0] == '#' && strlen(cname) == 7) {
                            unsigned int r = 0, g = 0, b = 0;
                            if (sscanf(cname + 1, "%02x%02x%02x", &r, &g, &b) == 3) {
                                PROMPT_APPEND("\x1b[%d;2;%u;%u;%um", is_bg ? 48 : 38, r, g, b);
                            }
                        } else if (cname[0] >= '0' && cname[0] <= '9') {
                            PROMPT_APPEND("\x1b[%d;5;%dm", is_bg ? 48 : 38, atoi(cname));
                        } else if (_stricmp(cname, "black") == 0)   PROMPT_APPEND("\x1b[%dm", is_bg ? 40 : 30);
                        else if (_stricmp(cname, "red") == 0)     PROMPT_APPEND("\x1b[%dm", is_bg ? 41 : 31);
                        else if (_stricmp(cname, "green") == 0)   PROMPT_APPEND("\x1b[%dm", is_bg ? 42 : 32);
                        else if (_stricmp(cname, "yellow") == 0)  PROMPT_APPEND("\x1b[%dm", is_bg ? 43 : 33);
                        else if (_stricmp(cname, "blue") == 0)    PROMPT_APPEND("\x1b[%dm", is_bg ? 44 : 34);
                        else if (_stricmp(cname, "magenta") == 0) PROMPT_APPEND("\x1b[%dm", is_bg ? 45 : 35);
                        else if (_stricmp(cname, "cyan") == 0)    PROMPT_APPEND("\x1b[%dm", is_bg ? 46 : 36);
                        else if (_stricmp(cname, "white") == 0)   PROMPT_APPEND("\x1b[%dm", is_bg ? 47 : 37);
                        else                                      PROMPT_APPEND("\x1b[%dm", is_bg ? 49 : 39);
                    }
                    break;
                }
                case 'f': PROMPT_APPEND("\x1b[39m"); break;
                case 'k': PROMPT_APPEND("\x1b[49m"); break;
                case '(': {
                    /* Conditional ternary %(?.true.false) or %(N?.true.false) */
                    if (*p) p++;
                    int target_val = 0;
                    if (*p >= '0' && *p <= '9') {
                        target_val = atoi(p);
                        while (*p >= '0' && *p <= '9') p++;
                    }
                    char cond_ch = *p ? *p++ : '?';
                    char delim = *p ? *p++ : '.';
                    char tbuf[256] = {0}, fbuf[256] = {0};
                    size_t ti = 0, fi = 0;
                    while (*p && *p != delim) {
                        if (ti + 1 < sizeof(tbuf)) tbuf[ti++] = *p;
                        p++;
                    }
                    if (*p == delim) p++;
                    while (*p && *p != ')') {
                        if (fi + 1 < sizeof(fbuf)) fbuf[fi++] = *p;
                        p++;
                    }
                    bool cond = (cond_ch == '?') ? (self->last_exit_code == target_val) : false;
                    const char *chosen = cond ? tbuf : fbuf;
                    char saved_fmt[256];
                    strncpy(saved_fmt, self->prompt_format, sizeof(saved_fmt) - 1);
                    saved_fmt[sizeof(saved_fmt) - 1] = '\0';
                    char sub_out[512] = {0};
                    /* Evaluate chosen branch without trailing space */
                    const char *cp = chosen;
                    while (*cp && out < out_end) {
                        if (cp[0] == '%' && cp[1] == 'F' && cp[2] == '{') {
                            cp += 3;
                            char cname[32] = {0};
                            size_t ci = 0;
                            while (*cp && *cp != '}' && ci + 1 < sizeof(cname)) cname[ci++] = *cp++;
                            if (*cp == '}') cp++;
                            if (_stricmp(cname, "red") == 0) PROMPT_APPEND("\x1b[31m");
                            else if (_stricmp(cname, "green") == 0) PROMPT_APPEND("\x1b[32m");
                            else if (_stricmp(cname, "yellow") == 0) PROMPT_APPEND("\x1b[33m");
                            else if (_stricmp(cname, "blue") == 0) PROMPT_APPEND("\x1b[34m");
                            else if (_stricmp(cname, "magenta") == 0) PROMPT_APPEND("\x1b[35m");
                            else if (_stricmp(cname, "cyan") == 0) PROMPT_APPEND("\x1b[36m");
                            else if (_stricmp(cname, "white") == 0) PROMPT_APPEND("\x1b[37m");
                            else if (cname[0] >= '0' && cname[0] <= '9') PROMPT_APPEND("\x1b[38;5;%dm", atoi(cname));
                            else PROMPT_APPEND("\x1b[39m");
                        } else if (cp[0] == '%' && cp[1] == 'f') {
                            PROMPT_APPEND("\x1b[39m");
                            cp += 2;
                        } else {
                            *out++ = *cp++;
                        }
                    }
                    (void)sub_out;
                    (void)saved_fmt;
                    break;
                }
                case 'v':
                    if (venv_badge[0]) {
                        if (self->prompt_light_bg) PROMPT_APPEND("\x1b[38;2;20;90;170m%s\x1b[0m ", venv_badge);
                        else PROMPT_APPEND("\x1b[34m%s\x1b[0m ", venv_badge);
                    }
                    break;
                case 'A': {
                    char az_badge[96] = {0};
                    if (get_azure_badge(az_badge, sizeof(az_badge))) {
                        if (self->prompt_light_bg) PROMPT_APPEND("\x1b[38;2;0;120;135m%s\x1b[0m", az_badge);
                        else PROMPT_APPEND("\x1b[36m%s\x1b[0m", az_badge);
                    }
                    break;
                }
                case 'd':
                case '/': PROMPT_APPEND("%s", self->cwd); break;
                case 'C': {
                    const char *bs = strrchr(self->cwd, '\\');
                    const char *fwd = strrchr(self->cwd, '/');
                    if (fwd && (!bs || fwd > bs)) bs = fwd;
                    const char *bname = bs ? bs + 1 : self->cwd;
                    PROMPT_APPEND("%s", bname);
                    break;
                }
                case 'T':
                case '*': PROMPT_APPEND("%02d:%02d:%02d", st.wHour, st.wMinute, st.wSecond); break;
                case 't': {
                    int h12 = st.wHour % 12;
                    if (h12 == 0) h12 = 12;
                    PROMPT_APPEND("%02d:%02d%s", h12, st.wMinute, (st.wHour >= 12) ? "pm" : "am");
                    break;
                }
                case 'j': {
                    int jcnt = (self && self->job_mgr) ? self->job_mgr->count : 0;
                    PROMPT_APPEND("%d", jcnt);
                    break;
                }
                case 'L': {
                    char slvl[16] = "1";
                    GetEnvironmentVariableA("SHLVL", slvl, sizeof(slvl));
                    PROMPT_APPEND("%s", slvl);
                    break;
                }
                case '#':
                    if (self->last_exit_code != 0) {
                        if (self->prompt_light_bg) PROMPT_APPEND("\x1b[38;2;185;28;28m%s\x1b[0m", self->prompt_twoline ? "❯" : "%");
                        else PROMPT_APPEND("\x1b[91m%s\x1b[0m", self->prompt_twoline ? "❯" : "%");
                    } else {
                        PROMPT_APPEND("\x1b[38;2;%sm%s\x1b[0m", self->color_symbol, self->prompt_twoline ? "❯" : "%");
                    }
                    break;
                case '?': PROMPT_APPEND("%d", self->last_exit_code); break;
                case '%': *out++ = '%'; break;
                default:  *out++ = '%'; if (out < out_end) *out++ = *p; break;
            }
        } else {
            *out++ = *p;
        }
        if (*p) p++;
    }
#undef PROMPT_APPEND
    if (out < out_end && !override_fmt) *out++ = ' ';
    *out = '\0';
    return (int)(out - dest);
}

int shell_format_prompt(Shell *self, char *dest, size_t dest_size) {
    return shell_format_prompt_str(self, NULL, dest, dest_size);
}

void shell_render_prompt_impl(Shell *self) {
    char prompt_buf[1024];
    int len = shell_format_prompt(self, prompt_buf, sizeof(prompt_buf));
    if (len > 0) {
        fwrite(prompt_buf, 1, len, stdout);
        fflush(stdout);
    }
}
