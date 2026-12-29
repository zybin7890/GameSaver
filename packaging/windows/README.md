# 构建 Windows 安装包

在仓库根目录操作。桌面版按项目 README 使用 MinGW-w64、CMake 和 Ninja 构建为 x64 Release。以下示例使用 `build\windows` 作为构建目录。Windows 包使用 PowerShell 7 和 Inno Setup 6.7.3。单独构建 Linux 服务端时还需 Python 3 和 Go。

在 `build\inputs` 准备 Windows amd64 的 `rclone.exe`（v1.76.0）和 [Kira 维护的简体中文语言文件](https://github.com/kira-96/Inno-Setup-Chinese-Simplified-Translation) `ChineseSimplified.isl`。本次简体中文文件 SHA-256 为 `e0b0b350e2245f3c5e65586dfe43d574f6e7f06f2261149aba284954b3fc9a8d`。把 `ISCC.exe` 加入当前终端的 PATH。

```powershell
$ErrorActionPreference = 'Stop'
cmake -S . -B build/windows -G Ninja -DCMAKE_C_COMPILER=gcc -DCMAKE_BUILD_TYPE=Release
cmake --build build/windows

# 每次使用空目录。payload 里只放下列面向用户的文件。
$stage = Join-Path $PWD 'build/dist-152'
if (Test-Path -LiteralPath $stage) { throw '请选择新的打包目录' }
$payload = Join-Path $stage 'payload'
New-Item -ItemType Directory -Path "$payload\data" -Force | Out-Null
Copy-Item .\build\windows\GameSaver.exe,.\build\windows\gs.exe,.\build\inputs\rclone.exe $payload
Copy-Item .\data\games_db.svdb "$payload\data"
Copy-Item .\CHANGELOG.md,.\README.md,.\LICENSE,.\NOTICE,.\packaging\windows\THIRD-PARTY.txt $payload
Copy-Item .\packaging\windows\*.iss,.\build\inputs\ChineseSimplified.isl $stage
& .\packaging\windows\brand.ps1 -Destination $stage
if ((Get-ChildItem $payload -File -Recurse).Count -ne 9) { throw '打包文件不完整' }
ISCC.exe "$stage\GameSaver.iss"
if ($LASTEXITCODE) { throw '安装包构建失败' }
Compress-Archive -Path "$payload\*" -DestinationPath "$stage\GameSaver-v1.5.2-win64-portable.zip"
Get-FileHash -Path "$stage\*.exe","$stage\*.zip" -Algorithm SHA256

# 可选，独立构建并分发。不要放进 payload。
python server/package.py build/server
if ($LASTEXITCODE) { throw '服务端构建失败' }
Copy-Item .\build\server\GameSaver-Server.run,.\build\server\SERVER-THIRD-PARTY.txt $stage
Copy-Item .\server\README.md "$stage\GameSaver-Server-README.md"
```

`brand.ps1` 同时生成透明的 `emblem.png` 和 10 档 `wizard.ico`。如需改动图标，请在编译桌面版之前将新 ICO 复制到 `assets\savevault.ico`。使用相同图标可保持标题栏、安装包和安装后的快捷方式一致。

验收时检查安装目录、许可协议、桌面快捷方式、安装进度和完成页。覆盖安装时额外检查正常退出、拒绝退出和手动退出，验证其他目录的同名进程未受影响。安装使用当前用户权限，静默模式支持 `/VERYSILENT /NORESTART /TASKS=desktopicon /DIR=D:\Tool\GameSaver`。在临时环境里核对安装文件和 ZIP 内容。不要把本机配置、账号、配对链接、已配对设备或真实存档放入发布目录。

客户端只在点击「自行部署」时查找独立包。可以将它放在客户端旁边。安装时若安装程序与独立包同目录，将记录该目录供客户端定位。两者都没有时提供发布页入口，普通 WebDAV 和配对不受影响。
