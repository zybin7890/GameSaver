# Game Saver

**想看看另一个结局，又舍不得覆盖现在的进度？** 退出游戏，给这个存档做一次备份，再把它固定下来。等你想回到分支前，按时间找到那一份，点「还原」就行。

Game Saver 帮你在 Windows 和 Linux 上找存档、留历史版本、把进度带到另一台电脑。只想在本机备份，打开就能用，不用登录网盘。

## 下载 v1.1.3

| 你的电脑 | 下载 | 怎么用 |
| --- | --- | --- |
| Windows 64 位，准备长期用 | [安装版 EXE](https://github.com/zybin7890/GameSaver/releases/download/v1.1.3/GameSaver-v1.1.3-win64-setup.exe) | 跟着安装向导走，装好后从开始菜单打开 |
| Windows 64 位，想先试试 | [便携版 ZIP](https://github.com/zybin7890/GameSaver/releases/download/v1.1.3/GameSaver-v1.1.3-win64-portable.zip) | 完整解压到一个文件夹，运行 `GameSaver.exe` |
| Debian 13 等兼容系统，amd64 | [Linux DEB](https://github.com/zybin7890/GameSaver/releases/download/v1.1.3/gamesaver_1.1.3-1_amd64.deb) | 在下载目录运行 `sudo apt install ./gamesaver_1.1.3-1_amd64.deb` |

两个 Windows 包功能一样，选一个就好。各版本改动记录见 [更新日志](CHANGELOG.md)。**便携版免安装，但也会把备份放在用户目录里。** 换电脑时，光拷走程序文件夹，存档不会跟着走。

## 第一次用，先确认它找对了存档

下面用 Windows 版举例。拿一款刚玩过的游戏试试，最近一次保存的时间最好认。

1. 在游戏里存一次档，正常退出。打开「游戏库」，找到游戏，点 **立即备份**。
2. 点游戏封面或「详细操作」，就能看到「版本与还原」。核对新备份的时间和大小，点「打开位置」还能看里面有哪些文件。
3. 有一份特别想留的进度，点 **固定**。默认每款游戏保留最近 5 个普通版本，固定的另算。

以后让后台守护进程运行着，它会在监测到游戏退出后检查存档。内容没变，就不会再多出一份相同的备份。想让它随 Windows 一起启动，在「设置」里打开「开机自启动后台服务」。

**游戏库里找不到？** 先点「重新扫描」。有些游戏第一次手动保存后才会创建存档目录。如果还是没有，到「自定义游戏」里添加游戏进程和存档路径。只保存在游戏服务器上的角色进度，本机工具无法备份。

## 昨晚的进度被自动存档盖掉了

先退出游戏。要是今天这份进度也想留着，先点一次「立即备份」。

打开「版本与还原」，搜游戏名，按「最近备份」排序。找到昨晚那一行，核对时间后点 **还原**，再进游戏读档。遇到 Steam 云存档冲突提示时，先看清本地和云端的时间，别让刚恢复的进度又被覆盖。

## 换电脑，带走哪一份？

- **只带一个存档**，在「版本与还原」找到那一行，点「导出」。
- **带走这款游戏的整段历史**，选中游戏，点右上角「导出全部版本」。
- **准备重装系统**，到「自定义游戏」→「数据导出与导入」，点「导出备份包」，把 ZIP 放到另一块盘或网盘里。

在新电脑上，先运行一次游戏并退出，再到「自定义游戏」点 **导入备份包**。导入会把历史版本加到列表里。最后还要去「版本与还原」选中想接着玩的那一份，点 **还原**。确认游戏能读到进度，再清理旧电脑上的文件。

## 本地备份放在哪儿？

| 系统 | 默认备份目录 |
| --- | --- |
| Windows | `%APPDATA%\GameSaver\Backups` |
| Linux | `~/.local/share/GameSaver/backups` |

Windows 上可以把上面的路径直接粘到资源管理器地址栏。如果改过目录，以「设置」里的「本地备份存储目录」为准。

想在云端也留一份，可以在「云同步」里选 Google Drive、OneDrive 或 WebDAV。第一次建议先选「仅上传」，用一个小存档试一遍，确认云端能看到备份，再设定定时任务。换到另一台电脑想拉回云端存档时，直接在 Google Drive 或 OneDrive 卡片上点「立即下载」就行；传输过程中有上下两条独立进度条，分别显示当前游戏的版本进度和总的游戏完成数。

## Linux 版

Linux 版有 GTK 3 界面和命令行，能查找 Steam、Proton、Heroic、Lutris、Bottles 和 Wine 环境里的存档。终端里运行 `gamesaver scan` 扫描游戏，`gamesaver list` 查看备份。后台服务、依赖和打包步骤见 [Linux 使用说明](https://github.com/zybin7890/GameSaver/blob/v1.1.3/linux/README.md)。

<details>
<summary>从源码构建 Windows 版</summary>

使用支持 C23 的 MinGW-w64 UCRT64、CMake 3.22+ 和 Ninja。在仓库根目录打开 PowerShell，运行以下命令。

```powershell
cmake -S . -B build -G Ninja -DCMAKE_C_COMPILER=gcc -DCMAKE_BUILD_TYPE=Release
cmake --build build
.\build\gamesaver_tests.exe
.\build\GameSaver.exe
```

界面、备份逻辑和后台服务分别在 `src/ui`、`src/core` 和 `src/agent`。Windows 发布包另附 rclone，供需要它的云同步功能使用。

</details>

## 反馈与许可

[反馈问题](https://github.com/zybin7890/GameSaver/issues)时，请带上系统版本、游戏名、启动平台和复现步骤。存档、账号信息和网盘凭据请留在本机。

本项目使用 [MIT-NC 非商用许可](LICENSE)。商业使用须事先取得版权持有人的书面许可。作者另有[禁止用 Rust 改写或移植的声明](NOTICE)。第三方组件沿用各自的许可。
