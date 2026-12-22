# 来源与实现依据

主分支 0.3.5 已转为 C 原生 Windows 系统修复工具，不包含驱动数据库或第三方修复程序。功能研究、固定提交链接、来源许可和原理说明见 [docs/RESEARCH.md](docs/RESEARCH.md)。

参考 WinUtil 的系统工具组合与退出码处理，以及 Optimizer 的 DNS 缓存清理调用机制。Windows 命令细节通过微软文档核对，注册表和进程执行由本项目 C 代码实现。未复制或执行参考仓库的维护脚本。

历史驱动代码和当时的数据许可、快照、来源记录保存在 [archive/driver-0.3.4](https://github.com/dayazilaile/Driver-source/tree/archive/driver-0.3.4) 分支；既有 GitHub Releases 不受影响。
