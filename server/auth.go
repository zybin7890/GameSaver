package main

import (
	"crypto/rand"
	"crypto/sha256"
	"crypto/subtle"
	"encoding/base64"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"net/http"
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"time"
)

const linkMarker = "#gamesaver-pair="
const invitationLifetime = 10 * time.Minute

var validVault = regexp.MustCompile("^[a-z0-9][a-z0-9_-]{0,47}$")
var validDevice = regexp.MustCompile("^gs-[0-9a-f]{24}$")
var validSecret = regexp.MustCompile("^[a-zA-Z0-9_-]{43}$")
var validName = regexp.MustCompile("^[a-z][a-z0-9_-]{0,31}$")
var validPasscode = regexp.MustCompile("^[a-z2-9]{4}(-[a-z2-9]{4}){3}$")

type invitation struct {
	Vault   string
	Expires int64
}
type device struct {
	Vault        string
	SecretDigest string
	Created      int64
}
type login struct {
	User     string `json:"username"`
	Password string `json:"password"`
}

func randomBytes(n int) []byte { b := make([]byte, n); _, _ = rand.Read(b); return b }
func secret() string           { return base64.RawURLEncoding.EncodeToString(randomBytes(32)) }
func digest(s string) string   { d := sha256.Sum256([]byte(s)); return hex.EncodeToString(d[:]) }

func namedUser(s string) bool {
	return validName.MatchString(s) && !strings.HasPrefix(s, "gs-")
}

// Only the local operator can create a named login. Use 80 random bits in
// four groups, with no zero, one, lower-case L or O to confuse when typing.
func createUser(data, vault, name string) (string, error) {
	if !namedUser(name) || !validVault.MatchString(vault) {
		return "", errors.New("invalid vault or user name (start with a-z, use up to 32 lowercase letters, digits, - or _, reserve gs- for devices)")
	}
	const alphabet = "abcdefghijkmnpqrstuvwxyz23456789"
	pass := []byte("xxxx-xxxx-xxxx-xxxx")
	for i, b := range randomBytes(16) {
		pass[i+i/4] = alphabet[b&31]
	}
	if err := os.MkdirAll(filepath.Join(data, "vaults", vault, "files"), 0700); err != nil {
		return "", err
	}
	path := filepath.Join(data, "devices", name+".json")
	f, err := os.OpenFile(path, os.O_CREATE|os.O_WRONLY|os.O_EXCL, 0600)
	if errors.Is(err, os.ErrExist) {
		return "", errors.New("login already exists, choose another name or revoke it first")
	}
	if err != nil {
		return "", err
	}
	err = json.NewEncoder(f).Encode(device{vault, digest(string(pass)), time.Now().Unix()})
	if err == nil {
		err = f.Sync()
	}
	if e := f.Close(); err == nil {
		err = e
	}
	if err != nil {
		_ = os.Remove(path)
		return "", err
	}
	return string(pass), nil
}

// Publish records atomically. Neither the invitation nor the password is stored.
func saveJSON(path string, value any) error {
	f, err := os.CreateTemp(filepath.Dir(path), ".write-")
	if err != nil {
		return err
	}
	defer os.Remove(f.Name())
	err = json.NewEncoder(f).Encode(value)
	if err == nil {
		err = f.Sync()
	}
	if e := f.Close(); err == nil {
		err = e
	}
	if err != nil {
		return err
	}
	return os.Rename(f.Name(), path)
}
func loadJSON(path string, value any) error {
	b, err := os.ReadFile(path)
	if err != nil {
		return err
	}
	return json.Unmarshal(b, value)
}
func expireInvitations(dir string, now time.Time) {
	entries, _ := os.ReadDir(dir)
	for _, entry := range entries {
		if entry.IsDir() || !strings.HasSuffix(entry.Name(), ".json") {
			continue
		}
		path := filepath.Join(dir, entry.Name())
		var inv invitation
		if loadJSON(path, &inv) == nil && inv.Expires <= now.Unix() {
			_ = os.Remove(path)
		}
	}
}
func invite(data, vault string, now time.Time) (string, error) {
	if !validVault.MatchString(vault) {
		return "", errors.New("vault name must be 1-48 lowercase letters, digits, - or _ and start with a letter or digit")
	}
	var raw string
	if loadJSON(filepath.Join(data, "address.json"), &raw) != nil {
		return "", errors.New("start the service first")
	}
	u, err := parseBase(raw)
	if err != nil {
		return "", err
	}
	code := secret()
	dir := filepath.Join(data, "invitations")
	expireInvitations(dir, now)
	if err := saveJSON(filepath.Join(dir, digest(code)+".json"), invitation{vault, now.Add(invitationLifetime).Unix()}); err != nil {
		return "", err
	}
	return u.String() + linkMarker + code, nil
}
func listDevices(data string, out io.Writer) error {
	dir := filepath.Join(data, "devices")
	files, err := os.ReadDir(dir)
	if err != nil {
		return err
	}
	for _, file := range files {
		id := strings.TrimSuffix(file.Name(), ".json")
		if !validDevice.MatchString(id) && !namedUser(id) {
			continue
		}
		var d device
		if loadJSON(filepath.Join(dir, file.Name()), &d) == nil {
			fmt.Fprintf(out, "%s\t%s\t%s\n", id, d.Vault, time.Unix(d.Created, 0).UTC().Format(time.RFC3339))
		}
	}
	return nil
}
func revoke(data, id string) error {
	if !validDevice.MatchString(id) && !namedUser(id) {
		return errors.New("invalid device ID")
	}
	return os.Remove(filepath.Join(data, "devices", id+".json"))
}
func (a *app) pair(w http.ResponseWriter, r *http.Request) {
	if r.Method != "POST" {
		w.WriteHeader(405)
		return
	}
	if r.URL.RawQuery != "" || strings.ToLower(strings.TrimSpace(strings.Split(r.Header.Get("Content-Type"), ";")[0])) != "application/json" {
		w.WriteHeader(400)
		return
	}
	var request struct {
		Code string `json:"code"`
	}
	dec := json.NewDecoder(http.MaxBytesReader(w, r.Body, 512))
	dec.DisallowUnknownFields()
	if dec.Decode(&request) != nil || dec.Decode(new(any)) != io.EOF || !validSecret.MatchString(request.Code) {
		w.WriteHeader(400)
		return
	}
	path := filepath.Join(a.data, "invitations", digest(request.Code)+".json")
	// Serialize just the claim. Windows can report success to multiple callers
	// deleting a file while other readers still hold it open.
	a.pairMu.Lock()
	var ticket invitation
	now := time.Now().Unix()
	claimed := loadJSON(path, &ticket) == nil && ticket.Expires > now &&
		validVault.MatchString(ticket.Vault) && os.Remove(path) == nil
	a.pairMu.Unlock()
	if !claimed {
		w.WriteHeader(403)
		return
	}
	cred := login{"gs-" + hex.EncodeToString(randomBytes(12)), secret()}
	dir := filepath.Join(a.data, "vaults", ticket.Vault, "files")
	if os.MkdirAll(dir, 0700) != nil || saveJSON(filepath.Join(a.data, "devices", cred.User+".json"), device{ticket.Vault, digest(cred.Password), now}) != nil {
		w.WriteHeader(500)
		return
	}
	w.Header().Set("Content-Type", "application/json")
	_ = json.NewEncoder(w).Encode(cred)
}
func (a *app) authenticate(r *http.Request) (string, bool) {
	id, password, ok := r.BasicAuth()
	if !ok || !(validDevice.MatchString(id) && validSecret.MatchString(password) ||
		namedUser(id) && validPasscode.MatchString(password)) {
		return "", false
	}
	var d device
	if loadJSON(filepath.Join(a.data, "devices", id+".json"), &d) != nil || !validVault.MatchString(d.Vault) {
		return "", false
	}
	return d.Vault, subtle.ConstantTimeCompare([]byte(digest(password)), []byte(d.SecretDigest)) == 1
}
