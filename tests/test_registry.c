#ifndef UNICODE
#define UNICODE
#endif
#define _UNICODE
#include "../native/registry_repair.h"
#include <objbase.h>
#include <strsafe.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
static int cancel_calls;
static BOOL cancel_after_first(void) { return ++cancel_calls>1; }
static void set_value(HKEY root,const WCHAR *path,const WCHAR *name,DWORD type,const void *data,DWORD size) {
    HKEY key;assert(RegCreateKeyExW(root,path,0,NULL,0,KEY_ALL_ACCESS,NULL,&key,NULL)==0);
    assert(RegSetValueExW(key,name,0,type,data,size)==0);RegCloseKey(key);
}
static void assert_value(HKEY root,const WCHAR *path,const WCHAR *name,DWORD type,const void *data,DWORD size) {
    HKEY key;BYTE buffer[4096];DWORD got=sizeof(buffer),actual;
    assert(RegOpenKeyExW(root,path,0,KEY_READ,&key)==0);
    assert(RegQueryValueExW(key,name,NULL,&actual,buffer,&got)==0);RegCloseKey(key);
    assert(actual==type && got==size && !memcmp(buffer,data,size));
}
static void assert_absent(HKEY root,const WCHAR *path,const WCHAR *name) {
    HKEY key;LONG result=RegOpenKeyExW(root,path,0,KEY_READ,&key);
    if (result==ERROR_FILE_NOT_FOUND) return;
    assert(result==0);result=RegQueryValueExW(key,name,NULL,NULL,NULL,NULL);RegCloseKey(key);
    assert(result==ERROR_FILE_NOT_FOUND);
}
#include "check.h"
int main(void) {
    GUID id;WCHAR guid[40],path[256],temporary[MAX_PATH],backup[MAX_PATH],second[MAX_PATH],cancel_path[MAX_PATH],bad[MAX_PATH];
    assert(SUCCEEDED(CoCreateGuid(&id)));assert(StringFromGUID2(&id,guid,40));
    assert(SUCCEEDED(StringCchPrintfW(path,256,L"Software\\SystemRepairTests\\%s",guid)));
    HKEY root;assert(RegCreateKeyExW(HKEY_CURRENT_USER,path,0,NULL,0,KEY_ALL_ACCESS,NULL,&root,NULL)==0);
    assert(GetTempPathW(MAX_PATH,temporary));
    assert(SUCCEEDED(StringCchPrintfW(backup,MAX_PATH,L"%srepair-%s.srb",temporary,guid)));
    assert(SUCCEEDED(StringCchPrintfW(second,MAX_PATH,L"%srepair-second-%s.srb",temporary,guid)));
    assert(SUCCEEDED(StringCchPrintfW(cancel_path,MAX_PATH,L"%srepair-cancel-%s.srb",temporary,guid)));
    assert(SUCCEEDED(StringCchPrintfW(bad,MAX_PATH,L"%srepair-missing-%s\\file.srb",temporary,guid)));
    BYTE original[]={0,0xFF,0x34,0x12,0,0xA5};
    set_value(root,registry_targets[0].key,L"",REG_BINARY,original,sizeof(original));
    RegistryCheck checks[REGISTRY_GROUP_COUNT];registry_inspect(root,FALSE,checks);
    assert(checks[0].different==2);
    assert(registry_apply(root,0,backup,NULL)==ERROR_INVALID_PARAMETER);
    assert(registry_apply(root,1,bad,NULL)!=0);
    assert_value(root,registry_targets[0].key,L"",REG_BINARY,original,sizeof(original));
    assert(registry_apply(root,1,backup,NULL)==0);
    assert_value(root,registry_targets[0].key,L"",REG_SZ,L"exefile",sizeof(L"exefile"));
    assert_value(root,registry_targets[1].key,L"",REG_SZ,L"\"%1\" %*",sizeof(L"\"%1\" %*"));
    registry_inspect(root,FALSE,checks);assert(checks[0].standard==2);
    /* Never overwrite an existing backup. */
    assert(registry_apply(root,1,backup,NULL)==ERROR_FILE_EXISTS);
    assert(registry_restore(root,backup)==0);
    assert_value(root,registry_targets[0].key,L"",REG_BINARY,original,sizeof(original));
    assert_absent(root,registry_targets[1].key,L"");
    /* Preserve exact missing-value state and optional preference values. */
    DWORD preference=1;
    set_value(root,registry_targets[8].key,registry_targets[8].name,REG_DWORD,&preference,sizeof(preference));
    assert(registry_apply(root,(1u<<3)|(1u<<5),second,NULL)==0);
    DWORD zero=0;assert_value(root,registry_targets[8].key,registry_targets[8].name,REG_DWORD,&zero,sizeof(zero));
    set_value(root,registry_targets[8].key,registry_targets[8].name,REG_SZ,L"changed later",sizeof(L"changed later"));
    assert(registry_restore(root,second)==ERROR_REVISION_MISMATCH);
    assert_value(root,registry_targets[6].key,registry_targets[6].name,REG_DWORD,&zero,sizeof(zero));
    set_value(root,registry_targets[8].key,registry_targets[8].name,REG_DWORD,&zero,sizeof(zero));
    assert(registry_restore(root,second)==0);
    assert_value(root,registry_targets[8].key,registry_targets[8].name,REG_DWORD,&preference,sizeof(preference));
    assert_absent(root,registry_targets[6].key,registry_targets[6].name);
    /* Cancellation after the first write rolls that value back. */
    cancel_calls=0;assert(registry_apply(root,1,cancel_path,cancel_after_first)==ERROR_CANCELLED);
    assert_value(root,registry_targets[0].key,L"",REG_BINARY,original,sizeof(original));
    assert_absent(root,registry_targets[1].key,L"");
    HANDLE file=CreateFileW(backup,GENERIC_WRITE,0,NULL,OPEN_EXISTING,0,NULL);assert(file!=INVALID_HANDLE_VALUE);
    DWORD written;assert(WriteFile(file,"!",1,&written,NULL) && written==1);CloseHandle(file);
    assert(registry_restore(root,backup)==ERROR_INVALID_DATA);
    assert_value(root,registry_targets[0].key,L"",REG_BINARY,original,sizeof(original));
    /* Invalid oversized values must stop before writing any backup or target. */
    BYTE oversized[5000]={0};set_value(root,registry_targets[0].key,L"",REG_BINARY,oversized,sizeof(oversized));
    assert(registry_apply(root,1,bad,NULL)==ERROR_MORE_DATA);
    RegCloseKey(root);assert(RegDeleteTreeW(HKEY_CURRENT_USER,path)==0);
    assert(DeleteFileW(backup));assert(DeleteFileW(second));assert(DeleteFileW(cancel_path));
    puts("Isolated registry backup, exact restore, conflict, cancellation and malformed-file checks passed; no live associations changed");return 0;
}
