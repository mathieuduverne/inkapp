/*
 * app.h - application state shared by the screens.
 *
 * Screens (home, course, lesson, summary) each provide a render function
 * that draws the whole screen from the state, and a tap handler. The app
 * core redraws after every change and sends only the pixels that changed
 * to the e-ink panel (see app_refresh), which keeps refreshes small and
 * avoids flashing.
 */
#ifndef MB_APP_H
#define MB_APP_H

#include "../content/ladder.h"
#include "../learn/mastery.h"
#include "../learn/progress.h"
#include "paper/paper.h"
#include "platform/io.h"
#include "ui/ui.h"
#include "util/settings.h"

typedef enum { SCR_HOME, SCR_COURSE, SCR_LESSON, SCR_SUMMARY } ScreenId;

/* Tap target ids. Ranges are reserved for lists. */
enum {
	ID_NONE = 0,
	ID_BACK, ID_CLOSE, ID_CONTINUE, ID_HINT, ID_ANSWER, ID_NEXT_STEP, ID_SOLUTION, ID_GOT_IT, ID_NOT_YET,
	ID_COLLAPSE, ID_EXPAND, ID_REVIEW, ID_RESUME, ID_NEXT_LESSON, ID_NEXT_COURSE, ID_LIST_PREV, ID_LIST_NEXT, ID_HOME,
	ID_KEY_CLOSE, ID_KEY_CHECK, ID_KEY_BACKSPACE, ID_PREV_ITEM, ID_TRANSLATE, ID_SEE_COURSE, ID_BACK_TO_LESSON,
	ID_LAB_CHECK, ID_LAB_AGAIN, ID_LADDER_NEXT, ID_LADDER_LEAVE,
	ID_KEY_BASE    = 200, /* + ASCII character */
	ID_CHOICE_BASE = 400, /* + choice index */
	ID_COURSE_BASE = 500, /* + course index */
	ID_LANG_BASE     = 600, /* + Lang */
	ID_LAB_STEP_BASE = 700, /* + 2 * parameter, + 1 for the + button */
	ID_LESSON_BASE = 1000, /* + lesson index */
};

typedef struct {
	Course *course;
	Lesson *lesson;
	int     item;
} SeqEntry;

/* What the learner did on an item, kept so that going back shows it as it was. */
typedef struct {
	bool     visited;
	int      revealed, hints, attempts;
	bool     done, correct, solution_open;
	unsigned wrong_mask;
	int      chosen;
	char     input[32];
	char    *feedback;
	Lab      lab;
	bool     lab_again;
	LadderState ladder;
} ItemState;

typedef struct {
	bool      review;
	Course   *course;
	int       lesson_index; /* lesson mode */
	SeqEntry *seq;
	int       nseq, pos;
	int       first_try_correct, exercises;
	ItemState *states; /* one per entry of seq */

	/* state of the current item */
	int      revealed; /* steps shown */
	int      hints;    /* hints shown */
	int      attempts; /* wrong answers so far */
	bool     done;     /* answered / finished */
	bool     correct;
	unsigned wrong_mask; /* choices answered wrong */
	int      chosen;
	char     input[32];
	bool     keypad; /* for the answer of a number question, or a cell of a lab */
	bool     solution_open;
	bool     collapsed;
	bool     translated; /* this card is shown in the other language (the translate button) */
	char    *feedback; /* short message under the question */

	/* a ladder: where the learner is, and the current problem in each language */
	LadderState ladder;
	Item        rung[LANG_COUNT];

	/* interactive exercise (labcard.c) */
	Lab      lab;
	LabView  view;             /* what the last drawing left to grab */
	Rect     lab_area;         /* view and steppers on screen */
	int      lab_held;         /* spot under the pen + 1, 0 = none */
	bool     lab_drags;        /* ... and it follows the pen */
	bool     lab_choosing;     /* ... unless the pen goes the other way: it came down between two */
	bool     lab_pending;      /* the pen moved since the last drawing */
	bool     lab_again;        /* extra practice: the card has its result already */
	int      lab_x, lab_y, lab_dx, lab_dy;
	uint32_t lab_start;
	uint32_t lab_drawn;        /* when the last drawing was sent */
	int      lab_moves;        /* since the last check */

	char    *ink_path; /* of the scratch paper of this item */

	int  stars;        /* result, for the summary */
	char answers[160]; /* of the "ask" cards: "2 A, 3 C" */
} Run;

typedef struct App {
	PlatformInfo info;
	Screen       panel;
	Canvas      *canvas; /* panel.canvas, what we draw */
	UI           ui;
	Library      lib;
	Progress    *prog;
	Mastery     *mastery;
	char        *data_dir;
	ScreenId     screen;
	int          course;      /* selected course index */
	int          list_page;   /* page in long lists */
	/* the lesson left for a full course ("Course" button): the course screen offers to go back to it */
	bool         has_back;
	int          back_course, back_lesson;
	int          see_lesson;  /* the chapter it was left for, outlined in the course list */
	Run          run;
	int          nav_count;   /* screen changes since the last full refresh */
	bool         quit;
	Paper        paper;       /* the scratch paper */
	Settings     settings;    /* those of inkapp */
	Lang         lang;        /* interface and course language */
	int          today;
} App;

/* core */
void app_refresh(App *a, RefreshMode mode);
void app_navigated(App *a); /* call after switching screen or item */
void app_go(App *a, ScreenId s);

/* settings (data/settings.txt) */
void app_follow_settings(App *a);
void app_clean_screen(App *a); /* the next picture flashes, unless the owner wants few of them */
void app_set_lang(App *a, Lang lang);
Lang lang_other(Lang lang); /* the language the translate button switches to */

/* screens */
void home_render(App *a);
void home_tap(App *a, int id);
void course_render(App *a);
void course_tap(App *a, int id);
void lesson_render(App *a);
void lesson_tap(App *a, int id);
void lesson_key(App *a, EventType key);
void summary_render(App *a);
void summary_tap(App *a, int id);

/* lessons */
void lesson_start(App *a, Course *c, int lesson_index);
void review_start(App *a);
void lesson_leave(App *a); /* save scratch work, free state */
void lesson_save(App *a);  /* save everything (going to sleep), stay in the lesson */
void lesson_feedback(App *a, const char *msg);  /* the line under the exercise, NULL to clear */
void lesson_outcome(App *a, bool success);      /* the exercise is over: score, review date, save */
/* interactive exercises (labcard.c) */
void labcard_enter(App *a, const ItemState *st);  /* a new problem, or the one left in st */
void exercise_answered(App *a, bool success);     /* the same for an exercise */
void ladder_answered(App *a, bool success);       /* ... and for one problem of a ladder */
void labcard_answered(App *a);                    /* an "ask" card: log what was seen */
int  labcard_draw(App *a, int x, int y, int w);   /* returns its height */
bool labcard_tap(App *a, int id);                 /* true if the id was one of its buttons */
bool labcard_ready(App *a);                       /* something new to check, and no cell empty */
bool labcard_event(App *a, const Event *ev);      /* true if consumed; NULL = nothing for a while */
int  review_due_count(App *a);

/* shared drawing helpers */
void draw_top_bar(App *a, const char *title, int title_end); /* back arrow and title; the title stops at title_end */

#endif
