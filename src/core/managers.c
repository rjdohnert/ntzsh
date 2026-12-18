/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "managers.h"
#include "shell_utils.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ========================================================================= */
/*                       1. REGISTRY MANAGER OBJECT                          */
/* ========================================================================= */

static HKEY parse_root_key(const char *root_str, const char **subkey_out) {
    if (!root_str) {
        *subkey_out = "";
        return HKEY_CURRENT_USER;
    }

    const char *slash = strchr(root_str, '\\');
    size_t root_len = slash ? (size_t)(slash - root_str) : strlen(root_str);
    *subkey_out = slash ? (slash + 1) : "";

    char hive_name[64];
    if (root_len >= sizeof(hive_name)) root_len = sizeof(hive_name) - 1;
    strncpy(hive_name, root_str, root_len);
    hive_name[root_len] = '\0';

    if (_stricmp(hive_name, "HKLM") == 0 || _stricmp(hive_name, "HKEY_LOCAL_MACHINE") == 0) {
        return HKEY_LOCAL_MACHINE;
    } else if (_stricmp(hive_name, "HKCU") == 0 || _stricmp(hive_name, "HKEY_CURRENT_USER") == 0) {
        return HKEY_CURRENT_USER;
    } else if (_stricmp(hive_name, "HKCR") == 0 || _stricmp(hive_name, "HKEY_CLASSES_ROOT") == 0) {
        return HKEY_CLASSES_ROOT;
    } else if (_stricmp(hive_name, "HKU") == 0 || _stricmp(hive_name, "HKEY_USERS") == 0) {
        return HKEY_USERS;
    } else if (_stricmp(hive_name, "HKCC") == 0 || _stricmp(hive_name, "HKEY_CURRENT_CONFIG") == 0) {
        return HKEY_CURRENT_CONFIG;
    }

    return HKEY_CURRENT_USER;
}

static const char *normalize_val_name(const char *val_name) {
    if (!val_name || strcmp(val_name, "@") == 0 || strcmp(val_name, "(Default)") == 0 || strcmp(val_name, "\"\"") == 0 || *val_name == '\0') {
        return NULL;
    }
    return val_name;
}

static bool reg_read_impl(RegistryManager *self, const char *path, const char *val_name) {
    (void)self;
    const char *subkey;
    HKEY root = parse_root_key(path, &subkey);
    HKEY hKey;

    const char *target_sub = (*subkey == '\0') ? NULL : subkey;
    if (RegOpenKeyExA(root, target_sub, 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        printf("\x1b[31mntzsh: cannot open registry key: %s\x1b[0m\n", path);
        return false;
    }

    const char *reg_val = normalize_val_name(val_name);
    DWORD type = 0;
    DWORD size = 0;
    if (RegQueryValueExA(hKey, reg_val, NULL, &type, NULL, &size) != ERROR_SUCCESS) {
        printf("\x1b[31mntzsh: value not found: %s\x1b[0m\n", reg_val ? reg_val : "(Default)");
        RegCloseKey(hKey);
        return false;
    }

    if (size > 64u * 1024u * 1024u) {
        RegCloseKey(hKey);
        return false;
    }
    size_t alloc_sz = (size_t)size + 4;
    if (alloc_sz < sizeof(unsigned long long)) alloc_sz = sizeof(unsigned long long);
    BYTE *data = (BYTE *)malloc(alloc_sz);
    if (!data) {
        RegCloseKey(hKey);
        return false;
    }
    memset(data, 0, alloc_sz);
    if (RegQueryValueExA(hKey, reg_val, NULL, &type, data, &size) != ERROR_SUCCESS) {
        free(data);
        RegCloseKey(hKey);
        return false;
    }

    printf("\x1b[36mValue:\x1b[0m %s\n\x1b[36mType: \x1b[0m", reg_val ? reg_val : "(Default)");
    switch (type) {
        case REG_SZ:        printf("REG_SZ\n\x1b[36mData: \x1b[0m%s\n", (char *)data); break;
        case REG_EXPAND_SZ: printf("REG_EXPAND_SZ\n\x1b[36mData: \x1b[0m%s\n", (char *)data); break;
        case REG_DWORD:     printf("REG_DWORD\n\x1b[36mData: \x1b[0m0x%08lX (%lu)\n", *(DWORD *)data, *(DWORD *)data); break;
        case REG_QWORD: {
            unsigned long long qval = 0;
            memcpy(&qval, data, sizeof(unsigned long long));
            printf("REG_QWORD\n\x1b[36mData: \x1b[0m0x%016llX (%llu)\n", qval, qval);
            break;
        }
        case REG_MULTI_SZ: {
            printf("REG_MULTI_SZ\n\x1b[36mData: \x1b[0m\n");
            char *p = (char *)data;
            while (*p) {
                printf("  \"%s\"\n", p);
                p += strlen(p) + 1;
            }
            break;
        }
        case REG_BINARY:
        default: {
            printf("REG_BINARY (%lu bytes)\n\x1b[36mData: \x1b[0m", size);
            for (DWORD i = 0; i < size; i++) {
                printf("%02X ", data[i]);
                if ((i + 1) % 16 == 0 && (i + 1) < size) printf("\n       ");
            }
            printf("\n");
            break;
        }
    }

    free(data);
    RegCloseKey(hKey);
    return true;
}

static bool reg_write_impl(RegistryManager *self, const char *path, const char *val_name, const char *type, const char *data) {
    (void)self;
    const char *subkey;
    HKEY root = parse_root_key(path, &subkey);
    HKEY hKey;

    const char *target_sub = (*subkey == '\0') ? NULL : subkey;
    if (RegCreateKeyExA(root, target_sub, 0, NULL, 0, KEY_WRITE, NULL, &hKey, NULL) != ERROR_SUCCESS) {
        printf("\x1b[31mntzsh: could not open/create key: %s\x1b[0m\n", path);
        return false;
    }

    const char *reg_val = normalize_val_name(val_name);
    LONG status = ERROR_INVALID_PARAMETER;

    if (_stricmp(type, "SZ") == 0) {
        status = RegSetValueExA(hKey, reg_val, 0, REG_SZ, (const BYTE *)data, (DWORD)strlen(data) + 1);
    } else if (_stricmp(type, "EXPAND_SZ") == 0) {
        status = RegSetValueExA(hKey, reg_val, 0, REG_EXPAND_SZ, (const BYTE *)data, (DWORD)strlen(data) + 1);
    } else if (_stricmp(type, "DWORD") == 0) {
        DWORD dval = (DWORD)strtoul(data, NULL, 0);
        status = RegSetValueExA(hKey, reg_val, 0, REG_DWORD, (const BYTE *)&dval, sizeof(DWORD));
    } else if (_stricmp(type, "QWORD") == 0) {
        unsigned long long qval = _strtoui64(data, NULL, 0);
        status = RegSetValueExA(hKey, reg_val, 0, REG_QWORD, (const BYTE *)&qval, sizeof(unsigned long long));
    } else if (_stricmp(type, "BINARY") == 0) {
        size_t len = strlen(data);
        DWORD byte_count = (DWORD)(len / 2);
        BYTE *bin_buf = (BYTE *)malloc(byte_count ? byte_count : 1);
        if (!bin_buf) {
            RegCloseKey(hKey);
            return false;
        }
        for (DWORD i = 0; i < byte_count; i++) {
            char hex[3] = { data[i * 2], data[i * 2 + 1], '\0' };
            bin_buf[i] = (BYTE)strtoul(hex, NULL, 16);
        }
        status = RegSetValueExA(hKey, reg_val, 0, REG_BINARY, bin_buf, byte_count);
        free(bin_buf);
    } else {
        printf("\x1b[31mntzsh: unsupported type '%s'. Use SZ, EXPAND_SZ, DWORD, QWORD, or BINARY.\x1b[0m\n", type);
        RegCloseKey(hKey);
        return false;
    }

    RegCloseKey(hKey);
    if (status == ERROR_SUCCESS) {
        printf("\x1b[32mSuccessfully wrote [%s] to %s\x1b[0m\n", reg_val ? reg_val : "(Default)", path);
        return true;
    }
    printf("\x1b[31mntzsh: failed to write value (Error %ld)\x1b[0m\n", status);
    return false;
}

static bool reg_delete_impl(RegistryManager *self, const char *path, const char *val_name) {
    (void)self;
    const char *subkey;
    HKEY root = parse_root_key(path, &subkey);
    HKEY hKey;

    const char *target_sub = (*subkey == '\0') ? NULL : subkey;
    if (RegOpenKeyExA(root, target_sub, 0, KEY_SET_VALUE, &hKey) != ERROR_SUCCESS) {
        printf("\x1b[31mntzsh: cannot open key: %s\x1b[0m\n", path);
        return false;
    }

    const char *reg_val = normalize_val_name(val_name);
    LONG status = RegDeleteValueA(hKey, reg_val);
    RegCloseKey(hKey);

    if (status == ERROR_SUCCESS) {
        printf("\x1b[32mSuccessfully deleted [%s]\x1b[0m\n", reg_val ? reg_val : "(Default)");
        return true;
    }
    printf("\x1b[31mntzsh: delete failed. Error: %ld\x1b[0m\n", status);
    return false;
}

static bool reg_delete_key_impl(RegistryManager *self, const char *path) {
    (void)self;
    const char *subkey;
    HKEY root = parse_root_key(path, &subkey);
    if (!subkey || *subkey == '\0') {
        printf("\x1b[31mntzsh: cannot delete root hive\x1b[0m\n");
        return false;
    }

    LONG status = RegDeleteTreeA(root, subkey);
    if (status != ERROR_SUCCESS) {
        status = RegDeleteKeyA(root, subkey);
    }

    if (status == ERROR_SUCCESS) {
        printf("\x1b[32mSuccessfully deleted key %s\x1b[0m\n", path);
        return true;
    }
    printf("\x1b[31mntzsh: delete key failed. Error: %ld\x1b[0m\n", status);
    return false;
}

static bool reg_list_impl(RegistryManager *self, const char *path) {
    (void)self;
    const char *subkey;
    HKEY root = parse_root_key(path, &subkey);
    HKEY hKey;

    const char *target_sub = (*subkey == '\0') ? NULL : subkey;
    if (RegOpenKeyExA(root, target_sub, 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        printf("\x1b[31mntzsh: cannot open registry key: %s\x1b[0m\n", path);
        return false;
    }

    char keyName[256];
    DWORD keyNameLen = sizeof(keyName);
    DWORD index = 0;

    printf("\x1b[1;34m[Subkeys]\x1b[0m\n");
    while (RegEnumKeyExA(hKey, index++, keyName, &keyNameLen, NULL, NULL, NULL, NULL) == ERROR_SUCCESS) {
        printf("  📁 %s\n", keyName);
        keyNameLen = sizeof(keyName);
    }
    if (index == 1) printf("  (none)\n");

    char valName[256];
    DWORD valNameLen = sizeof(valName);
    DWORD type = 0;
    index = 0;

    printf("\x1b[1;33m[Values]\x1b[0m\n");
    while (RegEnumValueA(hKey, index++, valName, &valNameLen, NULL, &type, NULL, NULL) == ERROR_SUCCESS) {
        const char *type_name = "OTHER";
        switch (type) {
            case REG_SZ:        type_name = "REG_SZ"; break;
            case REG_EXPAND_SZ: type_name = "REG_EXPAND_SZ"; break;
            case REG_DWORD:     type_name = "REG_DWORD"; break;
            case REG_QWORD:     type_name = "REG_QWORD"; break;
            case REG_MULTI_SZ:  type_name = "REG_MULTI_SZ"; break;
            case REG_BINARY:    type_name = "REG_BINARY"; break;
        }
        printf("  🔑 %-28s (%s)\n", valName[0] ? valName : "(Default)", type_name);
        valNameLen = sizeof(valName);
    }
    if (index == 1) printf("  (none)\n");

    RegCloseKey(hKey);
    return true;
}

static void reg_destroy_impl(RegistryManager *self) {
    if (self) free(self);
}

static const IRegistryManager g_reg_vtable = {
    .destroy = reg_destroy_impl,
    .read_value = reg_read_impl,
    .write_value = reg_write_impl,
    .delete_value = reg_delete_impl,
    .delete_key = reg_delete_key_impl,
    .list_keys = reg_list_impl
};

RegistryManager *RegistryManager_Create(void) {
    RegistryManager *obj = (RegistryManager *)malloc(sizeof(RegistryManager));
    if (!obj) return NULL;
    obj->vptr = &g_reg_vtable;
    obj->current_root = HKEY_CURRENT_USER;
    return obj;
}

/* ========================================================================= */
/*                        2. ALIAS MANAGER OBJECT                            */
/* ========================================================================= */

static void alias_set_impl(AliasManager *self, const char *name, const char *replacement) {
    if (!name || !replacement) return;

    char cleaned_val[NTZSH_MAX_INPUT];
    strncpy(cleaned_val, replacement, sizeof(cleaned_val) - 1);
    cleaned_val[sizeof(cleaned_val) - 1] = '\0';
    shell_strip_surrounding_quotes(cleaned_val);

    for (size_t i = 0; i < self->count; i++) {
        if (strcmp(self->entries[i].name, name) == 0) {
            char *r_dup = _strdup(cleaned_val);
            if (!r_dup) return;
            free(self->entries[i].replacement);
            self->entries[i].replacement = r_dup;
            return;
        }
    }
    if (self->count == self->capacity) {
        size_t new_cap = self->capacity ? self->capacity * 2 : 64;
        AliasEntry *grown = (AliasEntry *)realloc(self->entries, new_cap * sizeof(AliasEntry));
        if (!grown) return;
        self->entries = grown;
        self->capacity = new_cap;
    }
    char *n_dup = _strdup(name);
    char *r_dup = _strdup(cleaned_val);
    if (!n_dup || !r_dup) { free(n_dup); free(r_dup); return; }
    self->entries[self->count].name = n_dup;
    self->entries[self->count].replacement = r_dup;
    self->count++;
}

static bool alias_unset_impl(AliasManager *self, const char *name) {
    for (size_t i = 0; i < self->count; i++) {
        if (strcmp(self->entries[i].name, name) == 0) {
            free(self->entries[i].name);
            free(self->entries[i].replacement);
            for (size_t j = i; j < self->count - 1; j++) {
                self->entries[j] = self->entries[j + 1];
            }
            self->count--;
            return true;
        }
    }
    return false;
}

static void alias_unset_all_impl(AliasManager *self) {
    for (size_t i = 0; i < self->count; i++) {
        free(self->entries[i].name);
        free(self->entries[i].replacement);
    }
    self->count = 0;
}

static const char *alias_resolve_impl(AliasManager *self, const char *name) {
    if (!name) return NULL;
    for (size_t i = 0; i < self->count; i++) {
        if (strcmp(self->entries[i].name, name) == 0) {
            return self->entries[i].replacement;
        }
    }
    return NULL;
}

static void alias_print_all_impl(AliasManager *self, bool prefix) {
    for (size_t i = 0; i < self->count; i++) {
        if (prefix) printf("alias %s='%s'\n", self->entries[i].name, self->entries[i].replacement);
        else printf("%s='%s'\n", self->entries[i].name, self->entries[i].replacement);
    }
}

const char *shell_resolve_alias(Shell *self, const char *name) {
    if (!self || !self->alias_mgr) return NULL;
    return alias_resolve_impl(self->alias_mgr, name);
}

static bool alias_print_one_impl(AliasManager *self, const char *name, bool prefix) {
    for (size_t i = 0; i < self->count; i++) {
        if (strcmp(self->entries[i].name, name) == 0) {
            if (prefix) printf("alias %s='%s'\n", self->entries[i].name, self->entries[i].replacement);
            else printf("%s='%s'\n", self->entries[i].name, self->entries[i].replacement);
            return true;
        }
    }
    return false;
}

static void alias_destroy_impl(AliasManager *self) {
    if (!self) return;
    alias_unset_all_impl(self);
    free(self->entries);
    free(self);
}

static const IAliasManager g_alias_vtable = {
    .destroy = alias_destroy_impl,
    .set = alias_set_impl,
    .unset = alias_unset_impl,
    .unset_all = alias_unset_all_impl,
    .resolve = alias_resolve_impl,
    .print_all = alias_print_all_impl,
    .print_one = alias_print_one_impl
};

AliasManager *AliasManager_Create(void) {
    AliasManager *obj = (AliasManager *)malloc(sizeof(AliasManager));
    if (!obj) return NULL;
    obj->vptr = &g_alias_vtable;
    obj->capacity = 64;
    obj->entries = (AliasEntry *)calloc(obj->capacity, sizeof(AliasEntry));
    if (!obj->entries) { free(obj); return NULL; }
    obj->count = 0;
    return obj;
}

/* ========================================================================= */
/*                       3. HISTORY MANAGER OBJECT                           */
/* ========================================================================= */

static bool history_ensure_cap(HistoryManager *self) {
    if (self->count < self->capacity) return true;
    size_t new_cap = self->capacity ? self->capacity * 2 : 256;
    if (new_cap > 16384) new_cap = 16384;
    if (self->count >= new_cap) return false;
    HistoryEntry *grown = (HistoryEntry *)realloc(self->entries, new_cap * sizeof(HistoryEntry));
    if (!grown) return false;
    self->entries = grown;
    self->capacity = new_cap;
    return true;
}

static void history_add_impl(HistoryManager *self, const char *line) {
    if (!line || *line == '\0') return;
    if (self->count > 0 && strcmp(self->entries[self->count - 1].line, line) == 0) {
        return;
    }
    time_t now = time(NULL);

    if (!history_ensure_cap(self) && self->count > 0) {
        free(self->entries[0].line);
        for (size_t i = 1; i < self->count; i++) {
            self->entries[i - 1] = self->entries[i];
        }
        self->count--;
    }
    char *ldup = _strdup(line);
    if (!ldup) return;
    self->entries[self->count].line = ldup;
    self->entries[self->count].timestamp = now;
    self->count++;

    if (self->filepath[0] != '\0') {
        FILE *fp = fopen(self->filepath, "a");
        if (fp) {
            fprintf(fp, ": %lld:0;%s\n", (long long)now, line);
            fclose(fp);
        }
    }
}

static void history_display_impl(HistoryManager *self, int limit, bool reverse, bool timestamps) {
    size_t start = 0;
    if (limit > 0 && (size_t)limit < self->count) {
        start = self->count - (size_t)limit;
    }

    if (reverse) {
        for (size_t i = self->count; i > start; i--) {
            size_t idx = i - 1;
            if (timestamps) {
                struct tm *tm_info = localtime(&self->entries[idx].timestamp);
                char tmbuf[32];
                if (tm_info) strftime(tmbuf, sizeof(tmbuf), "%Y-%m-%d %H:%M:%S", tm_info);
                else strcpy(tmbuf, "1970-01-01 00:00:00");
                printf("  %4zu  %s  %s\n", i, tmbuf, self->entries[idx].line);
            } else {
                printf("  %4zu  %s\n", i, self->entries[idx].line);
            }
        }
    } else {
        for (size_t i = start; i < self->count; i++) {
            if (timestamps) {
                struct tm *tm_info = localtime(&self->entries[i].timestamp);
                char tmbuf[32];
                if (tm_info) strftime(tmbuf, sizeof(tmbuf), "%Y-%m-%d %H:%M:%S", tm_info);
                else strcpy(tmbuf, "1970-01-01 00:00:00");
                printf("  %4zu  %s  %s\n", i + 1, tmbuf, self->entries[i].line);
            } else {
                printf("  %4zu  %s\n", i + 1, self->entries[i].line);
            }
        }
    }
}

static bool history_delete_entry_impl(HistoryManager *self, size_t index) {
    if (index >= self->count) return false;
    free(self->entries[index].line);
    for (size_t i = index; i < self->count - 1; i++) {
        self->entries[i] = self->entries[i + 1];
    }
    self->count--;
    return true;
}

static void history_clear_impl(HistoryManager *self) {
    for (size_t i = 0; i < self->count; i++) {
        free(self->entries[i].line);
    }
    self->count = 0;
    if (self->filepath[0] != '\0') {
        FILE *fp = fopen(self->filepath, "w");
        if (fp) fclose(fp);
    }
}

static void history_load_impl(HistoryManager *self, const char *path) {
    if (!path) return;
    strncpy(self->filepath, path, sizeof(self->filepath) - 1);
    self->filepath[sizeof(self->filepath) - 1] = '\0';

    FILE *fp = fopen(path, "r");
    if (!fp) return;

    char line[NTZSH_MAX_INPUT];
    while (fgets(line, sizeof(line), fp)) {
        line[strcspn(line, "\r\n")] = '\0';
        if (*line == '\0') continue;

        time_t ts = time(NULL);
        char *cmd = line;

        if (line[0] == ':' && line[1] == ' ') {
            char *semi = strchr(line + 2, ';');
            if (semi) {
                ts = (time_t)_strtoi64(line + 2, NULL, 10);
                cmd = semi + 1;
            }
        }

        if (history_ensure_cap(self)) {
            char *ldup = _strdup(cmd);
            if (ldup) {
                self->entries[self->count].line = ldup;
                self->entries[self->count].timestamp = ts;
                self->count++;
            }
        }
    }
    fclose(fp);
}

static void history_destroy_impl(HistoryManager *self) {
    if (!self) return;
    for (size_t i = 0; i < self->count; i++) {
        free(self->entries[i].line);
    }
    free(self->entries);
    free(self);
}

static const IHistoryManager g_history_vtable = {
    .destroy = history_destroy_impl,
    .add = history_add_impl,
    .display = history_display_impl,
    .delete_entry = history_delete_entry_impl,
    .clear = history_clear_impl,
    .load = history_load_impl
};

HistoryManager *HistoryManager_Create(void) {
    HistoryManager *obj = (HistoryManager *)malloc(sizeof(HistoryManager));
    if (!obj) return NULL;
    obj->vptr = &g_history_vtable;
    obj->capacity = 256;
    obj->entries = (HistoryEntry *)calloc(obj->capacity, sizeof(HistoryEntry));
    if (!obj->entries) { free(obj); return NULL; }
    obj->count = 0;
    obj->filepath[0] = '\0';
    return obj;
}
