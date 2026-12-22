#include "repair_catalog.h"
const RegistryGroup registry_groups[REGISTRY_GROUP_COUNT] = {
    {L"EXE 程序打开关联", L"将当前账户 .exe 和 exefile 打开命令恢复为 Windows 标准值。"},
    {L"快捷方式关联及标识", L"恢复 .lnk → lnkfile 及 IsShortcut 标识；自定义箭头效果可能变化。"},
    {L"文件夹默认打开方式", L"恢复 Directory/Folder 的默认 shell 动作；会影响自定义默认打开动作。"},
    {L"显示桌面回收站", L"将当前账户桌面回收站的隐藏标记设为 0。属于显示偏好，不表示系统损坏。"},
    {L"显示桌面此电脑", L"将当前账户桌面此电脑的隐藏标记设为 0。属于显示偏好，不表示系统损坏。"},
    {L"显示文件扩展名", L"将 HideFileExt 设为 0，显示文件扩展名；属于显示偏好。"}
};
/* Append-only target IDs: backup files refer to these stable indices, not arbitrary paths. */
const RegistryTarget registry_targets[REGISTRY_TARGET_COUNT] = {
    {0,L"Software\\Classes\\.exe",L"",L"exefile",0,0,1},
    {0,L"Software\\Classes\\exefile\\shell\\open\\command",L"",L"\"%1\" %*",0,0,1},
    {1,L"Software\\Classes\\.lnk",L"",L"lnkfile",0,0,1},
    {1,L"Software\\Classes\\lnkfile",L"IsShortcut",L"",0,0,1},
    {2,L"Software\\Classes\\Directory\\shell",L"",L"none",0,0,1},
    {2,L"Software\\Classes\\Folder\\shell",L"",L"",0,0,1},
    {3,L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\HideDesktopIcons\\NewStartPanel",L"{645FF040-5081-101B-9F08-00AA002F954E}",NULL,0,1,0},
    {4,L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\HideDesktopIcons\\NewStartPanel",L"{20D04FE0-3AEA-1069-A2D8-08002B30309D}",NULL,0,1,0},
    {5,L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced",L"HideFileExt",NULL,0,1,0}
};
const SystemTask system_tasks[SYSTEM_TASK_COUNT] = {
    {L"组件存储快速检查",L"DISM /Online /Cleanup-Image /CheckHealth /English",L"诊断已有损坏标记；不执行 RestoreHealth。",0},
    {L"系统文件完整性检查",L"SFC /verifyonly",L"检查受保护系统文件；不执行修复。可能需要数分钟。",0},
    {L"系统文件修复（DISM → SFC）",L"先 DISM /RestoreHealth /NoRestart，再 SFC /scannow",L"修改系统组件和文件，可能联网获取修复源；可能需重启。缺少源时保留错误，不自动更改更新策略。",1},
    {L"清理 DNS 解析缓存",L"ipconfig /flushdns",L"清理临时 DNS 缓存；不会更改 DNS 服务器地址。",1},
    {L"重置 Winsock 网络目录",L"netsh winsock reset",L"可能影响 VPN、代理及第三方网络软件，通常需手动重启。没有一键撤销；先检查并记录当前网络配置。",1},
    {L"系统盘在线检查（NTFS）",L"chkdsk 系统盘 /scan",L"在线检查并可能执行在线纠错；不安排 /f 或 /r 离线修复。非 NTFS 不运行。",1},
    {L"查看网络配置",L"ipconfig /all",L"只读取网络配置，输出保存在本机日志；不会上传。",0},
    {L"组件存储完整扫描",L"DISM /Online /Cleanup-Image /ScanHealth /English",L"完整扫描组件存储，不执行 RestoreHealth；通常比快速检查耗时更长。",0}
};
TaskOutcome system_task_outcome(unsigned task, uint32_t code) {
    if (task >= SYSTEM_TASK_COUNT) return TASK_FAILED;
    if (code == 3010 || code == 1641) return TASK_REBOOT;
    if (task == 4 && code == 0) return TASK_REBOOT;
    if (task == 5 && (code == 1 || code == 2)) return TASK_REVIEW;
    if (code) return TASK_FAILED;
    return TASK_COMPLETED;
}
int registry_selection_valid(uint32_t selection) {
    return selection && !(selection & ~((UINT32_C(1) << REGISTRY_GROUP_COUNT) - 1));
}
