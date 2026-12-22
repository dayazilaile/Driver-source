# 系统修复工具 · C 原生版 0.3.5

这个仓库从驱动下载器转为 Windows 系统修复工具，使用 C17、Win32 和 Windows 自带维护工具。运行无需 Python、.NET、驱动数据库或第三方修复软件。适用于 Windows 10/11 x64，需要管理员权限。

旧驱动项目完整保存在 [archive/driver-0.3.4](https://github.com/dayazilaile/Driver-source/tree/archive/driver-0.3.4)，提交为 `54ff8d5`，旧发行版及 Git 历史保留。当前主分支不再打包驱动目录。

功能与实现依据见 [参考研究与修复原理](docs/RESEARCH.md)。修复规则在本项目 C 源码中，未直接运行网上脚本，也未复制第三方修复程序。

## 运行

完整解压 `SystemRepair-Windows-x64.zip` 后启动 `SystemRepair.exe`。启动只读取状态，所有勾选项默认为空，修改前展示确认。窗口标题显示实际运行账户；注册表操作针对这个账户。以其他账户凭据提权运行时，不会修复原桌面账户的 HKCU。

“注册表修复”包含六组具体操作：EXE 文件关联、快捷方式关联与标识、文件夹默认打开方式、桌面回收站、桌面此电脑、文件扩展名显示。检测结果为“与目标不同”时需结合具体症状判断，自定义偏好也会产生差异，不作为系统损坏的结论。

1. 选择一行可查看具体键名、值名和目标值，勾选需要的项目。
2. 点击“备份并修复勾选项”，确认后在 EXE 根目录 `备份/Registry-{GUID}` 保存 `registry.srb`，成功落盘后才修改。
3. 每个备份保留原始数据、注册表类型、值与键是否存在及账户 SID。恢复入口检查格式、损坏校验和与账户 SID；目标键由内置编号指定，备份不能指定任意路径。
4. 修改中断时尝试恢复已写入的原值。回退不完整会明确报错并保留备份；值后来被其他操作更改时，恢复会报告冲突，不能把它当成恢复成功。
5. “恢复注册表备份”选择本工具自行生成的 `.srb` 文件。部分外观与关联设置可能需要重新登录。恢复后可能保留空的中间父键，不删除其他应用的数据。

备份是本工具的有限值快照，不是整个注册表或系统镜像。内置校验和用于发现文件损坏，不提供来源认证；只恢复自己保存的备份。启动检测对文件关联读取合并的 HKCR，修改写入当前账户的 HKCU 覆盖值，不修改 HKLM。第一版不修改受 Windows 保护的 UserChoice 哈希或浏览器默认应用，提供“默认应用设置”入口。

“系统检查与修复”每次只运行所选功能：

| 功能 | 实现 | 结果与影响 |
| --- | --- | --- |
| 组件快速检查 | DISM CheckHealth | 查看已有损坏标记，不是完整扫描 |
| 组件完整扫描 | DISM ScanHealth | 检查组件存储，不执行 RestoreHealth |
| 系统文件检查 | SFC verifyonly | 检查受保护文件，不修复 |
| 系统文件修复 | DISM RestoreHealth → SFC scannow | DISM 失败或要求重启时停止，避免继续运行 SFC |
| DNS 缓存清理 | ipconfig /flushdns | 不更改 DNS 服务器配置 |
| Winsock 重置 | 记录 ipconfig /all 与 Winsock 目录，再 netsh winsock reset | 可能影响 VPN/代理，要求手动重启，没有自动撤销 |
| 系统盘在线检查 | chkdsk 系统盘 /scan | 仅 NTFS，可能执行在线纠错，不安排 /f 或 /r |
| 网络配置查看 | ipconfig /all | 报告仅保存在本机 |

系统工具通过 `GetSystemDirectoryW` 的绝对路径启动，界面参数来自内置功能表。执行时显示当前步骤和等待时间，详细输出分别写入 `日志/System-{GUID}`。可以点击“打开备份 / 日志”查看当前运行目录。停止按钮只阻止后续步骤，不强制终止 DISM、SFC 等正在执行的维护；关闭窗口也会等待当前维护结束。

退出码为 0 只表示命令执行完成，界面不会因此声称系统已经修好。3010/1641 要求重启；CHKDSK 的 1/2 归为“需查看报告”，与 SFC/DISM 使用不同解释。DISM 可能通过 Windows Update 获取系统组件，缺少修复源时报告实际错误，不自动改变 WSUS 或更新策略。

注册表备份不能撤销系统文件修复、网络重置或磁盘维护。需要时先点“打开系统保护”手动创建还原点，或使用自己的系统备份；软件不会伪报还原点创建成功。

## 自行编译

下载 `SystemRepair-Source-and-Build.zip`，完整解压，双击 `build-windows.bat`。包含完整 C 源码、研究说明、测试、编译入口和预编译 EXE；编译器需要自行准备。

- Windows x64 MinGW-w64 GCC，包含 `windres`，将 bin 加入 PATH，或放在项目 `tools/mingw64` 或 `mingw64`。
- 或 Visual Studio 2022 Build Tools，安装 MSVC C/C++ 工具和 Windows SDK；入口自动初始化 x64 环境。

```bat
build-windows.bat
build-windows.bat mingw --no-pause
build-windows.bat msvc --no-pause
build-windows.bat --diagnose --no-pause
```

输出 `dist/SystemRepair.exe`，编译日志 `build/build.log`。双击后保留结果窗口，逐文件显示进度，等待时每 5 秒提示，每条编译命令默认 300 秒超时。较慢电脑可运行 `scripts/build-windows.ps1 -CommandTimeoutSeconds 900`。入口使用 Windows 自带 PowerShell 5.1，运行程序不依赖 PowerShell。

也支持 CMake 3.20+：

```bat
cmake -S . -B build-vs -G "Visual Studio 17 2022" -A x64
cmake --build build-vs --config Release
```

## 验证范围

GitHub Actions 分别使用 MSVC 和 MinGW 编译。注册表测试只在随机命名的 HKCU 临时子键中验证原始类型/字节恢复、缺失值恢复、写备份失败不修改、冲突拒绝、取消回退及损坏备份拒绝；不修改 CI 电脑的文件关联。进程测试仅启动系统 cmd 执行无害文本和固定退出码。维护命令没有在 CI 中执行，损坏系统修复效果和 VPN 等第三方软件兼容性需实机验证。

界面检查只读状态并确认没有自动勾选和修复；源码包检查会解压到含中文、空格、`&`、`!` 和括号的目录重新编译并启动。构建失败、等待提示和超时清理保留原有验证。
