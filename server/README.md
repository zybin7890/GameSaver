# Game Saver Server 1.5.1

在自己的 Linux 服务器上保存游戏备份。用 Windows 桌面版配对，服务器上无需安装桌面程序。已有普通 WebDAV 账号也可以继续在客户端手动填写，不必使用这个安装包。

## 第一次安装

1. 在「云同步 → WebDAV → 自行部署」查看安装步骤。服务端独立提供，把 `GameSaver-Server.run` 上传到自己的 Linux 服务器。支持 amd64 和 arm64，需要 systemd 和 Bash。
2. 将域名指向服务器。独立部署需要放行并空出 TCP 80 和 443。已有网站时选反向代理，见下方「已有 HTTPS 网站」。
3. 在服务器的安装包目录运行下面的命令。选 1 填域名，选 2 填已有网站的 HTTPS 地址。核对后输入 `y` 确认。直接回车取消。

```sh
sudo bash GameSaver-Server.run
```

程序会创建独立服务账户并启动 systemd 服务。独立域名模式首次访问时向 Let's Encrypt 申请证书。已准备好域名时也可直接运行 `sudo bash GameSaver-Server.run saves.example.org`，把示例域名换成自己的域名。

4. 复制终端最后输出的**完整配对链接**，保留 `#` 后面的内容。回到桌面版「云同步」→「WebDAV」→「粘贴配对链接」。核对地址后点确认。链接 10 分钟内有效，只能使用一次。请直接粘贴到客户端，别在浏览器打开或转发给他人。
5. 想保留原来的主云盘，先打开「多云备份」，再配对。未开启多云时，配对会切换到 WebDAV。需要自动上传时，选「仅上传」并打开「备份后按所选模式同步」。配对本身不会立即上传全部历史。第二台电脑可先用「仅下载」，再从「版本与还原」选择要玩的进度。

## 多台设备与不同用户

同一人的不同电脑可以共享默认存档空间 `main`。每台电脑都要生成新链接。

```sh
sudo gamesaver-server pair
```

不同用户请使用不同的存档空间名。示例中的 `player2` 可以换成 1 到 48 位小写字母、数字、下划线或短横线，开头必须是字母或数字。

```sh
sudo gamesaver-server pair --vault player2
```

同一空间里的设备可以读写该空间的全部存档。查看设备用 `sudo gamesaver-server devices`。要撤销设备，请将下方的 `DEVICE_ID` 替换成列表里的完整设备 ID。撤销不会删除存档。

```sh
sudo gamesaver-server revoke DEVICE_ID
```

## 手动填写 WebDAV 账号

想用自己选的用户名登录，可以在服务器终端创建账号。默认空间是 `main`，与该空间已配对的设备共享存档。给其他人开账号时，请指定单独的空间。

```sh
# 为自己的默认空间创建账号
sudo gamesaver-server user player1

# 为另一位用户创建独立空间和账号
sudo gamesaver-server user --vault player2 player2
```

用户名以小写字母开头，最多 32 位，可包含小写字母、数字、下划线和短横线。`gs-` 前缀由配对设备占用。已有账号不会被覆盖。

1. 终端只显示一次随机生成的四组密码，复制时保留短横线。
2. 在桌面版「云同步 → WebDAV」填入地址、用户名和密码。地址是站点地址加上 `dav/`，例如 `https://example.org/gamesaver/dav/`。
3. 点「测试并保存」。需要更换密码时，用 `sudo gamesaver-server revoke player1` 撤销旧账号，再用同一空间名和用户名重新创建，随后更新客户端。撤销账号会让使用它的设备立即失去访问权，存档仍保留在原空间。

## 已有 HTTPS 网站

使用独立路径，例如 `https://example.org/gamesaver/`。以下方式只在 `127.0.0.1:18985` 监听，证书由已有网站管理。安装程序不会修改你的网站配置。

```sh
sudo bash GameSaver-Server.run --proxy https://example.org/gamesaver/ --no-pair
```

把下段放进对应的 Nginx HTTPS 站点，保留请求路径和 Host。这里的 `proxy_pass` 端口后没有斜杠。为避免上传被中断，请一并检查上游网关的请求大小和超时限制。

```nginx
location ^~ /gamesaver/ {
    client_max_body_size 0;
    proxy_pass http://127.0.0.1:18985;
    proxy_set_header Host $http_host;
    proxy_http_version 1.1;
    proxy_request_buffering off;
    proxy_buffering off;
    proxy_send_timeout 300s;
    proxy_read_timeout 300s;
    access_log off;
}
```

```sh
sudo nginx -t && sudo systemctl reload nginx
curl -fsS https://example.org/gamesaver/healthz
sudo gamesaver-server pair
```

健康检查返回 `{"service":"gamesaver","api":1}` 后即可配对。根路径没有网页。直接访问 `dav/` 返回 401 表示访问需要设备凭据。

## 维护

- 运行状态用 `sudo systemctl status gamesaver-server` 检查。查看最近日志用 `sudo journalctl -u gamesaver-server -n 50`。
- 使用同一域名和相同模式重新运行安装命令即可更新。加上 `--no-pair` 可以跳过生成配对链接。更新保留原存档和已配对设备。
- 存档在 `/var/lib/gamesaver-server/vaults/<空间名>/files/`。默认留出最后 1 GiB 可用磁盘空间，空间不足会拒绝新上传。设备口令在 Windows 端用 DPAPI 保护，服务端只保存摘要。传输使用 HTTPS，备份文件本身没有额外的端到端加密，请只使用可信服务器。
- 服务为 Game Saver 实现了 WebDAV 的 OPTIONS、PROPFIND（Depth 0/1）、HEAD、GET、MKCOL、PUT、DELETE。上传需要声明长度。其他依赖 MOVE、LOCK 等操作的通用挂载工具可能不兼容。
- 开发者可在源码根目录执行 `python server/package.py build/server` 重建双架构安装包。Go 版本以 `server/go.mod` 为准。第三方组件许可随安装包提供。
