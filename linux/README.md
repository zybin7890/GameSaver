# GameSaver Linux (64-bit C23 / GTK3)

Native 64-bit Linux port (`-std=c23 -m64`) of **GameSaver v1.1.1** for Debian, Ubuntu, and Kubuntu (`amd64`).

## Features

- **XDG & Logs**: Config in `~/.config/GameSaver`, backups & database in `~/.local/share/GameSaver`, poster cache in `~/.cache/GameSaver/posters`, rotating logs in `~/GameSaver/logs/gamesaver.log` (7-day / 10 MB retention).
- **Steam + Proton + Multi-Launcher Discovery**: Scans Steam (`~/.steam/steam`, `~/.local/share/Steam`, Flatpak `com.valvesoftware.Steam`, `libraryfolders.vdf`, `appmanifest_*.acf`, `userdata/<uid>/<appid>/remote`, `compatdata/<appid>/pfx/...`), Heroic Games Launcher (`~/.config/heroic` & Flatpak `com.heroicgameslauncher.hgl` GOG/Epic/Legendary/Nile/sideload configs & Wine/Proton prefixes), Lutris (`~/.config/lutris/games/*.yml`, `~/.local/share/lutris/prefixes`, Flatpak `net.lutris.Lutris`), Bottles (`~/.local/share/bottles/bottles/*/bottle.yml`, Flatpak `com.usebottles.bottles`), default Wine (`~/.wine`, `$WINEPREFIX`), and `custom_games.json`, powered by `games_db.svdb`.
- **Cover Posters (`sv_poster`)**: Resolves local Steam 600×900 library cache (`appcache/librarycache/<appid>_library_600x900.jpg`, `<appid>/library_600x900.jpg`, and hashed subdirs) and XDG cache (`~/.cache/GameSaver/posters/<appid>.jpg`), renders thumbnails in GTK3 grid/list cards with graceful monogram fallback badges when absent, and supports optional online `curl` caching (`gamesaver posters --fetch` or UI **Posters** button).
- **Deduplicated Backup, Restore & Export**: SHA-256 tree fingerprinting, volatile noise filtering (`.log`, `.tmp`, `.lock`, shader caches), pin/note/delete, `max_backups` pruning, integrity verification, and `.zip`/`.svb` export/import via `miniz`.
- **Atomic Cloud Sync**: Ordered Google Drive -> OneDrive -> WebDAV (`~/GoogleDrive/GameSaver`, `~/OneDrive/GameSaver`, GVFS/rclone mounts via `.uploading_*.tmp` -> `fsync` -> SHA-256 verify -> `rename`, plus WebDAV via `curl`/`rclone`).
- **Desktop GUI, CLI & Daemon**:
  - `/usr/bin/gamesaver`: GTK3 dark Mica-styled UI + single-instance `flock`/Unix socket + CLI (`--version`, `--help`, `--self-test`, `scan`, `backup`, `list`, `restore`, `verify`, `export`, `import`, `posters [--fetch]`). `--self-test` succeeds cleanly even in headless environments without `DISPLAY`/`WAYLAND_DISPLAY`.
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
