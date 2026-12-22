#ifndef UNICODE
#define UNICODE
#endif
#define _UNICODE
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <strsafe.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "registry_repair.h"
#include "system_jobs.h"
#define ID_TAB 100
#define ID_SCAN 101
#define ID_APPLY 102
#define ID_RESTORE 103
#define ID_RUN 104
#define ID_STOP 105
#define ID_LOGS 106
#define ID_DEFAULTS 107
#define ID_PROTECTION 108
#define WM_NOTE (WM_APP+1)
#define WM_FINISH (WM_APP+2)
#define WM_FOLDER (WM_APP+3)
#define JOB_REGISTRY 1
#define JOB_RESTORE 2
#define JOB_SYSTEM 3
static HWND main_window,tabs,registry_list,system_list,description,status,progress;
static HWND scan_button,apply_button,restore_button,run_button,stop_button,logs_button,defaults_button,protection_button;
static HFONT font;
static BOOL busy,close_requested;
static HANDLE worker;
static volatile LONG cancelled;
static WCHAR app_root[MAX_PATH],backup_root[MAX_PATH],log_root[MAX_PATH],last_folder[MAX_PATH];
typedef struct { int kind; uint32_t groups; unsigned task; WCHAR backup[MAX_PATH]; } Job;
typedef struct { int kind; DWORD error; TaskOutcome outcome; WCHAR folder[MAX_PATH]; } Finished;
static BOOL is_cancelled(void) { return InterlockedCompareExchange(&cancelled,0,0)!=0; }
static void post_text(UINT message,const WCHAR *text) {
    size_t bytes=(wcslen(text)+1)*sizeof(WCHAR);
    WCHAR *copy=malloc(bytes);
    if (copy) { memcpy(copy,text,bytes); if (!PostMessageW(main_window,message,0,(LPARAM)copy)) free(copy); }
}
static void note(const WCHAR *text) { post_text(WM_NOTE,text); }
static void error_text(DWORD error,WCHAR *out,size_t chars) {
    WCHAR detail[512]=L"";
    FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM|FORMAT_MESSAGE_IGNORE_INSERTS,NULL,error,0,detail,512,NULL);
    StringCchPrintfW(out,chars,L"%lu (0x%08lX) %s",(unsigned long)error,(unsigned long)error,detail);
}
static void inspect_registry(void) {
    RegistryCheck checks[REGISTRY_GROUP_COUNT];
    registry_inspect(HKEY_CURRENT_USER,TRUE,checks);
    for (int i=0;i<REGISTRY_GROUP_COUNT;++i) {
        WCHAR text[128];
        if (checks[i].unavailable) StringCchPrintfW(text,128,L"%u 项无法读取，需核对",checks[i].unavailable);
        else if (checks[i].different) StringCchPrintfW(text,128,L"%u 个值与目标不同，需核对",checks[i].different);
        else StringCchCopyW(text,128,L"符合此项标准值");
        ListView_SetItemText(registry_list,i,1,text);
    }
}
static void show_description(void) {
    WCHAR text[4096]=L"请选择一项查看具体操作。检测到差异不代表系统损坏；自定义设置也会产生差异。";
    BOOL registry=TabCtrl_GetCurSel(tabs)==0;
    int selected=ListView_GetNextItem(registry?registry_list:system_list,-1,LVNI_SELECTED);
    if (registry && selected>=0 && selected<REGISTRY_GROUP_COUNT) {
        StringCchPrintfW(text,4096,L"%s\r\n\r\n仅修改当前运行账户的以下值；先保存 .srb 备份，恢复会检查后续修改冲突：\r\n",registry_groups[selected].description);
        for (unsigned i=0;i<REGISTRY_TARGET_COUNT;++i) if (registry_targets[i].group==(unsigned)selected) {
            WCHAR line[768]; const RegistryTarget *target=&registry_targets[i];
            if (target->is_dword) StringCchPrintfW(line,768,L"HKCU\\%s | %s → DWORD %lu\r\n",target->key,target->name,(unsigned long)target->number);
            else StringCchPrintfW(line,768,L"HKCU\\%s | %s → %s\r\n",target->key,target->name[0]?target->name:L"(默认)",target->text[0]?target->text:L"(空字符串)");
            StringCchCatW(text,4096,line);
        }
    } else if (!registry && selected>=0 && selected<SYSTEM_TASK_COUNT) {
        StringCchPrintfW(text,4096,L"%s\r\n\r\n实现：%s\r\n影响：%s\r\n\r\n系统维护不支持注册表备份撤销。请先按需创建系统还原点或系统备份。输出与退出码保存到本机日志。",
            system_tasks[selected].title,system_tasks[selected].principle,system_tasks[selected].impact);
    }
    SetWindowTextW(description,text);
}
static void show_tab(void) {
    BOOL registry=TabCtrl_GetCurSel(tabs)==0;
    ShowWindow(registry_list,registry?SW_SHOW:SW_HIDE);ShowWindow(system_list,registry?SW_HIDE:SW_SHOW);
    ShowWindow(scan_button,registry?SW_SHOW:SW_HIDE);ShowWindow(apply_button,registry?SW_SHOW:SW_HIDE);
    ShowWindow(restore_button,registry?SW_SHOW:SW_HIDE);ShowWindow(run_button,registry?SW_HIDE:SW_SHOW);
    show_description();
}
static void set_busy(BOOL value) {
    busy=value;
    HWND controls[]={registry_list,system_list,scan_button,apply_button,restore_button,run_button,defaults_button,protection_button};
    for (size_t i=0;i<sizeof(controls)/sizeof(controls[0]);++i) EnableWindow(controls[i],!value);
    EnableWindow(stop_button,value);
    SendMessageW(progress,PBM_SETMARQUEE,(WPARAM)value,80);
}
static DWORD WINAPI worker_main(void *parameter) {
    Job *job=parameter; Finished *done=calloc(1,sizeof(*done));
    if (!done) { PostMessageW(main_window,WM_FINISH,ERROR_NOT_ENOUGH_MEMORY,0);free(job);return 0; }
    done->kind=job->kind;
    HRESULT initialized=CoInitializeEx(NULL,COINIT_MULTITHREADED);
    if (job->kind==JOB_REGISTRY) {
        done->error=repair_new_folder(backup_root,L"Registry",done->folder,MAX_PATH);
        if (!done->error) post_text(WM_FOLDER,done->folder);
        WCHAR backup[MAX_PATH];
        if (!done->error && FAILED(StringCchPrintfW(backup,MAX_PATH,L"%s\\registry.srb",done->folder))) done->error=ERROR_FILENAME_EXCED_RANGE;
        if (!done->error) {
            note(L"正在读取原值并持久保存备份。备份写入失败时不修改注册表。");
            done->error=registry_apply(HKEY_CURRENT_USER,job->groups,backup,is_cancelled);
        }
    } else if (job->kind==JOB_RESTORE) {
        done->error=repair_new_folder(log_root,L"RegistryRestore",done->folder,MAX_PATH);
        if (!done->error) post_text(WM_FOLDER,done->folder);
        if (!done->error) { note(L"正在验证备份格式和当前值，检查恢复冲突…");done->error=registry_restore(HKEY_CURRENT_USER,job->backup); }
    } else {
        done->error=repair_new_folder(log_root,L"System",done->folder,MAX_PATH);
        if (!done->error) post_text(WM_FOLDER,done->folder);
        if (!done->error) done->error=system_run_task(job->task,done->folder,is_cancelled,note,&done->outcome);
    }
    if (done->folder[0] && job->kind==JOB_SYSTEM && done->error) {
        WCHAR log[MAX_PATH],text[2048],detail[768];error_text(done->error,detail,768);
        StringCchPrintfW(text,2048,L"系统操作：%s\r\n结果：%s\r\n部分前置检查失败时，维护命令尚未启动；以此目录的步骤输出为准。\r\n",system_tasks[job->task].title,detail);
        if (SUCCEEDED(StringCchPrintfW(log,MAX_PATH,L"%s\\应用错误.txt",done->folder))) (void)repair_write_text(log,text);
    }
    if (done->folder[0] && job->kind!=JOB_SYSTEM) {
        WCHAR log[MAX_PATH],text[2048],detail[768];error_text(done->error,detail,768);
        StringCchPrintfW(text,2048,L"系统修复工具 " APP_VERSION L"\r\n操作：%s\r\n注册表组位图：0x%08lX\r\n结果：%s\r\n备份原值按类型和字节保存，恢复仅涉及内置目标。\r\n不会恢复到备份后的其他用户修改；中间空父键可能保留。\r\n%s\r\n",
            job->kind==JOB_REGISTRY?L"备份后修复当前账户注册表":L"恢复注册表备份",(unsigned long)job->groups,detail,
            done->error==REPAIR_ERROR_ROLLBACK_INCOMPLETE?L"回退未完整完成，请保留备份与日志，核对当前值后再恢复。":L"此备份只覆盖本工具的注册表值，不代表整个系统备份。");
        if (SUCCEEDED(StringCchPrintfW(log,MAX_PATH,L"%s\\结果.txt",done->folder))) {
            DWORD written=repair_write_text(log,text);
            if (written && !done->error) done->error=written;
        }
    }
    if (SUCCEEDED(initialized)) CoUninitialize();
    if (!PostMessageW(main_window,WM_FINISH,0,(LPARAM)done)) free(done);
    free(job);return 0;
}
static void begin_job(Job *job) {
    if (busy) { free(job);return; }
    InterlockedExchange(&cancelled,0);set_busy(TRUE);
    SetWindowTextW(status,L"正在准备操作；输出和结果保存在软件目录的日志或备份文件夹。");
    worker=CreateThread(NULL,0,worker_main,job,0,NULL);
    if (!worker) { free(job);set_busy(FALSE);MessageBoxW(main_window,L"无法启动后台线程。",L"启动失败",MB_OK|MB_ICONERROR); }
}
static void apply_registry(void) {
    Job *job=calloc(1,sizeof(*job)); if (!job) return;
    job->kind=JOB_REGISTRY;
    for (int i=0;i<REGISTRY_GROUP_COUNT;++i) if (ListView_GetCheckState(registry_list,i)) job->groups |= 1u<<i;
    if (!job->groups) { free(job);MessageBoxW(main_window,L"请勾选需要恢复标准值的具体项目。不会自动全选或扫描清理整个注册表。",L"选择修复项",MB_OK);return; }
    WCHAR message[4096]=L"将修改当前运行账户的以下注册表项目：\r\n\r\n";
    for (int i=0;i<REGISTRY_GROUP_COUNT;++i) if (job->groups & (1u<<i)) { StringCchCatW(message,4096,registry_groups[i].title);StringCchCatW(message,4096,L"\r\n"); }
    StringCchCatW(message,4096,L"\r\n自定义值将被替换。先自动备份原值，备份失败不执行修改。部分设置需重新登录后生效。继续？");
    if (MessageBoxW(main_window,message,L"确认注册表修改",MB_YESNO|MB_ICONQUESTION)!=IDYES) { free(job);return; }
    begin_job(job);
}
static void restore_registry(void) {
    Job *job=calloc(1,sizeof(*job)); if (!job) return;
    job->kind=JOB_RESTORE;
    OPENFILENAMEW picker={.lStructSize=sizeof(picker),.hwndOwner=main_window,
        .lpstrFilter=L"系统修复工具备份 (*.srb)\0*.srb\0\0",.lpstrFile=job->backup,
        .nMaxFile=MAX_PATH,.lpstrInitialDir=backup_root,.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR};
    if (!GetOpenFileNameW(&picker)) { free(job);return; }
    if (MessageBoxW(main_window,L"将恢复该备份记录的原始值及类型。恢复前检查当前值是否已被其他操作改变；有冲突则拒绝自动覆盖。只选择你自己保存的备份。继续？",L"恢复注册表备份",MB_YESNO|MB_ICONQUESTION)!=IDYES) { free(job);return; }
    begin_job(job);
}
static void run_system(void) {
    int selected=ListView_GetNextItem(system_list,-1,LVNI_SELECTED);
    if (selected<0 || selected>=SYSTEM_TASK_COUNT) { MessageBoxW(main_window,L"请选择一个系统检查或修复项目。",L"选择功能",MB_OK);return; }
    if (!repair_is_administrator()) { MessageBoxW(main_window,L"系统维护需要管理员权限。请以管理员身份运行本工具。",L"权限不足",MB_OK);return; }
    WCHAR message[2048];
    StringCchPrintfW(message,2048,L"%s\r\n\r\n%s\r\n\r\n注册表备份不能撤销此系统操作。可先打开系统保护创建还原点。操作日志保存在本机；停止按钮只停止后续步骤，不强制终止当前系统维护。继续？",system_tasks[selected].title,system_tasks[selected].impact);
    if (MessageBoxW(main_window,message,L"确认系统操作",MB_YESNO|MB_ICONQUESTION)!=IDYES) return;
    Job *job=calloc(1,sizeof(*job));if (!job) return;
    job->kind=JOB_SYSTEM;job->task=(unsigned)selected;begin_job(job);
}
static HWND control(HWND window,const WCHAR *kind,const WCHAR *text,DWORD style,int id) {
    HWND out=CreateWindowExW(0,kind,text,WS_CHILD|WS_VISIBLE|style,0,0,0,0,window,(HMENU)(INT_PTR)id,GetModuleHandleW(NULL),NULL);
    SendMessageW(out,WM_SETFONT,(WPARAM)font,TRUE);return out;
}
static void column(HWND list,int index,const WCHAR *title,int width) {
    LVCOLUMNW value={.mask=LVCF_TEXT|LVCF_WIDTH,.pszText=(WCHAR *)title,.cx=width};ListView_InsertColumn(list,index,&value);
}
static void create_controls(HWND window) {
    NONCLIENTMETRICSW metrics={.cbSize=sizeof(metrics)};SystemParametersInfoW(SPI_GETNONCLIENTMETRICS,sizeof(metrics),&metrics,0);
    font=CreateFontIndirectW(&metrics.lfMessageFont);
    tabs=control(window,WC_TABCONTROLW,L"",WS_TABSTOP,ID_TAB);
    TCITEMW tab={.mask=TCIF_TEXT,.pszText=L"注册表修复"};TabCtrl_InsertItem(tabs,0,&tab);tab.pszText=L"系统检查与修复";TabCtrl_InsertItem(tabs,1,&tab);
    registry_list=control(window,WC_LISTVIEWW,L"",LVS_REPORT|LVS_SHOWSELALWAYS|LVS_SINGLESEL|WS_TABSTOP,0);
    system_list=control(window,WC_LISTVIEWW,L"",LVS_REPORT|LVS_SHOWSELALWAYS|LVS_SINGLESEL|WS_TABSTOP,0);
    ListView_SetExtendedListViewStyle(registry_list,LVS_EX_CHECKBOXES|LVS_EX_FULLROWSELECT|LVS_EX_DOUBLEBUFFER);
    ListView_SetExtendedListViewStyle(system_list,LVS_EX_FULLROWSELECT|LVS_EX_DOUBLEBUFFER);
    column(registry_list,0,L"当前账户修复项（按需勾选）",245);column(registry_list,1,L"检测结果：差异不等于故障",255);column(registry_list,2,L"作用范围",350);
    column(system_list,0,L"Windows 自带工具",245);column(system_list,1,L"影响及说明",590);
    for (int i=0;i<REGISTRY_GROUP_COUNT;++i) {
        LVITEMW item={.mask=LVIF_TEXT,.iItem=i,.pszText=(WCHAR *)registry_groups[i].title};ListView_InsertItem(registry_list,&item);
        ListView_SetItemText(registry_list,i,2,(WCHAR *)registry_groups[i].description);
    }
    for (int i=0;i<SYSTEM_TASK_COUNT;++i) {
        LVITEMW item={.mask=LVIF_TEXT,.iItem=i,.pszText=(WCHAR *)system_tasks[i].title};ListView_InsertItem(system_list,&item);
        ListView_SetItemText(system_list,i,1,(WCHAR *)system_tasks[i].impact);
    }
    description=control(window,L"EDIT",L"",ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL|WS_VSCROLL|WS_BORDER,0);
    scan_button=control(window,L"BUTTON",L"重新检测",WS_TABSTOP,ID_SCAN);
    apply_button=control(window,L"BUTTON",L"备份并修复勾选项",WS_TABSTOP,ID_APPLY);
    restore_button=control(window,L"BUTTON",L"恢复注册表备份…",WS_TABSTOP,ID_RESTORE);
    run_button=control(window,L"BUTTON",L"运行选中的系统功能",WS_TABSTOP,ID_RUN);
    stop_button=control(window,L"BUTTON",L"停止后续步骤",WS_TABSTOP,ID_STOP);
    logs_button=control(window,L"BUTTON",L"打开备份 / 日志",WS_TABSTOP,ID_LOGS);
    defaults_button=control(window,L"BUTTON",L"默认应用设置",WS_TABSTOP,ID_DEFAULTS);
    protection_button=control(window,L"BUTTON",L"打开系统保护",WS_TABSTOP,ID_PROTECTION);
    progress=control(window,PROGRESS_CLASSW,L"",PBS_MARQUEE,0);
    status=control(window,L"STATIC",L"已读取注册表状态。请按具体症状选择功能，所有修复均需确认；系统维护结果以工具日志为准。",0,0);
    inspect_registry();set_busy(FALSE);show_tab();
}
static void resize(int width,int height) {
    MoveWindow(tabs,12,12,width-24,height-268,TRUE);
    MoveWindow(registry_list,22,48,width-44,height-318,TRUE);MoveWindow(system_list,22,48,width-44,height-318,TRUE);
    MoveWindow(description,16,height-254,width-32,115,TRUE);
    MoveWindow(scan_button,16,height-129,105,29,TRUE);MoveWindow(apply_button,133,height-129,175,29,TRUE);
    MoveWindow(restore_button,320,height-129,170,29,TRUE);MoveWindow(run_button,16,height-129,240,29,TRUE);
    MoveWindow(stop_button,502,height-129,140,29,TRUE);MoveWindow(logs_button,width-192,height-129,176,29,TRUE);
    MoveWindow(defaults_button,16,height-91,145,28,TRUE);MoveWindow(protection_button,173,height-91,145,28,TRUE);
    MoveWindow(progress,332,height-84,width-348,14,TRUE);MoveWindow(status,16,height-52,width-32,44,TRUE);
}
static void open_system_tool(const WCHAR *name) {
    WCHAR system[MAX_PATH],tool[MAX_PATH];UINT n=GetSystemDirectoryW(system,MAX_PATH);
    if (n && n<MAX_PATH && SUCCEEDED(StringCchPrintfW(tool,MAX_PATH,L"%s\\%s",system,name)))
        ShellExecuteW(main_window,L"open",tool,NULL,NULL,SW_SHOWNORMAL);
}
static LRESULT CALLBACK window_proc(HWND window,UINT message,WPARAM wp,LPARAM lp) {
    if (message==WM_CREATE) { main_window=window;create_controls(window);return 0; }
    if (message==WM_SIZE) { resize(LOWORD(lp),HIWORD(lp));return 0; }
    if (message==WM_GETMINMAXINFO) { MINMAXINFO *limits=(MINMAXINFO *)lp;limits->ptMinTrackSize.x=1000;limits->ptMinTrackSize.y=680;return 0; }
    if (message==WM_NOTIFY) {
        NMHDR *notify=(NMHDR *)lp;
        if (notify->hwndFrom==tabs && notify->code==TCN_SELCHANGE) show_tab();
        if ((notify->hwndFrom==registry_list || notify->hwndFrom==system_list) && notify->code==LVN_ITEMCHANGED) show_description();
        return 0;
    }
    if (message==WM_COMMAND) {
        switch (LOWORD(wp)) {
        case ID_SCAN: if (!busy) inspect_registry();break;
        case ID_APPLY: if (!busy) apply_registry();break;
        case ID_RESTORE: if (!busy) restore_registry();break;
        case ID_RUN: if (!busy) run_system();break;
        case ID_STOP: InterlockedExchange(&cancelled,1);EnableWindow(stop_button,FALSE);SetWindowTextW(status,L"已请求停止后续步骤。当前系统维护会继续到返回结果，期间可查看日志。");break;
        case ID_DEFAULTS: if (!busy) ShellExecuteW(window,L"open",L"ms-settings:defaultapps",NULL,NULL,SW_SHOWNORMAL);break;
        case ID_PROTECTION: if (!busy) open_system_tool(L"SystemPropertiesProtection.exe");break;
        case ID_LOGS:
            if (last_folder[0]) ShellExecuteW(window,L"open",last_folder,NULL,NULL,SW_SHOWNORMAL);
            else ShellExecuteW(window,L"open",app_root,NULL,NULL,SW_SHOWNORMAL);
            break;
        }
        return 0;
    }
    if (message==WM_FOLDER) { WCHAR *text=(WCHAR *)lp;StringCchCopyW(last_folder,MAX_PATH,text);free(text);return 0; }
    if (message==WM_NOTE) { WCHAR *text=(WCHAR *)lp;SetWindowTextW(status,text);free(text);return 0; }
    if (message==WM_FINISH) {
        Finished *done=(Finished *)lp;WCHAR text[2048],detail[768];DWORD error=done?done->error:(DWORD)wp;
        if (worker) { CloseHandle(worker);worker=NULL; }
        set_busy(FALSE);inspect_registry();
        if (done && done->folder[0]) StringCchCopyW(last_folder,MAX_PATH,done->folder);
        if (error) {
            error_text(error,detail,768);
            StringCchPrintfW(text,2048,L"操作未完整完成：%s%s 详情：%s",detail,
                error==ERROR_REVISION_MISMATCH?L"检测到后续修改冲突，未自动覆盖。":error==REPAIR_ERROR_ROLLBACK_INCOMPLETE?L"部分值回退失败，请保留备份并核对。":L"",last_folder);
        } else if (done && done->kind==JOB_SYSTEM) {
            StringCchPrintfW(text,2048,L"%s%s 详细输出：%s",done->outcome==TASK_REVIEW?L"系统工具返回需要检查的结果。":L"系统命令执行完成，请查看报告判断实际修复情况。",
                done->outcome==TASK_REBOOT?L"需要手动重启，后续步骤未执行。":L"",last_folder);
        } else StringCchPrintfW(text,2048,L"注册表操作完成，已重新检测。部分设置可能需重新登录生效。备份 / 结果：%s",last_folder);
        SetWindowTextW(status,text);
        if (done && done->kind!=JOB_SYSTEM) SHChangeNotify(SHCNE_ASSOCCHANGED,SHCNF_IDLIST,NULL,NULL);
        free(done);
        if (close_requested) DestroyWindow(window);
        return 0;
    }
    if (message==WM_CLOSE) {
        if (busy) {
            if (MessageBoxW(window,L"当前操作尚未结束。确认后停止后续步骤，并在当前系统工具结束后关闭窗口；不会强制终止系统维护。",L"等待当前操作结束",MB_OKCANCEL|MB_ICONQUESTION)!=IDOK) return 0;
            if (!busy) { DestroyWindow(window);return 0; }
            close_requested=TRUE;InterlockedExchange(&cancelled,1);return 0;
        }
        DestroyWindow(window);return 0;
    }
    if (message==WM_DESTROY) { PostQuitMessage(0);return 0; }
    return DefWindowProcW(window,message,wp,lp);
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE previous,PWSTR command,int show) {
    (void)previous;
    DWORD length=GetModuleFileNameW(NULL,app_root,MAX_PATH);
    if (!length || length>=MAX_PATH || !PathRemoveFileSpecW(app_root) ||
        !PathCombineW(backup_root,app_root,L"备份") || !PathCombineW(log_root,app_root,L"日志")) return 1;
    if (!wcscmp(command,L"--self-test")) return registry_selection_valid(1) && system_task_outcome(2,3010)==TASK_REBOOT?0:2;
    if (*command && wcscmp(command,L"--smoke-test")) return 3;
    INITCOMMONCONTROLSEX common={sizeof(common),ICC_LISTVIEW_CLASSES|ICC_TAB_CLASSES|ICC_PROGRESS_CLASS};InitCommonControlsEx(&common);
    HRESULT initialized=CoInitializeEx(NULL,COINIT_APARTMENTTHREADED);
    WNDCLASSW type={0};type.lpfnWndProc=window_proc;type.hInstance=instance;type.lpszClassName=L"SystemRepairNativeC";
    type.hCursor=LoadCursorW(NULL,IDC_ARROW);type.hIcon=LoadIconW(NULL,IDI_APPLICATION);type.hbrBackground=(HBRUSH)(COLOR_BTNFACE+1);
    RegisterClassW(&type);
    WCHAR account[256]=L"未知账户",title[512];DWORD account_chars=256;GetUserNameW(account,&account_chars);
    StringCchPrintfW(title,512,L"系统修复工具 " APP_VERSION L" · %s · %s",account,repair_is_administrator()?L"管理员":L"普通权限");
    HWND window=CreateWindowExW(0,type.lpszClassName,title,WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,1100,760,NULL,NULL,instance,NULL);
    if (!window) { if (SUCCEEDED(initialized)) CoUninitialize();return 4; }
    ShowWindow(window,show);UpdateWindow(window);
    int code=0;
    if (!wcscmp(command,L"--smoke-test")) {
        if (ListView_GetItemCount(registry_list)!=REGISTRY_GROUP_COUNT || ListView_GetItemCount(system_list)!=SYSTEM_TASK_COUNT || busy) code=5;
        for (int i=0;i<REGISTRY_GROUP_COUNT;++i) if (ListView_GetCheckState(registry_list,i)) code=6;
        TabCtrl_SetCurSel(tabs,1);show_tab();if (!IsWindowVisible(system_list) || IsWindowVisible(registry_list)) code=7;
        TabCtrl_SetCurSel(tabs,0);show_tab();DestroyWindow(window);
    }
    MSG message;
    while (GetMessageW(&message,NULL,0,0)>0) if (!IsDialogMessageW(window,&message)) { TranslateMessage(&message);DispatchMessageW(&message); }
    if (font) DeleteObject(font);
    if (SUCCEEDED(initialized)) CoUninitialize();
    return code;
}
