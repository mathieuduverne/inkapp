/* apps.c - see apps.h. */
#include "apps.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

char *app_folder(const char *adds, const char *id)
{
	bool top = !strcmp(id, "inkapp") || !strcmp(id, "mathlab");
	return xasprintf("%s/%s%s", adds, top ? "" : "inkapp/", id);
}

static char *read_in(const char *dir, const char *name)
{
	char *p = path_join(dir, name), *txt = file_read_all(p, NULL);
	free(p);
	return txt;
}

bool app_read(App *a, const char *adds, const char *id)
{
	*a = (App) { 0 };
	snprintf(a->id, sizeof a->id, "%s", id);
	char *dir = app_folder(adds, id), *script = xasprintf("%s/%s.sh", dir, id);
	char *v = read_in(dir, "version.txt"), *text = read_in(dir, "app.txt");
	if (v) sscanf(v, "%63s", a->version);
	a->starts    = file_exists(script);
	a->installed = a->starts || a->version[0];
	a->text      = text ? text : xstrdup("");
	free(v);
	free(script);
	free(dir);
	return a->installed;
}

void app_free(App *a)
{
	free(a->text);
	a->text = NULL;
}

static int by_id(const void *a, const void *b) { return strcmp(((const App *) a)->id, ((const App *) b)->id); }

int apps_list(const char *adds, App out[MAX_APPS])
{
	int   n    = app_read(&out[0], adds, "mathlab") ? 1 : (app_free(&out[0]), 0), first = n;
	char *root = path_join(adds, "inkapp");
	DIR  *d    = opendir(root);
	for (struct dirent *e; d && n < MAX_APPS && (e = readdir(d));) {
		/* sync/ and fonts/ are inkapp's own: they have no version */
		if (e->d_name[0] == '.' || strlen(e->d_name) >= sizeof out->id || !strcmp(e->d_name, "sync")) continue;
		if (app_read(&out[n], adds, e->d_name)) n++;
		else app_free(&out[n]);
	}
	if (d) closedir(d);
	free(root);
	qsort(out + first, (size_t) (n - first), sizeof *out, by_id);
	return n;
}

char *app_value(const char *text, const char *key)
{
	size_t k = strlen(key);
	for (const char *l = text; l && *l; l = strchr(l, '\n'), l += l != NULL)
		if (!strncmp(l, key, k) && l[k] == '=') {
			char *copy = xstrdup(l + k + 1);
			copy[strcspn(copy, "\r\n")] = 0;
			return copy;
		}
	return NULL;
}

char *app_value_in(const char *text, const char *key, bool fr)
{
	char  k[64];
	snprintf(k, sizeof k, "%s-fr", key);
	char *v = fr ? app_value(text, k) : NULL;
	return v ? v : app_value(text, key);
}

int version_compare(const char *a, const char *b)
{
	int x[3] = { -1 }, y[3] = { -1 };
	if (sscanf(a, "v%d.%d.%d", &x[0], &x[1], &x[2]) != 3) x[0] = -1, x[1] = x[2] = 0;
	if (sscanf(b, "v%d.%d.%d", &y[0], &y[1], &y[2]) != 3) y[0] = -1, y[1] = y[2] = 0;
	for (int i = 0; i < 3; i++)
		if (x[i] != y[i]) return x[i] - y[i];
	return 0;
}
