package main

import (
	"context"
	"encoding/hex"
	"errors"
	"io"
	"io/fs"
	"net/http"
	"net/url"
	"os"
	"path/filepath"
	"strings"
	"sync"
	"unicode/utf8"

	"golang.org/x/net/webdav"
)

type app struct {
	data    string
	public  *url.URL
	reserve uint64
	pairMu  sync.Mutex
	mu      sync.Mutex
	pending uint64
}

func newApp(data string, u *url.URL, reserve uint64) (*app, error) {
	for _, dir := range []string{"", "devices", "invitations", "vaults"} {
		if err := os.MkdirAll(filepath.Join(data, dir), 0700); err != nil {
			return nil, err
		}
	}
	return &app{data: data, public: u, reserve: reserve}, nil
}

// Every request opens only its own data directory, never the device database.
// The standard WebDAV handler is used for property XML and read requests.
type files struct{ root *os.Root }

func localName(p string) (string, error) {
	p = strings.TrimSuffix(strings.TrimPrefix(p, "/"), "/")
	if p == "" {
		return ".", nil
	}
	if !fs.ValidPath(p) || p == "." || !utf8.ValidString(p) || strings.ContainsAny(p, "\\:\x00\r\n") || strings.Count(p, "/") > 63 {
		return "", fs.ErrInvalid
	}
	return filepath.Localize(p)
}
func (f files) Mkdir(_ context.Context, name string, _ os.FileMode) error {
	p, err := localName(name)
	if err != nil {
		return err
	}
	return f.root.Mkdir(p, 0700)
}
func (f files) OpenFile(_ context.Context, name string, flag int, _ os.FileMode) (webdav.File, error) {
	p, err := localName(name)
	if err != nil {
		return nil, err
	}
	if flag != os.O_RDONLY {
		return nil, fs.ErrPermission
	}
	return f.root.Open(p)
}
func (f files) RemoveAll(_ context.Context, name string) error {
	p, err := localName(name)
	if err != nil || p == "." {
		return fs.ErrPermission
	}
	return f.root.RemoveAll(p)
}
func (f files) Rename(context.Context, string, string) error { return fs.ErrPermission }
func (f files) Stat(_ context.Context, name string) (os.FileInfo, error) {
	p, err := localName(name)
	if err != nil {
		return nil, err
	}
	return f.root.Stat(p)
}

func (a *app) ServeHTTP(w http.ResponseWriter, r *http.Request) {
	w.Header().Set("Cache-Control", "no-store")
	w.Header().Set("X-Content-Type-Options", "nosniff")
	w.Header().Set("Referrer-Policy", "no-referrer")
	if !strings.EqualFold(r.Host, a.public.Host) || !strings.HasPrefix(r.URL.Path, a.public.Path) {
		w.WriteHeader(404)
		return
	}
	path := strings.TrimPrefix(r.URL.Path, a.public.Path)
	switch path {
	case "healthz":
		if r.Method != "GET" && r.Method != "HEAD" {
			w.WriteHeader(405)
			return
		}
		w.Header().Set("Content-Type", "application/json")
		_, _ = io.WriteString(w, "{\"service\":\"gamesaver\",\"api\":1}\n")
		return
	case "api/v1/pair":
		a.pair(w, r)
		return
	}
	if path != "dav" && !strings.HasPrefix(path, "dav/") {
		w.WriteHeader(404)
		return
	}
	vault, ok := a.authenticate(r)
	if !ok {
		w.Header().Set("WWW-Authenticate", "Basic realm=\"Game Saver\", charset=\"UTF-8\"")
		w.WriteHeader(401)
		return
	}
	raw := strings.TrimPrefix(path, "dav")
	if strings.Contains(raw, "//") || r.URL.RawQuery != "" {
		w.WriteHeader(400)
		return
	}
	name, err := localName(raw)
	if err != nil {
		w.WriteHeader(400)
		return
	}
	const methods = "OPTIONS, PROPFIND, GET, HEAD, MKCOL, PUT, DELETE"
	switch r.Method {
	case "OPTIONS":
		w.Header().Set("Allow", methods)
		w.Header().Set("DAV", "1")
		w.WriteHeader(200)
		return
	case "PROPFIND":
		depth := r.Header.Get("Depth")
		if depth != "0" && depth != "1" {
			w.WriteHeader(403)
			return
		}
		r.Body = http.MaxBytesReader(w, r.Body, 64<<10)
	case "PUT", "MKCOL", "DELETE":
		if name == "." {
			w.WriteHeader(405)
			return
		}
	case "GET", "HEAD":
		w.Header().Set("Content-Disposition", "attachment")
	default:
		w.Header().Set("Allow", methods)
		w.WriteHeader(405)
		return
	}
	dir := filepath.Join(a.data, "vaults", vault)
	root, err := os.OpenRoot(filepath.Join(dir, "files"))
	if err != nil {
		w.WriteHeader(503)
		return
	}
	defer root.Close()
	if r.Method == "PUT" {
		if strings.HasSuffix(raw, "/") {
			w.WriteHeader(409)
			return
		}
		w.WriteHeader(a.put(r, dir, root, name))
		return
	}
	if r.Method == "DELETE" || r.Method == "MKCOL" {
		a.mu.Lock()
		defer a.mu.Unlock()
	}
	h := webdav.Handler{Prefix: a.public.Path + "dav", FileSystem: files{root}, LockSystem: webdav.NewMemLS()}
	h.ServeHTTP(w, r)
}

// Reserve the length before accepting the body. A partial transfer stays next
// to, but outside, the visible DAV tree. Publish with a single rename.
func (a *app) put(r *http.Request, dir string, root *os.Root, name string) int {
	if r.ContentLength < 0 {
		return http.StatusLengthRequired
	}
	if r.Header.Get("Content-Range") != "" || r.Header.Get("If-Match") != "" || (r.Header.Get("If-None-Match") != "" && r.Header.Get("If-None-Match") != "*") {
		return 412
	}
	noReplace := r.Header.Get("If-None-Match") == "*"
	validate := func() (int, bool) {
		info, e := root.Lstat(name)
		if e == nil {
			if noReplace {
				return 412, false
			}
			if !info.Mode().IsRegular() {
				return 409, false
			}
			return 204, true
		}
		if !errors.Is(e, fs.ErrNotExist) {
			return 409, false
		}
		d, e := root.Stat(filepath.Dir(name))
		if e != nil || !d.IsDir() {
			return 409, false
		}
		return 201, true
	}
	if status, ok := validate(); !ok {
		return status
	}
	n := uint64(r.ContentLength)
	a.mu.Lock()
	free, e := freeBytes(dir)
	if e != nil || free < a.reserve || a.pending > free-a.reserve || n > free-a.reserve-a.pending {
		a.mu.Unlock()
		return 507
	}
	a.pending += n
	a.mu.Unlock()
	defer func() { a.mu.Lock(); a.pending -= n; a.mu.Unlock() }()
	slot, e := os.OpenRoot(dir)
	if e != nil {
		return 500
	}
	defer slot.Close()
	tmp := ".upload-" + hex.EncodeToString(randomBytes(16))
	f, e := slot.OpenFile(tmp, os.O_CREATE|os.O_EXCL|os.O_WRONLY, 0600)
	if e != nil {
		return 507
	}
	defer slot.Remove(tmp)
	count, e := io.Copy(f, io.LimitReader(r.Body, r.ContentLength+1))
	if e == nil {
		e = f.Sync()
	}
	if err := f.Close(); e == nil {
		e = err
	}
	if e != nil || count != r.ContentLength || r.Context().Err() != nil {
		return 400
	}
	a.mu.Lock()
	defer a.mu.Unlock()
	status, ok := validate()
	if !ok {
		return status
	}
	// No DAV operation can create symlinks. Reject local symlink parents too.
	for p := filepath.Dir(name); p != "."; p = filepath.Dir(p) {
		info, err := root.Lstat(p)
		if err != nil || !info.IsDir() {
			return 409
		}
	}
	if err := slot.Rename(tmp, filepath.Join("files", name)); err != nil {
		return 507
	}
	return status
}
