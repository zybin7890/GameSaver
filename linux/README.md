# Game Saver 1.3.0 · Linux

玩完游戏退出后自动留一份进度，换电脑时可以先把云端版本下载到本地，再决定是否还原。安装包面向 Debian 13 与兼容的 x86-64 桌面系统。

## 安装与第一次备份

下载 [amd64 安装包](https://github.com/zybin7890/GameSaver/releases/download/v1.3.0/gamesaver_1.3.0-1_amd64.deb)，在下载目录运行以下命令。

```bash
sudo apt install ./gamesaver_1.3.0-1_amd64.deb
gamesaver
```

1. 在「游戏库」点「重新扫描」。支持 Steam、Proton、Heroic、Lutris、Bottles、Wine 和部分原生 Linux 游戏。没有识别到时，在「自定义游戏」添加实际存档目录。
2. 点游戏卡片上的「详细设置」，核对存档位置，必要时更改安装目录。已知的图形设置、日志、缓存、上传标记等会被过滤。自定义时尽量选具体的存档子目录，避免把整个安装目录当作存档。
3. 退出游戏后点「立即备份」，到「版本与还原」校验版本。进度没有变化时会跳过重复备份。想长期保留某个版本，可以将它固定。
4. 想在退出游戏时自动备份，在「设置」中启动后台服务 gs，再到「详细设置」开启这款游戏的自动备份。需要下次登录后继续运行时，勾选登录桌面时自动启动。

「设置」支持切换简体中文、英语、日语、韩语、西班牙语和俄语，可以调整版本保留数量、日志天数和容量，以及批量备份、上传、下载各自的并发上限。「更新游戏库」合并已有规则、Ludusavi、内置规则和 Game Save Manager 的资料。更新失败时保留本地库。离线安装包内含 21,146 款游戏的资料，实际可识别的游戏取决于平台、存档位置和安装情况。

首次离线扫描、游戏库更新和批量同步都会跳过已知的纯网游及非游戏应用。旧版留下的备份仍可在「版本与还原」中查看。支持单人进度的游戏会继续备份。

## 云同步与计划任务

在「云同步」中勾选需要的服务。Google Drive 和 OneDrive 使用已经同步或挂载的本地目录，例如 GVFS 或 rclone 挂载点。填写可访问的绝对路径，默认在其下使用 `game_saver` 子目录。WebDAV 请使用专门存放备份的目录地址，填写账号和应用专用密码，先点「测试连接」。

| 模式 | 运行后会发生什么 |
| --- | --- |
| 仅上传 | 将本地备份中云端缺少的版本上传。不会下载或改动正在玩的存档。 |
| 仅下载 | 将云端有、本机缺少的版本下载到「版本与还原」。不会上传，也不会替换正在玩的存档。 |
| 双向同步 | 对比实际游戏进度文件的修改时间。本地更新时先备份再上传，云端更新时先给当前进度做快照，再还原匹配的版本。 |

双向同步要求云端版本在本轮仍然存在，且能匹配本机存档位置并通过内容校验。游戏正在运行、修改时间相差不超过两秒、旧版备份缺少明确的进度时间或无法匹配本机目录时，不会自动覆盖。刚换设备还没有本地进度时，建议先「仅下载」，然后手动选择版本还原。

在云同步页下方可以设置按分钟间隔或每天定点执行。计划任务的动作单独选择，包括「备份并上传」「仅上传云端」「仅下载云端存档」和「双向同步」。点「保存配置」生效。「立即执行」运行当前计划。定时任务依赖后台服务，退出主窗口后请保持 gs 运行。

## 还原与文件位置

先退出游戏。到「版本与还原」选择游戏和版本，点击还原，核对弹窗中的目标和时间。替换已有进度前会创建本地 `PreRestore` 快照，快照创建失败会中止还原。还原前的文件保存在 `PreRestore/<游戏 ID>/<时间与随机后缀>/path1` 等目录中，`backup_info.json` 记录各路径的对应关系。需要找回旧进度时，先关闭游戏并保留当前文件，再按对应关系复制回去。

| 内容 | 默认位置 |
| --- | --- |
| 设置、自定义规则 | `~/.config/GameSaver/` |
| 备份、还原前快照 | `~/.local/share/GameSaver/backups/`、`~/.local/share/GameSaver/PreRestore/` |
| 游戏库 | `~/.local/share/GameSaver/games_db.svdb` |
| 封面缓存 | `~/.cache/GameSaver/posters/` |
| 日志 | `~/GameSaver/logs/gamesaver.log` |

路径会随 XDG 设置和自定义备份目录变化。在「自定义游戏」页面可以导入、导出 ZIP 或 SVB 归档。仅导入来源可信的归档。

## 后台服务与命令行

后台程序安装在 `/usr/lib/gamesaver/gs`，保留 `gamesaver-agent` 兼容命令及 `gamesaver-agent.service` 别名。`/usr/bin/gs` 留给 Ghostscript。使用 systemd 的桌面可以通过以下命令管理服务。

```bash
systemctl --user daemon-reload
systemctl --user enable --now gs.service
systemctl --user status gs.service
systemctl --user disable --now gs.service
```

```bash
gamesaver --help
gamesaver scan --json
gamesaver backup steam_1245620
gamesaver list steam_1245620
gamesaver verify steam_1245620
```

## 从仓库构建与检查

在仓库根目录运行。构建需要支持 C23 的编译器，Debian 13 上已使用 GCC 14、GTK 3 和 CMake 验证。安装后可以用最后两条命令分别检查图形界面和后台程序。

```bash
sudo apt install build-essential cmake pkg-config libgtk-3-dev libssl-dev zlib1g-dev libexpat1-dev libsqlite3-0 curl python3 xvfb xauth
cmake -S linux -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
ctest --test-dir build --output-on-failure
bash linux/packaging/build_deb.sh "$PWD/linux" "$PWD/build" "$PWD/gamesaver_1.3.0-1_amd64.deb"
sudo apt install ./gamesaver_1.3.0-1_amd64.deb
G_DEBUG=fatal-criticals xvfb-run -a gamesaver --self-test
/usr/lib/gamesaver/gs --self-test
```

[项目主页](https://gamesaver.zybin.live/) · [使用许可](../LICENSE) · [游戏资料来源与作者声明](../NOTICE)
