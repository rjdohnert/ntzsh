/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#ifndef NTZSH_MANAGERS_H
#define NTZSH_MANAGERS_H

#include "shell.h"

RegistryManager *RegistryManager_Create(void);
AliasManager *AliasManager_Create(void);
HistoryManager *HistoryManager_Create(void);

#endif /* NTZSH_MANAGERS_H */
