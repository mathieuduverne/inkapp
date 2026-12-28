package main

import (
	"errors"
	"io/fs"
	"os"
	"path"
	"path/filepath"
	"regexp"
	"slices"
	"strconv"
	"strings"
)

// A package is what has its own version: inkapp itself (the list of apps,
// Sync, what the apps share) or one app. Its id gives everything else:
//
//	            release           package file            folder in .adds
//	inkapp      v0.4.0            inkapp-v0.4.0.zip       inkapp/
//	mathlab     mathlab-v0.4.0    mathlab-v0.4.0.zip      mathlab/ (where it has always been)
//	any other   chess-v0.4.0      chess-v0.4.0.zip        inkapp/chess/
//
// The folder holds version.txt, app.txt (what the app is) and files.txt (every
// file of the package): tools/pack.sh. An app starts with ID.sh.
const core = "inkapp"

var (
	appID = regexp.MustCompile(`^[a-z][a-z0-9-]{1,23}$`)
	// folders of inkapp itself, next to those of the apps
	coreFolders = []string{"sync", "fonts", "data"}
	releaseTag  = regexp.MustCompile(`^(?:([a-z][a-z0-9-]*)-)?(v(\d+)\.(\d+)\.(\d+))$`)
)

func validID(id string) bool {
	return id == core || appID.MatchString(id) && !slices.Contains(coreFolders, id)
}

// splitTag gives the package and the version of a release: "", "" if it is not one of ours.
func splitTag(tag string) (id, version string) {
	m := releaseTag.FindStringSubmatch(tag)
	if m == nil || m[1] == core {
		return "", ""
	}
	if m[1] == "" {
		return core, m[2]
	}
	if !validID(m[1]) {
		return "", ""
	}
	return m[1], m[2]
}

func tagOf(id, version string) string {
	if id == core {
		return version
	}
	return id + "-" + version
}

func newer(a, b string) bool {
	x, y := releaseTag.FindStringSubmatch(a), releaseTag.FindStringSubmatch(b)
	for i := 3; i <= 5; i++ {
		m, _ := strconv.Atoi(x[i])
		n, _ := strconv.Atoi(y[i])
		if m != n {
			return m > n
		}
	}
	return false
}

func folder(id string) string {
	if id == core || id == "mathlab" {
		return id
	}
	return core + "/" + id
}

// target checks a path in the archive of a package: "" if it may not write
// it. A package stays in its own folder and never touches a data/ folder.
func target(id, name string) string {
	rel, ok := strings.CutPrefix(name, ".adds/")
	if !ok || path.Clean(rel) != rel || strings.Contains(rel, "\\") || !fs.ValidPath(rel) {
		return ""
	}
	in, ok := strings.CutPrefix(rel, folder(id)+"/")
	if !ok || keeps(in) {
		return ""
	}
	if dir, _, deep := strings.Cut(in, "/"); id == core && deep && !slices.Contains(coreFolders, dir) {
		return "" // an app's folder
	}
	return rel
}

// keeps tells what is the owner's in the folder of a package: what the app
// saved, and the models trained on their own hand.
func keeps(in string) bool {
	parts := strings.Split(in, "/")
	return slices.Contains(parts, "data") || slices.Contains(parts, "mine")
}

// programFiles lists what an installed package put in its folder: its files.txt.
func (u *updater) programFiles() []string {
	return u.checked(readList(u.path(folder(u.id), "files.txt")))
}

// checked turns the lines of a files.txt into paths in .adds.
func (u *updater) checked(files []string) []string {
	var out []string
	for _, in := range files {
		if rel := target(u.id, ".adds/"+folder(u.id)+"/"+in); rel != "" {
			out = append(out, rel)
		}
	}
	return out
}

// adopt gives an app of version 0.3, installed when everything came together,
// the two files that updates rely on.
func (u *updater) adopt() error {
	root := u.path(folder(u.id))
	if _, err := os.Stat(filepath.Join(root, u.id+".sh")); err != nil || u.id == core || u.installed() != "" {
		return nil
	}
	files, err := u.listFiles(root)
	if err != nil {
		return err
	}
	list := append(slices.DeleteFunc(files, keeps), "files.txt", "version.txt")
	if err := writeFile(filepath.Join(root, "files.txt"), []byte(strings.Join(list, "\n")+"\n")); err != nil {
		return err
	}
	return writeFile(filepath.Join(root, "version.txt"), []byte("v0.3\n"))
}

func readList(name string) []string {
	text, err := os.ReadFile(name)
	if err != nil {
		return nil
	}
	return strings.Split(strings.TrimSpace(string(text)), "\n")
}

// remove takes a package off the Kobo. What the app saved stays, for the day it comes back.
func (u *updater) remove() error {
	if u.id == core {
		return fail("release", "inkapp itself stays")
	}
	if _, err := os.Stat(u.stage("ready")); err == nil {
		return fail("release", "an installation is not finished")
	}
	root := u.path(folder(u.id))
	files, err := u.listFiles(root)
	if err != nil {
		return err
	}
	for _, in := range files { // the version last: until then, it is still there
		if keeps(in) {
			continue
		}
		if err := os.Remove(filepath.Join(root, in)); err != nil && !errors.Is(err, fs.ErrNotExist) {
			return err
		}
	}
	dropEmpty(root)
	return os.RemoveAll(u.stage())
}

// dropEmpty removes the folders that hold nothing any more.
func dropEmpty(root string) {
	entries, _ := os.ReadDir(root)
	for _, e := range entries {
		if e.IsDir() {
			dropEmpty(filepath.Join(root, e.Name()))
		}
	}
	os.Remove(root) // refused if something is left
}
