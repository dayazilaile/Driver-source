#ifndef SYSTEM_REGISTRY_REPAIR_H
#define SYSTEM_REGISTRY_REPAIR_H
#include <windows.h>
#include "repair_catalog.h"
#define REPAIR_ERROR_ROLLBACK_INCOMPLETE ((DWORD)0x20000001u)
typedef BOOL (*RepairCancelled)(void);
typedef struct { unsigned standard, different, unavailable; } RegistryCheck;
/* user_root is HKCU in production, an isolated temporary HKCU subkey in tests. */
void registry_inspect(HKEY user_root, BOOL merged_classes, RegistryCheck checks[REGISTRY_GROUP_COUNT]);
DWORD registry_apply(HKEY user_root, uint32_t groups, const WCHAR *backup_path, RepairCancelled cancelled);
DWORD registry_restore(HKEY user_root, const WCHAR *backup_path);
#endif
