/******************************************************************************
 * door_ui.c - LVGL v9 door panel (800 x 480). See door_ui.h.
 *
 * Layout
 *   0..232   status panel in the state colour: room, clock, title, detail
 *   240..376 evidence (left) + "looks empty" confidence and countdown (right)
 *            or the duration picker
 *   388..460 two big buttons, each tagged with the physical button (BTN1/BTN2)
 *   462..478 footer: what the panel decides on and what it never stores
 *****************************************************************************/
#include "door_ui.h"
#include "lvgl.h"

#include <string.h>
#include <stdio.h>

/* ---- fonts: use big sizes when lv_conf.h enables them, else fall back ---- */
#if LV_FONT_MONTSERRAT_48
#define FONT_XL (&lv_font_montserrat_48)
#else
#define FONT_XL (&lv_font_montserrat_24)
#endif
#if LV_FONT_MONTSERRAT_28
#define FONT_L  (&lv_font_montserrat_28)
#else
#define FONT_L  (&lv_font_montserrat_24)
#endif
#define FONT_M  (&lv_font_montserrat_22)
#define FONT_S  (&lv_font_montserrat_16)
#define FONT_XS (&lv_font_montserrat_14)

#define W 800
#define H 480

/* ---- colours ---- */
#define C_PAGE      0x101418
#define C_CARD      0x1E242B
#define C_MUTED     0x8A96A3
#define C_TEXT      0xF2F5F7
#define C_DARK_TEXT 0x1A1A1A
#define C_OK        0x4CD07D
#define C_ALERT     0xFFB547

static const uint32_t theme_bg[4]   = { 0xC62828, 0xF2A900, 0x1E8E3E, 0x1565C0 };
static const uint32_t theme_text[4] = { C_TEXT, C_DARK_TEXT, C_TEXT, C_TEXT };

/* ---- widgets ---- */
static lv_obj_t *panel, *lbl_room, *lbl_clock, *lbl_title, *lbl_sub, *lbl_detail;
static lv_obj_t *lbl_ev[VIEW_EVIDENCE];
static lv_obj_t *lbl_conf_t, *lbl_conf_v, *bar_conf;
static lv_obj_t *lbl_cd, *lbl_cd_cap, *bar_cd;
static lv_obj_t *opt_box[ROOM_N_OPTIONS], *opt_lbl[ROOM_N_OPTIONS];
static lv_obj_t *btn1, *btn1_lbl, *btn1_chip, *btn2, *btn2_lbl, *btn2_chip;
static lv_obj_t *banner_box, *banner_lbl, *lbl_footer;

static door_ui_input_cb_t  s_on_input;
static door_ui_option_cb_t s_on_option;
static int                 s_theme = -1;
static room_state_t        s_state = RS_COUNT;

/* text cache so unchanged labels are not invalidated every frame */
#define N_CACHE 24
static char s_cache[N_CACHE][96];

static void set_text(lv_obj_t *l, int slot, const char *t)
{
    if (strncmp(s_cache[slot], t, sizeof s_cache[slot]) != 0)
    {
        snprintf(s_cache[slot], sizeof s_cache[slot], "%s", t);
        lv_label_set_text(l, t);
    }
}

static void show(lv_obj_t *o, bool on)
{
    if (on) { lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); }
    else    { lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }
}

static lv_obj_t *box(lv_obj_t *parent, int x, int y, int w, int h, uint32_t bg)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_color(o, lv_color_hex(bg), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_radius(o, 0, 0);
    lv_obj_set_style_pad_all(o, 0, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

static lv_obj_t *label(lv_obj_t *parent, int x, int y, int w, const lv_font_t *f, uint32_t color)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_pos(l, x, y);
    if (w > 0)
    {
        lv_obj_set_width(l, w);
        lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
    }
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_label_set_text(l, "");
    return l;
}

static void btn_event(lv_event_t *e)
{
    room_input_t in = (room_input_t)(uintptr_t)lv_event_get_user_data(e);
    if (s_on_input) { s_on_input(in); }
}

static void opt_event(lv_event_t *e)
{
    uint8_t i = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
    if (s_on_option) { s_on_option(i); }
}

static lv_obj_t *make_button(int x, int w, const char *chip_text, room_input_t in,
                             lv_obj_t **lbl, lv_obj_t **chip, const lv_font_t *f)
{
    lv_obj_t *b = lv_button_create(lv_screen_active());
    lv_obj_set_pos(b, x, 388);
    lv_obj_set_size(b, w, 70);
    lv_obj_set_style_radius(b, 14, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_pad_all(b, 0, 0);
    lv_obj_add_event_cb(b, btn_event, LV_EVENT_CLICKED, (void *)(uintptr_t)in);

    *chip = lv_label_create(b);
    lv_label_set_text(*chip, chip_text);
    lv_obj_set_style_text_font(*chip, FONT_XS, 0);
    lv_obj_set_style_bg_color(*chip, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(*chip, LV_OPA_40, 0);
    lv_obj_set_style_text_color(*chip, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_pad_hor(*chip, 8, 0);
    lv_obj_set_style_pad_ver(*chip, 4, 0);
    lv_obj_set_style_radius(*chip, 6, 0);
    lv_obj_align(*chip, LV_ALIGN_LEFT_MID, 12, 0);

    *lbl = lv_label_create(b);
    lv_obj_set_style_text_font(*lbl, f, 0);
    lv_label_set_text(*lbl, "");
    lv_obj_align(*lbl, LV_ALIGN_LEFT_MID, 80, 0);
    return b;
}

void door_ui_create(door_ui_input_cb_t on_input, door_ui_option_cb_t on_option)
{
    s_on_input  = on_input;
    s_on_option = on_option;
    memset(s_cache, 0, sizeof s_cache);

    lv_obj_t *scr = lv_screen_active();
    lv_obj_clean(scr);
    lv_obj_set_style_bg_color(scr, lv_color_hex(C_PAGE), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

    /* status panel */
    panel      = box(scr, 0, 0, W, 232, theme_bg[0]);
    lbl_room   = label(panel, 24, 12, 0, FONT_L, C_TEXT);
    lbl_clock  = label(panel, 0, 12, 0, FONT_L, C_TEXT);
    lv_obj_align(lbl_clock, LV_ALIGN_TOP_RIGHT, -24, 12);
    lbl_title  = label(panel, 24, 52, 752, FONT_XL, C_TEXT);
    lbl_sub    = label(panel, 24, 116, 752, FONT_M, C_TEXT);
    lbl_detail = label(panel, 24, 152, 752, FONT_M, C_TEXT);

    /* evidence */
    for (int i = 0; i < VIEW_EVIDENCE; i++)
    {
        lbl_ev[i] = label(scr, 24, 248 + i * 40, 440, FONT_M, C_TEXT);
    }

    /* confidence */
    lbl_conf_t = label(scr, 480, 250, 0, FONT_M, C_MUTED);
    lv_label_set_text(lbl_conf_t, "Looks empty");
    lbl_conf_v = label(scr, 0, 244, 0, FONT_L, C_TEXT);
    lv_obj_align(lbl_conf_v, LV_ALIGN_TOP_RIGHT, -24, 244);
    bar_conf = lv_bar_create(scr);
    lv_obj_set_pos(bar_conf, 480, 284);
    lv_obj_set_size(bar_conf, 296, 16);
    lv_bar_set_range(bar_conf, 0, 100);
    lv_obj_set_style_bg_color(bar_conf, lv_color_hex(C_CARD), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(bar_conf, LV_OPA_COVER, LV_PART_MAIN);

    /* countdown */
    lbl_cd     = label(scr, 480, 308, 0, FONT_XL, C_TEXT);
    lbl_cd_cap = label(scr, 600, 320, 180, FONT_S, C_MUTED);
    bar_cd = lv_bar_create(scr);
    lv_obj_set_pos(bar_cd, 480, 366);
    lv_obj_set_size(bar_cd, 296, 8);
    lv_bar_set_range(bar_cd, 0, 100);
    lv_obj_set_style_bg_color(bar_cd, lv_color_hex(C_CARD), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(bar_cd, LV_OPA_COVER, LV_PART_MAIN);

    /* duration picker */
    for (int i = 0; i < ROOM_N_OPTIONS; i++)
    {
        opt_box[i] = box(scr, 24 + i * 256, 248, 240, 120, C_CARD);
        lv_obj_set_style_radius(opt_box[i], 16, 0);
        lv_obj_set_style_border_color(opt_box[i], lv_color_hex(0xFFFFFF), 0);
        lv_obj_add_flag(opt_box[i], LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(opt_box[i], opt_event, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
        opt_lbl[i] = label(opt_box[i], 0, 0, 0, FONT_L, C_TEXT);
        lv_obj_center(opt_lbl[i]);
    }

    /* buttons, tagged with the physical button that does the same */
    btn1 = make_button(24, 400, "BTN1", IN_BTN1, &btn1_lbl, &btn1_chip, FONT_L);
    btn2 = make_button(440, 336, "BTN2", IN_BTN2, &btn2_lbl, &btn2_chip, FONT_M);
    lv_obj_set_style_bg_color(btn2, lv_color_hex(0x3A4250), 0);

    lbl_footer = label(scr, 24, 462, 752, FONT_XS, C_MUTED);

    /* transient message */
    banner_box = box(panel, 16, 148, 768, 74, 0x000000);
    lv_obj_set_style_bg_opa(banner_box, LV_OPA_70, 0);
    lv_obj_set_style_radius(banner_box, 14, 0);
    lv_obj_set_style_border_width(banner_box, 3, 0);
    lv_obj_set_style_border_color(banner_box, lv_color_hex(0xFFFFFF), 0);
    banner_lbl = label(banner_box, 0, 0, 0, FONT_L, C_TEXT);
    lv_obj_center(banner_lbl);
    show(banner_box, false);

    s_theme = -1;
    s_state = RS_COUNT;
}

static void apply_theme(int th)
{
    uint32_t bg = theme_bg[th], fg = theme_text[th];
    lv_obj_set_style_bg_color(panel, lv_color_hex(bg), 0);
    lv_obj_t *texts[] = { lbl_room, lbl_clock, lbl_title, lbl_sub, lbl_detail };
    for (unsigned i = 0; i < sizeof texts / sizeof texts[0]; i++)
    {
        lv_obj_set_style_text_color(texts[i], lv_color_hex(fg), 0);
    }
    lv_obj_set_style_bg_color(btn1, lv_color_hex(bg), 0);
    lv_obj_set_style_text_color(btn1_lbl, lv_color_hex(fg), 0);
    lv_obj_set_style_bg_color(bar_conf, lv_color_hex(theme_bg[1]), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(bar_cd, lv_color_hex(bg), LV_PART_INDICATOR);
    for (int i = 0; i < ROOM_N_OPTIONS; i++)
    {
        lv_obj_set_style_text_color(opt_lbl[i], lv_color_hex(C_TEXT), 0);
    }
}

void door_ui_render(const room_view_t *v)
{
    char buf[96];

    if ((int)v->theme != s_theme) { s_theme = (int)v->theme; apply_theme(s_theme); }

    set_text(lbl_room, 0, v->room);
    set_text(lbl_clock, 1, v->clock);
    set_text(lbl_title, 2, v->title);
    set_text(lbl_sub, 3, v->subtitle);
    set_text(lbl_detail, 4, v->detail);

    /* evidence lines with a symbol per channel; colour = what it points to */
    static const char *const sym[VIEW_EVIDENCE] = { LV_SYMBOL_AUDIO, LV_SYMBOL_SHUFFLE, LV_SYMBOL_HOME };
    for (int i = 0; i < VIEW_EVIDENCE; i++)
    {
        show(lbl_ev[i], v->show_evidence);
        if (v->show_evidence)
        {
            snprintf(buf, sizeof buf, "%s  %s", sym[i], v->evidence[i]);
            set_text(lbl_ev[i], 5 + i, buf);
            lv_obj_set_style_text_color(lbl_ev[i],
                lv_color_hex(v->evidence_alert[i] ? C_ALERT : C_OK), 0);
        }
    }

    show(lbl_conf_t, v->show_conf);
    show(lbl_conf_v, v->show_conf);
    show(bar_conf, v->show_conf);
    if (v->show_conf)
    {
        snprintf(buf, sizeof buf, "%u %%", (unsigned)v->conf_pct);
        set_text(lbl_conf_v, 8, buf);
        lv_obj_align(lbl_conf_v, LV_ALIGN_TOP_RIGHT, -24, 244);
        lv_bar_set_value(bar_conf, v->conf_pct, LV_ANIM_OFF);
    }

    show(lbl_cd, v->show_countdown);
    show(lbl_cd_cap, v->show_countdown);
    show(bar_cd, v->show_countdown);
    if (v->show_countdown)
    {
        set_text(lbl_cd, 9, v->countdown);
        const char *cap = (v->state == RS_UNDO)     ? "s to undo" :
                          (v->state == RS_LATE_BOOKER) ? "s, then back to the booking" :
                                                      "until the room is released";
        set_text(lbl_cd_cap, 10, cap);
        lv_bar_set_value(bar_cd, v->countdown_pct, LV_ANIM_OFF);
    }

    for (int i = 0; i < ROOM_N_OPTIONS; i++)
    {
        show(opt_box[i], v->show_options);
        if (v->show_options)
        {
            bool sel = (i == v->option_sel);
            set_text(opt_lbl[i], 11 + i, v->options[i]);
            lv_obj_center(opt_lbl[i]);
            lv_obj_set_style_bg_color(opt_box[i], lv_color_hex(sel ? theme_bg[s_theme] : C_CARD), 0);
            lv_obj_set_style_border_width(opt_box[i], sel ? 4 : 0, 0);
        }
    }

    show(btn1, v->btn1[0] != '\0');
    set_text(btn1_lbl, 14, v->btn1);
    show(btn2, v->btn2[0] != '\0');
    set_text(btn2_lbl, 15, v->btn2);

    show(banner_box, v->banner[0] != '\0');
    show(lbl_detail, v->banner[0] == '\0');
    if (v->banner[0])
    {
        set_text(banner_lbl, 16, v->banner);
        lv_obj_center(banner_lbl);
    }
    set_text(lbl_footer, 17, v->footer);

    s_state = v->state;
}
