/* settings_page.c - see settings_page.h. */
#include "settings_page.h"

#include "gfx/font.h"

#define DEBUG_ROW   SETTING_COUNT /* not in the file of the settings: data/debug (docs/debug.md) */
#define MAX_CHOICES SETTING_VALUES_MAX

typedef struct {
	int         value;
	const char *en, *fr;
} Choice;

static const struct {
	int         id; /* SettingId, or DEBUG_ROW */
	const char *en, *fr, *hint_en, *hint_fr;
	Choice      choice[MAX_CHOICES]; /* as shown, from left to right */
} ROWS[] = {
	{ SET_LANG, "Language", "Langue", "The list, Sync and the apps", "La liste, Synchroniser et les apps",
	  { { LANG_SAME, "As the Kobo", "Comme la Kobo" }, { LANG_ENGLISH, "English", "English" }, { LANG_FRENCH, "Français", "Français" } } },
	{ SET_LANG_MATHLAB, "Language of Math Lab", "Langue de Math Lab", "Its courses and its exercises", "Ses cours et ses exercices",
	  { { LANG_SAME, "As inkapp", "Comme inkapp" }, { LANG_ENGLISH, "English", "English" }, { LANG_FRENCH, "Français", "Français" } } },
	{ SET_LANG_WRITING, "My handwriting", "Mon écriture", "The words expected when it is turned into text", "Les mots attendus quand elle devient du texte",
	  { { LANG_SAME, "As the app", "Comme l'app" }, { LANG_ENGLISH, "English", "English" }, { LANG_FRENCH, "Français", "Français" } } },
	{ SET_PAPER, "Paper", "Papier", "What is printed on the scratch paper", "Ce qui est imprimé sur le brouillon",
	  { { PAPER_DOTS, "Dots", "Points" }, { PAPER_SQUARES, "Squares", "Carreaux" }, { PAPER_LINES, "Lines", "Lignes" }, { PAPER_BLANK, "Blank", "Uni" } } },
	{ SET_FINGER, "Writing with a finger", "Écrire au doigt", "Always stops once the stylus is used", "S'arrête toujours dès que le stylet sert",
	  { { FINGER_WRITES, "Yes", "Oui" }, { FINGER_NEVER, "No", "Non" } } },
	{ SET_SHAPES, "Clean shapes", "Formes nettes", "Draw a line or a circle, keep the pen still: it straightens", "Trace un trait ou un cercle, reste immobile : il se redresse",
	  { { SHAPES_ON, "Yes", "Oui" }, { SHAPES_OFF, "No", "Non" } } },
	{ SET_CLEANING, "Cleaning flash", "Flash de nettoyage", "Black for an instant, it wipes old traces off the screen", "Noir un instant, il efface les traces de l'écran",
	  { { CLEANING_OFTEN, "Often", "Souvent" }, { CLEANING_NORMAL, "Normal", "Normal" }, { CLEANING_RARELY, "Rarely", "Rarement" } } },
	{ DEBUG_ROW, "Debug mode", "Mode debug", "Test tools and a technical log", "Outils de test et journal technique",
	  { { false, "Off", "Non" }, { true, "On", "Oui" } } },
};

static int value_of(const SettingsPage *p, int row) { return ROWS[row].id == DEBUG_ROW ? p->debug : p->set->v[ROWS[row].id]; }

void settings_page_draw(UI *ui, const SettingsPage *p)
{
	Canvas *c = ui->c;
	int     x = dp(ui, 60), w = c->w - 2 * x, y = dp(ui, 170), gap = dp(ui, 16), reset = dp(ui, 330);
	ui_icon_button(ui, ID_SETTINGS_BACK, rect_make(dp(ui, 20), dp(ui, 20), dp(ui, 110), dp(ui, 110)), ICON_BACK, false, true);
	draw_text(c, FONT_SERIF_BOLD, dp(ui, FS_TITLE), dp(ui, 160), dp(ui, 105), p->fr ? "Réglages" : "Settings", GRAY_BLACK);
	ui_button(ui, ID_SETTINGS_RESET, rect_make(c->w - reset - dp(ui, 40), dp(ui, 26), reset, dp(ui, 96)), p->fr ? "Réinitialiser" : "Reset", BTN_QUIET);
	canvas_hline(c, 0, c->w - 1, dp(ui, 150), dp(ui, 2), GRAY_LIGHT);
	for (int r = 0; r < (int) MB_ARRAY_LEN(ROWS); r++) {
		if (ROWS[r].id == SET_LANG_MATHLAB && !p->mathlab) continue;
		const char *name = p->fr ? ROWS[r].fr : ROWS[r].en;
		int         base = y + dp(ui, 42), n = 0;
		draw_text(c, FONT_SANS_BOLD, dp(ui, FS_LABEL), x, base, name, GRAY_BLACK);
		draw_text(c, FONT_SANS, dp(ui, FS_SMALL), x + text_width(FONT_SANS_BOLD, dp(ui, FS_LABEL), name) + dp(ui, 24), base,
		          p->fr ? ROWS[r].hint_fr : ROWS[r].hint_en, GRAY_DARK);
		while (n < MAX_CHOICES && ROWS[r].choice[n].en) n++;
		int bw = (w - (n - 1) * gap) / n;
		for (int k = 0; k < n; k++) {
			const Choice *o = &ROWS[r].choice[k];
			ui_button(ui, ID_SETTINGS_ROW + r * MAX_CHOICES + k, rect_make(x + k * (bw + gap), y + dp(ui, 60), bw, dp(ui, 96)),
			          p->fr ? o->fr : o->en, o->value == value_of(p, r) ? BTN_PRIMARY : BTN_SECONDARY);
		}
		y += dp(ui, 184);
	}
}

bool settings_page_tap(SettingsPage *p, int id)
{
	if (id == ID_SETTINGS_RESET) {
		settings_reset(p->set);
		return true;
	}
	int at = id - ID_SETTINGS_ROW, row = at / MAX_CHOICES;
	if (at < 0 || row >= (int) MB_ARRAY_LEN(ROWS)) return false;
	int value = ROWS[row].choice[at % MAX_CHOICES].value;
	if (value == value_of(p, row)) return true;
	if (ROWS[row].id == DEBUG_ROW) p->debug = value;
	else settings_set(p->set, (SettingId) ROWS[row].id, value);
	return true;
}
