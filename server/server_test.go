package main

import (
	"bytes"
	"encoding/json"
	"fmt"
	"net/http/httptest"
	"os"
	"path/filepath"
	"strings"
	"sync"
	"sync/atomic"
	"testing"
	"time"
)

const publicForTest = "https://saves.example.org/game/"

func fixture(t *testing.T) *app {
	t.Helper()
	u, err := parseBase(publicForTest)
	if err != nil {
		t.Fatal(err)
	}
	a, err := newApp(t.TempDir(), u, 0)
	if err != nil {
		t.Fatal(err)
	}
	if err := saveJSON(filepath.Join(a.data, "address.json"), u.String()); err != nil {
		t.Fatal(err)
	}
	return a
}
func (a *app) request(cred login, method, resource, body string, extra ...string) *httptest.ResponseRecorder {
	r := httptest.NewRequest(method, publicForTest+resource, strings.NewReader(body))
	if cred.User != "" {
		r.SetBasicAuth(cred.User, cred.Password)
	}
	if method == "POST" {
		r.Header.Set("Content-Type", "application/json")
	}
	for i := 0; i < len(extra); i += 2 {
		r.Header.Set(extra[i], extra[i+1])
	}
	w := httptest.NewRecorder()
	a.ServeHTTP(w, r)
	return w
}
func check(t *testing.T, w *httptest.ResponseRecorder, want int) {
	t.Helper()
	if w.Code != want {
		t.Fatalf("unexpected HTTP status %d, expected %d", w.Code, want)
	}
}
func (a *app) issue(t *testing.T, vault string, when time.Time) string {
	t.Helper()
	link, err := invite(a.data, vault, when)
	if err != nil {
		t.Fatal(err)
	}
	code := strings.TrimPrefix(link, publicForTest+linkMarker)
	if !validSecret.MatchString(code) {
		t.Fatal("invalid invitation")
	}
	return fmt.Sprintf("{\"code\":%q}", code)
}
func (a *app) device(t *testing.T, vault string) login {
	t.Helper()
	body := a.issue(t, vault, time.Now())
	w := a.request(login{}, "POST", "api/v1/pair", body)
	check(t, w, 200)
	var c login
	if json.Unmarshal(w.Body.Bytes(), &c) != nil || !validDevice.MatchString(c.User) || !validSecret.MatchString(c.Password) {
		t.Fatal("invalid credential")
	}
	if w.Header().Get("Cache-Control") != "no-store" {
		t.Fatal("unexpected caching policy")
	}
	data, _ := os.ReadFile(filepath.Join(a.data, "devices", c.User+".json"))
	if bytes.Contains(data, []byte(c.Password)) {
		t.Fatal("secret stored in cleartext")
	}
	check(t, a.request(login{}, "POST", "api/v1/pair", body), 403)
	return c
}
func TestNamedWebDAVAccount(t *testing.T) {
	a := fixture(t)
	for _, name := range []string{"", "../test", "gs-111111111111111111111111", "device:pass", "UPPER"} {
		if _, err := createUser(a.data, "mine", name); err == nil {
			t.Error("accepted invalid username")
		}
	}
	if _, err := createUser(a.data, "../outside", "player"); err == nil {
		t.Fatal("accepted invalid vault")
	}
	pw, err := createUser(a.data, "mine", "player")
	if err != nil || !validPasscode.MatchString(pw) {
		t.Fatal("account generation failed", err)
	}
	if _, err := createUser(a.data, "mine", "player"); err == nil {
		t.Fatal("replaced an existing account")
	}
	data, err := os.ReadFile(filepath.Join(a.data, "devices", "player.json"))
	var devices bytes.Buffer
	if err != nil || bytes.Contains(data, []byte(pw)) || listDevices(a.data, &devices) != nil ||
		!strings.Contains(devices.String(), "player\tmine\t") || strings.Contains(devices.String(), pw) {
		t.Fatal("invalid credential storage or device listing")
	}
	cred := login{"player", pw}
	paired := a.device(t, "mine")
	check(t, a.request(cred, "PUT", "dav/test.sav", "data"), 201)
	check(t, a.request(paired, "GET", "dav/test.sav", ""), 200)
	check(t, a.request(a.device(t, "another"), "GET", "dav/test.sav", ""), 404)
	if err := revoke(a.data, "player"); err != nil {
		t.Fatal(err)
	}
	check(t, a.request(cred, "PROPFIND", "dav/", ""), 401)
	check(t, a.request(paired, "GET", "dav/test.sav", ""), 200)
}

func TestPairOnceEvenWhenSimultaneous(t *testing.T) {
	a := fixture(t)
	check(t, a.request(login{}, "POST", "api/v1/pair", a.issue(t, "mine", time.Now().Add(-11*time.Minute))), 403)
	if _, e := invite(a.data, "../invalid", time.Now()); e == nil {
		t.Fatal("invalid vault")
	}
	body := a.issue(t, "mine", time.Now())
	var accepted atomic.Int32
	var wg sync.WaitGroup
	for range 8 {
		wg.Go(func() {
			w := a.request(login{}, "POST", "api/v1/pair", body)
			if w.Code == 200 {
				accepted.Add(1)
			} else if w.Code != 403 {
				t.Error(w.Code)
			}
		})
	}
	wg.Wait()
	if count := accepted.Load(); count != 1 {
		t.Fatalf("invitation accepted %d times, want exactly once", count)
	}
	devices, err := os.ReadDir(filepath.Join(a.data, "devices"))
	if err != nil || len(devices) != 1 {
		t.Fatalf("got %d device records, want one (read error %v)", len(devices), err)
	}
	check(t, a.request(login{}, "POST", "api/v1/pair", body), 403)
}
func TestSharedDeviceAndSeparateVault(t *testing.T) {
	a := fixture(t)
	c1, c2, other := a.device(t, "mine"), a.device(t, "mine"), a.device(t, "yours")
	check(t, a.request(login{}, "PROPFIND", "dav/", "", "Depth", "0"), 401)
	check(t, a.request(c1, "PROPFIND", "dav/", "", "Depth", "0"), 207)
	check(t, a.request(c1, "MKCOL", "dav/saves", ""), 201)
	uri := "dav/saves/slot%201.zip"
	check(t, a.request(c1, "PUT", uri, "sample", "If-None-Match", "*"), 201)
	check(t, a.request(c1, "PUT", uri, "other", "If-None-Match", "*"), 412)
	listing := a.request(c2, "PROPFIND", "dav/saves/", "", "Depth", "1")
	check(t, listing, 207)
	if !strings.Contains(listing.Body.String(), "/game/dav/saves/slot%201.zip") {
		t.Fatal("missing encoded DAV path")
	}
	w := a.request(c2, "GET", uri, "")
	check(t, w, 200)
	if w.Body.String() != "sample" {
		t.Fatal("unexpected body")
	}
	check(t, a.request(other, "GET", uri, ""), 404)
	check(t, a.request(c1, "PUT", uri, "resaved"), 204)
	check(t, a.request(c1, "DELETE", "dav/", ""), 405)
	check(t, a.request(c1, "GET", "dav/../devices/", ""), 400)
	check(t, a.request(c1, "GET", "dav/%2e%2e/devices/", ""), 400)
	var devices bytes.Buffer
	if listDevices(a.data, &devices) != nil || !strings.Contains(devices.String(), c1.User) || strings.Contains(devices.String(), c1.Password) {
		t.Fatal("device listing")
	}
	if revoke(a.data, c1.User) != nil {
		t.Fatal("device revoke")
	}
	check(t, a.request(c1, "GET", uri, ""), 401)
	check(t, a.request(c2, "DELETE", uri, ""), 204)
	check(t, a.request(c2, "GET", uri, ""), 404)
}
func TestShortUploadAndDiskReserve(t *testing.T) {
	a := fixture(t)
	c := a.device(t, "test")
	check(t, a.request(c, "PUT", "dav/slot", "first"), 201)
	r := httptest.NewRequest("PUT", publicForTest+"dav/slot", strings.NewReader("short"))
	r.ContentLength = 100
	r.SetBasicAuth(c.User, c.Password)
	w := httptest.NewRecorder()
	a.ServeHTTP(w, r)
	check(t, w, 400)
	if a.request(c, "GET", "dav/slot", "").Body.String() != "first" {
		t.Fatal("lost previous file")
	}
	a.reserve = ^uint64(0)
	check(t, a.request(c, "PUT", "dav/full", "blocked"), 507)
	check(t, a.request(c, "GET", "dav/full", ""), 404)
	if a.pending != 0 {
		t.Fatal("reservation not cleared")
	}
}
func TestAddressPolicy(t *testing.T) {
	for _, s := range []string{"http://example.org/", "https://user@a/", "https://example.org/a/../b/", "https://host//", "https://host:0/", "https://host/?code=1", "https://invalid:80808/"} {
		if _, err := parseBase(s); err == nil {
			t.Errorf("accepted %s", s)
		}
	}
	for _, s := range []string{"http://127.0.0.1:8080/", "https://example.org", "https://host:9443/cloud/v1"} {
		if _, err := parseBase(s); err != nil {
			t.Error(err)
		}
	}
}
