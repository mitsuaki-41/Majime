#ifndef MAJIME_APP_H
#define MAJIME_APP_H
#include "store.h"
#include <stddef.h>

#define ROOT "ms0:/PSP/GAME/Majime/"
#define DEFAULT_SFX "Chemical"
#define MAX_DECKS 512
#define DECK_ROWS 6
#define LINES 256
#define LOG_ROWS 11

typedef struct {
    char path[320], uuid[33], name[512];
    int id, owner;
    uint16_t depth, package;
    unsigned char expanded, branch, shuffle;
    int64_t paused;
    Counts counts;
} Deck;

typedef struct {
    uint16_t visible[MAX_DECKS];
    int size, cursor, top, has_branches, fonts;
} DeckList;

enum Action { START_STUDY, NEW_LIMIT, RANDOMIZE, PAUSE_DECK, ACTION_COUNT };
enum Setting { RETENTION, THEME, SFX, DEBUG_MODE, ABOUT_ITEM, SETTING_COUNT };
enum Sound { MOVE, OPEN, BACK, FLIP, SAVED, SOUND_COUNT };
enum { SFX_OFF, SFX_NAME = 16 };
extern char sfx_names[][SFX_NAME + 1];
extern int sfx_count;
void sfx_init(const char *name);
void sfx_select(int index);
void audio_load_effects(const char *folder, const char *fallback);
enum Scene { HOME, DECKS, DETAIL, SETTINGS, ABOUT, STUDY, COMPLETE };

typedef struct {
    Store store;
    Card card;
    Deck decks[MAX_DECKS];
    DeckList list;
    Calendar calendar;
    int count, index, day;
    int front_scroll, layout_dirty;
    int retention, theme, sfx, setting, home, action, side, rating, scroll, bottom;
    int debug, logs, offset, dirty, scene;
    uint64_t sampled, stats_start, stats_next, busy;
    unsigned gif_decode_us;
    int gif_decoded;
    int64_t now;
    uint64_t marquee_next, picture_next;
    uint64_t notice_start, notice_next;
    char notice[80];
    char rating_labels[4][24];
} App;

extern App app;
extern char entries[LINES][96], metrics[96];
extern int logged;
enum { LOG_ONLY_WARNING = 2 };
void blink_notice(const char *text);
void message(int error, const char *text);
void set_debug_mode(int enabled);
void sample_stats(uint64_t now);
void reset_gif_stats(void);
void record_gif_frame(uint64_t now, unsigned decode_us);
int gif_stats(char *text, size_t size);
void deck_list_reset(void);
void deck_list_snapshot(void);
int deck_list_restore(void);
int deck_list_move(int dx, int dy);
void refresh(void);
void show_decks(void);
void finish_study(void);
void close_deck_edit(int counts_changed);
void service_close(void);
void wait_for_close(void);
void input(unsigned keys);
int notice_visible(uint64_t now);
void suspend_app(void);
void resume_app(void);
void start_app(void);
void audio_stop(void);
void audio_play(int id);
int audio_update(void);
void audio_effect(enum Sound sound);
void draw(void);
void fonts_init(void);
void fonts_close(void);
void fonts_load(int flags);
#endif
