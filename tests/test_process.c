#ifndef UNICODE
#define UNICODE
#endif
#include "../native/system_jobs.h"
#include <objbase.h>
#include <strsafe.h>
#include <assert.h>
#include <stdio.h>
#include "check.h"
int main(void) {
    GUID id;WCHAR guid[40],temporary[MAX_PATH],path[MAX_PATH];DWORD code=0;
    assert(SUCCEEDED(CoCreateGuid(&id)));assert(StringFromGUID2(&id,guid,40));assert(GetTempPathW(MAX_PATH,temporary));
    assert(SUCCEEDED(StringCchPrintfW(path,MAX_PATH,L"%sSystemRepair-%s.txt",temporary,guid)));
    assert(system_run_command(L"..\\cmd.exe",L"/d /c exit 0",path,NULL,&code)==ERROR_INVALID_PARAMETER);
    assert(system_run_command(L"cmd.exe",L"/d /c echo harmless-fixture & exit 23",path,NULL,&code)==0);
    assert(code==23);
    HANDLE file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);assert(file!=INVALID_HANDLE_VALUE);
    LARGE_INTEGER size;assert(GetFileSizeEx(file,&size) && size.QuadPart>0);CloseHandle(file);
    assert(system_run_command(L"cmd.exe",L"/d /c exit 0",path,NULL,&code)==ERROR_FILE_EXISTS);
    assert(DeleteFileW(path));puts("Absolute system tool launch, original exit code and captured output checks passed; no maintenance command executed");return 0;
}
