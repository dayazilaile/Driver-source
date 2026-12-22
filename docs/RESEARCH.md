# 系统修复功能研究与第一版实现

目标是使用自己的 C 修复规则和 Windows 已有能力，减少外部下载库失效对功能的影响。系统修复工具通常由“诊断、固定操作、前置备份、进程执行、结果解释、恢复”组成，不存在一个能可靠修好所有注册表问题的通用数据库。

## 已阅读的参考实现

| 参考项目 | 固定版本及实际阅读位置 | 可借鉴的原理 |
| --- | --- | --- |
| Chris Titus Tech WinUtil（MIT） | [aae45786e58737aa1eb8d6694d20100178a07895 的系统修复函数](https://github.com/ChrisTitusTech/winutil/blob/aae45786e58737aa1eb8d6694d20100178a07895/functions/public/Invoke-WPFSystemRepair.ps1) | 组合 CHKDSK、DISM、SFC；检查实际退出码，DISM 要求重启时停止，工具之间不能混用退出码含义 |
| WinUtil 网络修复 | [固定提交的网络函数](https://github.com/ChrisTitusTech/winutil/blob/aae45786e58737aa1eb8d6694d20100178a07895/functions/public/Invoke-WPFFixesNetwork.ps1) | 网络修复通过 netsh 调用系统能力，重置后需要重启。第一版只提供 Winsock 操作，并先记录配置 |
| WinUtil 更新修复 | [固定提交的更新修复函数](https://github.com/ChrisTitusTech/winutil/blob/aae45786e58737aa1eb8d6694d20100178a07895/functions/public/Invoke-WPFFixesUpdate.ps1) | 更新问题可能涉及缓存、服务、组件存储及企业策略，不能作为所有电脑的一键默认操作 |
| Optimizer（GPL-3.0） | [a01ddd969f97a4e9fb6bac0a7b4861fb2673233f 的 PingerHelper.cs](https://github.com/hellzerg/optimizer/blob/a01ddd969f97a4e9fb6bac0a7b4861fb2673233f/Optimizer/PingerHelper.cs#L173) | DNS 缓存清理通过 ipconfig /flushdns 实现，缓存清理不等于修改 DNS 配置 |

这些仓库只作为功能和调用机制参考。没有复制其 PowerShell/C# 实现或打包其可执行程序；本项目使用独立 C 代码。项目许可证只说明参考来源的许可，不意味着把来源许可或版权替换成本项目许可。

## 功能、原理与实现边界

| 问题 | 修复原理 | 第一版实现 |
| --- | --- | --- |
| EXE 打不开/被错误关联 | Windows 从 Classes 中的扩展名与 ProgID 打开命令找到启动方式；HKCU 可以覆盖机器级关联 | 显示目标键，将选中值恢复为标准关联和 `"%1" %*`，先保存原值 |
| 快捷方式标识异常 | `.lnk` 指向 `lnkfile`，`IsShortcut` 标记影响 Shell 对快捷方式的处理 | 恢复关联和标识；箭头定制也会表现为差异，不能标成故障 |
| 文件夹打开动作异常 | Directory/Folder 的 shell 默认值决定默认动作，错误自定义可能改变双击行为 | 仅处理两个内置默认值，不批量删除扩展菜单或整个 Classes |
| 桌面图标隐藏/扩展名不显示 | Explorer 读取当前账户外观偏好 | 明确标为可选显示偏好，按需设置，不称作损坏修复 |
| 系统组件/受保护文件损坏 | DISM 修复组件源，SFC 再依据受保护组件校验系统文件 | 分开提供 CheckHealth、ScanHealth、verifyonly；确认后执行 RestoreHealth → scannow |
| 域名解析缓存过期 | DNS 客户端缓存可清理后重新解析 | ipconfig /flushdns，不替换用户 DNS 地址 |
| 网络目录异常 | Winsock 重置影响分层服务提供者与第三方网络组件 | 先记录 ipconfig /all、winsock show catalog，再重置；提示 VPN/代理影响和重启 |
| 文件系统异常 | CHKDSK 可扫描 NTFS 并完成可在线执行的修复 | 验证系统盘是 NTFS，再运行 /scan；错误或离线修复需求留给报告和用户处理 |

## 备份与结果设计

注册表仅有固定的九个目标值，分成六组。使用 Win32 `RegQueryValueExW` 保留原始类型、字节和缺失状态，先以 `CREATE_NEW` 保存完整快照并 `FlushFileBuffers`，才执行 `RegSetValueExW`。无法读取、数据超限或备份失败时停止。修改失败时尝试恢复已写入值；恢复前预检当前值，检测到之后的自定义修改时拒绝自动覆盖，回退失败明确报错。

`.srb` 只包含内置目标编号，不接受文件中的任意注册表路径。恢复检查固定文件长度、模式版本、计数、目标集合、重复编号、数据长度、账户 SID 和损坏校验和。校验和不是签名，不能作为恶意备份来源认证；只导入自己保留的备份。

后台线程用绝对系统路径和固定参数启动维护命令。每步输出独立保存，保留退出码，定期显示等待时间。3010/1641 视为重启条件，CHKDSK 的 1/2 是需要阅读报告的结果。退出码为 0 不等于所有损坏均修复。停止或关闭请求只阻止后续步骤，等待当前服务工具结束。

## 第一版外的功能

更新缓存重建、打印队列清理、图标缓存重建、离线系统修复等有价值，但各自需要服务状态备份、文件备份、版本判断及明确的影响确认。当前先提供稳定的内置操作。

全盘权限重置、批量 DLL 注册、清空用户策略、关闭安全服务和扫描删除“无效注册表项”不作为默认修复：它们缺少统一正确目标，可能影响应用或单位管理配置。浏览器默认应用使用 Windows 设置入口，避免伪造 UserChoice 校验信息。

## 官方依据

- [SFC 命令与 verifyonly/scannow](https://learn.microsoft.com/windows-server/administration/windows-commands/sfc)；已读取 [官方文档源文件](https://github.com/MicrosoftDocs/windowsserverdocs/blob/main/WindowsServerDocs/administration/windows-commands/sfc.md)。
- [CHKDSK、NTFS 在线扫描和退出码](https://learn.microsoft.com/windows-server/administration/windows-commands/chkdsk)；已读取 [官方文档源文件](https://github.com/MicrosoftDocs/windowsserverdocs/blob/main/WindowsServerDocs/administration/windows-commands/chkdsk.md)。
- [Repair a Windows image](https://learn.microsoft.com/windows-hardware/manufacture/desktop/repair-a-windows-image)（DISM 参考入口）。
- [Merged View of HKEY_CLASSES_ROOT](https://learn.microsoft.com/windows/win32/sysinfo/merged-view-of-hkey-classes-root)（用户级覆盖与机器级关联的合并）。

实机损坏状态、OEM 定制、VPN/代理兼容性不可能通过临时测试键证明。自动验证只覆盖本工具的状态、备份恢复和执行机制，不把模拟测试称为真实故障修复验证。
