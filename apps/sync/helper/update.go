package main

import (
	"archive/zip"
	"bytes"
	"context"
	"crypto/sha256"
	"encoding/hex"
	"errors"
	"fmt"
	"io"
	"io/fs"
	"net/http"
	"os"
	"path"
	"path/filepath"
	"slices"
	"sort"
	"strings"
	"syscall"
	"time"
)

const maxZip = 200 << 20

// updater installs a version of one package (packages.go) in adds (.adds on
// the Kobo). It works in .inkapp-update/ for inkapp itself, and in
// .inkapp-update-ID/ for an app:
//
//	part/        a download under way: zip, and package ("v0.2.0 SIZE SHA256")
//	new/         the version, unpacked; manifest lists the check sum of its files
//	downloaded   exists once new/ is complete and checked: the version
//	ready        exists while an installation is under way: the version
//	old/         the files it replaced: the "previous version"
//	trial-APP    APP has not started yet since the installation (packaging/trial.sh)
//
// Downloading never touches the apps. Installing replaces each file by a
// rename, then takes away those the new version no longer has, the version
// file last. If the Kobo stops halfway, "ready" is still there and the next
// start of the app finishes the job. Nothing under a data/ folder is ever
// written.
type updater struct {
	adds string
	id   string
}

func (u *updater) path(parts ...string) string {
	return filepath.Join(append([]string{u.adds}, parts...)...)
}
func (u *updater) stage(parts ...string) string {
	dir := ".inkapp-update"
	if u.id != core {
		dir += "-" + u.id
	}
	return u.path(append([]string{dir}, parts...)...)
}

func (u *updater) versionFile() string { return folder(u.id) + "/version.txt" }

func (u *updater) installed() string {
	text, _ := os.ReadFile(u.path(u.versionFile()))
	return strings.TrimSpace(string(text))
}

// partial reads part/package: a download may go on without asking GitHub again.
func (u *updater) partial() pack {
	var p pack
	text, _ := os.ReadFile(u.stage("part/package"))
	fmt.Sscanf(string(text), "%s %d %s", &p.version, &p.size, &p.sha256)
	return p
}

// get downloads a version and unpacks it in new/.
func (u *updater) get(g *github, repo, version string, set func(code, arg string)) error {
	if _, err := os.Stat(u.stage("ready")); err == nil {
		return fail("release", "an installation is not finished")
	}
	if text, err := os.ReadFile(u.stage("downloaded")); err == nil && strings.TrimSpace(string(text)) == version {
		return nil
	}
	for try := 0; ; try++ {
		p := u.partial()
		if p.version != version || u.partSize() != p.size {
			set("run", fmt.Sprintf("%s %d", version, percent(p, version, u.partSize())))
			if err := u.fetch(g, repo, version, set); err != nil {
				return err
			}
		}
		set("unpack", version)
		err := u.verify()
		if err == nil {
			return u.unpack(version)
		}
		// cut by a flat battery, the end of the file can be anything: once more, from the start
		if rerr := os.RemoveAll(u.stage("part")); rerr != nil || try > 0 {
			return err
		}
		log(err)
	}
}

func percent(p pack, version string, have int64) int64 {
	if p.version != version || p.size <= 0 {
		return 0
	}
	return have * 100 / p.size
}

func (u *updater) partSize() int64 {
	info, err := os.Stat(u.stage("part/zip"))
	if err != nil {
		return 0
	}
	return info.Size()
}

const chunk = 1 << 20

var (
	stall    = 30 * time.Second // without a byte: try again
	patience = 10 * time.Minute // without progress: give up (what is there stays)
	pause    = 2 * time.Second
)

// fetch downloads what is missing of part/zip. Lost connections, sleep and a
// slow network only make it longer.
func (u *updater) fetch(g *github, repo, version string, set func(code, arg string)) error {
	var p pack
	wait := pause
	for since := time.Now(); ; {
		err := error(nil)
		if p.url == "" {
			if p, err = find(g, repo, u.id, version); err == nil {
				err = u.prepare(p)
			}
		}
		if err == nil {
			before := u.partSize()
			err = u.fetchOnce(g.client, p, set)
			if err == nil {
				return nil
			}
			if u.partSize() > before {
				since, wait = time.Now(), pause
			}
		}
		if codeOf(err) != "net" || time.Since(since) > patience {
			return err
		}
		log(err)
		set("again", fmt.Sprintf("%s %d", version, percent(p, version, u.partSize())))
		time.Sleep(wait)
		wait = min(2*wait, 16*pause)
	}
}

// prepare makes room for p, and keeps part/ only if it is the same package.
func (u *updater) prepare(p pack) error {
	if old := u.partial(); old.version != p.version || old.size != p.size || old.sha256 != p.sha256 {
		if err := u.erase(); err != nil {
			return err
		}
	}
	// the package, the same unpacked (about 1.6 times larger), and the files it will replace
	var fs syscall.Statfs_t
	if err := syscall.Statfs(u.adds, &fs); err == nil && int64(fs.Bavail)*int64(fs.Bsize) < 5*p.size-u.partSize() {
		return fail("space", "%d MB free", int64(fs.Bavail)*int64(fs.Bsize)>>20)
	}
	return writeFile(u.stage("part/package"), []byte(fmt.Sprintf("%s %d %s\n", p.version, p.size, p.sha256)))
}

func (u *updater) fetchOnce(client *http.Client, p pack, set func(code, arg string)) error {
	have := u.partSize()
	if have > p.size {
		if err := os.Remove(u.stage("part/zip")); err != nil {
			return err
		}
		have = 0
	}
	if have == p.size {
		return nil
	}
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	watch := time.AfterFunc(stall, cancel)
	defer watch.Stop()
	req, err := http.NewRequestWithContext(ctx, "GET", p.url, nil)
	if err != nil {
		return fail("release", "%w", err)
	}
	req.Header.Set("User-Agent", "inkapp-sync")
	if have > 0 {
		req.Header.Set("Range", fmt.Sprintf("bytes=%d-", have))
	}
	resp, err := client.Do(req)
	if err != nil {
		return err
	}
	defer resp.Body.Close()
	switch {
	case resp.StatusCode == 206 && strings.HasPrefix(resp.Header.Get("Content-Range"), fmt.Sprintf("bytes %d-", have)):
	case resp.StatusCode == 200: // the server starts over
		if err := os.WriteFile(u.stage("part/zip"), nil, 0o644); err != nil {
			return err
		}
		have = 0
	case resp.StatusCode == 404:
		return fail("release", "download: HTTP 404")
	default:
		return fmt.Errorf("download: HTTP %d", resp.StatusCode)
	}
	buf := make([]byte, chunk)
	for have < p.size {
		n := 0
		for n < len(buf) && err == nil {
			var k int
			k, err = resp.Body.Read(buf[n:])
			n += k
			if k > 0 {
				watch.Reset(stall)
			}
		}
		if have+int64(n) > p.size {
			return fail("release", "the package is larger than announced")
		}
		if n > 0 {
			if werr := appendFile(u.stage("part/zip"), buf[:n]); werr != nil {
				return werr
			}
			have += int64(n)
			set("run", fmt.Sprintf("%s %d", p.version, have*100/p.size))
		}
		if err != nil && have < p.size {
			return fmt.Errorf("download stopped at %d of %d bytes: %w", have, p.size, err)
		}
	}
	return nil
}

// appendFile opens the file for this piece only: the storage is never held.
func appendFile(name string, piece []byte) error {
	f, err := os.OpenFile(name, os.O_WRONLY|os.O_CREATE|os.O_APPEND, 0o644)
	if err != nil {
		return err
	}
	_, err = f.Write(piece)
	if err == nil {
		err = f.Sync()
	}
	if cerr := f.Close(); err == nil {
		err = cerr
	}
	return err
}

func hashFile(name string) (string, error) {
	f, err := os.Open(name)
	if err != nil {
		return "", err
	}
	defer f.Close()
	h := sha256.New()
	if _, err := io.Copy(h, f); err != nil {
		return "", err
	}
	return hex.EncodeToString(h.Sum(nil)), nil
}

func (u *updater) verify() error {
	sum, err := hashFile(u.stage("part/zip"))
	if err == nil && sum != u.partial().sha256 {
		err = fail("release", "wrong check sum")
	}
	return err
}

func (u *updater) unpack(version string) error {
	zr, err := zip.OpenReader(u.stage("part/zip"))
	if err != nil {
		return fail("release", "%w", err)
	}
	defer zr.Close()
	for _, name := range []string{"downloaded", "new"} {
		if err := os.RemoveAll(u.stage(name)); err != nil {
			return err
		}
	}
	var manifest strings.Builder
	for _, f := range zr.File {
		if f.FileInfo().IsDir() {
			continue
		}
		rel := target(u.id, f.Name)
		if rel == "" {
			return fail("release", "unexpected file %q", f.Name)
		}
		r, err := f.Open()
		if err != nil {
			return fail("release", "%w", err)
		}
		text, err := io.ReadAll(io.LimitReader(r, maxZip))
		r.Close()
		if err != nil {
			return fail("release", "%s: %w", f.Name, err)
		}
		if err := writeFile(u.stage("new", rel), text); err != nil {
			return err
		}
		fmt.Fprintf(&manifest, "%x %s\n", sha256.Sum256(text), rel)
	}
	got, _ := os.ReadFile(u.stage("new", u.versionFile()))
	if strings.TrimSpace(string(got)) != version {
		return fail("release", "the package says version %q, not %q", got, version)
	}
	if err := writeFile(u.stage("manifest"), []byte(manifest.String())); err != nil {
		return err
	}
	syscall.Sync()
	if err := writeFile(u.stage("downloaded"), []byte(version+"\n")); err != nil {
		return err
	}
	return os.RemoveAll(u.stage("part"))
}

// erase forgets a download, finished or not.
func (u *updater) erase() error {
	for _, name := range []string{"downloaded", "new", "manifest", "part"} {
		if name == "new" {
			if _, err := os.Stat(u.stage("ready")); err == nil {
				return fail("release", "an installation is not finished")
			}
		}
		if err := os.RemoveAll(u.stage(name)); err != nil {
			return err
		}
	}
	return nil
}

// install puts new/ in place, or finishes doing so, and returns the version.
func (u *updater) install() (string, error) {
	if text, err := os.ReadFile(u.stage("ready")); err == nil {
		return strings.TrimSpace(string(text)), u.apply()
	}
	text, err := os.ReadFile(u.stage("downloaded"))
	if err != nil {
		return "", fail("release", "nothing to install")
	}
	version := strings.TrimSpace(string(text))
	if err := u.intact(); err != nil {
		if eerr := u.erase(); eerr != nil {
			return "", eerr
		}
		return "", fail("damaged", "%w", err)
	}
	// the files it replaces are the "previous version" from now on
	for _, name := range []string{"old", "reverted"} {
		if err := os.RemoveAll(u.stage(name)); err != nil {
			return "", err
		}
	}
	if err := u.adopt(); err != nil {
		return "", err
	}
	if err := writeFile(u.stage("ready"), []byte(version+"\n")); err != nil {
		return "", err
	}
	return version, u.apply()
}

// intact checks new/ once more: it may have waited for days on a storage that
// computers write to.
func (u *updater) intact() error {
	text, err := os.ReadFile(u.stage("manifest"))
	if err != nil {
		return err
	}
	lines := strings.Split(strings.TrimSpace(string(text)), "\n")
	files, err := u.listFiles(u.stage("new"))
	if err != nil {
		return err
	}
	if len(files) != len(lines) {
		return fmt.Errorf("%d files, not %d", len(files), len(lines))
	}
	for _, line := range lines {
		want, rel, _ := strings.Cut(line, " ")
		if target(u.id, ".adds/"+rel) == "" {
			return fmt.Errorf("unexpected file %q", rel)
		}
		sum, err := hashFile(u.stage("new", rel))
		if err != nil {
			return err
		}
		if sum != want {
			return fmt.Errorf("%s has changed", rel)
		}
	}
	return nil
}

// trial marks what must show its screen once before the new version is
// trusted: the app, or the two programs of inkapp itself (packaging/trial.sh).
func (u *updater) trial(on bool) error {
	marks, _ := filepath.Glob(u.stage("trial-*"))
	for _, name := range marks {
		if err := os.Remove(name); err != nil {
			return err
		}
	}
	apps := []string{u.id}
	if u.id == core {
		apps = append(apps, "sync")
	} else if _, err := os.Stat(u.path(folder(u.id), u.id+".sh")); err != nil {
		return nil // nothing to start: a package of models
	}
	for _, app := range apps {
		if on {
			if err := os.WriteFile(u.stage("trial-"+app), nil, 0o644); err != nil {
				return err
			}
		}
	}
	return nil
}

func minus(a, b []string) []string {
	return slices.DeleteFunc(slices.Clone(a), func(s string) bool { return slices.Contains(b, s) })
}

// retire moves what the new version no longer has to old/.
func (u *updater) retire() error {
	next := readList(u.stage("new", folder(u.id), "files.txt"))
	if next == nil {
		return nil // done already, before the Kobo stopped
	}
	for _, rel := range minus(u.programFiles(), u.checked(next)) {
		if strings.HasPrefix(rel, "mathlab/models/") {
			continue // from version 0.3: mathlab.sh drops them once the handwriting package is there
		}
		if err := os.MkdirAll(filepath.Dir(u.stage("old", rel)), 0o755); err != nil {
			return err
		}
		if err := os.Rename(u.path(rel), u.stage("old", rel)); err != nil && !errors.Is(err, fs.ErrNotExist) {
			return err
		}
	}
	dropEmpty(u.path(folder(u.id)))
	return nil
}

func (u *updater) apply() error {
	files, err := u.listFiles(u.stage("new"))
	if err != nil {
		return err
	}
	for _, rel := range files {
		from, to, old := u.stage("new", rel), u.path(rel), u.stage("old", rel)
		if path.Base(rel) == "files.txt" {
			if err := u.retire(); err != nil {
				return err
			}
		}
		next, err := os.ReadFile(from)
		if err != nil {
			return err
		}
		now, err := os.ReadFile(to)
		exists := err == nil
		if exists && bytes.Equal(now, next) {
			if err := os.Remove(from); err != nil {
				return err
			}
			continue
		}
		if exists {
			if err := writeFile(old, now); err != nil {
				return err
			}
		}
		if err := os.MkdirAll(filepath.Dir(to), 0o755); err != nil {
			return err
		}
		if err := os.Rename(from, to); err != nil {
			return err
		}
	}
	if err := u.trial(true); err != nil {
		return err
	}
	for _, name := range []string{"downloaded", "manifest"} {
		if err := os.RemoveAll(u.stage(name)); err != nil {
			return err
		}
	}
	syscall.Sync()
	if err := os.Remove(u.stage("ready")); err != nil {
		return err
	}
	return os.RemoveAll(u.stage("new"))
}

// undo puts the files of the version before back.
func (u *updater) undo() error {
	if _, err := os.Stat(u.stage("ready")); err == nil {
		if err := u.apply(); err != nil { // finish first, so that "old" is complete
			return err
		}
	}
	files, err := u.listFiles(u.stage("old"))
	if err != nil {
		return err
	}
	if len(files) == 0 {
		return fail("release", "no previous version")
	}
	// what the update added goes, if the version before says what it had
	if before := readList(u.stage("old", folder(u.id), "files.txt")); before != nil {
		for _, rel := range minus(u.programFiles(), u.checked(before)) {
			if err := os.Remove(u.path(rel)); err != nil && !errors.Is(err, fs.ErrNotExist) {
				return err
			}
		}
	}
	for _, rel := range files {
		if err := os.MkdirAll(filepath.Dir(u.path(rel)), 0o755); err != nil {
			return err
		}
		if err := os.Rename(u.stage("old", rel), u.path(rel)); err != nil {
			return err
		}
	}
	if err := u.trial(false); err != nil {
		return err
	}
	syscall.Sync()
	return os.RemoveAll(u.stage("old"))
}

// listFiles returns paths relative to root: files.txt, then the version file, at the end.
func (u *updater) listFiles(root string) ([]string, error) {
	var files []string
	err := filepath.WalkDir(root, func(p string, d fs.DirEntry, err error) error {
		if err != nil {
			if errors.Is(err, fs.ErrNotExist) {
				return nil
			}
			return err
		}
		if !d.IsDir() && !strings.HasSuffix(p, ".tmp") {
			rel, err := filepath.Rel(root, p)
			if err != nil {
				return err
			}
			files = append(files, filepath.ToSlash(rel))
		}
		return nil
	})
	last := func(rel string) int {
		return slices.Index([]string{"files.txt", "version.txt"}, strings.TrimPrefix(rel, folder(u.id)+"/"))
	}
	sort.Slice(files, func(i, j int) bool {
		if a, b := last(files[i]), last(files[j]); a != b {
			return a < b
		}
		return files[i] < files[j]
	})
	return files, err
}

// writeFile is atomic: temporary file, fsync, rename.
func writeFile(name string, text []byte) error {
	if err := os.MkdirAll(filepath.Dir(name), 0o755); err != nil {
		return err
	}
	f, err := os.Create(name + ".tmp")
	if err != nil {
		return err
	}
	_, err = f.Write(text)
	if err == nil {
		err = f.Sync()
	}
	if cerr := f.Close(); err == nil {
		err = cerr
	}
	if err != nil {
		return err
	}
	return os.Rename(name+".tmp", name)
}
