# GameSaver Linux (64-bit C23 / GTK3)

Native 64-bit Linux port (`-std=c23 -m64`) of **GameSaver v1.1.1** for Debian, Ubuntu, and Kubuntu (`amd64`).

## Features

- **XDG & Logs**: Config in `~/.config/GameSaver`, backups & database in `~/.local/share/GameSaver`, rotating logs in `~/GameSaver/logs/gamesaver.log` (7-day / 10 MB retention).
- **Steam + Proton + Native Linux Discovery**: Scans `~/.steam/steam`, `~/.local/share/Steam`, Flatpak Steam, `libraryfolders.vdf`, `appmanifest_*.acf`, `userdata/<uid>/<appid>/remote`, `compatdata/<appid>/pfx/drive_c/users/steamuser/...`, and `custom_games.json`, powered by the 17,819-entry `games_db.svdb` database with bilingual zh/en normalization and online-only game filtering.
- **Deduplicated Backup, Restore & Export**: SHA-256 tree fingerprinting, volatile noise filtering (`.log`, `.tmp`, `.lock`, shader caches), pin/note/delete, `max_backups` pruning, integrity verification, and `.zip`/`.svb` export/import via `miniz`.
- **Atomic Cloud Sync**: Ordered Google Drive -> OneDrive -> WebDAV (`~/GoogleDrive/GameSaver`, `~/OneDrive/GameSaver`, GVFS/rclone mounts via `.uploading_*.tmp` -> `fsync` -> SHA-256 verify -> `rename`, plus WebDAV via `curl`/`rclone`).
- **Desktop GUI, CLI & Daemon**:
  - `/usr/bin/gamesaver`: GTK3 dark Mica-styled UI + single-instance `flock`/Unix socket + CLI (`--version`, `--self-test`, `scan`, `backup`, `list`, `restore`, `verify`, `export`, `import`).
  - `/usr/bin/gamesaver-agent`: `/proc` background daemon with `flock` + Unix socket IPC and systemd user unit (`gamesaver-agent.service`).

## Build & Package (`amd64`)

```bash
sudo apt install build-essential cmake pkg-config libgtk-3-dev libssl-dev zlib1g-dev curl
cd linux
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
ctest --test-dir build --output-on-failure
bash packaging/build_deb.sh "$(pwd)" "$(pwd)/build" "$(pwd)/gamesaver_1.1.1-1_amd64.deb"
sudo apt install ./gamesaver_1.1.1-1_amd64.deb
```
