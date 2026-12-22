#ifndef UNICODE
#define UNICODE
#endif
#define _UNICODE
#define _WIN32_WINNT 0x0A00
#include "system_jobs.h"
#include <shellapi.h>
#include <shlobj.h>
#include <strsafe.h>
#include <objbase.h>
#include <wchar.h>
BOOL repair_is_administrator(void) {
    SID_IDENTIFIER_AUTHORITY authority=SECURITY_NT_AUTHORITY;
    PSID administrators=NULL; BOOL member=FALSE;
    if (AllocateAndInitializeSid(&authority,2,SECURITY_BUILTIN_DOMAIN_RID,
            DOMAIN_ALIAS_RID_ADMINS,0,0,0,0,0,0,&administrators)) {
        CheckTokenMembership(NULL,administrators,&member); FreeSid(administrators);
    }
    return member;
}
DWORD repair_new_folder(const WCHAR *root, const WCHAR *prefix, WCHAR *out, size_t chars) {
    int result=SHCreateDirectoryExW(NULL,root,NULL);
    if (result!=ERROR_SUCCESS && result!=ERROR_ALREADY_EXISTS) return (DWORD)result;
    GUID id; WCHAR guid[40];
    if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(&id,guid,40)) return ERROR_GEN_FAILURE;
    if (FAILED(StringCchPrintfW(out,chars,L"%s\\%s-%s",root,prefix,guid))) return ERROR_FILENAME_EXCED_RANGE;
    return CreateDirectoryW(out,NULL)?0:GetLastError();
}
DWORD repair_write_text(const WCHAR *path, const WCHAR *text) {
    HANDLE file=CreateFileW(path,GENERIC_WRITE,FILE_SHARE_READ,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if (file==INVALID_HANDLE_VALUE) return GetLastError();
    DWORD bytes=(DWORD)(wcslen(text)*sizeof(WCHAR)),written=0; WORD bom=0xFEFF; DWORD result=0;
    if (!WriteFile(file,&bom,sizeof(bom),&written,NULL) || written!=sizeof(bom) ||
        !WriteFile(file,text,bytes,&written,NULL) || written!=bytes || !FlushFileBuffers(file))
        result=GetLastError()?GetLastError():ERROR_WRITE_FAULT;
    CloseHandle(file); return result;
}
DWORD system_run_command(const WCHAR *name, const WCHAR *arguments, const WCHAR *log,
                         SystemProgress progress, DWORD *exit_code) {
    WCHAR system[MAX_PATH],tool[MAX_PATH],command[2048];
    if (!name || !*name || wcspbrk(name,L"\\/:\" ") || !arguments || !exit_code) return ERROR_INVALID_PARAMETER;
    UINT length=GetSystemDirectoryW(system,MAX_PATH);
    if (!length || length>=MAX_PATH) return ERROR_FILENAME_EXCED_RANGE;
    if (FAILED(StringCchPrintfW(tool,MAX_PATH,L"%s\\%s",system,name)) ||
        FAILED(StringCchPrintfW(command,2048,L"\"%s\" %s",tool,arguments))) return ERROR_FILENAME_EXCED_RANGE;
    SECURITY_ATTRIBUTES security={sizeof(security),NULL,TRUE};
    HANDLE output=CreateFileW(log,GENERIC_WRITE,FILE_SHARE_READ,&security,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if (output==INVALID_HANDLE_VALUE) return GetLastError();
    HANDLE input=CreateFileW(L"NUL",GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,&security,OPEN_EXISTING,0,NULL);
    if (input==INVALID_HANDLE_VALUE) { DWORD error=GetLastError(); CloseHandle(output); return error; }
    STARTUPINFOW startup={.cb=sizeof(startup),.dwFlags=STARTF_USESTDHANDLES,
        .hStdInput=input,.hStdOutput=output,.hStdError=output};
    PROCESS_INFORMATION process={0};
    BOOL started=CreateProcessW(tool,command,NULL,NULL,TRUE,CREATE_NO_WINDOW,NULL,system,&startup,&process);
    DWORD result=started?0:GetLastError();
    CloseHandle(input); CloseHandle(output);
    if (!started) return result;
    CloseHandle(process.hThread);
    ULONGLONG began=GetTickCount64(),last=began;
    for (;;) {
        DWORD wait=WaitForSingleObject(process.hProcess,250);
        if (wait==WAIT_OBJECT_0) break;
        if (wait==WAIT_FAILED) {
            result=GetLastError();
            /* Never abandon an active servicing tool when a wait fails. */
            WaitForSingleObject(process.hProcess,INFINITE); break;
        }
        ULONGLONG now=GetTickCount64();
        if (progress && now-last>=2000) {
            WCHAR text[1024];
            StringCchPrintfW(text,1024,L"%s 正在运行，已等待 %llu 秒。输出：%s",name,
                (unsigned long long)((now-began)/1000),log);
            progress(text); last=now;
        }
    }
    if (!result && !GetExitCodeProcess(process.hProcess,exit_code)) result=GetLastError();
    CloseHandle(process.hProcess); return result;
}
DWORD system_run_task(unsigned task,const WCHAR *folder,RepairCancelled cancelled,
                      SystemProgress progress,TaskOutcome *outcome) {
    if (task>=SYSTEM_TASK_COUNT || !folder || !outcome) return ERROR_INVALID_PARAMETER;
    *outcome=TASK_FAILED;
    WCHAR first[1024],summary_path[MAX_PATH],summary[2048];
    if (FAILED(StringCchPrintfW(first,1024,L"%s\r\n\r\n原理：%s\r\n影响：%s\r\n\r\n系统工具输出分别保存在此目录。中止仅停止后续步骤，不强制终止系统维护。\r\n",
            system_tasks[task].title,system_tasks[task].principle,system_tasks[task].impact)) ||
        FAILED(StringCchPrintfW(summary_path,MAX_PATH,L"%s\\说明.txt",folder))) return ERROR_FILENAME_EXCED_RANGE;
    DWORD result=repair_write_text(summary_path,first); if (result) return result;
    const WCHAR *tool=L"dism.exe", *arguments=L"/Online /Cleanup-Image /CheckHealth /English";
    WCHAR disk_arguments[64];
    if (task==1) { tool=L"sfc.exe"; arguments=L"/verifyonly"; }
    if (task==2) arguments=L"/Online /Cleanup-Image /RestoreHealth /NoRestart /English";
    if (task==3) { tool=L"ipconfig.exe"; arguments=L"/flushdns"; }
    if (task==4) { tool=L"netsh.exe"; arguments=L"winsock reset"; }
    if (task==5) {
        WCHAR system[MAX_PATH],volume[4],filesystem[32];
        UINT length=GetWindowsDirectoryW(system,MAX_PATH);
        if (!length || length>=MAX_PATH || system[1]!=L':') return ERROR_NOT_SUPPORTED;
        volume[0]=system[0];volume[1]=L':';volume[2]=L'\\';volume[3]=0;
        if (!GetVolumeInformationW(volume,NULL,0,NULL,NULL,NULL,filesystem,32)) return GetLastError();
        if (_wcsicmp(filesystem,L"NTFS")) return ERROR_NOT_SUPPORTED;
        tool=L"chkdsk.exe";
        StringCchPrintfW(disk_arguments,64,L"%c: /scan",system[0]); arguments=disk_arguments;
    }
    if (task==6) { tool=L"ipconfig.exe"; arguments=L"/all"; }
    if (task==7) arguments=L"/Online /Cleanup-Image /ScanHealth /English";
    unsigned steps=task==2?2u:task==4?3u:1u;
    DWORD code=0;
    for (unsigned step=0;step<steps;++step) {
        if (cancelled && cancelled()) { result=ERROR_CANCELLED;break; }
        if (task==4) {
            tool=step==0?L"ipconfig.exe":L"netsh.exe";
            arguments=step==0?L"/all":step==1?L"winsock show catalog":L"winsock reset";
        }
        if (task==2 && step==1) { tool=L"sfc.exe";arguments=L"/scannow"; }
        WCHAR log[MAX_PATH],message[1024];
        if (FAILED(StringCchPrintfW(log,MAX_PATH,L"%s\\%u-%s.txt",folder,step+1,tool))) { result=ERROR_FILENAME_EXCED_RANGE;break; }
        StringCchPrintfW(message,1024,L"第 %u/%u 步：%s %s；详细输出写入本机日志。",step+1,steps,tool,arguments);
        if (progress) progress(message);
        result=system_run_command(tool,arguments,log,progress,&code);
        if (result) break;
        *outcome=system_task_outcome(task==4 && step<2?6u:task,code);
        if (*outcome!=TASK_COMPLETED) break;
    }
    StringCchPrintfW(summary,2048,L"系统调用结果：%lu (0x%08lX)\r\n最近工具退出码：%lu (0x%08lX)\r\n结果分类：%s\r\n\r\n退出码为 0 只表示命令执行结束，是否发现或修复损坏须查看对应工具输出。\r\nDISM 完整日志：Windows\\Logs\\DISM\\dism.log\r\nSFC 完整日志：Windows\\Logs\\CBS\\CBS.log\r\n当前账户注册表备份只能还原本工具的注册表修改，不能撤销 DISM、SFC、网络重置或磁盘维护。\r\n",
        (unsigned long)result,(unsigned long)result,(unsigned long)code,(unsigned long)code,
        result?L"未完成":*outcome==TASK_REBOOT?L"要求重启":*outcome==TASK_REVIEW?L"需要查看报告":*outcome==TASK_FAILED?L"工具返回失败":L"命令执行完成，详情见报告");
    if (FAILED(StringCchPrintfW(summary_path,MAX_PATH,L"%s\\结果.txt",folder))) return ERROR_FILENAME_EXCED_RANGE;
    DWORD saved=repair_write_text(summary_path,summary);
    if (result) return result;
    if (saved) return saved;
    return *outcome==TASK_FAILED?(code?code:ERROR_GEN_FAILURE):0;
}
