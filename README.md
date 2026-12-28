# Game Saver

**想看看另一个结局，又舍不得覆盖现在的进度？** 退出游戏，给这个存档做一次备份，再把它固定下来。等你想回到分支前，按时间找到那一份，点「还原」就行。

Game Saver 帮你在 Windows 和 Linux 上找存档、留历史版本、把进度带到另一台电脑。只想在本机备份，打开就能用，不用登录网盘。

[项目主页](https://gamesaver.zybin.live/) · [隐私政策](https://gamesaver.zybin.live/privacy.html) · [更新日志](CHANGELOG.md)

## 下载 v1.3.0

| 你的电脑 | 下载 | 怎么用 |
| --- | --- | --- |
| Windows 64 位，准备长期用 | [安装版 EXE](https://github.com/zybin7890/GameSaver/releases/download/v1.3.0/GameSaver-v1.3.0-win64-setup.exe) | 跟着安装向导走，装好后从开始菜单打开 |
| Windows 64 位，想先试试 | [便携版 ZIP](https://github.com/zybin7890/GameSaver/releases/download/v1.3.0/GameSaver-v1.3.0-win64-portable.zip) | 完整解压到一个文件夹，运行 `GameSaver.exe` |
| Debian 13 等兼容系统，amd64 | [Linux DEB](https://github.com/zybin7890/GameSaver/releases/download/v1.3.0/gamesaver_1.3.0-1_amd64.deb) | 在下载目录运行 `sudo apt install ./gamesaver_1.3.0-1_amd64.deb` |

Windows 两个包功能相同。**便携版也会把备份放在用户目录里**，换电脑时别只拷程序文件夹。安装包的 [SHA-256 校验值](https://github.com/zybin7890/GameSaver/releases/download/v1.3.0/SHA256SUMS.txt) 随版本发布。

从旧版升级前，先等备份或同步完成，在「设置」里退出后台服务，再退出主程序。安装版沿用原目录。便携版请完整解压到原目录，运行一次新版，确认「设置」里的后台服务已启动后再移走旧的 `gamesaver_agent.exe`。新版后台程序叫 `gs.exe`，开机启动项叫 `GameSaver`。

## 第一次用，先确认它找对了存档

下面用 Windows 版举例。拿一款刚玩过的游戏试试，最近一次保存的时间最好认。

1. 在游戏里存一次档，正常退出。打开「游戏库」，找到游戏，点 **立即备份**。
2. 点 **详细设置** 查看存档位置、游戏安装目录和自动备份开关。已有备份的游戏可以从这里进入 **版本与还原**，核对版本时间和大小，点「打开位置」查看文件。
3. 有一份特别想留的进度，点 **固定**。默认每款游戏保留最近 5 个普通版本，固定的另算。

以后让后台守护进程运行着，它会在监测到游戏退出后检查存档。内容没变，就不会再多出一份相同的备份。想让它随 Windows 一起启动，在「设置」里打开「开机自启动后台服务」。

**游戏库里找不到？** 先在游戏里手动保存一次，退出后点「重新扫描」。也可以点「更新游戏库」再试一次。如果还是没有，到「自定义游戏」里添加游戏进程和存档路径。只保存在游戏服务器上的角色进度，本机工具无法备份。

## 昨晚的进度被自动存档盖掉了

先退出游戏。要是今天这份进度也想留着，先点一次「立即备份」。

打开「版本与还原」，搜游戏名，按「最近备份」排序。找到昨晚那一行，点 **还原**。弹窗里再核对一次游戏名和版本时间，点 **确认还原**，完成后再进游戏读档。遇到 Steam 云存档冲突提示时，先看清本地和云端的时间，别让刚恢复的进度又被覆盖。

Windows 会在覆盖前把现有存档另存到 `%APPDATA%\GameSaver\PreRestore`，每款游戏最多留 3 份。快照写入失败时会停止还原。想长期留存的分支，请在「版本与还原」里固定。

## 两台电脑接着玩，怎么选同步模式？

在「云同步」里配置 Google Drive、OneDrive 或 WebDAV。第一次使用，可以先在玩得最多的电脑上备份并仅上传，再到另一台电脑选仅下载，核对版本后手动还原。

| 模式 | 会发生什么 |
| --- | --- |
| 仅上传 | 把本机的备份传到云端，当前游戏进度不变。 |
| 仅下载 | 把缺少的版本加到本机备份库。不会上传、清理云端版本或覆盖正在玩的进度。要接着玩，请到「版本与还原」选一份还原。 |
| 双向同步 | 比较存档实际修改时间。本机进度更新就备份并上传，云端进度更新就先保留本机快照，再还原到已识别的存档位置。 |

双向同步会改动本机存档。请先退出游戏，校准两台电脑的时钟。时间相差不超过 2 秒时不会自动覆盖。缺少存档时间的旧备份可以手动还原。建议在一台电脑同步完成后再打开另一台。

「设置」里的 **备份后按所选模式同步** 控制新建备份后的动作。若开启了定时任务，还要在「云同步」里单独查看它的执行方式。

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

## Linux 版

Linux 版有 GTK 3 界面和命令行，能查找 Steam、Proton、Heroic、Lutris、Bottles 和 Wine 环境里的存档。终端里运行 `gamesaver scan` 扫描游戏，`gamesaver list` 查看备份。后台服务为 `gs.service`，程序安装在 `/usr/lib/gamesaver/gs`，保留系统的 `/usr/bin/gs`。依赖和打包步骤见 [Linux 使用说明](https://github.com/zybin7890/GameSaver/blob/v1.3.0/linux/README.md)。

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

## 游戏库和版本号

v1.3.0 内置 21,146 条游戏记录，其中 8,811 条有简体中文名称。游戏库合并了项目已有规则、[Ludusavi 清单](https://github.com/mtkennerly/ludusavi-manifest)和 [Game Save Manager](https://github.com/dyang886/Game-Save-Manager) 的存档路径。合并时优先核对 Steam AppID，保留编号不同的同名游戏。实际能找到哪些存档，取决于平台和本机文件。

首次离线扫描、游戏库更新和批量同步都会跳过已知的纯网游及非游戏应用。旧版留下的备份仍可在「版本与还原」中查看。支持单人进度的游戏会继续备份。

版本号采用 `x.y.z`。重大更新递增 `x`，增加功能递增 `y`，修复问题递增 `z`。

## 反馈与许可

[反馈问题](https://github.com/zybin7890/GameSaver/issues)时，请带上系统版本、游戏名、启动平台和复现步骤。存档、账号信息和网盘凭据请留在本机。

本项目使用 [MIT-NC 非商用许可](LICENSE)。商业使用须事先取得版权持有人的书面许可。作者另有[禁止用 Rust 改写或移植的声明](NOTICE)。第三方组件沿用各自的许可。
