// Game Saver Server runs as a separate, unprivileged account. Only the local
// operator has access to the invitation and device management commands.
package main

import (
	"context"
	"crypto/tls"
	"errors"
	"flag"
	"fmt"
	"log"
	"net"
	"net/http"
	"net/url"
	"os"
	"os/signal"
	"path/filepath"
	"regexp"
	"strconv"
	"strings"
	"syscall"
	"time"

	"golang.org/x/crypto/acme/autocert"
)

const version = "1.5.1"
const defaultState = "/var/lib/gamesaver-server"

var pathPart = regexp.MustCompile("^[A-Za-z0-9_-]+$")
var dnsLabel = regexp.MustCompile("^[A-Za-z0-9]([A-Za-z0-9-]{0,61}[A-Za-z0-9])?$")

// Use exactly the same base URL grammar in the desktop client. Never trust an
// exchange response to choose the server where the credentials will be sent.
func parseBase(raw string) (*url.URL, error) {
	invalid := errors.New("use https://domain[/prefix/] or http://127.0.0.1:port/ for a local test")
	if raw == "" || len(raw) > 480 || strings.ContainsAny(raw, "\\%?#@ \r\n\t") || strings.HasSuffix(raw, ":") {
		return nil, invalid
	}
	u, err := url.Parse(raw)
	if err != nil || u.User != nil || u.Host == "" || u.Hostname() == "" || strings.HasSuffix(u.Host, ":") || len(u.Hostname()) > 253 {
		return nil, invalid
	}
	if u.Scheme != "https" && !(u.Scheme == "http" && u.Hostname() == "127.0.0.1" && u.Port() != "") {
		return nil, invalid
	}
	for _, label := range strings.Split(u.Hostname(), ".") {
		if !dnsLabel.MatchString(label) {
			return nil, invalid
		}
	}
	if u.Port() != "" {
		v, e := strconv.Atoi(u.Port())
		if e != nil || v < 1 || v > 65535 || len(u.Port()) > 5 {
			return nil, invalid
		}
	}
	if u.Path != "" && u.Path != "/" {
		for _, piece := range strings.Split(strings.TrimSuffix(strings.TrimPrefix(u.Path, "/"), "/"), "/") {
			if !pathPart.MatchString(piece) {
				return nil, invalid
			}
		}
	}
	u.Path = strings.TrimSuffix(u.Path, "/") + "/"
	u.Host = strings.ToLower(u.Host)
	return u, nil
}

func start(data, public, listen string, automatic bool, reserveMiB uint64) error {
	u, err := parseBase(public)
	if err != nil {
		return err
	}
	if automatic {
		if u.Scheme != "https" || u.Port() != "" || !strings.Contains(u.Hostname(), ".") || net.ParseIP(u.Hostname()) != nil {
			return errors.New("automatic HTTPS requires a public DNS host on port 443")
		}
		listen = ":443"
	} else {
		host, port, err := net.SplitHostPort(listen)
		n, e := strconv.Atoi(port)
		if err != nil || e != nil || n <= 0 || n > 65535 || host != "127.0.0.1" {
			return errors.New("proxy mode listens only on 127.0.0.1:port")
		}
		if u.Scheme == "http" && u.Host != listen {
			return errors.New("local test address and listener must match")
		}
	}
	if reserveMiB > 1<<40 {
		return errors.New("invalid disk reserve")
	}
	a, err := newApp(data, u, reserveMiB<<20)
	if err != nil {
		return err
	}
	ctx, cancel := signal.NotifyContext(context.Background(), os.Interrupt, syscall.SIGTERM)
	defer cancel()
	srv := &http.Server{Addr: listen, Handler: a, ReadHeaderTimeout: 10 * time.Second, IdleTimeout: 75 * time.Second, ReadTimeout: 2 * time.Hour, WriteTimeout: 2 * time.Hour, MaxHeaderBytes: 32 << 10}
	ln, err := net.Listen("tcp", listen)
	if err != nil {
		return err
	}
	defer ln.Close()
	var challenges *http.Server
	stop := make(chan error, 2)
	if automatic {
		m := &autocert.Manager{Prompt: autocert.AcceptTOS, Cache: autocert.DirCache(filepath.Join(data, "certificates")), HostPolicy: autocert.HostWhitelist(u.Hostname())}
		srv.TLSConfig = m.TLSConfig()
		srv.TLSConfig.MinVersion = tls.VersionTLS12
		h80, err := net.Listen("tcp", ":80")
		if err != nil {
			return err
		}
		defer h80.Close()
		challenges = &http.Server{Handler: m.HTTPHandler(http.NotFoundHandler()), ReadHeaderTimeout: 10 * time.Second, IdleTimeout: 30 * time.Second}
		go func() { stop <- challenges.Serve(h80) }()
	}
	if err := saveJSON(filepath.Join(data, "address.json"), u.String()); err != nil {
		return err
	}
	go func() {
		if automatic {
			stop <- srv.ServeTLS(ln, "", "")
		} else {
			stop <- srv.Serve(ln)
		}
	}()
	log.Printf("Game Saver Server %s ready", version)
	select {
	case err := <-stop:
		return err
	case <-ctx.Done():
		timeout, done := context.WithTimeout(context.Background(), 25*time.Second)
		defer done()
		if challenges != nil {
			_ = challenges.Shutdown(timeout)
		}
		return srv.Shutdown(timeout)
	}
}

func command(args []string) error {
	if len(args) == 0 {
		return errors.New("usage: gamesaver-server serve | pair [--vault NAME] | user [--vault NAME] USER | devices | revoke DEVICE | version")
	}
	if args[0] == "version" {
		fmt.Println(version)
		return nil
	}
	flags := flag.NewFlagSet(args[0], flag.ContinueOnError)
	data := flags.String("data", defaultState, "private service state directory")
	switch args[0] {
	case "serve", "check":
		public := flags.String("url", "", "public HTTPS base URL")
		listen := flags.String("listen", "127.0.0.1:18985", "local HTTP endpoint for a reverse proxy")
		automatic := flags.Bool("auto-https", false, "obtain and renew a certificate on ports 80 and 443")
		reserve := flags.Uint64("reserve-mib", 1024, "reject uploads that would consume the last N MiB")
		if err := flags.Parse(args[1:]); err != nil {
			return err
		}
		if flags.NArg() != 0 {
			return errors.New("unexpected arguments")
		}
		if args[0] == "check" {
			u, err := parseBase(*public)
			if err != nil {
				return err
			}
			if u.Scheme != "https" {
				return errors.New("a public install requires HTTPS")
			}
			if *automatic && (u.Port() != "" || net.ParseIP(u.Hostname()) != nil || !strings.Contains(u.Hostname(), ".")) {
				return errors.New("a public DNS host is required")
			}
			fmt.Println(u.String())
			return nil
		}
		return start(*data, *public, *listen, *automatic, *reserve)
	case "pair":
		vault := flags.String("vault", "main", "same vault for your own devices, separate names for separate users")
		if err := flags.Parse(args[1:]); err != nil {
			return err
		}
		if flags.NArg() != 0 {
			return errors.New("unexpected arguments")
		}
		link, err := invite(*data, *vault, time.Now())
		if err != nil {
			return err
		}
		fmt.Println(link)
		return nil
	case "user":
		vault := flags.String("vault", "main", "storage shared with devices in this vault")
		if err := flags.Parse(args[1:]); err != nil {
			return err
		}
		if flags.NArg() != 1 {
			return errors.New("expected one user name")
		}
		passcode, err := createUser(*data, *vault, flags.Arg(0))
		if err != nil {
			return err
		}
		_, err = fmt.Println(passcode)
		return err
	case "devices":
		if err := flags.Parse(args[1:]); err != nil {
			return err
		}
		if flags.NArg() != 0 {
			return errors.New("unexpected arguments")
		}
		return listDevices(*data, os.Stdout)
	case "revoke":
		if err := flags.Parse(args[1:]); err != nil {
			return err
		}
		if flags.NArg() != 1 {
			return errors.New("expected one device ID")
		}
		return revoke(*data, flags.Arg(0))
	default:
		return errors.New("unknown command")
	}
}
func main() {
	if err := command(os.Args[1:]); err != nil {
		log.Fatal(err)
	}
}
