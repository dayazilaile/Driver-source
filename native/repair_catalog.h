#ifndef SYSTEM_REPAIR_CATALOG_H
#define SYSTEM_REPAIR_CATALOG_H
#include <stddef.h>
#include <stdint.h>
#include <wchar.h>
#define APP_VERSION L"0.3.5"
#define REGISTRY_GROUP_COUNT 6
#define REGISTRY_TARGET_COUNT 9
#define SYSTEM_TASK_COUNT 8
typedef struct {
    const wchar_t *title, *description;
} RegistryGroup;
typedef struct {
    unsigned group;
    const wchar_t *key, *name;
    const wchar_t *text;
    uint32_t number;
    int is_dword, classes;
} RegistryTarget;
typedef struct {
    const wchar_t *title, *principle, *impact;
    int changes_system;
} SystemTask;
typedef enum { TASK_COMPLETED, TASK_REBOOT, TASK_REVIEW, TASK_FAILED } TaskOutcome;
extern const RegistryGroup registry_groups[REGISTRY_GROUP_COUNT];
extern const RegistryTarget registry_targets[REGISTRY_TARGET_COUNT];
extern const SystemTask system_tasks[SYSTEM_TASK_COUNT];
TaskOutcome system_task_outcome(unsigned task, uint32_t exit_code);
int registry_selection_valid(uint32_t selection);
#endif
