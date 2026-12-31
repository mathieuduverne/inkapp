/*
 * sync.c - the Sync screen: send the notes; get, update and remove the apps,
 * each with its own versions, and inkapp itself. Nothing of this starts by
 * itself; opening the screen only looks up what is published.
 *
 *   sync --root DIR --run DIR --adds DIR [--settings FILE]   (simulator: --sim SCRIPT ...)
 *
 * ROOT holds fonts/ and sync/data/ (configuration, log, what is published).
 * RUN, in /tmp on the Kobo, holds the helper (inkapp-sync) and what it says it
 * is doing, one file per verb. The helper is detached: a download goes on when
 * this screen closes. A lock that it inherits tells whether it is still there.
 * Exit code 10: another version of inkapp is in place, start again (packaging/sync.sh).
 */
#include "gfx/font.h"
#include "platform/screen.h"
#include "platform/io.h"
#include "ui/ui.h"
#include "util/apps.h"
#include "util/settings.h"
#include "util/util.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define EXIT_AGAIN 10
#define MAX_VERSIONS 6 /* as many as the helper lists */
#define CORE "inkapp"  /* the package that is not an app */

typedef enum { V_SEND, V_CHECK, V_GET, V_INSTALL, V_UNDO, V_ERASE, V_REMOVE, NVERBS } Verb;
static const char *const VERB[NVERBS] = { "send", "check", "get", "install", "undo", "erase", "remove" };

enum { ID_CLOSE = 1, ID_BACK, ID_SEND, ID_CHECK, ID_UNDO, ID_GET, ID_STOP, ID_ERASE, ID_INSTALL, ID_REMOVE, ID_VERSIONS, ID_VERSION, ID_PREV = 90, ID_NEXT, ID_PACK = 100 };

typedef struct {
	char  tag[64], date[32], needs[32]; /* needs: the version of inkapp */
	char *notes;                        /* one per line */
	long  size;
} Version;

/* inkapp itself or an app (util/apps.h), published or only installed. */
typedef struct {
	char    id[32];
	char   *text; /* its app.txt, as published or as installed */
	Version v[MAX_VERSIONS];
	int     nv;
	bool    installed;
	char    have[64], downloaded[64], previous[64], reverted[64], partial[64];
	int     percent; /* of `partial` */
} Pack;

typedef struct {
	char *root, *adds, *run, *config, *log, *list;
	bool  fr, wait_helper;
	bool  started[NVERBS];    /* since this screen opened */
	char  on[NVERBS][32];     /* the package it was started for */
	bool  running[NVERBS];
	char  state[NVERBS][128]; /* "CODE ARG", see helper/main.go */
	Pack  p[MAX_APPS + 1];    /* inkapp first */
	int   np, page;
	char  open[32];           /* the package shown, "" = the main page */
	char  version[64];        /* one version of it, "" = the newest */
	bool  versions;           /* the list of its versions */
	bool  sure;               /* "Remove" was tapped once */
} Sync;

static const char *tr(const Sync *y, const char *en, const char *fr) { return y->fr ? fr : en; }

static const struct {
	const char *code, *en, *fr;
} FAILURE[] = {
	{ "setup", "Not set up yet (see docs/sync.md)", "Pas encore configuré (docs/sync.md)" },
	{ "wifi", "No Wi-Fi: open Sync from the Kobo menu", "Pas de Wi-Fi : ouvre Sync depuis le menu Kobo" },
	{ "token", "GitHub refused the key", "GitHub a refusé la clé" },
	{ "public", "That repository is public: nothing sent", "Ce dépôt est public : rien n'a été envoyé" },
	{ "clock", "The date of the Kobo is wrong", "La date de la Kobo est fausse" },
	{ "disk", "Storage error", "Erreur de stockage" },
	{ "space", "Not enough free space", "Pas assez de place libre" },
	{ "release", "This cannot be done", "C'est impossible" },
	{ "damaged", "The download was damaged: download it again", "Téléchargement abîmé : télécharge-le à nouveau" },
	{ "limit", "GitHub is busy: try again in an hour", "GitHub est saturé : réessaie dans une heure" },
	{ "net", "The connection was lost", "Connexion perdue" },
	{ "cable", "Stopped by the USB cable", "Arrêté par le câble USB" },
	{ "stopped", "Stopped", "Arrêté" },
};

static const char *reason(const Sync *y, const char *code)
{
	for (size_t i = 0; i < MB_ARRAY_LEN(FAILURE); i++)
		if (!strcmp(FAILURE[i].code, code)) return tr(y, FAILURE[i].en, FAILURE[i].fr);
	return code;
}

static const char *failure(const Sync *y, const char *state)
{
	return str_starts_with(state, "fail ") ? reason(y, state + 5) : NULL;
}

/* ---- the helper ---- */

static char *run_file(const Sync *y, Verb v, const char *ext)
{
	return xasprintf("%s/%s%s", y->run, VERB[v], ext);
}

/* The lock of a verb, or -1 while its helper runs. */
static int take_lock(const Sync *y, Verb v)
{
	char *p  = run_file(y, v, ".lock");
	int   fd = open(p, O_RDWR | O_CREAT, 0644);
	free(p);
	if (fd >= 0 && flock(fd, LOCK_EX | LOCK_NB) != 0) {
		close(fd);
		fd = -1;
	}
	return fd;
}

static bool is_running(const Sync *y, Verb v)
{
	int fd = take_lock(y, v);
	if (fd >= 0) close(fd);
	return fd < 0;
}

static void start(Sync *y, Verb v, const char *id, const char *version)
{
	int lock = take_lock(y, v);
	if (lock < 0) return;
	LOG_INFO("%s %s %s", VERB[v], id, version);
	snprintf(y->on[v], sizeof y->on[v], "%s", id);
	char *state = run_file(y, v, "");
	unlink(state);
	free(state);
	char *helper = path_join(y->run, "inkapp-sync");
	pid_t pid    = fork();
	if (pid == 0) {
		setsid();
		if (fork() != 0) _exit(0); /* the grandchild belongs to nobody: it stays when we quit */
		int null = open("/dev/null", O_RDWR);
		for (int fd = 0; fd < 3; fd++) dup2(null, fd);
		for (int fd = 3; fd < 256; fd++) /* above all the touchscreen, which we hold for ourselves */
			if (fd != lock) close(fd);
		signal(SIGALRM, SIG_IGN); /* the app's watchdog is not the helper's */
		execl(helper, "inkapp-sync", VERB[v], "--adds", y->adds, "--config", y->config, "--run", y->run, "--log", y->log,
		      "--app", id, "--version", version, (char *) NULL);
		_exit(1);
	}
	if (pid > 0) waitpid(pid, NULL, 0);
	else LOG_ERR("fork failed (%s)", strerror(errno));
	close(lock); /* the helper has it now */
	free(helper);
	y->started[v] = true;
	/* tests: a quick helper is over before the next scripted tap */
	for (int i = 0; y->wait_helper && i < 100 && is_running(y, v); i++) nanosleep(&(struct timespec) { 0, 10 * 1000000 }, NULL);
}

/* Stops a download; what is there stays. */
static void stop(const Sync *y, Verb v)
{
	char *p   = run_file(y, v, ".pid");
	char *txt = file_read_all(p, NULL);
	int   pid = txt ? atoi(txt) : 0;
	free(p);
	free(txt);
	if (pid > 1 && is_running(y, v)) kill(pid, SIGTERM);
	for (int i = 0; i < 100 && is_running(y, v); i++) nanosleep(&(struct timespec) { 0, 10 * 1000000 }, NULL);
}

static bool any_running(const Sync *y)
{
	for (int v = 0; v < NVERBS; v++)
		if (y->running[v]) return true;
	return false;
}

/* ---- what is on the storage ---- */

static void read_word(const char *dir, const char *name, char out[64])
{
	char *p = path_join(dir, name), *txt = file_read_all(p, NULL);
	out[0] = 0;
	if (txt) sscanf(txt, "%63s", out);
	free(p);
	free(txt);
}

static void free_packs(Sync *y)
{
	for (int i = 0; i < y->np; i++) {
		free(y->p[i].text);
		for (int k = 0; k < y->p[i].nv; k++) free(y->p[i].v[k].notes);
	}
	y->np = 0;
}

static Pack *add_pack(Sync *y, int at, const char *id)
{
	memmove(&y->p[at + 1], &y->p[at], (size_t) (y->np++ - at) * sizeof(Pack));
	y->p[at] = (Pack) { .text = xstrdup("") };
	snprintf(y->p[at].id, sizeof y->p[at].id, "%s", id);
	return &y->p[at];
}

static Pack *find_pack(Sync *y, const char *id)
{
	for (int i = 0; i < y->np; i++)
		if (!strcmp(y->p[i].id, id)) return &y->p[i];
	return NULL;
}

static void append_line(char **text, const char *line)
{
	char *longer = xasprintf("%s%s\n", *text, line);
	free(*text);
	*text = longer;
}

/* data/store.txt: what is published (helper/releases.go). */
static void read_store(Sync *y)
{
	char *txt = file_read_all(y->list, NULL), *save = NULL;
	Pack *p = NULL;
	for (char *l = txt ? strtok_r(txt, "\n", &save) : NULL; l; l = strtok_r(NULL, "\n", &save)) {
		Version v = { 0 };
		char    id[32];
		if (sscanf(l, "@ %31s", id) == 1) p = y->np < MAX_APPS ? add_pack(y, y->np, id) : NULL;
		else if (p && sscanf(l, "= %63s %31s %ld %31s", v.tag, v.date, &v.size, v.needs) == 4) {
			v.notes = xstrdup("");
			if (p->nv < MAX_VERSIONS) p->v[p->nv++] = v;
			else free(v.notes);
		} else if (p && !p->nv) append_line(&p->text, l);
		else if (p && (str_starts_with(l, "* ") || str_starts_with(l, y->fr ? "fr " : "en "))) append_line(&p->v[p->nv - 1].notes, strchr(l, ' ') + 1);
	}
	free(txt);
}

/* What is installed, and where an update of it stands. */
static void read_installed(Sync *y, const App *a)
{
	Pack *p = find_pack(y, a->id);
	if (!p) p = add_pack(y, !strcmp(a->id, CORE) ? 0 : y->np, a->id);
	p->installed = a->installed;
	snprintf(p->have, sizeof p->have, "%s", a->version);
	if (!p->text[0]) {
		free(p->text);
		p->text = xstrdup(a->text);
	}
}

static void read_stage(const Sync *y, Pack *p)
{
	char *stage = !strcmp(p->id, CORE) ? path_join(y->adds, ".inkapp-update") : xasprintf("%s/.inkapp-update-%s", y->adds, p->id);
	char *old = path_join(stage, "old"), *before = app_folder(old, p->id);
	read_word(stage, "downloaded", p->downloaded);
	read_word(stage, "reverted", p->reverted);
	read_word(stage, "part/package", p->partial);
	read_word(before, "version.txt", p->previous);
	if (p->partial[0]) {
		char       *f = path_join(stage, "part/package"), *txt = file_read_all(f, NULL), *z = path_join(stage, "part/zip");
		long        size = 0;
		struct stat st;
		if (txt && sscanf(txt, "%*s %ld", &size) == 1 && size > 0 && stat(z, &st) == 0)
			p->percent = (int) ((long long) st.st_size * 100 / size);
		free(f);
		free(txt);
		free(z);
	}
	free(before);
	free(old);
	free(stage);
}

static void refresh(Sync *y)
{
	for (int v = 0; v < NVERBS; v++) {
		y->running[v] = is_running(y, (Verb) v);
		char *p = run_file(y, (Verb) v, ""), *txt = file_read_all(p, NULL);
		snprintf(y->state[v], sizeof y->state[v], "%s", txt ? str_trim(txt) : "wait");
		free(p);
		free(txt);
		/* it died without a word */
		if (!y->running[v] && !str_starts_with(y->state[v], "ok") && !str_starts_with(y->state[v], "fail"))
			snprintf(y->state[v], sizeof y->state[v], "fail stopped");
	}
	free_packs(y);
	read_store(y);
	App core, apps[MAX_APPS];
	app_read(&core, y->adds, CORE);
	read_installed(y, &core);
	app_free(&core);
	int n = apps_list(y->adds, apps);
	for (int i = 0; i < n; i++) {
		if (y->np <= MAX_APPS) read_installed(y, &apps[i]);
		app_free(&apps[i]);
	}
	for (int i = 0; i < y->np; i++) read_stage(y, &y->p[i]);
}

/* A newer version than the installed one is published. */
static bool can_update(const Pack *p) { return p->installed && p->nv && version_compare(p->v[0].tag, p->have) > 0; }

static bool getting(const Sync *y, const Pack *p, const Version *v)
{
	char  *key  = xasprintf(" %s %s", p->id, v->tag);
	size_t n    = strlen(key);
	char  *at   = y->running[V_GET] ? strstr(y->state[V_GET], key) : NULL;
	bool   mine = at && (at[n] == ' ' || !at[n]);
	free(key);
	return mine;
}

/* An app installed with version 0.3, when everything came together, does not say which one it is. */
static const char *have_of(const Sync *y, const Pack *p) { return p->have[0] ? p->have : tr(y, "an older one", "une ancienne"); }

static char *name_of(const Sync *y, const Pack *p)
{
	char *name = app_value_in(p->text, "name", y->fr);
	return name ? name : xstrdup(p->id);
}

/* ---- drawing ---- */

/* Wrapped text from y down to `bottom`; returns the y after it. */
static int paragraph(UI *ui, int x, int y, int w, int bottom, int px, const char *text)
{
	int    step = px * 14 / 10;
	char  *copy = xstrdup(text), *save = NULL;
	StrBuf line = { 0 };
	for (char *word = strtok_r(copy, " ", &save); word || line.len;) {
		char *longer = word ? xasprintf("%s%s%s", line.len ? line.data : "", line.len ? " " : "", word) : NULL;
		if (longer && (!line.len || text_width(FONT_SANS, px, longer) <= (float) w)) {
			sb_free(&line);
			line = (StrBuf) { 0 };
			sb_append(&line, longer);
			word = strtok_r(NULL, " ", &save);
		} else {
			if (y + step > bottom) break;
			y += step;
			char *t = text_ellipsize(FONT_SANS, px, line.data, w);
			draw_text(ui->c, FONT_SANS, px, x, y, t, GRAY_BLACK);
			free(t);
			sb_free(&line);
			line = (StrBuf) { 0 };
		}
		free(longer);
	}
	sb_free(&line);
	free(copy);
	return y;
}

static char *day(const Sync *y, const char *iso)
{
	int Y, M, D;
	if (y->fr && sscanf(iso, "%d-%d-%d", &Y, &M, &D) == 3) return xasprintf("%02d/%02d/%d", D, M, Y);
	return xstrdup(iso);
}

static char *send_state(const Sync *y)
{
	const char *s = y->state[V_SEND], *f = failure(y, s), *arg = strchr(s, ' ');
	arg = arg ? arg + 1 : "";
	if (y->running[V_SEND] && str_starts_with(s, "models"))
		return xasprintf(tr(y, "Sent. Your handwriting models: %d %%", "Envoyé. Tes modèles d'écriture : %d %%"), atoi(arg) / 5 * 5);
	if (y->running[V_SEND])
		return str_starts_with(s, "run") ? xasprintf(tr(y, "Sending %s", "Envoi %s"), arg) : xstrdup(tr(y, "Waiting for Wi-Fi…", "En attente du Wi-Fi…"));
	if (y->started[V_SEND]) {
		if (f) return xstrdup(f);
		/* "ok FILES", then "new" when models came, or why they did not */
		int         n = atoi(arg);
		const char *models = strchr(arg, ' ');
		char       *sent = n ? xasprintf(tr(y, "Sent: %d file(s)", "Envoyé : %d fichier(s)"), n)
		                     : xstrdup(tr(y, "Everything was already sent", "Tout était déjà envoyé"));
		if (!models) return sent;
		char *both = !strcmp(models, " new")
		                 ? xasprintf(tr(y, "%s. New handwriting models are in place", "%s. Nouveaux modèles d'écriture en place"), sent)
		                 : xasprintf(tr(y, "%s. Handwriting models not received: %s", "%s. Modèles d'écriture non reçus : %s"), sent, reason(y, models + 1));
		free(sent);
		return both;
	}
	char       *p = path_join(y->root, "sync/data/sent.txt");
	struct stat st;
	char        when[64];
	bool        sent = stat(p, &st) == 0;
	free(p);
	if (!sent) return xstrdup(tr(y, "Sends your notes, fetches your handwriting models", "Envoie tes notes, reçoit tes modèles d'écriture"));
	strftime(when, sizeof when, y->fr ? "%d/%m/%Y %H:%M" : "%Y-%m-%d %H:%M", localtime(&st.st_mtime));
	return xasprintf(tr(y, "Last sent: %s", "Dernier envoi : %s"), when);
}

static char *apps_state(const Sync *y)
{
	const char *f = failure(y, y->state[V_CHECK]);
	int         updates = 0;
	bool        published = false;
	for (int i = 0; i < y->np; i++) {
		const Pack *p = &y->p[i];
		updates += can_update(p);
		published |= p->nv > 0;
		if (!p->reverted[0]) continue;
		char *name = name_of(y, p);
		char *say = xasprintf(tr(y, "%s %s did not start: back to %s", "%s %s ne démarrait pas : retour à %s"), name, p->reverted, p->have);
		free(name);
		return say;
	}
	if (y->running[V_CHECK]) return xstrdup(tr(y, "Looking for apps and updates…", "Recherche des apps et mises à jour…"));
	if (y->started[V_CHECK] && f) return xstrdup(f);
	if (updates) return xasprintf(updates > 1 ? tr(y, "%d updates", "%d mises à jour") : tr(y, "%d update", "%d mise à jour"), updates);
	return xstrdup(published ? tr(y, "Up to date", "À jour") : tr(y, "Nothing published yet", "Rien de publié pour l'instant"));
}

/* A word or two at the right of a package. */
static char *pack_tag(const Sync *y, const Pack *p)
{
	if (p->downloaded[0]) return xstrdup(tr(y, "Ready to install", "Prête à installer"));
	if (p->partial[0]) return xasprintf("%d %%", p->percent / 5 * 5);
	if (can_update(p)) return xstrdup(tr(y, "Update", "Mise à jour"));
	return xstrdup(p->installed ? tr(y, "Installed", "Installée") : "");
}

static char *version_tag(const Sync *y, const Pack *p, const Version *v)
{
	if (p->installed && !strcmp(v->tag, p->have)) return xstrdup(tr(y, "Installed", "Installée"));
	if (!strcmp(v->tag, p->downloaded)) return xstrdup(tr(y, "Ready to install", "Prête à installer"));
	if (!strcmp(v->tag, p->partial)) return xasprintf("%d %%", p->percent / 5 * 5);
	return xstrdup("");
}

static void header(UI *ui, bool back, bool can_leave, const char *title)
{
	Canvas *c = ui->c;
	if (can_leave) ui_icon_button(ui, ID_CLOSE, rect_make(c->w - dp(ui, 130), dp(ui, 20), dp(ui, 110), dp(ui, 110)), ICON_CLOSE, false, true);
	if (back && can_leave) ui_icon_button(ui, ID_BACK, rect_make(dp(ui, 20), dp(ui, 20), dp(ui, 110), dp(ui, 110)), ICON_BACK, false, true);
	draw_text(c, FONT_SERIF_BOLD, dp(ui, FS_TITLE), dp(ui, back ? 160 : 60), dp(ui, 105), title, GRAY_BLACK);
	canvas_hline(c, 0, c->w - 1, dp(ui, 150), dp(ui, 2), GRAY_LIGHT);
}

static void card(UI *ui, int top, const char *title, const char *state, int id, const char *label, bool busy)
{
	Canvas *c = ui->c;
	Rect    r = rect_make(dp(ui, 40), top, c->w - dp(ui, 80), dp(ui, 230));
	int     x = r.x + dp(ui, 40), bw = dp(ui, 300), w = r.w - bw - dp(ui, 110);
	canvas_round_rect(c, r, dp(ui, 24), GRAY_WHITE, dp(ui, 3), GRAY_LIGHT);
	draw_text(c, FONT_SANS_BOLD, dp(ui, FS_HEADING), x, top + dp(ui, 85), title, GRAY_BLACK);
	paragraph(ui, x, top + dp(ui, 108), w, top + r.h, dp(ui, FS_LABEL), state);
	ui_button(ui, id, rect_make(r.x + r.w - bw - dp(ui, 35), top + (r.h - dp(ui, 120)) / 2, bw, dp(ui, 120)), label, busy ? BTN_DISABLED : BTN_SECONDARY);
}

/* A line of a list: something bold, something grey, a state, an arrow. */
static void row(UI *ui, int id, int top, int h, const char *bold, const char *grey, const char *state)
{
	Canvas *c    = ui->c;
	Rect    r    = rect_make(dp(ui, 40), top, c->w - dp(ui, 80), h);
	int     base = top + h / 2 + dp(ui, 15), px = dp(ui, FS_LABEL), x = r.x + dp(ui, 40);
	draw_text(c, FONT_SANS_BOLD, dp(ui, FS_BODY), x, base, bold, GRAY_BLACK);
	x += MB_MAX((int) text_width(FONT_SANS_BOLD, dp(ui, FS_BODY), bold) + dp(ui, 30), dp(ui, 330));
	draw_text(c, FONT_SANS, px, x, base, grey, GRAY_DARK);
	draw_text(c, FONT_SANS_BOLD, px, r.x + r.w - dp(ui, 110) - text_width(FONT_SANS_BOLD, px, state), base, state, GRAY_BLACK);
	ui_icon(c, ICON_NEXT, rect_make(r.x + r.w - dp(ui, 90), top + (h - dp(ui, 60)) / 2, dp(ui, 60), dp(ui, 60)), GRAY_DARK);
	canvas_hline(c, r.x, r.x + r.w - 1, top + h - 1, dp(ui, 2), GRAY_LIGHT);
	if (id) ui_hit(ui, id, r);
}

static void main_page(UI *ui, Sync *y)
{
	Canvas *c    = ui->c;
	bool    busy = y->running[V_UNDO] || y->running[V_INSTALL] || y->running[V_REMOVE];
	header(ui, false, !busy, tr(y, "Sync", "Synchroniser"));
	char *s = send_state(y), *a = apps_state(y);
	card(ui, dp(ui, 190), tr(y, "My notes", "Mes notes"), s, ID_SEND, tr(y, "Send", "Envoyer"), y->running[V_SEND]);
	card(ui, dp(ui, 460), tr(y, "Apps", "Applications"), a, ID_CHECK, tr(y, "Look again", "Rechercher"), y->running[V_CHECK] || busy);
	free(s);
	free(a);
	int top = dp(ui, 720), room = c->h - top - dp(ui, 20), thin = dp(ui, 104), fit = y->np;
	if (y->np * thin > room) {
		int  s = dp(ui, 104), at = c->h - s - dp(ui, 10);
		char say[32];
		room      = at - top;
		fit       = MB_MAX(1, room / thin);
		int pages = (y->np + fit - 1) / fit;
		y->page   = MB_MAX(0, MB_MIN(y->page, pages - 1));
		snprintf(say, sizeof say, "%d / %d", y->page + 1, pages);
		ui_icon_button(ui, ID_PREV, rect_make(c->w / 2 - dp(ui, 214), at, s, s), ICON_PREV, false, y->page > 0);
		ui_icon_button(ui, ID_NEXT, rect_make(c->w / 2 + dp(ui, 110), at, s, s), ICON_NEXT, false, y->page + 1 < pages);
		draw_text_centered(c, FONT_SANS, dp(ui, FS_LABEL), rect_make(c->w / 2 - dp(ui, 110), at, dp(ui, 220), s), say, GRAY_DARK);
	} else y->page = 0;
	int h = MB_MIN(dp(ui, 120), room / MB_MAX(1, fit)), first = y->page * fit;
	top -= first * h;
	for (int i = first; i < y->np && i < first + fit; i++) {
		const Pack *p    = &y->p[i];
		char       *name = name_of(y, p), *tag = pack_tag(y, p);
		row(ui, busy ? 0 : ID_PACK + i, top + i * h, h, name, p->installed ? have_of(y, p) : tr(y, "Not installed", "Pas installée"), tag);
		free(name);
		free(tag);
	}
}

static void versions_page(UI *ui, const Sync *y, const Pack *p)
{
	char *name = name_of(y, p), *title = xasprintf(tr(y, "%s: versions", "%s : versions"), name);
	bool  busy = y->running[V_UNDO];
	header(ui, true, !busy, title);
	for (int i = 0; i < p->nv; i++) {
		char *d = day(y, p->v[i].date), *t = version_tag(y, p, &p->v[i]);
		row(ui, busy ? 0 : ID_VERSION + i, dp(ui, 190 + 120 * i), dp(ui, 120), p->v[i].tag, d, t);
		free(d);
		free(t);
	}
	const char *f = y->started[V_UNDO] && !strcmp(y->on[V_UNDO], p->id) ? failure(y, y->state[V_UNDO]) : NULL;
	if (busy || f) paragraph(ui, dp(ui, 60), dp(ui, 1420), ui->c->w - dp(ui, 120), dp(ui, 1500), dp(ui, FS_LABEL), busy ? tr(y, "Going back…", "Retour en arrière…") : f);
	if (p->previous[0] && !busy) {
		char *b = xasprintf(tr(y, "Go back to %s", "Revenir à %s"), p->previous);
		ui_button(ui, ID_UNDO, rect_make(dp(ui, 40), dp(ui, 1520), ui->c->w - dp(ui, 80), dp(ui, 120)), b, BTN_SECONDARY);
		free(b);
	}
	free(name);
	free(title);
}

/* What it is, and what it works better with. */
static void presentation(UI *ui, Sync *y, const Pack *p)
{
	int   x = dp(ui, 60), w = ui->c->w - 2 * x, px = dp(ui, FS_LABEL);
	char *what = app_value_in(p->text, "about", y->fr), *with = app_value(p->text, "with");
	int   at = paragraph(ui, x, dp(ui, 170), w, dp(ui, 330), px, what ? what : "");
	char *have = p->installed ? xasprintf(tr(y, "Installed: %s", "Installée : %s"), have_of(y, p)) : xstrdup(tr(y, "Not installed", "Pas installée"));
	Pack *more = with ? find_pack(y, with) : NULL;
	if (more && !more->installed) {
		char *name = name_of(y, more), *line = xasprintf(tr(y, "%s. Works better with: %s", "%s. Marche mieux avec : %s"), have, name);
		free(name);
		free(have);
		have = line;
	}
	paragraph(ui, x, at + dp(ui, 8), w, dp(ui, 390), px, have);
	free(have);
	free(what);
	free(with);
}

/* One version of a package. shown alone: from the list of versions. */
static void version_page(UI *ui, Sync *y, const Pack *p, const Version *v, bool alone)
{
	Canvas     *c       = ui->c;
	const Pack *core    = find_pack(y, CORE);
	bool        current = p->installed && !strcmp(v->tag, p->have), ready = !strcmp(v->tag, p->downloaded);
	bool        part = !strcmp(v->tag, p->partial), busy = getting(y, p, v), installing = y->running[V_INSTALL];
	bool        first = !p->installed, too_old = version_compare(v->needs, core->have) > 0 && version_compare(core->have, "v0.0.0") >= 0;
	int         x = dp(ui, 60), w = c->w - 2 * x, mb = (int) (v->size / 1000000), at = dp(ui, 470), bottom = dp(ui, 1080);
	char       *d = day(y, v->date), *sub = xasprintf("%s, %s", v->tag, d);
	draw_text(c, FONT_SANS_BOLD, dp(ui, FS_HEADING), x, at, tr(y, "What is new", "Nouveautés"), GRAY_BLACK);
	draw_text(c, FONT_SANS, dp(ui, FS_LABEL), x + w - text_width(FONT_SANS, dp(ui, FS_LABEL), sub), at, sub, GRAY_DARK);
	char *notes = xstrdup(v->notes[0] ? v->notes : tr(y, "Nothing written", "Rien d'écrit")), *save = NULL;
	at += dp(ui, 15);
	for (char *l = strtok_r(notes, "\n", &save); l && at < bottom - dp(ui, 70); l = strtok_r(NULL, "\n", &save)) {
		canvas_fill_rect(c, rect_make(x, at + dp(ui, 34), dp(ui, 12), dp(ui, 12)), GRAY_BLACK);
		at = paragraph(ui, x + dp(ui, 40), at, w - dp(ui, 40), bottom, dp(ui, FS_LABEL), l) + dp(ui, 16);
	}
	free(notes);

	char       *say;
	bool        ours = y->started[V_GET] && !strcmp(y->on[V_GET], p->id);
	const char *why  = !y->running[V_GET] && part && ours ? failure(y, y->state[V_GET]) : NULL;
	if (why && !strcmp(y->state[V_GET], "fail stopped")) why = tr(y, "Paused.", "En pause.");
	const char *bad = y->started[V_INSTALL] && !strcmp(y->on[V_INSTALL], p->id) && !installing ? failure(y, y->state[V_INSTALL]) : NULL;
	int         pct = p->percent / 5 * 5; /* a step of 5 is enough for e-ink */
	if (installing) say = xstrdup(tr(y, "Installing: do not switch the Kobo off", "Installation : n'éteins pas la Kobo"));
	else if (current) say = xstrdup(tr(y, "This is the version in use", "C'est la version en cours"));
	else if (ready) say = xstrdup(tr(y, "Downloaded and checked. Nothing changes until you install it.", "Téléchargée et vérifiée. Rien ne change tant que tu ne l'installes pas."));
	else if (busy && str_starts_with(y->state[V_GET], "unpack")) say = xstrdup(tr(y, "Checking the download…", "Vérification du téléchargement…"));
	else if (busy && str_starts_with(y->state[V_GET], "again"))
		say = xasprintf(tr(y, "%d %%. The connection was lost: trying again…", "%d %%. Connexion perdue : nouvel essai…"), pct);
	else if (busy) say = xasprintf(tr(y, "%d %%. You can leave this page, it goes on.", "%d %%. Tu peux quitter cette page, ça continue."), pct);
	else if (too_old) say = xasprintf(tr(y, "Needs inkapp %s: update inkapp first.", "Demande inkapp %s : mets d'abord inkapp à jour."), v->needs);
	else if (part) say = xasprintf(tr(y, "%d %% downloaded. %s", "%d %% téléchargés. %s"), pct, why ? why : "");
	else if (bad) say = xstrdup(bad);
	else if (ours && !y->running[V_GET] && failure(y, y->state[V_GET])) say = xstrdup(failure(y, y->state[V_GET]));
	else say = xstrdup("");
	paragraph(ui, x, dp(ui, 1085), w, dp(ui, 1210), dp(ui, FS_LABEL), say);
	free(say);
	if (busy || part) ui_progress(c, rect_make(x, dp(ui, 1220), w, dp(ui, 14)), pct, 100);

	Rect b = rect_make(dp(ui, 40), dp(ui, 1255), c->w - dp(ui, 80), dp(ui, 130)), b2 = b;
	b2.y += dp(ui, 145);
	if (installing || current) {
	} else if (ready) {
		ui_button(ui, ID_INSTALL, b, tr(y, "Install now", "Installer maintenant"), BTN_PRIMARY);
		ui_button(ui, ID_ERASE, b2, tr(y, "Delete the download", "Effacer le téléchargement"), BTN_SECONDARY);
	} else if (busy) {
		ui_button(ui, ID_STOP, b, tr(y, "Pause", "Mettre en pause"), BTN_SECONDARY);
	} else if (y->running[V_GET]) {
		ui_button(ui, ID_GET, b, tr(y, "Another download is under way", "Un autre téléchargement est en cours"), BTN_DISABLED);
	} else if (part) {
		ui_button(ui, ID_GET, b, tr(y, "Continue", "Reprendre"), BTN_PRIMARY);
		ui_button(ui, ID_ERASE, b2, tr(y, "Delete the download", "Effacer le téléchargement"), BTN_SECONDARY);
	} else {
		const char *what  = first || alone ? tr(y, "Download (%d MB)", "Télécharger (%d Mo)") : tr(y, "Download the update (%d MB)", "Télécharger la mise à jour (%d Mo)");
		char       *label = xasprintf(what, MB_MAX(mb, 1));
		ui_button(ui, ID_GET, b, label, too_old ? BTN_DISABLED : BTN_PRIMARY);
		free(label);
	}
	free(d);
	free(sub);
}

static void pack_page(UI *ui, Sync *y, const Pack *p)
{
	const Version *v = p->nv ? &p->v[0] : NULL;
	for (int i = 0; i < p->nv; i++)
		if (!strcmp(p->v[i].tag, y->version)) v = &p->v[i];
	char *name = name_of(y, p);
	bool  busy = y->running[V_INSTALL] || y->running[V_REMOVE], alone = y->version[0];
	header(ui, true, !busy, name);
	free(name);
	presentation(ui, y, p);
	if (v) version_page(ui, y, p, v, alone);
	if (alone || busy) return;
	int  top = dp(ui, 1555), h = dp(ui, 100), w = (ui->c->w - dp(ui, 120)) / 2;
	if (p->nv > 1 || p->previous[0]) ui_button(ui, ID_VERSIONS, rect_make(dp(ui, 40), top, w, h), tr(y, "Other versions", "Autres versions"), BTN_QUIET);
	if (p->installed && strcmp(p->id, CORE))
		ui_button(ui, ID_REMOVE, rect_make(dp(ui, 80) + w, top, w, h),
		          y->sure ? tr(y, "Tap again: notes stay", "Retape : notes gardées") : tr(y, "Remove", "Retirer"), y->sure ? BTN_SECONDARY : BTN_QUIET);
}

static void render(UI *ui, Sync *y)
{
	const Pack *p = find_pack(y, y->open);
	ui_begin(ui);
	canvas_reset_clip(ui->c);
	canvas_clear(ui->c, GRAY_WHITE);
	if (!p) main_page(ui, y);
	else if (y->versions && !y->version[0]) versions_page(ui, y, p);
	else pack_page(ui, y, p);
}

/* For what takes a moment: the next picture shows it done. */
static void start_and_wait(Sync *y, Verb v, const char *id)
{
	start(y, v, id, "");
	for (int i = 0; i < 300 && is_running(y, v); i++) nanosleep(&(struct timespec) { 0, 10 * 1000000 }, NULL);
}

/* Returns false to close the screen. */
static bool tap(Sync *y, int id)
{
	const Pack *p    = find_pack(y, y->open);
	bool        sure = y->sure;
	y->sure          = false;
	if (id == ID_CLOSE) return false;
	if (id == ID_BACK) {
		if (y->version[0]) y->version[0] = 0;
		else if (y->versions) y->versions = false;
		else y->open[0] = 0;
	} else if (id == ID_SEND) start(y, V_SEND, CORE, "");
	else if (id == ID_CHECK) start(y, V_CHECK, CORE, "");
	else if (id == ID_PREV || id == ID_NEXT) y->page += id == ID_NEXT ? 1 : -1;
	else if (id >= ID_PACK && id < ID_PACK + y->np) snprintf(y->open, sizeof y->open, "%s", y->p[id - ID_PACK].id);
	else if (!p) return true;
	else if (id == ID_VERSIONS) y->versions = true;
	else if (id >= ID_VERSION && id < ID_VERSION + p->nv) snprintf(y->version, sizeof y->version, "%s", p->v[id - ID_VERSION].tag);
	else if (id == ID_UNDO) start(y, V_UNDO, p->id, "");
	else if (id == ID_STOP) stop(y, V_GET);
	else if (id == ID_ERASE) start_and_wait(y, V_ERASE, p->id);
	else if (id == ID_REMOVE && !sure) y->sure = true;
	else if (id == ID_REMOVE) start_and_wait(y, V_REMOVE, p->id);
	else if (y->running[V_GET]) return true;
	else if (id == ID_INSTALL) start(y, V_INSTALL, p->id, "");
	else if (id == ID_GET && p->nv) start(y, V_GET, p->id, y->version[0] ? y->version : p->v[0].tag);
	return true;
}

int main(int argc, char **argv)
{
	const char *root = NULL, *run = NULL, *adds = NULL, *settings = NULL;
	Sync        y = { 0 };
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--wait-helper")) y.wait_helper = true;
		if (i + 1 == argc) break;
		if (!strcmp(argv[i], "--root")) root = argv[++i];
		else if (!strcmp(argv[i], "--run")) run = argv[++i];
		else if (!strcmp(argv[i], "--adds")) adds = argv[++i];
		else if (!strcmp(argv[i], "--settings")) settings = argv[++i];
	}
	if (!root || !run || !adds) {
		fputs("usage: sync --root DIR --run DIR --adds DIR [--settings FILE]\n", stderr);
		return 2;
	}
	log_set_name("sync");
	char *data = path_join(root, "sync/data");
	dir_ensure(data);
	y.root   = xstrdup(root);
	y.adds   = xstrdup(adds);
	y.run    = xstrdup(run);
	y.config = path_join(data, "config.txt");
	y.log    = path_join(data, "sync.log");
	y.list   = path_join(data, "store.txt");
	log_open_file(y.log);
	Settings set;
	settings_load(&set, settings);
	y.fr = !strcmp(settings_lang(&set, SET_LANG, NULL), "fr");
	settings_free(&set);
	char *fonts = path_join(root, "fonts");
	if (!fonts_init(fonts)) {
		LOG_ERR("fonts missing in %s", fonts);
		return 2;
	}
	free(fonts);

	PlatformInfo info;
	if (!platform_init(argc, argv, &info)) return 2;
	Screen s;
	UI     ui = { 0 };
	screen_init(&s, &info);
	ui.c   = s.canvas;
	ui.dpi = info.dpi;
	start(&y, V_CHECK, CORE, "");
	refresh(&y);
	render(&ui, &y);
	screen_update(&s, REFRESH_UI);

	int code = 0;
	for (;;) {
		Event ev;
		if (any_running(&y)) platform_stay_awake();
		/* once a second is plenty for e-ink */
		if (!io_wait_event(&ev, any_running(&y) ? 1000 : -1)) ev.type = EV_NONE;
		if (ev.type == EV_QUIT) break;
		if (ev.type == EV_RESUME) screen_invalidate(&s);
		if ((ev.type == EV_TOUCH_DOWN || ev.type == EV_PEN_DOWN) && !tap(&y, ui_hit_test(&ui, ev.x, ev.y))) break;
		refresh(&y);
		for (Verb v = V_INSTALL; v <= V_UNDO; v++)
			if (y.started[v] && !y.running[v] && !strcmp(y.on[v], CORE) && str_starts_with(y.state[v], "ok")) code = EXIT_AGAIN;
		if (code) break;
		render(&ui, &y);
		screen_update(&s, REFRESH_UI);
	}
	LOG_INFO("closed (%d)", code);
	platform_shutdown();
	screen_free(&s);
	fonts_shutdown();
	free_packs(&y);
	return code;
}
