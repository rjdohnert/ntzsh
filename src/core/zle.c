/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "zle.h"
#include "zsh_omz.h"
#include "shell.h"
#include "shell_utils.h"
#include "unicode_width.h"
#include "../path/path_utils.h"

#include <windows.h>
#include <conio.h>
#include <ctype.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ========================================================================= */
/*                          7. TAB COMPLETION & ZLE                          */
/* ========================================================================= */

typedef enum CompletionCategory {
    COMP_CAT_COMMAND = 0,
    COMP_CAT_DIRSTACK,
    COMP_CAT_DIRECTORY,
    COMP_CAT_FILE,
    COMP_CAT_OPTION
} CompletionCategory;

typedef struct CompletionCandidate {
    char text[MAX_PATH];
    char description[64];
    bool is_dir;
    CompletionCategory category;
} CompletionCandidate;

static void add_candidate(CompletionCandidate *candidates, int *count, const char *str, bool is_dir, CompletionCategory cat, const char *desc) {
    if (*count >= NTZSH_MAX_CANDIDATES) return;
    for (int i = 0; i < *count; i++) {
        if (strcmp(candidates[i].text, str) == 0) return;
    }
    strncpy(candidates[*count].text, str, sizeof(candidates[*count].text) - 1);
    candidates[*count].text[sizeof(candidates[*count].text) - 1] = '\0';
    candidates[*count].is_dir = is_dir;
    candidates[*count].category = cat;
    if (desc) {
        strncpy(candidates[*count].description, desc, sizeof(candidates[*count].description) - 1);
        candidates[*count].description[sizeof(candidates[*count].description) - 1] = '\0';
    } else {
        candidates[*count].description[0] = '\0';
    }
    (*count)++;
}

static const char *get_category_name(CompletionCategory cat) {
    switch (cat) {
        case COMP_CAT_COMMAND: return "commands";
        case COMP_CAT_DIRSTACK: return "directory stack";
        case COMP_CAT_DIRECTORY: return "directories";
        case COMP_CAT_FILE: return "files";
        case COMP_CAT_OPTION: return "options";
        default: return "completions";
    }
}

static int collect_completions(Shell *self, const char *buffer, int cursor_pos,
                               CompletionCandidate *candidates, int *word_start_out) {
    int count = 0;
    int start = cursor_pos;
    while (start > 0 && buffer[start - 1] != ' ' && buffer[start - 1] != '\t') start--;
    *word_start_out = start;

    char prefix[MAX_PATH] = {0};
    int len = cursor_pos - start;
    if (len >= (int)sizeof(prefix)) len = (int)sizeof(prefix) - 1;
    strncpy(prefix, buffer + start, len);
    prefix[len] = '\0';

    bool is_command = true;
    for (int i = 0; i < start; i++) {
        if (buffer[i] != ' ' && buffer[i] != '\t') { is_command = false; break; }
    }

    if (is_command) {
        static const char *builtins[] = {
            "cd", "pwd", "echo", "cat", "export", "unset", "alias", "unalias",
            "which", "history", "source", "setopt", "unsetopt", "registry",
            "clear", "help", "exit", "emulate", "psox", "wt", "terminal",
            "compdef", "compctl",
            "azsub", "azimds", "azrest",
            "jobs", "fg", "bg", "stop", "wait",
            "pushd", "popd", "dirs", "bindkey",
            "dir", "copy", "del", "erase", "move", "ren", "rename", "md",
            "mkdir", "rd", "rmdir", "type", "ver", "vol", "cls", "pause",
            "attrib", "tasklist", "taskkill", "set", "call", "goto", NULL
        };
        for (int i = 0; builtins[i]; i++) {
            if (_strnicmp(builtins[i], prefix, strlen(prefix)) == 0) {
                add_candidate(candidates, &count, builtins[i], false, COMP_CAT_COMMAND, NULL);
            }
        }
        const char **bsd_cmds = get_bsd_builtin_names();
        if (bsd_cmds) {
            for (int i = 0; bsd_cmds[i]; i++) {
                if (_strnicmp(bsd_cmds[i], prefix, strlen(prefix)) == 0) {
                    add_candidate(candidates, &count, bsd_cmds[i], false, COMP_CAT_COMMAND, NULL);
                }
            }
        }
        for (size_t i = 0; i < self->alias_mgr->count; i++) {
            if (_strnicmp(self->alias_mgr->entries[i].name, prefix, strlen(prefix)) == 0) {
                add_candidate(candidates, &count, self->alias_mgr->entries[i].name, false, COMP_CAT_COMMAND, "alias");
            }
        }
    }

    /* Compsys integration: try registered compdef / _main_complete first when completing arguments */
    if (!is_command && zsh_compsys_complete(self, buffer, cursor_pos, prefix) > 0) {
        size_t plen = strlen(prefix);
        for (int i = 0; i < self->compadd_count && count < NTZSH_MAX_CANDIDATES; i++) {
            const char *w = self->compadd_items[i].word;
            if (!w || !*w) continue;
            if (plen == 0 || _strnicmp(w, prefix, plen) == 0) {
                add_candidate(candidates, &count, w, false,
                              (w[0] == '-') ? COMP_CAT_OPTION : COMP_CAT_COMMAND,
                              self->compadd_items[i].desc);
            }
        }
        if (count > 0) return count;
    }

    /* Subcommand & Flag / Option completion when typing arguments after a command */
    if (!is_command) {
        /* Extract command name (first word of buffer) */
        char cmd_name[64] = {0};
        const char *p = buffer;
        while (*p == ' ' || *p == '\t') p++;
        size_t c_idx = 0;
        while (*p && *p != ' ' && *p != '\t' && c_idx < sizeof(cmd_name) - 1) {
            cmd_name[c_idx++] = *p++;
        }
        cmd_name[c_idx] = '\0';

        /* Subcommand / Resource completions when not typing a flag */
        if (prefix[0] != '-' && prefix[0] != '/') {
            if (_stricmp(cmd_name, "kubectl") == 0) {
                static const struct { const char *name; const char *desc; } k8s_subcmds[] = {
                    {"get", "display resources"},
                    {"describe", "detailed resource info"},
                    {"logs", "print container logs"},
                    {"exec", "execute command in container"},
                    {"apply", "apply configuration"},
                    {"delete", "delete resource"},
                    {"create", "create resource"},
                    {"edit", "edit resource"},
                    {"scale", "scale workload"},
                    {"rollout", "manage rollout"},
                    {"config", "kubeconfig settings"},
                    {"cluster-info", "cluster endpoints"},
                    {"top", "resource usage metrics"},
                    {"pods", "k8s pod instances"},
                    {"services", "network services (svc)"},
                    {"deployments", "application deployments (deploy)"},
                    {"namespaces", "cluster namespaces (ns)"},
                    {"nodes", "cluster worker nodes (no)"},
                    {"configmaps", "configuration maps (cm)"},
                    {"secrets", "sensitive secret data"},
                    {"ingresses", "ingress routes (ing)"},
                    {NULL, NULL}
                };
                for (int i = 0; k8s_subcmds[i].name; i++) {
                    if (_strnicmp(k8s_subcmds[i].name, prefix, strlen(prefix)) == 0) {
                        add_candidate(candidates, &count, k8s_subcmds[i].name, false, COMP_CAT_OPTION, k8s_subcmds[i].desc);
                    }
                }
            } else if (_stricmp(cmd_name, "aws") == 0) {
                static const struct { const char *name; const char *desc; } aws_services[] = {
                    {"s3", "Simple Storage Service"},
                    {"ec2", "Elastic Compute Cloud"},
                    {"eks", "Elastic Kubernetes Service"},
                    {"ecs", "Elastic Container Service"},
                    {"lambda", "Serverless compute"},
                    {"iam", "Identity and access management"},
                    {"sts", "Security token service"},
                    {"cloudformation", "Infrastructure as code"},
                    {"logs", "CloudWatch logs"},
                    {"secretsmanager", "Secrets storage"},
                    {"ssm", "Systems Manager"},
                    {NULL, NULL}
                };
                for (int i = 0; aws_services[i].name; i++) {
                    if (_strnicmp(aws_services[i].name, prefix, strlen(prefix)) == 0) {
                        add_candidate(candidates, &count, aws_services[i].name, false, COMP_CAT_OPTION, aws_services[i].desc);
                    }
                }
            } else if (_stricmp(cmd_name, "git") == 0) {
                static const struct { const char *name; const char *desc; } git_subcmds[] = {
                    {"status", "working tree status"},
                    {"commit", "record changes"},
                    {"push", "publish remote commits"},
                    {"pull", "fetch and merge"},
                    {"checkout", "switch branches"},
                    {"branch", "manage branches"},
                    {"diff", "show differences"},
                    {"log", "show commit history"},
                    {"add", "stage files"},
                    {"stash", "stash local changes"},
                    {NULL, NULL}
                };
                for (int i = 0; git_subcmds[i].name; i++) {
                    if (_strnicmp(git_subcmds[i].name, prefix, strlen(prefix)) == 0) {
                        add_candidate(candidates, &count, git_subcmds[i].name, false, COMP_CAT_OPTION, git_subcmds[i].desc);
                    }
                }
            }
        }

        /* 1. Check custom user completions (compdef) */
        for (int i = 0; i < self->compdef_count; i++) {
            if (_stricmp(self->compdefs[i].cmd, cmd_name) == 0) {
                if (self->compdefs[i].words[0] == ':') {
                    zsh_compadd_clear(self);
                    char words_buf[NTZSH_MAX_INPUT] = {0};
                    int c_len = (cursor_pos < (int)sizeof(words_buf) - 1) ? cursor_pos : (int)sizeof(words_buf) - 1;
                    memcpy(words_buf, buffer, (size_t)c_len);
                    words_buf[c_len] = '\0';
                    char *w_items[NTZSH_MAX_ARGS];
                    int w_cnt = 0;
                    char *w_save = NULL;
                    char *wtok = strtok_s(words_buf, " \t", &w_save);
                    while (wtok && w_cnt < NTZSH_MAX_ARGS - 1) {
                        w_items[w_cnt++] = wtok;
                        wtok = strtok_s(NULL, " \t", &w_save);
                    }
                    if (cursor_pos > 0 && (buffer[cursor_pos - 1] == ' ' || buffer[cursor_pos - 1] == '\t')) {
                        w_items[w_cnt++] = "";
                    }
                    zsh_array_set(self, "words", w_cnt, w_items, false);
                    char cur_buf[16];
                    snprintf(cur_buf, sizeof(cur_buf), "%d", (w_cnt > 0) ? w_cnt : 1);
                    SetEnvironmentVariableA("CURRENT", cur_buf);
                    SetEnvironmentVariableA("PREFIX", prefix);
                    char *fn_argv[1] = { self->compdefs[i].words + 1 };
                    shell_execute_argv(self, 1, fn_argv);
                    for (int ci = 0; ci < self->compadd_count; ci++) {
                        const char *w = self->compadd_items[ci].word;
                        if (w && _strnicmp(w, prefix, strlen(prefix)) == 0) {
                            add_candidate(candidates, &count, w, false, COMP_CAT_OPTION,
                                          self->compadd_items[ci].desc ? self->compadd_items[ci].desc : "compsys");
                        }
                    }
                    zsh_compadd_clear(self);
                } else {
                    char words_copy[512];
                    strncpy(words_copy, self->compdefs[i].words, sizeof(words_copy) - 1);
                    words_copy[sizeof(words_copy) - 1] = '\0';
                    char *w_sp = NULL;
                    char *tok = strtok_s(words_copy, " ", &w_sp);
                    while (tok) {
                        if (_strnicmp(tok, prefix, strlen(prefix)) == 0) {
                            add_candidate(candidates, &count, tok, false, COMP_CAT_OPTION, "custom");
                        }
                        tok = strtok_s(NULL, " ", &w_sp);
                    }
                }
            }
        }

        /* 2. Check built-in command option dictionaries */
        typedef struct CmdOption {
            const char *cmd;
            const char *opt;
            const char *desc;
        } CmdOption;

        static const CmdOption known_opts[] = {
            /* tar */
            {"tar", "-c", "create archive"},
            {"tar", "-x", "extract archive"},
            {"tar", "-t", "list archive contents"},
            {"tar", "-v", "verbose output"},
            {"tar", "-f", "specify archive file"},
            {"tar", "-z", "gzip compression / decompression"},
            {"tar", "-C", "change directory"},
            {"tar", "-k", "keep old files, do not overwrite"},
            {"tar", "--strip-components=", "strip leading path components"},
            /* zip */
            {"zip", "-r", "recurse into directories"},
            {"zip", "-q", "quiet operation"},
            {"zip", "-j", "junk paths"},
            {"zip", "-u", "update existing entries"},
            /* unzip */
            {"unzip", "-l", "list contents"},
            {"unzip", "-q", "quiet operation"},
            {"unzip", "-o", "overwrite existing"},
            {"unzip", "-n", "never overwrite"},
            {"unzip", "-d", "output directory"},
            {"unzip", "-p", "pipe to stdout"},
            /* gzip */
            {"gzip", "-d", "decompress"},
            {"gzip", "-c", "write to stdout"},
            {"gzip", "-k", "keep input files"},
            {"gzip", "-f", "force overwrite"},
            /* gunzip */
            {"gunzip", "-c", "write to stdout"},
            {"gunzip", "-k", "keep input files"},
            {"gunzip", "-f", "force overwrite"},
            /* diff */
            {"diff", "-u", "unified diff"},
            {"diff", "-c", "context diff"},
            {"diff", "-i", "ignore case"},
            {"diff", "-w", "ignore all whitespace"},
            {"diff", "-b", "ignore changes in whitespace"},
            {"diff", "-B", "ignore blank lines"},
            {"diff", "-q", "brief diff"},
            {"diff", "-r", "recursive diff"},
            {"diff", "-N", "treat absent files as empty"},
            {"diff", "-s", "report identical files"},
            /* patch */
            {"patch", "-p", "strip path prefix components"},
            {"patch", "-R", "reverse patch"},
            {"patch", "-i", "input patch file"},
            {"patch", "-s", "silent mode"},
            {"patch", "-b", "create backup (.orig)"},
            {"patch", "-E", "remove empty files"},
            /* robocopy */
            {"robocopy", "/S", "copy subdirectories, excluding empty"},
            {"robocopy", "/E", "copy subdirectories, including empty"},
            {"robocopy", "/MIR", "mirror directory tree (/E + /PURGE)"},
            {"robocopy", "/PURGE", "delete dest files not in source"},
            {"robocopy", "/MOV", "move files"},
            {"robocopy", "/MOVE", "move files and dirs"},
            {"robocopy", "/L", "list only (dry run)"},
            {"robocopy", "/NFL", "no file list logging"},
            {"robocopy", "/NDL", "no directory list logging"},
            /* rsync */
            {"rsync", "-a", "archive mode"},
            {"rsync", "-v", "verbose"},
            {"rsync", "-q", "quiet"},
            {"rsync", "-r", "recursive"},
            {"rsync", "-u", "update (skip newer on dest)"},
            {"rsync", "-n", "dry run"},
            {"rsync", "-P", "progress"},
            {"rsync", "--delete", "delete extraneous files on dest"},
            /* tree */
            {"tree", "-L", "max display depth"},
            {"tree", "-d", "directories only"},
            {"tree", "-a", "all files (including hidden)"},
            {"tree", "-h", "human readable sizes"},
            {"tree", "-f", "print full relative paths"},
            /* watch */
            {"watch", "-n", "interval in seconds"},
            {"watch", "-d", "highlight differences"},
            {"watch", "-t", "turn off header"},
            /* xxd */
            {"xxd", "-c", "format cols per line"},
            {"xxd", "-p", "plain continuous hex"},
            {"xxd", "-r", "reverse operation to binary"},
            {"xxd", "-i", "C include format"},
            {"xxd", "-u", "uppercase hex letters"},
            /* chflags */
            {"chflags", "-R", "recursive"},
            {"chflags", "-v", "verbose"},
            {"chflags", "unblock", "remove Zone.Identifier alternate stream"},
            {"chflags", "hidden", "set hidden attribute"},
            {"chflags", "nohidden", "clear hidden attribute"},
            /* shred */
            {"shred", "-u", "truncate and remove"},
            {"shred", "-n", "overwrite iterations"},
            {"shred", "-z", "final zero overwrite"},
            {"shred", "-v", "show progress"},
            /* git */
            {"git", "status", "show working tree status"},
            {"git", "commit", "record changes to repository"},
            {"git", "push", "update remote refs"},
            {"git", "pull", "fetch and integrate"},
            {"git", "checkout", "switch branches"},
            {"git", "branch", "list/create branches"},
            {"git", "diff", "show changes between commits"},
            {"git", "log", "show commit logs"},
            /* jq */
            {"jq", "-r", "raw output (omit string quotes)"},
            {"jq", "-c", "compact output instead of pretty-printed"},
            {"jq", "--raw-output", "raw output (omit string quotes)"},
            {"jq", "--compact-output", "compact output"},
            /* kubectl */
            {"kubectl", "get", "display one or many resources (pods, svc, etc.)"},
            {"kubectl", "describe", "show detailed state of one or more resources"},
            {"kubectl", "logs", "print the logs for a container in a pod"},
            {"kubectl", "exec", "execute a command in a container (-it)"},
            {"kubectl", "apply", "apply a configuration to a resource by filename"},
            {"kubectl", "delete", "delete resources by filenames, stdin, or names"},
            {"kubectl", "create", "create a resource from a file or stdin"},
            {"kubectl", "edit", "edit a resource on the server"},
            {"kubectl", "scale", "set a new size for a deployment, replica set"},
            {"kubectl", "rollout", "manage the rollout of a resource"},
            {"kubectl", "cluster-info", "display cluster info"},
            {"kubectl", "config", "modify kubeconfig files"},
            {"kubectl", "top", "display resource (CPU/memory) usage"},
            {"kubectl", "-n", "specify namespace"},
            {"kubectl", "--namespace", "specify namespace"},
            {"kubectl", "-A", "list across all namespaces"},
            {"kubectl", "--all-namespaces", "list across all namespaces"},
            {"kubectl", "-o", "output format (json, yaml, wide, name)"},
            {"kubectl", "--context", "specify kubeconfig context to use"},
            {"kubectl", "-f", "filename, directory, or URL to files"},
            /* aws */
            {"aws", "s3", "manage S3 buckets and objects (ls, cp, sync, mb, rm)"},
            {"aws", "s3api", "custom S3 API calls"},
            {"aws", "ec2", "manage EC2 instances, security groups, AMIs, VPCs"},
            {"aws", "ecs", "manage Elastic Container Service clusters and tasks"},
            {"aws", "eks", "manage Elastic Kubernetes Service clusters"},
            {"aws", "lambda", "manage serverless Lambda functions"},
            {"aws", "iam", "manage Identity and Access Management users and roles"},
            {"aws", "sts", "Security Token Service (get-caller-identity)"},
            {"aws", "cloudformation", "create and manage CloudFormation stacks"},
            {"aws", "logs", "interact with CloudWatch Logs"},
            {"aws", "secretsmanager", "retrieve and rotate secrets"},
            {"aws", "ssm", "AWS Systems Manager (start-session, get-parameter)"},
            {"aws", "--profile", "specify AWS CLI named profile"},
            {"aws", "--region", "specify AWS region"},
            {"aws", "--output", "output format (json, text, table, yaml)"},
            /* helm */
            {"helm", "install", "install a chart"},
            {"helm", "upgrade", "upgrade a release"},
            {"helm", "list", "list releases"},
            {"helm", "uninstall", "uninstall a release"},
            {"helm", "status", "display status of a release"},
            {"helm", "repo", "add, list, remove, update chart repositories"},
            {"helm", "show", "show information of a chart"},
            {"helm", "template", "locally render templates"},
            {"helm", "-n", "namespace scope for this request"},
            {"helm", "--create-namespace", "create release namespace if not present"},
            {NULL, NULL, NULL}
        };

        for (int i = 0; known_opts[i].cmd; i++) {
            if (_stricmp(known_opts[i].cmd, cmd_name) == 0) {
                if (_strnicmp(known_opts[i].opt, prefix, strlen(prefix)) == 0) {
                    add_candidate(candidates, &count, known_opts[i].opt, false, COMP_CAT_OPTION, known_opts[i].desc);
                }
            }
        }
    }

    /* Check if completing cd - (directory stack) */
    if ((start >= 3 && strncmp(buffer, "cd -", 4) == 0) || (start >= 1 && prefix[0] == '-' && strstr(buffer, "cd ") == buffer)) {
        for (int i = 0; i < self->dirstack_count; i++) {
            char num_str[16];
            snprintf(num_str, sizeof(num_str), "-%d", i + 1);
            add_candidate(candidates, &count, num_str, true, COMP_CAT_DIRSTACK, self->dirstack[i]);
        }
    }

    /* Path / File / Directory completion (supports / and \) */
    bool uses_slash = (strchr(prefix, '/') != NULL);
    char win32_prefix[MAX_PATH];
    path_to_win32(prefix, win32_prefix, sizeof(win32_prefix));

    char search_pattern[MAX_PATH];
    char dir_part[MAX_PATH] = {0};
    const char *file_prefix = win32_prefix;

    const char *last_slash = strrchr(win32_prefix, '\\');
    if (last_slash) {
        size_t dlen = last_slash - win32_prefix + 1;
        if (dlen >= sizeof(dir_part)) dlen = sizeof(dir_part) - 1;
        strncpy(dir_part, win32_prefix, dlen);
        dir_part[dlen] = '\0';
        file_prefix = last_slash + 1;
        snprintf(search_pattern, sizeof(search_pattern), "%s*", dir_part);
    } else {
        snprintf(search_pattern, sizeof(search_pattern), "./*");
    }

    WIN32_FIND_DATAA fd;
    HANDLE hFind = FindFirstFileA(search_pattern, &fd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;

            if (_strnicmp(fd.cFileName, file_prefix, strlen(file_prefix)) == 0) {
                char full_cand[MAX_PATH];
                bool is_dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                snprintf(full_cand, sizeof(full_cand), "%s%s", dir_part, fd.cFileName);
                if (uses_slash) {
                    char unix_cand[MAX_PATH];
                    path_to_unix(full_cand, unix_cand, sizeof(unix_cand));
                    add_candidate(candidates, &count, unix_cand, is_dir, is_dir ? COMP_CAT_DIRECTORY : COMP_CAT_FILE, NULL);
                } else {
                    add_candidate(candidates, &count, full_cand, is_dir, is_dir ? COMP_CAT_DIRECTORY : COMP_CAT_FILE, NULL);
                }
            }
        } while (FindNextFileA(hFind, &fd));
        FindClose(hFind);
    }

    return count;
}

static int get_visible_prompt_length(const char *prompt) {
    const char *last_nl = strrchr(prompt, '\n');
    const char *p = last_nl ? last_nl + 1 : prompt;
    return utf8_display_width(p, (int)strlen(p), 1);
}

static int get_terminal_width(void) {
    CONSOLE_SCREEN_BUFFER_INFO csbi;
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    if (GetConsoleScreenBufferInfo(hOut, &csbi)) {
        int w = csbi.srWindow.Right - csbi.srWindow.Left + 1;
        if (w > 10) return w;
        if (csbi.dwSize.X > 10) return csbi.dwSize.X;
    }
    return 80;
}

static const char *find_history_autosuggest(Shell *self, const char *buf, int buf_len) {
    if (!self || !self->history_mgr || buf_len == 0) return NULL;
    for (int i = (int)self->history_mgr->count - 1; i >= 0; i--) {
        const char *line = self->history_mgr->entries[i].line;
        if (strncmp(line, buf, buf_len) == 0 && (int)strlen(line) > buf_len) {
            return line + buf_len;
        }
    }
    return NULL;
}

static char g_kill_ring[NTZSH_MAX_INPUT] = {0};

static bool is_word_char(char c) {
    return isalnum((unsigned char)c) || c == '_' || c == '-' || c == '$' || c == '.' || c == '/';
}

static int find_prev_word_boundary(const char *buf, int pos) {
    if (pos <= 0) return 0;
    int p = pos;
    while (p > 0 && !is_word_char(buf[p - 1])) p--;
    while (p > 0 && is_word_char(buf[p - 1])) p--;
    return p;
}

static int find_next_word_boundary(const char *buf, int pos, int len) {
    if (pos >= len) return len;
    int p = pos;
    while (p < len && is_word_char(buf[p])) p++;
    while (p < len && !is_word_char(buf[p])) p++;
    return p;
}

bool is_executable_file(const char *name) {
    if (!name || *name == '\0') return false;
    char win32_cmd[MAX_PATH];
    path_to_win32(name, win32_cmd, sizeof(win32_cmd));
    if (strchr(win32_cmd, '\\') != NULL || strchr(name, '/') != NULL) {
        DWORD attr = GetFileAttributesA(win32_cmd);
        return (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY));
    }
    char res[MAX_PATH];
    static const char *exts[] = { "", ".exe", ".cmd", ".bat", ".com" };
    for (int e = 0; e < 5; e++) {
        if (SearchPathA(NULL, name, exts[e][0] ? exts[e] : NULL, MAX_PATH, res, NULL)) {
            return true;
        }
    }
    return false;
}

static void render_syntax_highlighted(Shell *self, const char *buf, int buf_len) {
    if (buf_len <= 0) return;

    const bool light = (self && self->prompt_light_bg);
    const char *p = buf;
    const char *end = buf + buf_len;
    bool is_first_word = true;

    while (p < end) {
        if (*p == ' ' || *p == '\t') {
            putchar(*p++);
            continue;
        }

        if (*p == '|' || *p == '&' || *p == ';' || *p == '>' || *p == '<') {
            printf("%s", light ? "\x1b[1;38;2;30;41;59m" : "\x1b[1;37m");
            if (*p == '|' && p + 1 < end && *(p + 1) == '|') { putchar(*p++); putchar(*p++); }
            else if (*p == '&' && p + 1 < end && *(p + 1) == '&') { putchar(*p++); putchar(*p++); }
            else if (*p == '>' && p + 1 < end && *(p + 1) == '>') { putchar(*p++); putchar(*p++); }
            else { putchar(*p++); }
            printf("\x1b[0m");
            is_first_word = true;
            continue;
        }

        if (*p == '\'') {
            printf("%s", light ? "\x1b[38;2;165;90;0m" : "\x1b[93m");
            putchar(*p++);
            while (p < end && *p != '\'') {
                putchar(*p++);
            }
            if (p < end && *p == '\'') putchar(*p++);
            printf("\x1b[0m");
            is_first_word = false;
            continue;
        }

        if (*p == '"') {
            printf("%s", light ? "\x1b[38;2;165;90;0m" : "\x1b[93m");
            putchar(*p++);
            while (p < end && *p != '"') {
                if (*p == '\\' && p + 1 < end) {
                    putchar(*p++);
                }
                putchar(*p++);
            }
            if (p < end && *p == '"') putchar(*p++);
            printf("\x1b[0m");
            is_first_word = false;
            continue;
        }

        const char *wstart = p;
        while (p < end && *p != ' ' && *p != '\t' && *p != '|' && *p != '&' && *p != ';' && *p != '>' && *p != '<' && *p != '"' && *p != '\'') {
            p++;
        }
        int wlen = (int)(p - wstart);
        char token[MAX_PATH];
        int cpy = (wlen < MAX_PATH - 1) ? wlen : MAX_PATH - 1;
        memcpy(token, wstart, cpy);
        token[cpy] = '\0';

        if (is_first_word) {
            bool valid = is_builtin(token) || 
                         (self && self->alias_mgr && self->alias_mgr->vptr->resolve(self->alias_mgr, token) != NULL) ||
                         (self && func_table_get(self, token) != NULL) ||
                         is_executable_file(token);
            if (valid) printf(light ? "\x1b[38;2;25;125;50m%s\x1b[0m" : "\x1b[92m%s\x1b[0m", token);
            else printf(light ? "\x1b[38;2;185;28;28m%s\x1b[0m" : "\x1b[91m%s\x1b[0m", token);
            is_first_word = false;
        } else if (token[0] == '-' || (token[0] == '/' && isalpha((unsigned char)token[1]) && token[2] == '\0')) {
            printf(light ? "\x1b[38;2;0;120;135m%s\x1b[0m" : "\x1b[96m%s\x1b[0m", token);
        } else {
            char wpath[MAX_PATH];
            path_to_win32(token, wpath, sizeof(wpath));
            DWORD attr = GetFileAttributesA(wpath);
            if (attr != INVALID_FILE_ATTRIBUTES) {
                if (attr & FILE_ATTRIBUTE_DIRECTORY) {
                    printf(light ? "\x1b[1;4;38;2;24;90;180m%s\x1b[0m" : "\x1b[1;34;4m%s\x1b[0m", token);
                } else {
                    printf("\x1b[4m%s\x1b[24m", token);
                }
            } else {
                printf("%s", token);
            }
        }
    }
}

static void render_region_highlighted(Shell *self, const char *buf, int buf_len) {
    int rh_len = (self && zsh_array_exists(self, "region_highlight")) ? zsh_array_len(self, "region_highlight") : 0;
    if (rh_len <= 0) {
        render_syntax_highlighted(self, buf, buf_len);
        return;
    }
    typedef struct RhSpan { int start, end; char sgr[48]; } RhSpan;
    RhSpan spans[64];
    int scnt = 0;
    for (int i = 1; i <= rh_len && scnt < 64; i++) {
        const char *entry = zsh_array_get_elem(self, "region_highlight", i);
        if (!entry) continue;
        int st = 0, en = 0;
        char style[64] = {0};
        if (sscanf(entry, "%d %d %63s", &st, &en, style) == 3 && en > st) {
            spans[scnt].start = st;
            spans[scnt].end = en;
            char *sgr = spans[scnt].sgr;
            sgr[0] = '\0';
            if (strstr(style, "bold")) strcat(sgr, "1;");
            if (strstr(style, "underline")) strcat(sgr, "4;");
            if (strstr(style, "standout") || strstr(style, "reverse")) strcat(sgr, "7;");
            const char *fg = strstr(style, "fg=");
            if (fg) {
                fg += 3;
                if (strncmp(fg, "black", 5) == 0) strcat(sgr, "30");
                else if (strncmp(fg, "red", 3) == 0) strcat(sgr, "31");
                else if (strncmp(fg, "green", 5) == 0) strcat(sgr, "32");
                else if (strncmp(fg, "yellow", 6) == 0) strcat(sgr, "33");
                else if (strncmp(fg, "blue", 4) == 0) strcat(sgr, "34");
                else if (strncmp(fg, "magenta", 7) == 0) strcat(sgr, "35");
                else if (strncmp(fg, "cyan", 4) == 0) strcat(sgr, "36");
                else if (strncmp(fg, "white", 5) == 0) strcat(sgr, "37");
                else if (isdigit((unsigned char)*fg)) {
                    char cbuf[20];
                    snprintf(cbuf, sizeof(cbuf), "38;5;%d", atoi(fg));
                    strcat(sgr, cbuf);
                }
            }
            size_t sl = strlen(sgr);
            if (sl > 0 && sgr[sl - 1] == ';') sgr[sl - 1] = '\0';
            if (sgr[0] != '\0') scnt++;
        }
    }
    if (scnt == 0) {
        render_syntax_highlighted(self, buf, buf_len);
        return;
    }
    for (int i = 0; i < buf_len; i++) {
        const char *active_sgr = NULL;
        for (int s = scnt - 1; s >= 0; s--) {
            if (i >= spans[s].start && i < spans[s].end) {
                active_sgr = spans[s].sgr;
                break;
            }
        }
        if (active_sgr) printf("\x1b[%sm%c\x1b[0m", active_sgr, buf[i]);
        else putchar(buf[i]);
    }
}

static int g_prev_buf_len = 0;
static int g_prev_cursor_pos = 0;
static int g_cached_prompt_vis_len = 0;
static bool g_force_prompt_redraw = false;

static void redraw_multiline_input(Shell *self, const char *buf, int buf_len, int cursor_pos,
                                   int *prev_buf_len, int *prev_cursor_pos, int prompt_vis_len) {
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    CONSOLE_SCREEN_BUFFER_INFO csbi;
    int cols = get_terminal_width();

    const char *ghost = NULL;
    int ghost_len = 0;
    char postdisplay_buf[256] = {0};
    DWORD pd_len = GetEnvironmentVariableA("POSTDISPLAY", postdisplay_buf, sizeof(postdisplay_buf));
    if (pd_len > 0 && pd_len < sizeof(postdisplay_buf)) {
        ghost = postdisplay_buf;
        ghost_len = (int)pd_len;
    } else if (cursor_pos == buf_len) {
        ghost = find_history_autosuggest(self, buf, buf_len);
        if (ghost) ghost_len = (int)strlen(ghost);
    }
    int total_drawn_len = buf_len + ghost_len;

    /* Hide cursor during all redraw operations so the cursor never blinks at column 0 / username */
    printf("\x1b[?25l");

    if (!GetConsoleScreenBufferInfo(hOut, &csbi)) {
        char out_buf[NTZSH_MAX_INPUT * 2 + 1024];
        int pos = 0;
        #define ZLE_OUT_APPEND(...) do { \
            if (pos < (int)sizeof(out_buf) - 1) { \
                int _n = snprintf(out_buf + pos, sizeof(out_buf) - (size_t)pos, __VA_ARGS__); \
                if (_n > 0) { \
                    if (_n < (int)sizeof(out_buf) - pos) pos += _n; \
                    else pos = (int)sizeof(out_buf) - 1; \
                } \
            } \
        } while (0)
        ZLE_OUT_APPEND("\r");
        if (pos < (int)sizeof(out_buf) - 1) {
            pos += shell_format_prompt(self, out_buf + pos, sizeof(out_buf) - (size_t)pos);
            if (pos >= (int)sizeof(out_buf)) pos = (int)sizeof(out_buf) - 1;
        }
        ZLE_OUT_APPEND("%s", buf);
        if (ghost) {
            ZLE_OUT_APPEND("\x1b[90m%s\x1b[0m", ghost);
        }
        ZLE_OUT_APPEND("\x1b[K");
        if (cursor_pos < total_drawn_len) {
            ZLE_OUT_APPEND("\x1b[%dD", total_drawn_len - cursor_pos);
        }
        ZLE_OUT_APPEND("\x1b[?25h");
        #undef ZLE_OUT_APPEND
        fwrite(out_buf, 1, (size_t)pos, stdout);
        fflush(stdout);
        *prev_buf_len = total_drawn_len;
        *prev_cursor_pos = cursor_pos;
        return;
    }

    int old_cursor_row = (prompt_vis_len + *prev_cursor_pos) / cols;
    int prompt_origin_y = csbi.dwCursorPosition.Y - old_cursor_row;
    if (prompt_origin_y < 0) prompt_origin_y = 0;

    int old_total_rows = (prompt_vis_len + *prev_buf_len) / cols;
    int new_total_rows = (prompt_vis_len + total_drawn_len) / cols;

    if (g_force_prompt_redraw) {
        COORD origin = {0, (SHORT)prompt_origin_y};
        SetConsoleCursorPosition(hOut, origin);
        char prompt_buf[1024];
        shell_format_prompt(self, prompt_buf, sizeof(prompt_buf));
        fputs(prompt_buf, stdout);
        g_force_prompt_redraw = false;
    } else {
        /* Move cursor directly to the start of the user's input line.
         * The prompt text (from column 0 to prompt_vis_len - 1) is already on the screen,
         * so column 0 / username is NEVER touched, preventing any flicker. */
        COORD input_start = {
            (SHORT)(prompt_vis_len % cols),
            (SHORT)(prompt_origin_y + (prompt_vis_len / cols))
        };
        SetConsoleCursorPosition(hOut, input_start);
    }

    render_region_highlighted(self, buf, buf_len);
    if (ghost) {
        printf("\x1b[90m%s\x1b[0m", ghost);
    }

    /* RPROMPT: Right-aligned prompt on the first prompt line (e.g. [HH:MM:SS]) */
    SYSTEMTIME st;
    GetLocalTime(&st);
    char branch_buf[64] = {0};
    get_git_branch(self->cwd, branch_buf, sizeof(branch_buf));
    char venv_buf[64] = {0};
    get_virtualenv_badge(venv_buf, sizeof(venv_buf));
    char kube_buf[64] = {0};
    get_kube_badge(kube_buf, sizeof(kube_buf));
    char aws_buf[64] = {0};
    get_aws_badge(aws_buf, sizeof(aws_buf));

    char vi_vis[16] = {0};
    if (self->keymap_vi) {
        snprintf(vi_vis, sizeof(vi_vis), "%s ", self->vi_insert_mode ? "[INS]" : "[NOR]");
    }

    char time_vis[32] = {0};
    if (self->last_cmd_duration_ms >= 1000) {
        snprintf(time_vis, sizeof(time_vis), "[%.1fs] ", (double)self->last_cmd_duration_ms / 1000.0);
    } else if (self->last_cmd_duration_ms >= 500) {
        snprintf(time_vis, sizeof(time_vis), "[%llums] ", self->last_cmd_duration_ms);
    }

    char branch_vis[64] = {0};
    if (branch_buf[0]) {
        snprintf(branch_vis, sizeof(branch_vis), "(%s) ", branch_buf);
    }

    char venv_vis[64] = {0};
    if (venv_buf[0]) {
        snprintf(venv_vis, sizeof(venv_vis), "%s ", venv_buf);
    }

    char kube_vis[64] = {0};
    if (kube_buf[0]) {
        snprintf(kube_vis, sizeof(kube_vis), "(%s) ", kube_buf);
    }

    char aws_vis[64] = {0};
    if (aws_buf[0]) {
        snprintf(aws_vis, sizeof(aws_vis), "(%s) ", aws_buf);
    }

    char time_str[32];
    snprintf(time_str, sizeof(time_str), "[%02d:%02d:%02d]", st.wHour, st.wMinute, st.wSecond);

    char rprompt_vis[256];
    int rprompt_vis_len = snprintf(rprompt_vis, sizeof(rprompt_vis), "%s%s%s%s%s%s%s",
                                   vi_vis, time_vis, venv_vis, kube_vis, aws_vis, branch_vis, time_str);
    if (rprompt_vis_len < 0) rprompt_vis_len = 0;
    if (rprompt_vis_len >= (int)sizeof(rprompt_vis)) rprompt_vis_len = (int)sizeof(rprompt_vis) - 1;

    if (prompt_vis_len + total_drawn_len < cols - rprompt_vis_len - 2) {
        COORD rprompt_pos = {(SHORT)(cols - rprompt_vis_len - 1), (SHORT)prompt_origin_y};
        SetConsoleCursorPosition(hOut, rprompt_pos);
        if (self->keymap_vi) {
            printf("%s", self->vi_insert_mode ? "\x1b[32m[INS]\x1b[0m " : "\x1b[33m[NOR]\x1b[0m ");
        }
        if (time_vis[0]) {
            printf("\x1b[35m%s\x1b[0m", time_vis);
        }
        if (venv_buf[0]) {
            printf(self->prompt_light_bg ? "\x1b[38;2;20;90;170m%s\x1b[0m " : "\x1b[34m%s\x1b[0m ", venv_buf);
        }
        if (kube_buf[0]) {
            printf(self->prompt_light_bg ? "\x1b[38;2;0;120;135m(%s)\x1b[0m " : "\x1b[36m(%s)\x1b[0m ", kube_buf);
        }
        if (aws_buf[0]) {
            printf(self->prompt_light_bg ? "\x1b[38;2;165;90;0m(%s)\x1b[0m " : "\x1b[33m(%s)\x1b[0m ", aws_buf);
        }
        if (branch_buf[0]) {
            printf(self->prompt_light_bg ? "\x1b[38;2;25;125;50m(%s)\x1b[0m " : "\x1b[32m(%s)\x1b[0m ", branch_buf);
        }
        printf(self->prompt_light_bg ? "\x1b[38;2;75;85;99m%s\x1b[0m" : "\x1b[90m%s\x1b[0m", time_str);
    }

    DWORD written;
    int new_end_col = (prompt_vis_len + total_drawn_len) % cols;
    if (new_end_col > 0) {
        COORD last_line_clear = {(SHORT)new_end_col, (SHORT)(prompt_origin_y + new_total_rows)};
        FillConsoleOutputCharacterA(hOut, ' ', cols - new_end_col, last_line_clear, &written);
    }

    for (int r = new_total_rows + 1; r <= old_total_rows; r++) {
        COORD extra_line = {0, (SHORT)(prompt_origin_y + r)};
        FillConsoleOutputCharacterA(hOut, ' ', cols, extra_line, &written);
    }

    int target_total = prompt_vis_len + cursor_pos;
    COORD target_pos = {
        (SHORT)(target_total % cols),
        (SHORT)(prompt_origin_y + (target_total / cols))
    };
    SetConsoleCursorPosition(hOut, target_pos);

    /* Show cursor only after final target position is reached */
    printf("\x1b[?25h");
    fflush(stdout);

    *prev_buf_len = total_drawn_len;
    *prev_cursor_pos = cursor_pos;
}

static void zle_fire_hook(Shell *self, const char *hook, char *buffer, int *cursor_pos, int *buf_len, size_t max_len) {
    if (!self || !hook || self->zle_hook_active) return;
    self->zle_hook_active = true;
    zsh_zle_invoke_widget(self, hook, buffer, cursor_pos, buf_len, max_len);
    self->zle_hook_active = false;
}

static void redraw_input_line(Shell *self, const char *buf, int cursor_pos) {
    if (g_cached_prompt_vis_len <= 0) {
        char prompt_buf[1024];
        shell_format_prompt(self, prompt_buf, sizeof(prompt_buf));
        g_cached_prompt_vis_len = get_visible_prompt_length(prompt_buf);
    }
    int buf_len = (int)strlen(buf);
    if (self && !self->zle_hook_active && self->zle_widgets) {
        char tmp[NTZSH_MAX_INPUT];
        strncpy(tmp, buf, sizeof(tmp) - 1);
        tmp[sizeof(tmp) - 1] = '\0';
        int tmp_len = buf_len;
        int tmp_cur = cursor_pos;
        zle_fire_hook(self, "zle-line-pre-redraw", tmp, &tmp_cur, &tmp_len, sizeof(tmp));
    }
    redraw_multiline_input(self, buf, buf_len, cursor_pos, &g_prev_buf_len, &g_prev_cursor_pos, g_cached_prompt_vis_len);
}

static void clear_menu_rows(HANDLE hOut, int start_y, int num_rows, int cols, WORD attr) {
    for (int r = 0; r < num_rows; r++) {
        COORD clear_pos = {0, (SHORT)(start_y + r)};
        DWORD written;
        FillConsoleOutputCharacterA(hOut, ' ', cols, clear_pos, &written);
        FillConsoleOutputAttribute(hOut, attr, cols, clear_pos, &written);
    }
}

static int interactive_menu_select(Shell *self, CompletionCandidate *candidates, int count, 
                                   char *buffer, size_t max_len, int *cursor_pos, int *buf_len, int comp_word_start) {
    if (count <= 0) return -1;

    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    CONSOLE_SCREEN_BUFFER_INFO csbi;
    int cols = get_terminal_width();

    int max_item_len = 0;
    for (int i = 0; i < count; i++) {
        int l = (int)strlen(candidates[i].text) + (candidates[i].is_dir ? 1 : 0);
        if (l > max_item_len) max_item_len = l;
    }
    int col_width = max_item_len + 3;
    if (col_width < 16) col_width = 16;
    int num_cols = cols / col_width;
    if (num_cols < 1) num_cols = 1;
    if (num_cols > 6) num_cols = 6;
    int num_rows = (count + num_cols - 1) / num_cols;
    int max_display_rows = (num_rows > 8) ? 8 : num_rows;
    int total_menu_rows = max_display_rows + 1;

    redraw_input_line(self, buffer, *cursor_pos);

    WORD default_attr = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE;
    if (GetConsoleScreenBufferInfo(hOut, &csbi)) {
        default_attr = csbi.wAttributes;
    }

    for (int i = 0; i < total_menu_rows; i++) {
        putchar('\n');
    }
    fflush(stdout);

    GetConsoleScreenBufferInfo(hOut, &csbi);
    int menu_origin_y = csbi.dwCursorPosition.Y - total_menu_rows + 1;
    if (menu_origin_y < 1) menu_origin_y = 1;
    int prompt_cursor_y = menu_origin_y - 1;

    int sel = 0;
    char filter[64] = {0};
    int filter_len = 0;
    int matched_indices[NTZSH_MAX_CANDIDATES];
    int matched_count = count;
    for (int i = 0; i < count; i++) matched_indices[i] = i;

    while (true) {
        if (matched_count == 0) {
            /* Clear menu display and exit */
            clear_menu_rows(hOut, menu_origin_y, total_menu_rows, cols, default_attr);
            SetConsoleCursorPosition(hOut, (COORD){0, (SHORT)prompt_cursor_y});
            g_force_prompt_redraw = true;
            redraw_input_line(self, buffer, *cursor_pos);
            return -1;
        }
        if (sel >= matched_count) sel = matched_count - 1;
        int active_idx = matched_indices[sel];

        /* Build the entire menu frame atomically with cursor hidden to eliminate flicker */
        char frame_buf[16384];
        int fpos = 0;
        #define MENU_APPEND(...) do { \
            if (fpos < (int)sizeof(frame_buf) - 1) { \
                int _n = snprintf(frame_buf + fpos, sizeof(frame_buf) - (size_t)fpos, __VA_ARGS__); \
                if (_n > 0) { \
                    if (_n < (int)sizeof(frame_buf) - fpos) fpos += _n; \
                    else fpos = (int)sizeof(frame_buf) - 1; \
                } \
            } \
        } while (0)
        MENU_APPEND("\x1b[?25l");

        if (filter_len > 0) {
            MENU_APPEND("\x1b[1;33mfilter: %s\x1b[0m  \x1b[1;36m-- %s --\x1b[0m",
                        filter, get_category_name(candidates[active_idx].category));
        } else {
            MENU_APPEND("\x1b[1;36m-- %s --\x1b[0m",
                        get_category_name(candidates[active_idx].category));
        }
        if (candidates[active_idx].description[0] != '\0') {
            MENU_APPEND("  \x1b[90m(%s)\x1b[0m", candidates[active_idx].description);
        }
        MENU_APPEND("\x1b[0m\x1b[K\r\n");

        int cur_num_rows = (matched_count + num_cols - 1) / num_cols;
        int start_row = (sel / num_cols) - (max_display_rows / 2);
        if (start_row < 0) start_row = 0;
        if (start_row + max_display_rows > cur_num_rows) start_row = cur_num_rows - max_display_rows;
        if (start_row < 0) start_row = 0;

        for (int r = 0; r < max_display_rows; r++) {
            int data_row = start_row + r;
            if (data_row < cur_num_rows) {
                for (int c = 0; c < num_cols; c++) {
                    int midx = data_row * num_cols + c;
                    if (midx < matched_count && fpos + 256 < (int)sizeof(frame_buf)) {
                        int real_idx = matched_indices[midx];
                        char item_label[MAX_PATH];
                        snprintf(item_label, sizeof(item_label), "%s%s",
                                 candidates[real_idx].text, candidates[real_idx].is_dir ? "/" : "");
                        if (midx == sel) {
                            MENU_APPEND("\x1b[30;46m %-*s\x1b[0m ", col_width - 2, item_label);
                        } else if (candidates[real_idx].is_dir) {
                            MENU_APPEND("\x1b[1;34m %-*s\x1b[0m ", col_width - 2, item_label);
                        } else {
                            MENU_APPEND(" %-*s ", col_width - 2, item_label);
                        }
                    }
                }
            }
            if (fpos + 16 < (int)sizeof(frame_buf)) {
                MENU_APPEND((r + 1 < max_display_rows) ? "\x1b[0m\x1b[K\r\n" : "\x1b[0m\x1b[K");
            }
        }
        #undef MENU_APPEND
        SetConsoleCursorPosition(hOut, (COORD){0, (SHORT)menu_origin_y});
        fwrite(frame_buf, 1, (size_t)fpos, stdout);
        fflush(stdout);

        int ch = _getch();
        if (ch == 13 || ch == 10) { /* Enter: select candidate */
            clear_menu_rows(hOut, menu_origin_y, total_menu_rows, cols, default_attr);
            char replacement[MAX_PATH];
            bool uses_fwd = (strchr(buffer + comp_word_start, '/') != NULL);
            snprintf(replacement, sizeof(replacement), "%s%s", candidates[active_idx].text, candidates[active_idx].is_dir ? (uses_fwd ? "/" : "\\") : " ");
            size_t rep_len = strlen(replacement);
            size_t tail_len = strlen(buffer + *cursor_pos);
            if (comp_word_start + rep_len + tail_len < max_len - 1) {
                memmove(buffer + comp_word_start + rep_len, buffer + *cursor_pos, tail_len + 1);
                memcpy(buffer + comp_word_start, replacement, rep_len);
                *buf_len = (int)(comp_word_start + rep_len + tail_len);
                *cursor_pos = (int)(comp_word_start + rep_len);
            }
            SetConsoleCursorPosition(hOut, (COORD){0, (SHORT)prompt_cursor_y});
            g_force_prompt_redraw = true;
            redraw_input_line(self, buffer, *cursor_pos);
            return active_idx;
        } else if (ch == 27 || ch == 3) { /* ESC or Ctrl+C: cancel menu */
            clear_menu_rows(hOut, menu_origin_y, total_menu_rows, cols, default_attr);
            SetConsoleCursorPosition(hOut, (COORD){0, (SHORT)prompt_cursor_y});
            g_force_prompt_redraw = true;
            redraw_input_line(self, buffer, *cursor_pos);
            return -1;
        } else if (ch == '\t') { /* Tab: next item */
            sel = (sel + 1) % matched_count;
        } else if (ch == 8) { /* Backspace: remove char from filter */
            if (filter_len > 0) {
                filter[--filter_len] = '\0';
                matched_count = 0;
                for (int i = 0; i < count; i++) {
                    if (filter_len == 0 || strstr(candidates[i].text, filter) != NULL) {
                        matched_indices[matched_count++] = i;
                    }
                }
                sel = 0;
            }
        } else if (ch == 0 || ch == 224) { /* Extended keys: Arrow navigation */
            int ext = _getch();
            if (ext == 75) { /* LEFT */
                sel = (sel > 0) ? sel - 1 : matched_count - 1;
            } else if (ext == 77) { /* RIGHT */
                sel = (sel + 1 < matched_count) ? sel + 1 : 0;
            } else if (ext == 72) { /* UP */
                if (sel - num_cols >= 0) sel -= num_cols;
                else sel = matched_count - 1;
            } else if (ext == 80) { /* DOWN */
                if (sel + num_cols < matched_count) sel += num_cols;
                else sel = 0;
            }
        } else if (ch >= 32 && ch < 127) {
            /* Interactive search typing: append to filter and re-filter candidates */
            if (filter_len < (int)sizeof(filter) - 1) {
                filter[filter_len++] = (char)ch;
                filter[filter_len] = '\0';
                matched_count = 0;
                for (int i = 0; i < count; i++) {
                    if (strstr(candidates[i].text, filter) != NULL) {
                        matched_indices[matched_count++] = i;
                    }
                }
                sel = 0;
            }
        }
    }
}

static bool reverse_i_search(Shell *self, char *buffer, size_t max_len) {
    char search_term[NTZSH_MAX_INPUT] = {0};
    int search_len = 0;
    int cur_match_idx = -1;

    int hist_count = (int)self->history_mgr->count;
    char original_draft[NTZSH_MAX_INPUT];
    strncpy(original_draft, buffer, sizeof(original_draft) - 1);
    original_draft[sizeof(original_draft) - 1] = '\0';
    bool search_changed = true;

    while (true) {
        if (search_changed) {
            cur_match_idx = -1;
        }
        if (search_changed && search_len > 0) {
            for (int i = hist_count - 1; i >= 0; i--) {
                if (strstr(self->history_mgr->entries[i].line, search_term) != NULL) {
                    cur_match_idx = i;
                    break;
                }
            }
        }
        search_changed = false;

        const char *matched_line = (cur_match_idx >= 0) ? self->history_mgr->entries[cur_match_idx].line : (search_len == 0 ? original_draft : "");

        printf("\r\x1b[2K\x1b[1;36m(reverse-i-search)\x1b[0m`\x1b[33m%s\x1b[0m': %s", search_term, matched_line);
        fflush(stdout);

        int ch = _getch();
        if (ch == 18) { /* Ctrl+R: Find earlier match */
            if (cur_match_idx > 0 && search_len > 0) {
                int next_match = -1;
                for (int i = cur_match_idx - 1; i >= 0; i--) {
                    if (strstr(self->history_mgr->entries[i].line, search_term) != NULL) {
                        next_match = i;
                        break;
                    }
                }
                if (next_match >= 0) {
                    cur_match_idx = next_match;
                }
            }
        } else if (ch == 13 || ch == 10) { /* Enter: execute matched line */
            if (cur_match_idx >= 0) {
                strncpy(buffer, self->history_mgr->entries[cur_match_idx].line, max_len - 1);
                buffer[max_len - 1] = '\0';
            }
            printf("\r\x1b[2K");
            zsh_run_hook_array(self, "precmd_functions", NULL);
    self->vptr->render_prompt(self);
            printf("%s\n", buffer);
            fflush(stdout);
            return true;
        } else if (ch == 27 || ch == 9) { /* ESC or Tab: accept into buffer for editing */
            if (cur_match_idx >= 0) {
                strncpy(buffer, self->history_mgr->entries[cur_match_idx].line, max_len - 1);
                buffer[max_len - 1] = '\0';
            }
            printf("\r\x1b[2K");
            return false;
        } else if (ch == 3 || ch == 7) { /* Ctrl+C or Ctrl+G: cancel */
            strncpy(buffer, original_draft, max_len - 1);
            buffer[max_len - 1] = '\0';
            printf("\r\x1b[2K");
            return false;
        } else if (ch == 8) { /* Backspace */
            if (search_len > 0) {
                search_term[--search_len] = '\0';
                search_changed = true;
            }
        } else if (ch == 0 || ch == 224) { /* Extended keys -> accept and return to editor */
            int ext = _getch();
            (void)ext;
            if (cur_match_idx >= 0) {
                strncpy(buffer, self->history_mgr->entries[cur_match_idx].line, max_len - 1);
                buffer[max_len - 1] = '\0';
            }
            printf("\r\x1b[2K");
            return false;
        } else if (ch >= 32 && ch < 256) {
            if (search_len < (int)sizeof(search_term) - 1) {
                search_term[search_len++] = (char)ch;
                search_term[search_len] = '\0';
                search_changed = true;
            }
        }
    }
}

static char g_pushed_line[NTZSH_MAX_INPUT] = {0};
static bool g_has_pushed_line = false;

void zle_push_line(const char *line) {
    if (!line) return;
    strncpy(g_pushed_line, line, sizeof(g_pushed_line) - 1);
    g_pushed_line[sizeof(g_pushed_line) - 1] = '\0';
    g_has_pushed_line = true;
}

const char *shell_continuation_needed(const char *buf, int len) {
    if (!buf || len <= 0) return NULL;

    /* Check trailing backslash (must be unescaped) */
    if (buf[len - 1] == '\\') {
        int backslashes = 0;
        for (int i = len - 1; i >= 0 && buf[i] == '\\'; i--) backslashes++;
        if (backslashes % 2 != 0) {
            int word_start = len - 1;
            while (word_start > 0 &&
                   buf[word_start - 1] != ' ' &&
                   buf[word_start - 1] != '\t' &&
                   buf[word_start - 1] != '\n' &&
                   buf[word_start - 1] != '\0') {
                word_start--;
            }
            int word_len = len - word_start;
            const char *path_start = buf + word_start;
            if (*path_start == '"' || *path_start == '\'') path_start++;
            int path_len = (int)(buf + len - path_start);
            bool is_drive_path = path_len >= 3 &&
                                 isalpha((unsigned char)path_start[0]) &&
                                 path_start[1] == ':' &&
                                 (path_start[2] == '\\' ||
                                  path_start[2] == '/');
            bool is_unc_path = word_len >= 3 &&
                               buf[word_start] == '\\' &&
                               buf[word_start + 1] == '\\';
            bool has_path_separator = word_len > 1 &&
                                      memchr(buf + word_start, '\\',
                                             (size_t)(word_len - 1)) != NULL;

            int command_start = 0;
            while (command_start < len &&
                   (buf[command_start] == ' ' ||
                    buf[command_start] == '\t')) {
                command_start++;
            }
            int command_end = command_start;
            while (command_end < len &&
                   buf[command_end] != ' ' &&
                   buf[command_end] != '\t' &&
                   buf[command_end] != '\n') {
                command_end++;
            }
            int command_len = command_end - command_start;
            bool is_directory_command =
                (command_len == 2 &&
                 _strnicmp(buf + command_start, "cd", 2) == 0) ||
                (command_len == 5 &&
                 _strnicmp(buf + command_start, "pushd", 5) == 0);

            if (!is_drive_path && !is_unc_path &&
                !has_path_separator && !is_directory_command) {
                return "> ";
            }
        }
    }

    /* Check unclosed quotes */
    bool in_single = false;
    bool in_double = false;
    for (int i = 0; i < len; i++) {
        if (buf[i] == '\'' && !in_double) {
            in_single = !in_single;
        } else if (buf[i] == '"' && !in_single) {
            int preceding_backslashes = 0;
            for (int p = i - 1; p >= 0 && buf[p] == '\\'; p--) {
                preceding_backslashes++;
            }
            bool quoted_windows_path = false;
            if (in_double && preceding_backslashes > 0) {
                int quoted_start = i - 1;
                while (quoted_start >= 0 &&
                       buf[quoted_start] != ' ' &&
                       buf[quoted_start] != '\t' &&
                       buf[quoted_start] != '\n') {
                    if (buf[quoted_start] == '"') break;
                    quoted_start--;
                }
                if (quoted_start >= 0 && buf[quoted_start] == '"') {
                    int path_start = quoted_start + 1;
                    int path_chars = i - path_start;
                    quoted_windows_path =
                        (path_chars >= 3 &&
                         isalpha((unsigned char)buf[path_start]) &&
                         buf[path_start + 1] == ':' &&
                         buf[path_start + 2] == '\\') ||
                        (path_chars >= 2 &&
                         buf[path_start] == '\\' &&
                         buf[path_start + 1] == '\\') ||
                        memchr(buf + path_start, '\\', (size_t)path_chars) != NULL;
                }
            }
            if (preceding_backslashes % 2 == 0 || quoted_windows_path) {
                in_double = !in_double;
            }
        }
    }
    if (in_single) return "quote> ";
    if (in_double) return "dquote> ";

    /* Check control blocks: if..then..fi, for/while..do..done, {..} */
    int if_count = 0, fi_count = 0;
    int loop_count = 0, done_count = 0;
    int brace_count = 0;

    const char *p = buf;
    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == '\n' || *p == ';' || *p == '|' || *p == '&') p++;
        if (!*p) break;
        const char *wstart = p;
        while (*p && *p != ' ' && *p != '\t' && *p != '\n' && *p != ';' && *p != '|' && *p != '&') p++;
        if (p == wstart) { p++; continue; }
        int wlen = (int)(p - wstart);
        char word[32];
        if (wlen < (int)sizeof(word)) {
            memcpy(word, wstart, wlen);
            word[wlen] = '\0';
            if (strcmp(word, "if") == 0) if_count++;
            else if (strcmp(word, "fi") == 0) fi_count++;
            else if (strcmp(word, "for") == 0 || strcmp(word, "while") == 0 || strcmp(word, "until") == 0) loop_count++;
            else if (strcmp(word, "done") == 0) done_count++;
            else if (strcmp(word, "{") == 0) brace_count++;
            else if (strcmp(word, "}") == 0 && brace_count > 0) brace_count--;
        }
    }

    if (if_count > fi_count) return "then> ";
    if (loop_count > done_count) return "do> ";
    if (brace_count > 0) return "cursh> ";

    return NULL;
}

static void undo_push_snapshot(Shell *self, const char *buf, int cursor_pos) {
    if (!self || !buf) return;
    if (self->undo_count > 0 && strcmp(self->undo_stack[self->undo_count - 1].buf, buf) == 0) return;
    if (self->undo_count >= NTZSH_UNDO_CAP) {
        for (int i = 0; i < NTZSH_UNDO_CAP - 1; i++) {
            self->undo_stack[i] = self->undo_stack[i + 1];
        }
        self->undo_count = NTZSH_UNDO_CAP - 1;
    }
    strncpy(self->undo_stack[self->undo_count].buf, buf, sizeof(self->undo_stack[self->undo_count].buf) - 1);
    self->undo_stack[self->undo_count].buf[sizeof(self->undo_stack[self->undo_count].buf) - 1] = '\0';
    self->undo_stack[self->undo_count].cursor_pos = cursor_pos;
    self->undo_count++;
    self->undo_idx = self->undo_count;
}

static bool undo_pop_snapshot(Shell *self, char *buf, size_t max_len, int *cursor_pos, int *buf_len) {
    if (!self || self->undo_count == 0 || self->undo_idx <= 0) return false;
    self->undo_idx--;
    strncpy(buf, self->undo_stack[self->undo_idx].buf, max_len - 1);
    buf[max_len - 1] = '\0';
    *buf_len = (int)strlen(buf);
    *cursor_pos = self->undo_stack[self->undo_idx].cursor_pos;
    if (*cursor_pos > *buf_len) *cursor_pos = *buf_len;
    return true;
}

static bool undo_redo_snapshot(Shell *self, char *buf, size_t max_len, int *cursor_pos, int *buf_len) {
    if (!self || self->undo_idx + 1 >= self->undo_count) return false;
    self->undo_idx++;
    strncpy(buf, self->undo_stack[self->undo_idx].buf, max_len - 1);
    buf[max_len - 1] = '\0';
    *buf_len = (int)strlen(buf);
    *cursor_pos = self->undo_stack[self->undo_idx].cursor_pos;
    if (*cursor_pos > *buf_len) *cursor_pos = *buf_len;
    return true;
}

static void url_quote_paste(const char *in, char *out, size_t out_max) {
    if (!in || !out || out_max == 0) return;
    bool is_url = (strncmp(in, "http://", 7) == 0 || strncmp(in, "https://", 8) == 0 ||
                   strncmp(in, "ftp://", 6) == 0 || strncmp(in, "git://", 6) == 0);
    size_t oi = 0;
    for (size_t i = 0; in[i] && oi < out_max - 2; i++) {
        char c = in[i];
        if (is_url && (c == '?' || c == '&' || c == '=' || c == ';' || c == '#' || c == '~')) {
            if (oi < out_max - 3) {
                out[oi++] = '\\';
                out[oi++] = c;
            }
        } else {
            out[oi++] = c;
        }
    }
    out[oi] = '\0';
}

static bool expand_history_magic_space(Shell *self, char *buffer, int *cursor_pos, int *buf_len, size_t max_len) {
    if (*cursor_pos == 0 || !self->history_mgr || self->history_mgr->count == 0) return false;
    int pos = *cursor_pos - 1;
    while (pos >= 0 && buffer[pos] != ' ' && buffer[pos] != '\t') pos--;
    int token_start = pos + 1;
    int token_len = *cursor_pos - token_start;
    if (token_len < 2 || buffer[token_start] != '!') return false;

    char token[NTZSH_MAX_INPUT];
    if (token_len >= (int)sizeof(token)) return false;
    memcpy(token, buffer + token_start, token_len);
    token[token_len] = '\0';

    const char *last_line = self->history_mgr->entries[self->history_mgr->count - 1].line;
    char replacement[NTZSH_MAX_INPUT] = {0};

    if (strcmp(token, "!!") == 0) {
        strncpy(replacement, last_line, sizeof(replacement) - 1);
    } else if (strcmp(token, "!$") == 0) {
        const char *p = last_line + strlen(last_line);
        while (p > last_line && (*(p - 1) == ' ' || *(p - 1) == '\t')) p--;
        const char *end_word = p;
        while (p > last_line && (*(p - 1) != ' ' && *(p - 1) != '\t')) p--;
        size_t wlen = end_word - p;
        if (wlen < sizeof(replacement)) {
            memcpy(replacement, p, wlen);
            replacement[wlen] = '\0';
        }
    } else if (strcmp(token, "!^") == 0) {
        const char *p = last_line;
        while (*p && (*p == ' ' || *p == '\t')) p++;
        while (*p && (*p != ' ' && *p != '\t')) p++;
        while (*p && (*p == ' ' || *p == '\t')) p++;
        const char *wstart = p;
        while (*p && (*p != ' ' && *p != '\t')) p++;
        size_t wlen = p - wstart;
        if (wlen > 0 && wlen < sizeof(replacement)) {
            memcpy(replacement, wstart, wlen);
            replacement[wlen] = '\0';
        }
    } else if (strcmp(token, "!*") == 0) {
        const char *p = last_line;
        while (*p && (*p == ' ' || *p == '\t')) p++;
        while (*p && (*p != ' ' && *p != '\t')) p++;
        while (*p && (*p == ' ' || *p == '\t')) p++;
        if (*p) strncpy(replacement, p, sizeof(replacement) - 1);
    } else if (token[1] == '-' && isdigit((unsigned char)token[2])) {
        int offset = atoi(token + 2);
        if (offset > 0 && offset <= (int)self->history_mgr->count) {
            strncpy(replacement, self->history_mgr->entries[self->history_mgr->count - offset].line, sizeof(replacement) - 1);
        }
    } else if (token[1] != '\0') {
        const char *prefix = token + 1;
        size_t plen = strlen(prefix);
        for (int i = (int)self->history_mgr->count - 1; i >= 0; i--) {
            if (strncmp(self->history_mgr->entries[i].line, prefix, plen) == 0) {
                strncpy(replacement, self->history_mgr->entries[i].line, sizeof(replacement) - 1);
                break;
            }
        }
    }

    if (replacement[0] == '\0') return false;

    size_t rep_len = strlen(replacement);
    int new_total_len = *buf_len - token_len + (int)rep_len;
    if (new_total_len >= (int)max_len - 1) return false;

    memmove(buffer + token_start + rep_len, buffer + token_start + token_len, *buf_len - (token_start + token_len) + 1);
    memcpy(buffer + token_start, replacement, rep_len);
    *buf_len = new_total_len;
    *cursor_pos = token_start + (int)rep_len;
    buffer[*buf_len] = '\0';
    return true;
}

bool readline_interactive(Shell *self, char *buffer, size_t max_len) {
    int buf_len = 0;
    int cursor_pos = 0;
    buffer[0] = '\0';

    char prompt_check[1024];
    shell_format_prompt(self, prompt_check, sizeof(prompt_check));
    int prompt_vis_len = get_visible_prompt_length(prompt_check);

    g_prev_buf_len = 0;
    g_prev_cursor_pos = 0;
    g_cached_prompt_vis_len = prompt_vis_len;
    g_force_prompt_redraw = false;

    int hist_idx = (int)self->history_mgr->count;
    char *saved_draft = (char *)calloc(1, NTZSH_MAX_INPUT);
    char *history_prefix = (char *)calloc(1, NTZSH_MAX_INPUT);
    bool in_history_nav = false;

    int consecutive_tabs = 0;
    CompletionCandidate *candidates = (CompletionCandidate *)calloc(NTZSH_MAX_CANDIDATES, sizeof(CompletionCandidate));
    if (!saved_draft || !history_prefix || !candidates) {
        free(saved_draft);
        free(history_prefix);
        free(candidates);
        return false;
    }
    int candidate_count = 0;
    int comp_word_start = 0;

    char title_buf[MAX_PATH];
    snprintf(title_buf, sizeof(title_buf), "ntzsh: %s", self->cwd);
    SetConsoleTitleA(title_buf);

    zsh_run_hook_array(self, "precmd_functions", NULL);
    self->vptr->render_prompt(self);

    if (g_has_pushed_line) {
        strncpy(buffer, g_pushed_line, max_len - 1);
        buffer[max_len - 1] = '\0';
        buf_len = (int)strlen(buffer);
        cursor_pos = buf_len;
        g_pushed_line[0] = '\0';
        g_has_pushed_line = false;
        redraw_input_line(self, buffer, cursor_pos);
    }

    if (self->keymap_vi) {
        self->vi_insert_mode = true;
        printf("\x1b[6 q"); /* Beam cursor */
        fflush(stdout);
    }
    zle_fire_hook(self, "zle-line-init", buffer, &cursor_pos, &buf_len, max_len);

    while (true) {
        int ch = _getch();

        /* Bracketed Paste Ingestion: \x1b[200~ ... \x1b[201~ */
        if (ch == 27 && _kbhit()) {
            int next1 = _getch();
            if (next1 == '[') {
                char seq[16] = {0};
                int si = 0;
                while (_kbhit() && si < 15) {
                    int c = _getch();
                    seq[si++] = (char)c;
                    if (c == '~') break;
                }
                seq[si] = '\0';
                if (strcmp(seq, "200~") == 0) {
                    /* Read until \x1b[201~ */
                    char *paste_buf = (char *)malloc(4096);
                    char *quoted_paste = (char *)malloc(4096 * 2);
                    if (!paste_buf || !quoted_paste) {
                        free(paste_buf);
                        free(quoted_paste);
                        continue;
                    }
                    int pi = 0;
                    while (pi < 4096 - 1) {
                        int pc = _getch();
                        if (pc == 27) {
                            if (_kbhit() && _getch() == '[') {
                                char end_seq[16] = {0};
                                int ei = 0;
                                while (_kbhit() && ei < 15) {
                                    int ec = _getch();
                                    end_seq[ei++] = (char)ec;
                                    if (ec == '~') break;
                                }
                                end_seq[ei] = '\0';
                                if (strcmp(end_seq, "201~") == 0) break;
                            }
                        }
                        if (pc == '\r') pc = '\n';
                        paste_buf[pi++] = (char)pc;
                    }
                    paste_buf[pi] = '\0';
                    /* url-quote-magic escaping */
                    url_quote_paste(paste_buf, quoted_paste, 4096 * 2);
                    int qp_len = (int)strlen(quoted_paste);
                    /* Insert quoted_paste at cursor_pos */
                    if (buf_len + qp_len < (int)max_len - 1) {
                        undo_push_snapshot(self, buffer, cursor_pos);
                        memmove(buffer + cursor_pos + qp_len, buffer + cursor_pos, buf_len - cursor_pos + 1);
                        memcpy(buffer + cursor_pos, quoted_paste, qp_len);
                        buf_len += qp_len;
                        cursor_pos += qp_len;
                        redraw_input_line(self, buffer, cursor_pos);
                    }
                    free(paste_buf);
                    free(quoted_paste);
                    continue;
                }
            } else if (next1 == 'u' || next1 == 'U') { /* Alt+U: Upcase word */
                in_history_nav = false;
                if (cursor_pos < buf_len) {
                    undo_push_snapshot(self, buffer, cursor_pos);
                    int end_w = find_next_word_boundary(buffer, cursor_pos, buf_len);
                    for (int i = cursor_pos; i < end_w; i++) {
                        buffer[i] = (char)toupper((unsigned char)buffer[i]);
                    }
                    cursor_pos = end_w;
                    redraw_input_line(self, buffer, cursor_pos);
                }
                continue;
            } else if (next1 == 'l' || next1 == 'L') { /* Alt+L: Downcase word */
                in_history_nav = false;
                if (cursor_pos < buf_len) {
                    undo_push_snapshot(self, buffer, cursor_pos);
                    int end_w = find_next_word_boundary(buffer, cursor_pos, buf_len);
                    for (int i = cursor_pos; i < end_w; i++) {
                        buffer[i] = (char)tolower((unsigned char)buffer[i]);
                    }
                    cursor_pos = end_w;
                    redraw_input_line(self, buffer, cursor_pos);
                }
                continue;
            } else if (next1 == 'c' || next1 == 'C') { /* Alt+C: Capitalize word */
                in_history_nav = false;
                if (cursor_pos < buf_len) {
                    undo_push_snapshot(self, buffer, cursor_pos);
                    while (cursor_pos < buf_len && (buffer[cursor_pos] == ' ' || buffer[cursor_pos] == '\t')) cursor_pos++;
                    if (cursor_pos < buf_len) {
                        buffer[cursor_pos] = (char)toupper((unsigned char)buffer[cursor_pos]);
                        int end_w = find_next_word_boundary(buffer, cursor_pos, buf_len);
                        for (int i = cursor_pos + 1; i < end_w; i++) {
                            buffer[i] = (char)tolower((unsigned char)buffer[i]);
                        }
                        cursor_pos = end_w;
                    }
                    redraw_input_line(self, buffer, cursor_pos);
                }
                continue;
            } else if (next1 == 't' || next1 == 'T') { /* Alt+T: Transpose words */
                in_history_nav = false;
                if (buf_len > 0) {
                    int p1 = find_prev_word_boundary(buffer, cursor_pos);
                    int p0 = find_prev_word_boundary(buffer, p1);
                    int end1 = find_next_word_boundary(buffer, p1, buf_len);
                    int end0 = find_next_word_boundary(buffer, p0, buf_len);
                    if (p0 != p1 && end0 <= p1) {
                        undo_push_snapshot(self, buffer, cursor_pos);
                        char w0[MAX_PATH], w1[MAX_PATH];
                        int len0 = end0 - p0;
                        int len1 = end1 - p1;
                        if (len0 < MAX_PATH - 1 && len1 < MAX_PATH - 1) {
                            memcpy(w0, buffer + p0, len0); w0[len0] = '\0';
                            memcpy(w1, buffer + p1, len1); w1[len1] = '\0';
                            char *rebuilt = (char *)malloc(NTZSH_MAX_INPUT);
                            if (rebuilt) {
                                snprintf(rebuilt, NTZSH_MAX_INPUT, "%.*s%s%.*s%s%s",
                                         p0, buffer,
                                         w1,
                                         p1 - end0, buffer + end0,
                                         w0,
                                         buffer + end1);
                                strncpy(buffer, rebuilt, max_len - 1);
                                buffer[max_len - 1] = '\0';
                                free(rebuilt);
                                buf_len = (int)strlen(buffer);
                                cursor_pos = end1;
                                redraw_input_line(self, buffer, cursor_pos);
                            }
                        }
                    }
                }
                continue;
            }
        }

        /* Check custom keybindings (macros) */
        if (self->keybinding_count > 0 && ch >= 1 && ch < 256) {
            char key_str[16];
            if (ch < 32) snprintf(key_str, sizeof(key_str), "^%c", ch + 64);
            else snprintf(key_str, sizeof(key_str), "%c", ch);
            bool macro_triggered = false;
            for (int k = 0; k < self->keybinding_count; k++) {
                if (strcmp(self->keybindings[k].seq, key_str) == 0) {
                    const char *macro = self->keybindings[k].macro;
                    if (zsh_zle_invoke_widget(self, macro, buffer, &cursor_pos, &buf_len, max_len)) {
                        redraw_input_line(self, buffer, cursor_pos);
                    } else {
                        size_t mlen = strlen(macro);
                        if (buf_len + mlen < max_len - 1) {
                            memmove(buffer + cursor_pos + mlen, buffer + cursor_pos, buf_len - cursor_pos + 1);
                            memcpy(buffer + cursor_pos, macro, mlen);
                            buf_len += (int)mlen;
                            cursor_pos += (int)mlen;
                            redraw_input_line(self, buffer, cursor_pos);
                        }
                    }
                    macro_triggered = true;
                    break;
                }
            }
            if (macro_triggered) continue;
        }

        /* Vi Normal Mode Command Handling */
        if (self->keymap_vi && !self->vi_insert_mode) {
            if (ch == 'u') { /* Undo in Vi mode */
                if (undo_pop_snapshot(self, buffer, max_len, &cursor_pos, &buf_len)) {
                    redraw_input_line(self, buffer, cursor_pos);
                }
                continue;
            } else if (ch == 18) { /* Ctrl+R: Redo in Vi mode */
                if (undo_redo_snapshot(self, buffer, max_len, &cursor_pos, &buf_len)) {
                    redraw_input_line(self, buffer, cursor_pos);
                }
                continue;
            } else if (ch == 'i') {
                self->vi_insert_mode = true;
                printf("\x1b[6 q"); /* Beam */
                fflush(stdout);
                redraw_input_line(self, buffer, cursor_pos);
                continue;
            } else if (ch == 'a') {
                self->vi_insert_mode = true;
                if (cursor_pos < buf_len) cursor_pos++;
                printf("\x1b[6 q");
                fflush(stdout);
                redraw_input_line(self, buffer, cursor_pos);
                continue;
            } else if (ch == 'I') {
                self->vi_insert_mode = true;
                cursor_pos = 0;
                while (cursor_pos < buf_len && (buffer[cursor_pos] == ' ' || buffer[cursor_pos] == '\t')) cursor_pos++;
                printf("\x1b[6 q");
                fflush(stdout);
                redraw_input_line(self, buffer, cursor_pos);
                continue;
            } else if (ch == 'A') {
                self->vi_insert_mode = true;
                cursor_pos = buf_len;
                printf("\x1b[6 q");
                fflush(stdout);
                redraw_input_line(self, buffer, cursor_pos);
                continue;
            } else if (ch == 'h') {
                if (cursor_pos > 0) { cursor_pos = grapheme_prev_cluster(buffer, cursor_pos); redraw_input_line(self, buffer, cursor_pos); }
                continue;
            } else if (ch == 'l') {
                if (cursor_pos < buf_len) { cursor_pos = grapheme_next_cluster(buffer, buf_len, cursor_pos); redraw_input_line(self, buffer, cursor_pos); }
                continue;
            } else if (ch == '0' || ch == '^') {
                cursor_pos = 0; redraw_input_line(self, buffer, cursor_pos);
                continue;
            } else if (ch == '$') {
                cursor_pos = buf_len; redraw_input_line(self, buffer, cursor_pos);
                continue;
            } else if (ch == 'w') {
                cursor_pos = find_next_word_boundary(buffer, cursor_pos, buf_len);
                redraw_input_line(self, buffer, cursor_pos);
                continue;
            } else if (ch == 'b') {
                cursor_pos = find_prev_word_boundary(buffer, cursor_pos);
                redraw_input_line(self, buffer, cursor_pos);
                continue;
            } else if (ch == 'x') {
                if (cursor_pos < buf_len) {
                    int next_cp = grapheme_next_cluster(buffer, buf_len, cursor_pos);
                    int del_len = next_cp - cursor_pos;
                    memmove(buffer + cursor_pos, buffer + next_cp, buf_len - next_cp + 1);
                    buf_len -= del_len;
                    redraw_input_line(self, buffer, cursor_pos);
                }
                continue;
            } else if (ch == 'd') {
                int next = _getch();
                if (next == 'd') {
                    buffer[0] = '\0';
                    buf_len = 0;
                    cursor_pos = 0;
                    redraw_input_line(self, buffer, cursor_pos);
                } else if (next == 'w') {
                    int next_wb = find_next_word_boundary(buffer, cursor_pos, buf_len);
                    int cut_len = next_wb - cursor_pos;
                    if (cut_len > 0) {
                        memmove(buffer + cursor_pos, buffer + next_wb, buf_len - next_wb + 1);
                        buf_len -= cut_len;
                        redraw_input_line(self, buffer, cursor_pos);
                    }
                } else if (next == '$') {
                    buffer[cursor_pos] = '\0';
                    buf_len = cursor_pos;
                    redraw_input_line(self, buffer, cursor_pos);
                }
                continue;
            } else if (ch == 'c') {
                int next = _getch();
                if (next == 'w') {
                    int next_wb = find_next_word_boundary(buffer, cursor_pos, buf_len);
                    int cut_len = next_wb - cursor_pos;
                    if (cut_len > 0) {
                        memmove(buffer + cursor_pos, buffer + next_wb, buf_len - next_wb + 1);
                        buf_len -= cut_len;
                    }
                    self->vi_insert_mode = true;
                    printf("\x1b[6 q");
                    fflush(stdout);
                    redraw_input_line(self, buffer, cursor_pos);
                } else if (next == 'c') {
                    buffer[0] = '\0';
                    buf_len = 0;
                    cursor_pos = 0;
                    self->vi_insert_mode = true;
                    printf("\x1b[6 q");
                    fflush(stdout);
                    redraw_input_line(self, buffer, cursor_pos);
                }
                continue;
            } else if (ch == 27) { /* ESC in Normal Mode */
                continue;
            }
        }

        /* Escape key in Insert Mode switches to Normal Mode */
        if (self->keymap_vi && self->vi_insert_mode && ch == 27) {
            self->vi_insert_mode = false;
            printf("\x1b[2 q"); /* Block cursor */
            fflush(stdout);
            if (cursor_pos > 0 && cursor_pos == buf_len) cursor_pos--;
            zle_fire_hook(self, "zle-keymap-select", buffer, &cursor_pos, &buf_len, max_len);
            redraw_input_line(self, buffer, cursor_pos);
            continue;
        }

        if (ch != '\t') {
            consecutive_tabs = 0;
            candidate_count = 0;
        }

        if (ch == 13 || ch == 10) { /* Enter */
            const char *ps2 = shell_continuation_needed(buffer, buf_len);
            if (ps2 && buf_len < (int)max_len - 2) {
                if (buf_len > 0 && buffer[buf_len - 1] == '\\') {
                    buffer[buf_len - 1] = '\n';
                } else {
                    buffer[buf_len++] = '\n';
                    buffer[buf_len] = '\0';
                }
                cursor_pos = buf_len;
                printf("\n\x1b[90m%s\x1b[0m", ps2);
                fflush(stdout);
                g_prev_buf_len = 0;
                g_prev_cursor_pos = 0;
                continue;
            }

            if (self->opt_transient) {
                int cols = get_terminal_width();
                int old_cursor_row = (prompt_vis_len + g_prev_cursor_pos) / cols;
                HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
                CONSOLE_SCREEN_BUFFER_INFO csbi;
                if (GetConsoleScreenBufferInfo(hOut, &csbi)) {
                    int prompt_origin_y = csbi.dwCursorPosition.Y - old_cursor_row;
                    /* Clear previous full prompt lines */
                    for (int r = prompt_origin_y; r <= csbi.dwCursorPosition.Y; r++) {
                        COORD line_pos = {0, (SHORT)r};
                        DWORD written;
                        FillConsoleOutputCharacterA(hOut, ' ', cols, line_pos, &written);
                    }
                    COORD orig_pos = {0, (SHORT)prompt_origin_y};
                    SetConsoleCursorPosition(hOut, orig_pos);
                    printf("\x1b[32m❯\x1b[0m %s\n", buffer);
                } else {
                    printf("\n");
                }
            } else {
                if (cursor_pos < buf_len) {
                    int cols = get_terminal_width();
                    int old_cursor_row = (prompt_vis_len + g_prev_cursor_pos) / cols;
                    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
                    CONSOLE_SCREEN_BUFFER_INFO csbi;
                    if (GetConsoleScreenBufferInfo(hOut, &csbi)) {
                        int prompt_origin_y = csbi.dwCursorPosition.Y - old_cursor_row;
                        int end_total = prompt_vis_len + buf_len;
                        COORD end_pos = {
                            (SHORT)(end_total % cols),
                            (SHORT)(prompt_origin_y + (end_total / cols))
                        };
                        SetConsoleCursorPosition(hOut, end_pos);
                    }
                }
                printf("\n");
            }
            buffer[buf_len] = '\0';
            g_prev_buf_len = 0;
            g_prev_cursor_pos = 0;
            free(saved_draft);
            free(history_prefix);
            free(candidates);
            return true;
        } else if (ch == 3) { /* Ctrl+C */
            printf("^C\n");
            buffer[0] = '\0';
            g_prev_buf_len = 0;
            g_prev_cursor_pos = 0;
            free(saved_draft);
            free(history_prefix);
            free(candidates);
            return true;
        } else if (ch == 18) { /* Ctrl+R: Reverse Interactive History Search */
            if (reverse_i_search(self, buffer, max_len)) {
                free(saved_draft);
                free(history_prefix);
                free(candidates);
                return true;
            }
            buf_len = (int)strlen(buffer);
            cursor_pos = buf_len;
            g_prev_buf_len = 0;
            g_prev_cursor_pos = 0;
            zsh_run_hook_array(self, "precmd_functions", NULL);
    self->vptr->render_prompt(self);
            redraw_input_line(self, buffer, cursor_pos);
        } else if (ch == 1) { /* Ctrl+A: Beginning of line */
            in_history_nav = false;
            cursor_pos = 0;
            redraw_input_line(self, buffer, cursor_pos);
        } else if (ch == 5) { /* Ctrl+E: End of line or accept autosuggest */
            in_history_nav = false;
            if (cursor_pos == buf_len) {
                const char *suggest = find_history_autosuggest(self, buffer, buf_len);
                if (suggest && *suggest) {
                    size_t slen = strlen(suggest);
                    if (buf_len + slen < max_len - 1) {
                        strcat(buffer, suggest);
                        buf_len += (int)slen;
                    }
                }
            }
            cursor_pos = buf_len;
            redraw_input_line(self, buffer, cursor_pos);
        } else if (ch == 6) { /* Ctrl+F: Forward char or accept autosuggest */
            in_history_nav = false;
            if (cursor_pos == buf_len) {
                const char *suggest = find_history_autosuggest(self, buffer, buf_len);
                if (suggest && *suggest) {
                    size_t slen = strlen(suggest);
                    if (buf_len + slen < max_len - 1) {
                        strcat(buffer, suggest);
                        buf_len += (int)slen;
                        cursor_pos = buf_len;
                        redraw_input_line(self, buffer, cursor_pos);
                    }
                }
            } else if (cursor_pos < buf_len) {
                cursor_pos++;
                redraw_input_line(self, buffer, cursor_pos);
            }
        } else if (ch == 2) { /* Ctrl+B: Backward char */
            in_history_nav = false;
            if (cursor_pos > 0) {
                cursor_pos--;
                redraw_input_line(self, buffer, cursor_pos);
            }
        } else if (ch == 31 || ch == 26) { /* Ctrl+_ or Ctrl+Z: Undo */
            in_history_nav = false;
            if (undo_pop_snapshot(self, buffer, max_len, &cursor_pos, &buf_len)) {
                redraw_input_line(self, buffer, cursor_pos);
            }
        } else if (ch == 21) { /* Ctrl+U: Kill line to start */
            in_history_nav = false;
            if (cursor_pos > 0) {
                undo_push_snapshot(self, buffer, cursor_pos);
                int klen = (cursor_pos < (int)sizeof(g_kill_ring) - 1) ? cursor_pos : (int)sizeof(g_kill_ring) - 1;
                strncpy(g_kill_ring, buffer, klen);
                g_kill_ring[klen] = '\0';
                memmove(buffer, buffer + cursor_pos, buf_len - cursor_pos + 1);
                buf_len -= cursor_pos;
                cursor_pos = 0;
                redraw_input_line(self, buffer, cursor_pos);
            }
        } else if (ch == 11) { /* Ctrl+K: Kill line to end */
            in_history_nav = false;
            if (cursor_pos < buf_len) {
                undo_push_snapshot(self, buffer, cursor_pos);
                strncpy(g_kill_ring, buffer + cursor_pos, sizeof(g_kill_ring) - 1);
                g_kill_ring[sizeof(g_kill_ring) - 1] = '\0';
                buffer[cursor_pos] = '\0';
                buf_len = cursor_pos;
                redraw_input_line(self, buffer, cursor_pos);
            }
        } else if (ch == 23) { /* Ctrl+W: Kill word backward */
            in_history_nav = false;
            if (cursor_pos > 0) {
                undo_push_snapshot(self, buffer, cursor_pos);
                int pword = find_prev_word_boundary(buffer, cursor_pos);
                int kill_len = cursor_pos - pword;
                int klen = (kill_len < (int)sizeof(g_kill_ring) - 1) ? kill_len : (int)sizeof(g_kill_ring) - 1;
                strncpy(g_kill_ring, buffer + pword, klen);
                g_kill_ring[klen] = '\0';
                memmove(buffer + pword, buffer + cursor_pos, buf_len - cursor_pos + 1);
                buf_len -= kill_len;
                cursor_pos = pword;
                redraw_input_line(self, buffer, cursor_pos);
            }
        } else if (ch == 25) { /* Ctrl+Y: Yank killed text */
            in_history_nav = false;
            int ylen = (int)strlen(g_kill_ring);
            if (ylen > 0 && buf_len + ylen < (int)max_len - 1) {
                undo_push_snapshot(self, buffer, cursor_pos);
                memmove(buffer + cursor_pos + ylen, buffer + cursor_pos, buf_len - cursor_pos + 1);
                memcpy(buffer + cursor_pos, g_kill_ring, ylen);
                buf_len += ylen;
                cursor_pos += ylen;
                redraw_input_line(self, buffer, cursor_pos);
            }
        } else if (ch == 20) { /* Ctrl+T: Transpose characters */
            in_history_nav = false;
            if (buf_len >= 2) {
                undo_push_snapshot(self, buffer, cursor_pos);
                int pos = (cursor_pos == buf_len) ? (cursor_pos - 1) : cursor_pos;
                if (pos > 0) {
                    char tmp = buffer[pos];
                    buffer[pos] = buffer[pos - 1];
                    buffer[pos - 1] = tmp;
                    if (cursor_pos < buf_len) cursor_pos++;
                    redraw_input_line(self, buffer, cursor_pos);
                }
            }
        } else if (ch == 4) { /* Ctrl+D: Exit on empty line, delete char otherwise */
            if (buf_len == 0) {
                printf("exit\n");
                self->running = false;
                buffer[0] = '\0';
                free(saved_draft);
                free(history_prefix);
                free(candidates);
                return false;
            } else if (cursor_pos < buf_len) {
                memmove(buffer + cursor_pos, buffer + cursor_pos + 1, buf_len - cursor_pos);
                buf_len--;
                redraw_input_line(self, buffer, cursor_pos);
            }
        } else if (ch == 12) { /* Ctrl+L: Clear screen */
            printf("\x1b[2J\x1b[H");
            g_prev_cursor_pos = 0;
            g_prev_buf_len = 0;
            g_force_prompt_redraw = true;
            redraw_input_line(self, buffer, cursor_pos);
        } else if (ch == 17) { /* Ctrl+Q: push-line */
            in_history_nav = false;
            if (buf_len > 0) {
                strncpy(g_pushed_line, buffer, sizeof(g_pushed_line) - 1);
                g_pushed_line[sizeof(g_pushed_line) - 1] = '\0';
                g_has_pushed_line = true;
            }
            buffer[0] = '\0';
            buf_len = 0;
            cursor_pos = 0;
            redraw_input_line(self, buffer, cursor_pos);
        } else if (ch == 24) { /* Ctrl+X prefix */
            int next_key = _getch();
            if (next_key == 5 || next_key == 'e' || next_key == 'E') { /* Ctrl+E or 'e': edit-command-line */
                char temp_dir[MAX_PATH] = {0};
                char temp_file[MAX_PATH] = {0};
                DWORD td_len = GetTempPathA(sizeof(temp_dir), temp_dir);
                if (td_len == 0 || td_len >= sizeof(temp_dir) ||
                    GetTempFileNameA(temp_dir, "nze", 0, temp_file) == 0) {
                    continue;
                }

                FILE *fp = fopen(temp_file, "w");
                if (fp) {
                    if (buf_len > 0) fputs(buffer, fp);
                    fclose(fp);

                    const char *editor = getenv("EDITOR");
                    if (!editor || !*editor) editor = getenv("VISUAL");
                    if (!editor || !*editor) editor = "notepad.exe";
                    if (strchr(editor, '"') != NULL) editor = "notepad.exe";

                    char edit_cmd[MAX_PATH * 2];
                    snprintf(edit_cmd, sizeof(edit_cmd), "\"%s\" \"%s\"", editor, temp_file);
                    STARTUPINFOA si;
                    PROCESS_INFORMATION pi;
                    ZeroMemory(&si, sizeof(si));
                    si.cb = sizeof(si);
                    ZeroMemory(&pi, sizeof(pi));
                    if (CreateProcessA(NULL, edit_cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
                        WaitForSingleObject(pi.hProcess, INFINITE);
                        CloseHandle(pi.hProcess);
                        CloseHandle(pi.hThread);
                    }

                    fp = fopen(temp_file, "r");
                    if (fp) {
                        size_t nr = fread(buffer, 1, max_len - 1, fp);
                        buffer[nr] = '\0';
                        fclose(fp);
                        while (nr > 0 && (buffer[nr - 1] == '\r' || buffer[nr - 1] == '\n')) {
                            buffer[--nr] = '\0';
                        }
                        buf_len = (int)nr;
                        cursor_pos = buf_len;
                    }
                    DeleteFileA(temp_file);
                    redraw_input_line(self, buffer, cursor_pos);
                } else {
                    DeleteFileA(temp_file);
                }
            }
        } else if (ch == 8) { /* Backspace */
            in_history_nav = false;
            if (cursor_pos > 0) {
                /* If opt_autopair enabled, check if deleting an empty pair */
                if (self->opt_autopair && cursor_pos < buf_len) {
                    char left = buffer[cursor_pos - 1];
                    char right = buffer[cursor_pos];
                    if ((left == '"' && right == '"') ||
                        (left == '\'' && right == '\'') ||
                        (left == '(' && right == ')') ||
                        (left == '[' && right == ']') ||
                        (left == '{' && right == '}')) {
                        memmove(buffer + cursor_pos - 1, buffer + cursor_pos + 1, buf_len - cursor_pos);
                        cursor_pos--;
                        buf_len -= 2;
                        buffer[buf_len] = '\0';
                        redraw_input_line(self, buffer, cursor_pos);
                        continue;
                    }
                }
                if (cursor_pos == buf_len) {
                    int prev_cp = grapheme_prev_cluster(buffer, cursor_pos);
                    int del_len = cursor_pos - prev_cp;
                    cursor_pos = prev_cp;
                    buf_len -= del_len;
                    buffer[buf_len] = '\0';
                    redraw_input_line(self, buffer, cursor_pos);
                } else {
                    int prev_cp = grapheme_prev_cluster(buffer, cursor_pos);
                    int del_len = cursor_pos - prev_cp;
                    memmove(buffer + prev_cp, buffer + cursor_pos, buf_len - cursor_pos + 1);
                    cursor_pos = prev_cp;
                    buf_len -= del_len;
                    redraw_input_line(self, buffer, cursor_pos);
                }
            }
        } else if (ch == '\t') { /* Tab: True Zsh Completion */
            in_history_nav = false;
            consecutive_tabs++;
            if (consecutive_tabs == 1) {
                candidate_count = collect_completions(self, buffer, cursor_pos, candidates, &comp_word_start);

                if (candidate_count == 0) {
                    putchar('\a');
                    fflush(stdout);
                } else if (candidate_count == 1) {
                    char replacement[MAX_PATH];
                    bool uses_fwd = (strchr(buffer + comp_word_start, '/') != NULL);
                    snprintf(replacement, sizeof(replacement), "%s%s", candidates[0].text, candidates[0].is_dir ? (uses_fwd ? "/" : "\\") : " ");
                    size_t rep_len = strlen(replacement);
                    if (comp_word_start + rep_len < max_len - 1) {
                        strcpy(buffer + comp_word_start, replacement);
                        buf_len = (int)strlen(buffer);
                        cursor_pos = buf_len;
                        redraw_input_line(self, buffer, cursor_pos);
                    }
                } else {
                    char lcp[MAX_PATH];
                    strncpy(lcp, candidates[0].text, sizeof(lcp) - 1);
                    lcp[sizeof(lcp) - 1] = '\0';
                    for (int i = 1; i < candidate_count; i++) {
                        int j = 0;
                        while (lcp[j] && candidates[i].text[j] &&
                               tolower((unsigned char)lcp[j]) == tolower((unsigned char)candidates[i].text[j])) {
                            j++;
                        }
                        lcp[j] = '\0';
                    }

                    int current_word_len = cursor_pos - comp_word_start;
                    if ((int)strlen(lcp) > current_word_len) {
                        size_t lcp_len = strlen(lcp);
                        if (comp_word_start + lcp_len < max_len - 1) {
                            strcpy(buffer + comp_word_start, lcp);
                            buf_len = (int)strlen(buffer);
                            cursor_pos = buf_len;
                            redraw_input_line(self, buffer, cursor_pos);
                        }
                    } else {
                        interactive_menu_select(self, candidates, candidate_count, buffer, max_len, &cursor_pos, &buf_len, comp_word_start);
                    }
                }
            } else if (candidate_count > 1) {
                interactive_menu_select(self, candidates, candidate_count, buffer, max_len, &cursor_pos, &buf_len, comp_word_start);
            }
        } else if (ch == 0 || ch == 224) { /* Extended keys */
            int ext = _getch();
            if (ext == 72) { /* UP: History Substring Search */
                if (!in_history_nav) {
                    in_history_nav = true;
                    strncpy(history_prefix, buffer, NTZSH_MAX_INPUT - 1);
                    history_prefix[NTZSH_MAX_INPUT - 1] = '\0';
                    strncpy(saved_draft, buffer, NTZSH_MAX_INPUT - 1);
                    saved_draft[NTZSH_MAX_INPUT - 1] = '\0';
                }
                int pre_len = (int)strlen(history_prefix);
                if (pre_len > 0) {
                    int next_idx = -1;
                    for (int i = hist_idx - 1; i >= 0; i--) {
                        if (strncmp(self->history_mgr->entries[i].line, history_prefix, pre_len) == 0) {
                            next_idx = i;
                            break;
                        }
                    }
                    if (next_idx >= 0) {
                        hist_idx = next_idx;
                        strncpy(buffer, self->history_mgr->entries[hist_idx].line, max_len - 1);
                        buffer[max_len - 1] = '\0';
                        buf_len = (int)strlen(buffer);
                        cursor_pos = buf_len;
                        redraw_input_line(self, buffer, cursor_pos);
                    }
                } else if (hist_idx > 0) {
                    hist_idx--;
                    strncpy(buffer, self->history_mgr->entries[hist_idx].line, max_len - 1);
                    buffer[max_len - 1] = '\0';
                    buf_len = (int)strlen(buffer);
                    cursor_pos = buf_len;
                    redraw_input_line(self, buffer, cursor_pos);
                }
            } else if (ext == 80) { /* DOWN: History Substring Search */
                int pre_len = (int)strlen(history_prefix);
                if (in_history_nav && pre_len > 0) {
                    int next_idx = -1;
                    for (int i = hist_idx + 1; i < (int)self->history_mgr->count; i++) {
                        if (strncmp(self->history_mgr->entries[i].line, history_prefix, pre_len) == 0) {
                            next_idx = i;
                            break;
                        }
                    }
                    if (next_idx >= 0) {
                        hist_idx = next_idx;
                        strncpy(buffer, self->history_mgr->entries[hist_idx].line, max_len - 1);
                        buffer[max_len - 1] = '\0';
                        buf_len = (int)strlen(buffer);
                        cursor_pos = buf_len;
                        redraw_input_line(self, buffer, cursor_pos);
                    } else if (hist_idx < (int)self->history_mgr->count) {
                        hist_idx = (int)self->history_mgr->count;
                        strncpy(buffer, saved_draft, max_len - 1);
                        buffer[max_len - 1] = '\0';
                        buf_len = (int)strlen(buffer);
                        cursor_pos = buf_len;
                        in_history_nav = false;
                        redraw_input_line(self, buffer, cursor_pos);
                    }
                } else if (hist_idx < (int)self->history_mgr->count) {
                    hist_idx++;
                    if (hist_idx == (int)self->history_mgr->count) {
                        strncpy(buffer, saved_draft, max_len - 1);
                        in_history_nav = false;
                    } else {
                        strncpy(buffer, self->history_mgr->entries[hist_idx].line, max_len - 1);
                    }
                    buffer[max_len - 1] = '\0';
                    buf_len = (int)strlen(buffer);
                    cursor_pos = buf_len;
                    redraw_input_line(self, buffer, cursor_pos);
                }
            } else if (ext == 75) { /* LEFT */
                in_history_nav = false;
                if (cursor_pos > 0) {
                    int prev_cp = grapheme_prev_cluster(buffer, cursor_pos);
                    int step_len = cursor_pos - prev_cp;
                    int cols = get_terminal_width();
                    bool crossing = ((prompt_vis_len + utf8_display_width(buffer, cursor_pos, 0)) % cols == 0);
                    cursor_pos = prev_cp;
                    if (crossing || step_len > 1) {
                        redraw_input_line(self, buffer, cursor_pos);
                    } else {
                        printf("\x1b[1D");
                        fflush(stdout);
                        g_prev_cursor_pos = cursor_pos;
                    }
                }
            } else if (ext == 77) { /* RIGHT: move right or accept autosuggestion */
                in_history_nav = false;
                if (cursor_pos == buf_len) {
                    const char *suggest = find_history_autosuggest(self, buffer, buf_len);
                    if (suggest && *suggest) {
                        size_t slen = strlen(suggest);
                        if (buf_len + slen < max_len - 1) {
                            strcat(buffer, suggest);
                            buf_len += (int)slen;
                            cursor_pos = buf_len;
                            redraw_input_line(self, buffer, cursor_pos);
                        }
                    }
                } else if (cursor_pos < buf_len) {
                    int next_cp = grapheme_next_cluster(buffer, buf_len, cursor_pos);
                    int step_len = next_cp - cursor_pos;
                    cursor_pos = next_cp;
                    int cols = get_terminal_width();
                    if ((prompt_vis_len + utf8_display_width(buffer, cursor_pos, 0)) % cols == 0 || step_len > 1) {
                        redraw_input_line(self, buffer, cursor_pos);
                    } else {
                        printf("\x1b[1C");
                        fflush(stdout);
                        g_prev_cursor_pos = cursor_pos;
                    }
                }
            } else if (ext == 115) { /* Ctrl+LEFT: Word backward */
                in_history_nav = false;
                cursor_pos = find_prev_word_boundary(buffer, cursor_pos);
                redraw_input_line(self, buffer, cursor_pos);
            } else if (ext == 116) { /* Ctrl+RIGHT: Word forward or accept next word of autosuggest */
                in_history_nav = false;
                if (cursor_pos == buf_len) {
                    const char *suggest = find_history_autosuggest(self, buffer, buf_len);
                    if (suggest && *suggest) {
                        /* Copy next word from suggestion up to space */
                        const char *sp = suggest;
                        while (*sp && *sp == ' ') sp++;
                        while (*sp && *sp != ' ') sp++;
                        size_t wlen = sp - suggest;
                        if (wlen > 0 && buf_len + wlen < max_len - 1) {
                            undo_push_snapshot(self, buffer, cursor_pos);
                            strncat(buffer, suggest, wlen);
                            buf_len += (int)wlen;
                            cursor_pos = buf_len;
                            redraw_input_line(self, buffer, cursor_pos);
                        }
                    }
                } else {
                    cursor_pos = find_next_word_boundary(buffer, cursor_pos, buf_len);
                    redraw_input_line(self, buffer, cursor_pos);
                }
            } else if (ext == 71) { /* HOME */
                in_history_nav = false;
                cursor_pos = 0; redraw_input_line(self, buffer, cursor_pos);
            } else if (ext == 79) { /* END: jump to end or accept autosuggestion */
                in_history_nav = false;
                if (cursor_pos == buf_len) {
                    const char *suggest = find_history_autosuggest(self, buffer, buf_len);
                    if (suggest && *suggest) {
                        size_t slen = strlen(suggest);
                        if (buf_len + slen < max_len - 1) {
                            strcat(buffer, suggest);
                            buf_len += (int)slen;
                        }
                    }
                }
                cursor_pos = buf_len; redraw_input_line(self, buffer, cursor_pos);
            } else if (ext == 83) { /* DEL */
                in_history_nav = false;
                if (cursor_pos < buf_len) {
                    memmove(buffer + cursor_pos, buffer + cursor_pos + 1, buf_len - cursor_pos);
                    buf_len--;
                    redraw_input_line(self, buffer, cursor_pos);
                }
            }
        } else if (ch >= 32 && ch < 256) {
            in_history_nav = false;

            /* Push undo snapshot on word boundary */
            if (ch == ' ' || ch == '/' || ch == '\\' || ch == '"' || ch == '\'') {
                undo_push_snapshot(self, buffer, cursor_pos);
            }

            /* Magic Space: expand ! history reference on space */
            if (ch == ' ') {
                if (expand_history_magic_space(self, buffer, &cursor_pos, &buf_len, max_len)) {
                    redraw_input_line(self, buffer, cursor_pos);
                }
            }

            /* Auto-closing pairs: step over closing delimiter */
            if (self->opt_autopair && (ch == ')' || ch == ']' || ch == '}' || ch == '"' || ch == '\'')) {
                if (cursor_pos < buf_len && buffer[cursor_pos] == (char)ch) {
                    cursor_pos++;
                    redraw_input_line(self, buffer, cursor_pos);
                    continue;
                }
            }

            /* Auto-closing pairs: insert matching delimiter */
            char pair_close = '\0';
            if (self->opt_autopair) {
                if (ch == '"') pair_close = '"';
                else if (ch == '\'') pair_close = '\'';
                else if (ch == '(') pair_close = ')';
                else if (ch == '[') pair_close = ']';
                else if (ch == '{') pair_close = '}';
            }

            if (buf_len < (int)max_len - (pair_close ? 2 : 1)) {
                if (pair_close) {
                    memmove(buffer + cursor_pos + 2, buffer + cursor_pos, buf_len - cursor_pos + 1);
                    buffer[cursor_pos] = (char)ch;
                    buffer[cursor_pos + 1] = pair_close;
                    cursor_pos++;
                    buf_len += 2;
                    redraw_input_line(self, buffer, cursor_pos);
                } else if (cursor_pos == buf_len) {
                    buffer[cursor_pos] = (char)ch;
                    cursor_pos++;
                    buf_len++;
                    buffer[cursor_pos] = '\0';
                    redraw_input_line(self, buffer, cursor_pos);
                } else {
                    memmove(buffer + cursor_pos + 1, buffer + cursor_pos, buf_len - cursor_pos + 1);
                    buffer[cursor_pos] = (char)ch;
                    cursor_pos++;
                    buf_len++;
                    redraw_input_line(self, buffer, cursor_pos);
                }
            }
        }
    }
}

