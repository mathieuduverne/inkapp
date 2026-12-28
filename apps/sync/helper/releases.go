package main

import (
	"errors"
	"fmt"
	"maps"
	"regexp"
	"slices"
	"sort"
	"strings"
)

type release struct {
	Tag    string `json:"tag_name"`
	Date   string `json:"published_at"`
	Notes  string `json:"body"`
	Draft  bool   `json:"draft"`
	Pre    bool   `json:"prerelease"`
	Assets []struct {
		Name   string `json:"name"`
		Size   int64  `json:"size"`
		URL    string `json:"browser_download_url"`
		Digest string `json:"digest"`
	} `json:"assets"`
}

// pack is the Kobo package of a release.
type pack struct {
	id, version, url, sha256 string
	size                     int64
}

func (r *release) pack() (pack, error) {
	id, version := splitTag(r.Tag)
	if id == "" || r.Draft || r.Pre {
		return pack{}, fail("release", "%q is not a version", r.Tag)
	}
	for _, a := range r.Assets {
		if a.Name != id+"-"+version+".zip" {
			continue
		}
		sum, ok := strings.CutPrefix(a.Digest, "sha256:")
		if !ok || len(sum) != 64 || a.Size <= 0 || a.Size > maxZip {
			return pack{}, fail("release", "%s: no check sum, or a wrong size", a.Name)
		}
		return pack{id, version, a.URL, sum, a.Size}, nil
	}
	return pack{}, fail("release", "%s has no Kobo package", r.Tag)
}

// find asks GitHub for one version, or fails with "release" if it is not there.
func find(g *github, repo, id, version string) (pack, error) {
	tag := tagOf(id, version)
	if i, _ := splitTag(tag); i != id {
		return pack{}, fail("release", "%q is not a version", tag)
	}
	var r release
	err := g.call("GET", "/repos/"+repo+"/releases/tags/"+tag, nil, &r)
	var api *apiError
	if errors.As(err, &api) && api.status == 404 {
		return pack{}, fail("release", "%s is not published any more", tag)
	}
	if err != nil {
		return pack{}, err
	}
	return r.pack()
}

const maxListed = 6 // versions of one package

// about reads what a release says of its package, in comments that a page of
// GitHub does not show: "<!-- name=Math Lab -->" (tools/dist.sh, from app.txt).
func about(body string) map[string]string {
	out := map[string]string{}
	for _, m := range comment.FindAllStringSubmatch(body, -1) {
		out[m[1]] = m[2]
	}
	return out
}

var comment = regexp.MustCompile(`(?m)^<!-- ([a-z-]+)=([^\r\n]*?) -->\r?$`)

// check writes the published packages for the screen, inkapp first, and their
// versions, newest first. Releases that say nothing of their package, those up
// to v0.3.0, are left out: they held everything together.
//
//	@ mathlab
//	name=Math Lab
//	about=What it is
//	= v0.5.0 2026-12-28 8110035 v0.4.0       date, size, and the inkapp it needs
//	* a line of what is new
//	en the same, in English only
//	fr the same, in French only
func check(g *github, repo, path string) error {
	var all []release
	if err := g.call("GET", "/repos/"+repo+"/releases?per_page=100", nil, &all); err != nil {
		return err
	}
	type version struct {
		pack
		r *release
	}
	packages := map[string][]version{}
	for i := range all {
		p, err := all[i].pack()
		if err == nil && about(all[i].Notes)["name"] != "" {
			packages[p.id] = append(packages[p.id], version{p, &all[i]})
		}
	}
	ids := slices.SortedFunc(maps.Keys(packages), func(a, b string) int {
		if (a == core) != (b == core) {
			if a == core {
				return -1
			}
			return 1
		}
		return strings.Compare(a, b)
	})
	var b strings.Builder
	for _, id := range ids {
		list := packages[id]
		sort.Slice(list, func(i, j int) bool { return newer(list[i].version, list[j].version) })
		says := about(list[0].r.Notes)
		fmt.Fprintf(&b, "@ %s\n", id)
		for _, key := range slices.Sorted(maps.Keys(says)) {
			fmt.Fprintf(&b, "%s=%s\n", key, says[key])
		}
		for _, v := range list[:min(len(list), maxListed)] {
			needs := about(v.r.Notes)["core"]
			if needs == "" {
				needs = "-"
			}
			fmt.Fprintf(&b, "= %s %.10s %d %.20s\n", v.version, v.r.Date+"-         ", v.size, needs)
			for _, line := range notes(v.r.Notes) {
				b.WriteString(line + "\n")
			}
		}
	}
	return writeFile(path, []byte(b.String()))
}

var (
	credit = regexp.MustCompile(` by @\S+ in https?://\S+$`)
	link   = regexp.MustCompile(`\[([^\]]*)\]\([^)]*\)`)
)

// notes turns the Markdown of a release into short lines of text. Under a
// heading "English" or "Français" (releases/*.md), they are for that language.
func notes(body string) []string {
	var out []string
	lang, n := "*", 0
	for _, line := range strings.Split(body, "\n") {
		line = strings.TrimSpace(line)
		if heading, ok := strings.CutPrefix(line, "#"); ok {
			lang, n = "*", 0
			switch strings.TrimSpace(strings.TrimLeft(heading, "#")) {
			case "English":
				lang = "en"
			case "Français":
				lang = "fr"
			}
		}
		if line == "" || strings.HasPrefix(line, "#") || strings.HasPrefix(line, "**Full Changelog") || strings.HasPrefix(line, "<!--") || strings.Contains(line, "made their first contribution") {
			continue
		}
		line = credit.ReplaceAllString(line, "")
		line = link.ReplaceAllString(line, "$1")
		line = strings.NewReplacer("**", "", "`", "").Replace(line)
		line = strings.TrimSpace(strings.TrimLeft(line, "*-= "))
		if line != "" && n < 12 {
			out = append(out, lang+" "+line)
			n++
		}
	}
	return out
}
