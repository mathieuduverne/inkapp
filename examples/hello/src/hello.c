/* hello.c - the smallest app: a button that counts its taps, and remembers them. */
#include "kit/kit.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { ID_COUNT = 1 };

static int g_taps;

static void draw(Kit *k)
{
	UI  *ui  = &k->ui;
	int  top = kit_header(k, "Hello");
	char label[32];
	snprintf(label, sizeof label, "Tapped %d times", g_taps);
	ui_button(ui, ID_COUNT, rect_make(dp(ui, 100), top + dp(ui, 150), k->c->w - dp(ui, 200), dp(ui, 140)), label, BTN_PRIMARY);
}

static void tap(Kit *k, int id)
{
	(void) k;
	if (id == ID_COUNT) g_taps++;
}

/* k->data is the app's own folder. No update touches it. */
static void open_count(Kit *k)
{
	char *path = path_join(k->data, "count.txt"), *text = file_read_all(path, NULL);
	g_taps     = text ? atoi(text) : 0;
	free(text);
	free(path);
}

static void save_count(Kit *k)
{
	char *path = path_join(k->data, "count.txt"), text[16];
	snprintf(text, sizeof text, "%d\n", g_taps);
	file_write_atomic(path, text, strlen(text));
	free(path);
}

int main(int argc, char **argv)
{
	return kit_run(argc, argv, &(KitApp) { .name = "hello", .open = open_count, .draw = draw, .tap = tap, .save = save_count });
}
