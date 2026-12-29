#!/bin/bash
# Game Saver Server. Run on the VPS with your public DNS name, or --proxy URL.
set -euo pipefail
umask 077
export PATH=/usr/sbin:/usr/bin:/sbin:/bin
cd -- "$(dirname -- "$0")"
usage() {
  cat <<'HELP'
Game Saver Server 1.5.1
  sudo bash GameSaver-Server.run
  sudo bash GameSaver-Server.run saves.example.org
  sudo bash GameSaver-Server.run --proxy https://example.org/gamesaver/ [--no-pair]
Run without arguments in a terminal for guided setup.
Standalone HTTPS uses Let's Encrypt and needs free public TCP ports 80 and 443.
Proxy mode only listens on 127.0.0.1:18985. Forward the original Host and path.
Use "sudo gamesaver-server pair" for an additional device.
HELP
}
fail() { printf 'Game Saver: %s\n' "$*" >&2; exit 1; }
guided=no
if [ "$#" -eq 0 ]; then
  if [ ! -t 0 ]; then usage; exit 0; fi
  guided=yes
  printf '%s\n' 'Game Saver Server 1.5.1' \
    '  1  独立域名 / Automatic HTTPS (80, 443)' \
    '  2  已有网站 / Existing HTTPS reverse proxy (127.0.0.1:18985)'
  read -r -p '选择部署方式 / Choose 1 or 2 [Enter = cancel]  ' choice || exit 0
  case "$choice" in
    1)
      read -r -p '指向本机的域名 / Domain (saves.example.org)  ' host || exit 0
      [[ "$host" =~ ^[a-zA-Z0-9][a-zA-Z0-9.-]*\.[a-zA-Z0-9-]+$ ]] || fail '请输入域名 / Enter a domain without https:// or a path.'
      set -- "$host"
      ;;
    2)
      read -r -p '公开地址 / Public URL (https://example.org/gamesaver/)  ' public || exit 0
      [[ "$public" == https://?* ]] || fail '请输入 HTTPS 地址 / Enter a public HTTPS URL.'
      set -- --proxy "$public" --no-pair
      ;;
    '') exit 0 ;;
    *) fail '请选择 1 或 2 / Choose 1 or 2.' ;;
  esac
elif [ "$1" = --help ]; then
  usage
  exit 0
fi
[ "$(id -u)" = 0 ] || fail "Run with sudo or as root."
[ -d /run/systemd/system ] || fail "This installer needs Linux with systemd."
for tool in systemctl runuser useradd getent install sha256sum; do command -v "$tool" >/dev/null || fail "Missing $tool"; done
case "$(uname -m)" in
 x86_64|amd64) arch=amd64 ;;
 aarch64|arm64) arch=arm64 ;;
 *) fail "Supported Linux architectures are amd64 and arm64." ;;
esac
bin=./linux-$arch/gamesaver-server
[ -f "$bin" ] || fail "Missing Linux executable"
sha256sum --check --status SHA256SUMS || fail "Damaged server package"
mode=auto
if [ "$1" = --proxy ]; then
  shift; [ "$#" -gt 0 ] || fail "Provide an HTTPS URL after --proxy"
  url=$1; mode=proxy; extra='--listen=127.0.0.1:18985'
  caps=; ambient=
else
  url=https://$1/; extra=--auto-https
  caps=CAP_NET_BIND_SERVICE; ambient=CAP_NET_BIND_SERVICE
fi
shift
pair=yes
if [ "$#" -gt 0 ] && [ "$1" = --no-pair ]; then pair=no; shift; fi
[ "$#" = 0 ] || fail "Unexpected arguments"
if [ "$mode" = auto ]; then
 url="$("$bin" check --url="$url" --auto-https)"
else
 url="$("$bin" check --url="$url")"
fi
name=gamesaver-server
state=/var/lib/$name
program=/usr/local/lib/$name
command_path=/usr/local/bin/$name
unit=/etc/systemd/system/$name.service
first=yes
for item in "$unit" "$program" "$command_path" "$state";do [ ! -L "$item" ] || fail "Unexpected symlink at $item";done
if [ -f "$unit" ];then
 grep -Fxq '# Managed by Game Saver Server' "$unit" || fail "A different systemd unit already exists"
 first=no
elif [ -e "$program" ] || [ -e "$command_path" ] || [ -e "$state" ] || getent passwd "$name" >/dev/null;then
 fail "A previous unmanaged install exists. Inspect it before upgrading."
fi
if [ "$first" = yes ] && command -v ss >/dev/null;then
 if [ "$mode" = auto ]; then
    [ -z "$(ss -Hlt 'sport = :80 or sport = :443')" ] || fail "Port 80/443 in use. Use --proxy and keep your existing web server."
 else
    [ -z "$(ss -Hlt 'sport = :18985')" ] || fail "Local port 18985 is in use."
 fi
fi
if [ "$guided" = yes ]; then
  printf '\n%s\n%s\n' "$url" '将在本机安装或更新服务 / Install or update the service on this server.'
  read -r -p '继续 / Continue? [y/N]  ' answer || exit 0
  case "$answer" in y|Y|yes|YES) ;; *) exit 0 ;; esac
fi
if [ "$first" = yes ];then
 useradd --system --user-group --home-dir "$state" --no-create-home --shell /usr/sbin/nologin "$name"
fi
[ "$(id -u "$name")" -ne 0 ] || fail "Invalid service account"
install -d -o "$name" -g "$name" -m 0700 "$state"
install -d -o root -g root -m 0755 "$program" /usr/local/bin
temp=$(mktemp -d)
trap 'rm -f -- "$temp/unit" "$temp/cli"; rmdir -- "$temp"' EXIT
cat >"$temp/unit" <<UNIT
# Managed by Game Saver Server
[Unit]
Description=Game Saver WebDAV and device pairing
After=network-online.target
Wants=network-online.target
[Service]
Type=simple
User=$name
Group=$name
UMask=0077
ExecStart=$program/gamesaver-server serve --url=$url $extra
Restart=on-failure
RestartSec=5
TimeoutStopSec=30
NoNewPrivileges=yes
ProtectSystem=strict
ReadWritePaths=$state
ProtectHome=yes
PrivateTmp=yes
PrivateDevices=yes
ProtectKernelTunables=yes
ProtectKernelModules=yes
ProtectControlGroups=yes
RestrictSUIDSGID=yes
CapabilityBoundingSet=$caps
AmbientCapabilities=$ambient
[Install]
WantedBy=multi-user.target
UNIT
cat >"$temp/cli" <<'CLI'
#!/bin/sh
set -eu
export PATH=/usr/sbin:/usr/bin:/sbin:/bin
case "$1" in
  pair|user|devices|revoke|version) exec runuser -u gamesaver-server -- /usr/local/lib/gamesaver-server/gamesaver-server "$@" ;;
  *) echo "Usage: sudo gamesaver-server pair [--vault name] | user [--vault name] USER | devices | revoke DEVICE | version" >&2; exit 1 ;;
esac
CLI
changed=no
if ! cmp -s "$bin" "$program/gamesaver-server"; then
 install -m 0755 "$bin" "$program/gamesaver-server.new"
 mv -fT "$program/gamesaver-server.new" "$program/gamesaver-server"
 changed=yes
fi
if ! cmp -s "$temp/unit" "$unit"; then
 install -m 0644 "$temp/unit" "$unit"
 systemctl daemon-reload
 changed=yes
fi
install -m 0755 "$temp/cli" "$command_path"
systemctl enable "$name.service" >/dev/null
if [ "$changed" = yes ]; then systemctl restart "$name.service"; else systemctl start "$name.service"; fi
for i in $(seq 1 40); do
 if systemctl is-active --quiet "$name.service" && [ -s "$state/address.json" ] && grep -Fqx "\"$url\"" "$state/address.json"; then break;fi
 sleep 0.25
done
[ -s "$state/address.json" ] && grep -Fqx "\"$url\"" "$state/address.json" && systemctl is-active --quiet "$name.service" || fail "Startup failed. Inspect journalctl -u gamesaver-server."
if [ "$mode" = proxy ]; then
 printf '%s\n' "Proxy $url to http://127.0.0.1:18985 with the same Host and path."
 if [ "$guided" = yes ]; then
   printf '%s\n' '反向代理配置完成后生成配对链接 / After configuring the proxy, run' 'sudo gamesaver-server pair'
 fi
else
 printf '%s\n' "HTTPS is configured for $url. First access requests the certificate."
fi
if [ "$pair" = yes ]; then
 printf '%s\n' 'Game Saver → 云同步 → WebDAV → 粘贴配对链接' 'Copy this private, single-use link into the desktop app within 10 minutes.'
 "$command_path" pair
fi
