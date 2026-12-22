#ifndef SYSTEM_REPAIR_JOBS_H
#define SYSTEM_REPAIR_JOBS_H
#include <windows.h>
#include "registry_repair.h"
typedef void (*SystemProgress)(const WCHAR *text);
DWORD system_run_command(const WCHAR *tool, const WCHAR *arguments, const WCHAR *log,
                         SystemProgress progress, DWORD *exit_code);
DWORD system_run_task(unsigned task, const WCHAR *folder, RepairCancelled cancelled,
                      SystemProgress progress, TaskOutcome *outcome);
BOOL repair_is_administrator(void);
DWORD repair_new_folder(const WCHAR *root, const WCHAR *prefix, WCHAR *out, size_t chars);
DWORD repair_write_text(const WCHAR *path, const WCHAR *text);
#endif
