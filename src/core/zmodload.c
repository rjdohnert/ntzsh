/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "zmodload.h"
#include "shell.h"
#include "../path/path_utils.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void zmodload_cleanup_all(Shell *self) {
    if (!self) return;
    ZshLoadedModule *cur = self->loaded_modules;
    while (cur) {
        ZshLoadedModule *next = cur->next;
        if (cur->cleanup) {
            cur->cleanup(self);
        }
        if (cur->hModule) {
            FreeLibrary(cur->hModule);
        }
        free(cur);
        cur = next;
    }
    self->loaded_modules = NULL;
}

static bool is_virtual_zsh_module(const char *name) {
    static const char *const k_vmods[] = {
        "zsh/datetime", "zsh/parameter", "zsh/zle", "zsh/util",
        "zsh/zutil", "zsh/mathfunc", "zsh/stat", "zsh/zpty",
        "zsh/computil", "zsh/complist", "zsh/complete", "zsh/compctl",
        "zsh/system", "zsh/files", "zsh/pcre", "zsh/termcap",
        "zsh/terminfo", "zsh/langinfo", "zsh/mapfile", "zsh/sched",
        "zsh/net/tcp", "zsh/net/socket", "zsh/deltochar", "zsh/clone",
        "zsh/cap", "zsh/attr", "zsh/curses", NULL
    };
    for (int i = 0; k_vmods[i]; i++) {
        if (_stricmp(name, k_vmods[i]) == 0) return true;
    }
    return false;
}

int cmd_zmodload(Shell *self, int argc, char **argv) {
    if (!self) return 1;
    bool unload = false;  /* -u */
    bool list = false;    /* -l or no args */
    bool query = false;   /* -e */
    const char *target = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-u") == 0) unload = true;
        else if (strcmp(argv[i], "-l") == 0 || strcmp(argv[i], "-L") == 0) list = true;
        else if (strcmp(argv[i], "-e") == 0) query = true;
        else if (strcmp(argv[i], "-i") == 0 || strcmp(argv[i], "-F") == 0) { /* compat */ }
        else if (argv[i][0] != '-') target = argv[i];
    }

    if (query) {
        if (!target) return self->loaded_modules ? 0 : 1;
        if (is_virtual_zsh_module(target)) return 0;
        for (ZshLoadedModule *c = self->loaded_modules; c; c = c->next) {
            if (_stricmp(c->name, target) == 0 || _stricmp(c->path, target) == 0) return 0;
        }
        return 1;
    }

    if (argc == 1 || list) {
        ZshLoadedModule *cur = self->loaded_modules;
        while (cur) {
            printf("%s (%s)\n", cur->name, cur->path);
            cur = cur->next;
        }
        fflush(stdout);
        return 0;
    }

    if (!target) {
        fprintf(stderr, "zmodload: usage: zmodload [-u] [-l] [module_or_dll]\n");
        return 1;
    }

    if (unload) {
        ZshLoadedModule **pp = &self->loaded_modules;
        while (*pp) {
            if (_stricmp((*pp)->name, target) == 0 || _stricmp((*pp)->path, target) == 0) {
                ZshLoadedModule *dead = *pp;
                *pp = dead->next;
                if (dead->cleanup) dead->cleanup(self);
                if (dead->hModule) FreeLibrary(dead->hModule);
                free(dead);
                return 0;
            }
            pp = &(*pp)->next;
        }
        fprintf(stderr, "zmodload: module '%s' not loaded\n", target);
        return 1;
    }

    /* Check if already loaded */
    ZshLoadedModule *chk = self->loaded_modules;
    while (chk) {
        if (_stricmp(chk->name, target) == 0 || _stricmp(chk->path, target) == 0) {
            return 0; /* Already loaded */
        }
        chk = chk->next;
    }

    /* Built-in virtual Zsh modules whose capabilities are natively integrated */
    if (is_virtual_zsh_module(target)) {
        if (_stricmp(target, "zsh/system") == 0) {
            shell_assoc_declare(self, "sysparams");
            char pid_buf[32];
            snprintf(pid_buf, sizeof(pid_buf), "%lu", (unsigned long)GetCurrentProcessId());
            shell_assoc_set(self, "sysparams", "pid", pid_buf);
            shell_assoc_set(self, "sysparams", "ppid", pid_buf);
        }
        ZshLoadedModule *vmod = (ZshLoadedModule *)calloc(1, sizeof(ZshLoadedModule));
        if (!vmod) return 1;
        strncpy(vmod->name, target, sizeof(vmod->name) - 1);
        strncpy(vmod->path, "<builtin>", sizeof(vmod->path) - 1);
        vmod->next = self->loaded_modules;
        self->loaded_modules = vmod;
        return 0;
    }

    /* Canonicalize before loading so a bare DLL name cannot use the unsafe
       default Win32 search path. Dependencies are restricted to the module
       directory and trusted system directories. */
    char full_path[MAX_PATH];
    path_to_win32(target, full_path, sizeof(full_path));

    char absolute_path[MAX_PATH];
    DWORD path_len = GetFullPathNameA(full_path, sizeof(absolute_path),
                                      absolute_path, NULL);
    if (path_len == 0 || path_len >= sizeof(absolute_path)) {
        fprintf(stderr, "zmodload: could not resolve module path '%s' (Win32 error %lu)\n",
                target, GetLastError());
        return 1;
    }

    strncpy(full_path, absolute_path, sizeof(full_path) - 1);
    full_path[sizeof(full_path) - 1] = '\0';

    DWORD load_flags = LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR |
                       LOAD_LIBRARY_SEARCH_SYSTEM32;
    HMODULE hLib = LoadLibraryExA(full_path, NULL, load_flags);
    const char *module_basename = strrchr(full_path, '\\');
    module_basename = module_basename ? module_basename + 1 : full_path;
    if (!hLib && strchr(module_basename, '.') == NULL) {
        char with_dll[MAX_PATH];
        snprintf(with_dll, sizeof(with_dll), "%s.dll", full_path);
        hLib = LoadLibraryExA(with_dll, NULL, load_flags);
        if (hLib) {
            strncpy(full_path, with_dll, sizeof(full_path) - 1);
            full_path[sizeof(full_path) - 1] = '\0';
        }
    }

    if (!hLib) {
        DWORD err = GetLastError();
        fprintf(stderr, "zmodload: failed to load module '%s' (Win32 error %lu)\n", target, err);
        return 1;
    }

    /* Locate initialization entry points */
    ZshModuleInitFn init_fn = (ZshModuleInitFn)GetProcAddress(hLib, "ntzsh_module_init");
    if (!init_fn) init_fn = (ZshModuleInitFn)GetProcAddress(hLib, "zsh_module_init");

    ZshModuleCleanupFn cleanup_fn = (ZshModuleCleanupFn)GetProcAddress(hLib, "ntzsh_module_cleanup");
    if (!cleanup_fn) cleanup_fn = (ZshModuleCleanupFn)GetProcAddress(hLib, "zsh_module_cleanup");

    if (init_fn) {
        int init_res = init_fn(self);
        if (init_res != 0) {
            fprintf(stderr, "zmodload: module '%s' initialization returned %d\n", target, init_res);
            FreeLibrary(hLib);
            return init_res;
        }
    }

    ZshLoadedModule *mod = (ZshLoadedModule *)malloc(sizeof(ZshLoadedModule));
    if (!mod) {
        if (cleanup_fn) cleanup_fn(self);
        FreeLibrary(hLib);
        return 1;
    }

    const char *bname = strrchr(target, '/');
    const char *bname2 = strrchr(target, '\\');
    const char *bn = (bname > bname2) ? bname : bname2;
    bn = bn ? bn + 1 : target;

    char clean_name[64];
    strncpy(clean_name, bn, sizeof(clean_name) - 1);
    clean_name[sizeof(clean_name) - 1] = '\0';
    char *dot = strrchr(clean_name, '.');
    if (dot) *dot = '\0';

    strncpy(mod->name, clean_name, sizeof(mod->name) - 1);
    mod->name[sizeof(mod->name) - 1] = '\0';
    strncpy(mod->path, full_path, sizeof(mod->path) - 1);
    mod->path[sizeof(mod->path) - 1] = '\0';
    mod->hModule = hLib;
    mod->cleanup = cleanup_fn;
    mod->next = self->loaded_modules;
    self->loaded_modules = mod;

    return 0;
}
