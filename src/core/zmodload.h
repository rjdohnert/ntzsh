/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#ifndef NTZSH_ZMODLOAD_H
#define NTZSH_ZMODLOAD_H

#include <windows.h>
#include <stdbool.h>

typedef struct Shell Shell;

typedef int (*ZshModuleInitFn)(Shell *self);
typedef void (*ZshModuleCleanupFn)(Shell *self);

typedef struct ZshLoadedModule {
    char name[64];
    char path[MAX_PATH];
    HMODULE hModule;
    ZshModuleCleanupFn cleanup;
    struct ZshLoadedModule *next;
} ZshLoadedModule;

int cmd_zmodload(Shell *self, int argc, char **argv);
void zmodload_cleanup_all(Shell *self);

#endif /* NTZSH_ZMODLOAD_H */
