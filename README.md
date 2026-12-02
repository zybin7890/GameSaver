# Game Saver (C23 · WinUI 3 Mica)

纯 **C23 (`-std=c23`)** 从零开发设计的 Windows 游戏存档备份、还原、迁移与云端同步工具，采用 **Windows 11 原生云母 (Mica) + Direct2D / DirectWrite / DirectComposition** 硬件加速 WinUI 3 风格界面，并配备超轻量后台自动运行守护进程（`gamesaver_agent.exe`，约 1.2 MB 内存占用）。

## 开源协议与声明 (License & Notice)

- **开源协议**：本项目基于 **GNU Affero General Public License v3.0 (AGPL-3.0)** 开源，详见 [LICENSE](LICENSE) 与 [NOTICE](NOTICE)。
- **特别声明（禁止 Rust 改写）**：**严禁使用 Rust 语言改写、重写或移植本项目（No Rust Rewrites Permitted）**。

## 核心特性

1. **参考 Game-Save-Manager (PCGamingWiki) 的存档定位引擎**
   - 自动扫描本机 **Steam**（`libraryfolders.vdf`、`loginusers.vdf`、`appmanifest_*.acf`）、**Epic Games**（`LauncherInstalled.dat`、`Saved/Data`）、**Ubisoft Connect**（`settings.yaml`、`savegames`）、**EA App**、**GOG Galaxy**、**Battle.net**、**Xbox**、**Rockstar** 平台安装目录与登录账号 UID。
   - 内置 `games_db.svdb`（从 PCGamingWiki / Ludusavi 清单编译，收录 **18,363 款游戏**），并支持应用内一键在线更新游戏库。
   - **已删除游戏同样平等识别**：即使游戏本体已卸载/删除，只要本地仍存在存档文件，启动扫描、快速扫描、定时备份与后台自动运行均平等识别与显示，不作差别对待。
   - 完整支持 `{{p|appdata}}`、`{{p|localappdata}}`、`{{p|userprofile/documents}}`、`{{p|userprofile/appdata/locallow}}`、`{{p|steam}}`、`{{p|uid}}`、`{{p|game}}`、`{{p|hkcu}}` 等占位符、`*`/`?`/`**` 通配符与注册表存档键导出/还原。

2. **WinUI 3 云母 (Mica) 现代界面**
   - 原生 Windows 11 `DWMWA_SYSTEMBACKDROP_TYPE` (Mica) + DirectComposition 预乘 Alpha 合成 + Direct2D/DirectWrite 高 DPI 渲染。
   - 支持深色 / 浅色 / 跟随系统主题实时切换，自定义标题栏与 NavigationView 侧边导航栏，提供海报视图、列表视图与 8 种排序方式。

3. **备份、还原、便携导出 (`.zip` / `.svb`) 与滚动保留策略**
   - 时间线多版本备份，支持**永久固定版本**（免受滚动保留上限清理）与版本冲突检测（本地存档更新时弹出确认）。
   - **保留最新 N 个版本并清理旧版**：支持自定义每款游戏保留最新 `N` 个备份版本；本地与云端（WebDAV / OneDrive / Google Drive）均自动删除旧的与超出 `N` 个的多余备份。
   - 支持将存档、自定义游戏规则与配置打包导出为标准 `.zip` / `.svb` 归档，并在新电脑一键智能合并导入。

4. **多云盘同步与多重备份**
   - **WebDAV**（坚果云 / Nextcloud / Alist / NAS）：`MKCOL` / `PROPFIND` / `PUT` / `GET` / `DELETE`，密码使用 Windows DPAPI 加密存储。
   - **OneDrive**（Microsoft Graph API v1.0 / 本机同步目录）：OAuth2 PKCE 浏览器授权，自动刷新 Token，支持分片上传大存档。
   - **Google Drive**（Drive API v3 / 本机同步目录）：OAuth2 PKCE 浏览器授权，统一收敛至单一远程根目录（自动合并清理重复目录），防止并发重复创建文件夹或重复文件。
   - 支持**备份 (仅上传)** / **同步 (双向)** 模式、**多重备份**（同时同步至多个已启用网盘）与**定时同步 / 上传备份**（间隔分钟或每日定点 `HH:MM`）。

5. **超轻量后台自动运行守护进程 (`gamesaver_agent.exe`)**
   - 独立极简 Win32 托盘进程（无 D3D/D2D 依赖，常驻内存约 1.2 MB）。
   - 检测目标游戏进程启动后通过 `OpenProcess` + `WaitForSingleObject` 零 CPU 等待退出（并兼容反作弊进程的快照回退检测），**游戏退出瞬间自动备份并立即触发云同步**。

## 构建与运行

需要 GCC 14+ / MinGW-w64 UCRT64（已验证 GCC 16.2.0 `-std=c23`）与 CMake 3.22+、Ninja：

```powershell
cmake -S . -B build -G Ninja -DCMAKE_C_COMPILER=gcc -DCMAKE_BUILD_TYPE=Release
cmake --build build
.\build\gamesaver_tests.exe
.\build\GameSaver.exe
```

## 目录结构

- `src/core/`：通用工具、DPAPI/加密、配置管理、平台检测、PCGamingWiki 数据库与路径解析、备份/还原/滚动清理/归档、WinHTTP、WebDAV/OneDrive/Google Drive 同步、Named Pipe IPC。
- `src/agent/`：`gamesaver_agent.exe` 超轻量后台自动运行守护进程与系统托盘。
- `src/ui/`：`GameSaver.exe` WinUI 3 Mica Direct2D/DirectComposition 桌面端。
- `tests/`：单元与端到端集成测试（包含本地 Mock WebDAV 同步/滚动清理测试与真实进程退出自动备份端到端测试）。
- `data/games_db.svdb`：预编译 PCGamingWiki 18,363 款游戏存档数据库索引。
