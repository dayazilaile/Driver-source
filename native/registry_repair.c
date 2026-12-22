#include "registry_repair.h"
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include <sddl.h>
#define VALUE_LIMIT 4096
typedef struct {
    DWORD id, key_present, present, type, bytes;
    BYTE data[VALUE_LIMIT];
} SavedValue;
typedef struct {
    BYTE magic[8];
    DWORD schema, count, groups;
    WCHAR account_sid[192];
    SavedValue values[REGISTRY_TARGET_COUNT];
    DWORD checksum;
} Snapshot;
static DWORD account_sid(WCHAR *out, size_t chars) {
    HANDLE token; BYTE buffer[1024]; DWORD bytes=0;
    if (!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token)) return GetLastError();
    BOOL ok=GetTokenInformation(token,TokenUser,buffer,sizeof(buffer),&bytes);
    DWORD result=ok?0:GetLastError();CloseHandle(token);
    if (result) return result;
    WCHAR *text=NULL;
    if (!ConvertSidToStringSidW(((TOKEN_USER *)buffer)->User.Sid,&text)) return GetLastError();
    size_t length=wcslen(text);
    if (length>=chars) result=ERROR_INSUFFICIENT_BUFFER;
    else memcpy(out,text,(length+1)*sizeof(WCHAR));
    LocalFree(text);return result;
}
static DWORD checksum(const BYTE *data, size_t bytes) {
    DWORD result = 2166136261u;
    for (size_t i = 0; i < bytes; ++i) result = (result ^ data[i]) * 16777619u;
    return result;
}
static DWORD read_value(HKEY root, const WCHAR *key, const WCHAR *name, SavedValue *out) {
    HKEY opened;
    DWORD result = (DWORD)RegOpenKeyExW(root,key,0,KEY_QUERY_VALUE,&opened);
    if (result == ERROR_FILE_NOT_FOUND) return ERROR_SUCCESS;
    if (result) return result;
    out->key_present = 1;
    out->bytes = sizeof(out->data);
    result = (DWORD)RegQueryValueExW(opened,name,NULL,&out->type,out->data,&out->bytes);
    RegCloseKey(opened);
    if (result == ERROR_FILE_NOT_FOUND) { out->type=0; out->bytes=0; return ERROR_SUCCESS; }
    if (!result) out->present = 1;
    return result;
}
static void desired_value(unsigned id, SavedValue *out) {
    const RegistryTarget *target = &registry_targets[id];
    ZeroMemory(out,sizeof(*out)); out->id=id; out->present=1; out->key_present=1;
    out->type = target->is_dword ? REG_DWORD : REG_SZ;
    if (target->is_dword) { out->bytes=sizeof(DWORD); memcpy(out->data,&target->number,sizeof(DWORD)); }
    else { out->bytes=(DWORD)((wcslen(target->text)+1)*sizeof(WCHAR)); memcpy(out->data,target->text,out->bytes); }
}
static BOOL value_equal(const SavedValue *a, const SavedValue *b) {
    if (a->present != b->present) return FALSE;
    return !a->present || (a->type == b->type && a->bytes == b->bytes && !memcmp(a->data,b->data,a->bytes));
}
static DWORD current(HKEY root, unsigned id, SavedValue *value) {
    ZeroMemory(value,sizeof(*value)); value->id=id;
    return read_value(root,registry_targets[id].key,registry_targets[id].name,value);
}
static DWORD write_value(HKEY root, const SavedValue *value) {
    const RegistryTarget *target = &registry_targets[value->id]; HKEY key;
    DWORD result=(DWORD)RegOpenKeyExW(root,target->key,0,KEY_SET_VALUE|KEY_QUERY_VALUE,&key);
    if (result == ERROR_FILE_NOT_FOUND && !value->present) return ERROR_SUCCESS;
    if (result == ERROR_FILE_NOT_FOUND) result=(DWORD)RegCreateKeyExW(root,target->key,0,NULL,0,KEY_SET_VALUE|KEY_QUERY_VALUE,NULL,&key,NULL);
    if (result) return result;
    if (value->present) result=(DWORD)RegSetValueExW(key,target->name,0,value->type,value->data,value->bytes);
    else { result=(DWORD)RegDeleteValueW(key,target->name); if (result == ERROR_FILE_NOT_FOUND) result=0; }
    RegCloseKey(key);
    if (!result && !value->key_present) {
        DWORD subkeys=0, values=0;
        if (RegOpenKeyExW(root,target->key,0,KEY_QUERY_VALUE|KEY_ENUMERATE_SUB_KEYS,&key)==ERROR_SUCCESS) {
            LONG query=RegQueryInfoKeyW(key,NULL,NULL,NULL,&subkeys,NULL,NULL,&values,NULL,NULL,NULL,NULL);
            RegCloseKey(key);
            if (query==ERROR_SUCCESS && !subkeys && !values) (void)RegDeleteKeyW(root,target->key);
        }
    }
    return result;
}
void registry_inspect(HKEY root, BOOL merged, RegistryCheck checks[REGISTRY_GROUP_COUNT]) {
    ZeroMemory(checks,sizeof(RegistryCheck)*REGISTRY_GROUP_COUNT);
    for (unsigned id=0; id<REGISTRY_TARGET_COUNT; ++id) {
        const RegistryTarget *target=&registry_targets[id]; SavedValue have={0}, wanted;
        DWORD result;
        if (merged && target->classes) result=read_value(HKEY_CLASSES_ROOT,target->key+wcslen(L"Software\\Classes\\"),target->name,&have);
        else result=current(root,id,&have);
        desired_value(id,&wanted);
        RegistryCheck *check=&checks[target->group];
        if (result) ++check->unavailable;
        else if (value_equal(&have,&wanted)) ++check->standard;
        else ++check->different;
    }
}
static DWORD save_snapshot(const WCHAR *path, Snapshot *snapshot) {
    snapshot->checksum=checksum((const BYTE *)snapshot,offsetof(Snapshot,checksum));
    HANDLE file=CreateFileW(path,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if (file==INVALID_HANDLE_VALUE) return GetLastError();
    DWORD written=0, result=ERROR_SUCCESS;
    if (!WriteFile(file,snapshot,sizeof(*snapshot),&written,NULL) || written!=sizeof(*snapshot) || !FlushFileBuffers(file)) result=GetLastError()?GetLastError():ERROR_WRITE_FAULT;
    CloseHandle(file);
    if (result) DeleteFileW(path);
    return result;
}
static DWORD load_snapshot(const WCHAR *path, Snapshot *snapshot) {
    HANDLE file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    if (file==INVALID_HANDLE_VALUE) return GetLastError();
    DWORD got=0; LARGE_INTEGER length; DWORD result=0;
    if (!GetFileSizeEx(file,&length) || length.QuadPart!=(LONGLONG)sizeof(*snapshot) ||
        !ReadFile(file,snapshot,sizeof(*snapshot),&got,NULL) || got!=sizeof(*snapshot)) result=ERROR_INVALID_DATA;
    CloseHandle(file);
    if (result) return result;
    if (memcmp(snapshot->magic,"SYSRPR1",8) || snapshot->schema!=1 ||
        !registry_selection_valid(snapshot->groups) || !snapshot->count || snapshot->count>REGISTRY_TARGET_COUNT ||
        snapshot->checksum!=checksum((const BYTE *)snapshot,offsetof(Snapshot,checksum))) return ERROR_INVALID_DATA;
    WCHAR sid[192];
    result=account_sid(sid,192);if (result) return result;
    if (!wmemchr(snapshot->account_sid,0,192) || wcscmp(snapshot->account_sid,sid)) return ERROR_ACCESS_DENIED;
    uint32_t seen=0;
    for (DWORD i=0; i<snapshot->count; ++i) {
        const SavedValue *v=&snapshot->values[i];
        if (v->id>=REGISTRY_TARGET_COUNT || v->present>1 || v->key_present>1 ||
            (v->present && !v->key_present) || v->bytes>VALUE_LIMIT ||
            (!v->present && v->bytes) || (seen & (1u<<v->id)) ||
            !(snapshot->groups & (1u<<registry_targets[v->id].group))) return ERROR_INVALID_DATA;
        seen |= 1u<<v->id;
    }
    for (unsigned id=0; id<REGISTRY_TARGET_COUNT; ++id)
        if (!!(snapshot->groups & (1u<<registry_targets[id].group)) != !!(seen & (1u<<id))) return ERROR_INVALID_DATA;
    return ERROR_SUCCESS;
}
static DWORD restore_values(HKEY root, const Snapshot *snapshot, DWORD count) {
    /* Preflight every target before the first write; avoid replacing later user changes. */
    for (DWORD i=0; i<count; ++i) {
        const SavedValue *old=&snapshot->values[i]; SavedValue have, wanted;
        DWORD result=current(root,old->id,&have); if (result) return result;
        desired_value(old->id,&wanted);
        if (!value_equal(&have,old) && !value_equal(&have,&wanted)) return ERROR_REVISION_MISMATCH;
    }
    DWORD outcome=0;
    for (DWORD i=count; i>0; --i) {
        const SavedValue *old=&snapshot->values[i-1]; SavedValue have, wanted;
        DWORD result=current(root,old->id,&have);
        desired_value(old->id,&wanted);
        if (!result && !value_equal(&have,old) && !value_equal(&have,&wanted)) result=ERROR_REVISION_MISMATCH;
        if (!result) result=write_value(root,old);
        if (result && !outcome) outcome=result;
    }
    return outcome;
}
DWORD registry_apply(HKEY root, uint32_t groups, const WCHAR *path, RepairCancelled cancelled) {
    if (!registry_selection_valid(groups) || !path || !*path) return ERROR_INVALID_PARAMETER;
    Snapshot *snapshot=calloc(1,sizeof(*snapshot)); if (!snapshot) return ERROR_NOT_ENOUGH_MEMORY;
    memcpy(snapshot->magic,"SYSRPR1",8); snapshot->schema=1; snapshot->groups=groups;
    DWORD result=account_sid(snapshot->account_sid,192), applied=0;
    if (result) goto done;
    for (unsigned id=0; id<REGISTRY_TARGET_COUNT; ++id) if (groups & (1u<<registry_targets[id].group)) {
        result=current(root,id,&snapshot->values[snapshot->count]);
        if (result) goto done;
        ++snapshot->count;
    }
    /* A durable, fully written backup is mandatory before creating or changing a value. */
    result=save_snapshot(path,snapshot); if (result) goto done;
    for (DWORD i=0; i<snapshot->count; ++i) {
        if (cancelled && cancelled()) { result=ERROR_CANCELLED; break; }
        SavedValue have,wanted; const SavedValue *old=&snapshot->values[i];
        result=current(root,old->id,&have); if (result) break;
        if (!value_equal(&have,old)) { result=ERROR_REVISION_MISMATCH; break; }
        desired_value(old->id,&wanted); result=write_value(root,&wanted);
        if (result) break;
        ++applied;
    }
    if (result && applied) {
        DWORD rollback=restore_values(root,snapshot,applied);
        if (rollback) result=REPAIR_ERROR_ROLLBACK_INCOMPLETE;
    }
done:
    free(snapshot); return result;
}
DWORD registry_restore(HKEY root, const WCHAR *path) {
    Snapshot *snapshot=calloc(1,sizeof(*snapshot)); if (!snapshot) return ERROR_NOT_ENOUGH_MEMORY;
    DWORD result=load_snapshot(path,snapshot);
    if (!result) result=restore_values(root,snapshot,snapshot->count);
    free(snapshot); return result;
}
