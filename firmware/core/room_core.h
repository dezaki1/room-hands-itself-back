/******************************************************************************
 * room_core.h - "The room that hands itself back": the door-panel brain.
 *
 * Hardware-free C99. No PDL, RTOS or LVGL includes, so the same file runs on
 * the PSOC Edge CM55 and in the host unit tests (firmware/test).
 *
 * Two clocks:
 *   - real ms (now_ms): drives UX timers that must NOT be compressed
 *     (10 s undo, picker timeout, banners).
 *   - room seconds: the simulated wall clock of the demo (13:59 -> 16:00),
 *     room_s = clock_start_s + now_ms * speed / 1000. Booking, evidence and
 *     grace timers use room time, so "10 min" can run in 60 s.
 *
 * Inputs are RAW signals (sound level, motion pulse, door pulse, buttons) or
 * human decisions (booker "still coming", booker arrived). The core makes every
 * room decision itself: presence inference, release, claim, conflicts.
 *****************************************************************************/
#ifndef ROOM_CORE_H
#define ROOM_CORE_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------- states */
typedef enum
{
    RS_FREE = 0,    /* no booking right now                                  */
    RS_BOOKED,      /* booking running, nobody has shown up yet              */
    RS_IN_USE,      /* booking running and someone is (or was) here          */
    RS_SUSPECT,     /* booked, but the evidence says the room looks empty    */
    RS_GRACE,       /* booker notified, release countdown running            */
    RS_HELD,        /* booker answered "still coming": one longer countdown  */
    RS_RELEASED,    /* booking handed back: anyone can use the room          */
    RS_PICK,        /* walk-up user is choosing a duration                   */
    RS_UNDO,        /* claim made, 10 s undo window                          */
    RS_CLAIMED,     /* walk-up user has the room                             */
    RS_LATE_BOOKER, /* booker turned up after the release: info, then back  */
    RS_COUNT
} room_state_t;

typedef enum
{
    IN_BTN1 = 0,     /* primary action (USER BTN1 / big touch button)   */
    IN_BTN2,         /* secondary action (USER BTN2 / small touch button)*/
    IN_MOTION,       /* raw motion pulse (PIR-like)                     */
    IN_DOOR,         /* raw door contact pulse                          */
    IN_HOLD,         /* booker pressed "still coming" in the booking app */
    IN_BOOKER,       /* booker checked in (app / badge)                 */
    IN_COUNT
} room_input_t;

typedef enum { THEME_RED = 0, THEME_AMBER, THEME_GREEN, THEME_BLUE } room_theme_t;

/* --------------------------------------------------------- configuration */
typedef struct
{
    const char *room_name;       /* "Z.1.09"                         */
    const char *booking_name;    /* "Tutoring group"                 */
    uint32_t    clock_start_s;   /* room time at now_ms = 0          */
    uint32_t    speed;           /* room seconds per real second     */
    uint32_t    booking_start_s;
    uint32_t    booking_end_s;

    /* evidence model: seconds of "no signal" after which a channel counts
     * as fully "empty", and its weight (weights sum to 100) */
    uint32_t    t_voice_s, t_motion_s, t_door_s;
    uint8_t     w_voice, w_motion, w_door;
    /* with the on-board person detector (NPU) running, the camera becomes the
     * strongest channel and these weights replace the ones above */
    uint32_t    t_person_s;
    uint8_t     wc_person, wc_voice, wc_motion, wc_door;

    uint8_t     suspect_pct;     /* empty-confidence to show "looks empty" */
    uint8_t     grace_pct;       /* empty-confidence to start the grace    */
    uint32_t    grace_s;         /* room seconds of grace                  */
    uint32_t    hold_s;          /* extra room seconds after "still coming"*/

    uint8_t     voice_margin;    /* level above noise floor = activity     */
    uint32_t    voice_min_ms;    /* real ms of sustained activity = voice  */

    uint32_t    undo_ms;         /* real ms                                */
    uint32_t    pick_timeout_ms;
    uint32_t    late_info_ms;
    uint32_t    banner_ms;

    /* forgotten items (camera scene change while the detector sees nobody) */
    uint32_t    code_period_ms;  /* check-in code changes this often (real ms) */
    uint16_t    item_change_pm;  /* share of the view that changed, permille */
    uint32_t    item_confirm_ms; /* real ms the change must persist         */
    uint32_t    item_window_s;   /* room s after a session ends to attribute */
    uint32_t    item_unclaimed_s;/* room s until "hand it to the porters"    */
} room_cfg_t;

/* Demo defaults: room Z.1.09, Tutoring group 14:00-16:00, clock starts 13:59,
 * speed 10 (1 room minute = 6 real seconds). */
void room_cfg_default(room_cfg_t *c);

/* ------------------------------------------------------------- state */
#define ROOM_N_OPTIONS 3
#define ROOM_OUT_Q     8
#define ROOM_OUT_LEN   192

typedef struct
{
    room_cfg_t   cfg;
    room_state_t state;
    room_state_t before_pick;     /* where PICK/UNDO return on cancel    */
    uint32_t     now_ms;          /* last time seen                      */

    /* evidence (room seconds of the last observation per channel) */
    uint32_t     last_voice_s, last_motion_s, last_door_s;
    uint8_t      sound_level;     /* last raw level 0..100               */
    int32_t      noise_floor_q8;  /* adaptive floor, level * 256         */
    uint32_t     loud_since_ms;   /* 0xFFFFFFFF = currently quiet        */
    uint32_t     last_loud_ms;
    uint32_t     warm_until_ms;   /* noise-floor learning after (re)start */
    bool         voice_now;       /* sustained activity right now        */
    uint8_t      empty_pct;       /* fused "room is empty" confidence    */

    /* booking lifecycle */
    bool         booking_live;    /* booking not cancelled by release    */
    bool         booker_here;
    bool         hold_used;
    uint32_t     deadline_s;      /* end of GRACE / HELD (room s)        */
    uint32_t     countdown_total_s;

    /* claim */
    uint8_t      option;          /* selected duration option            */
    uint32_t     claim_end_s;
    uint32_t     ux_deadline_ms;  /* PICK / UNDO / CONFLICT timeout       */

    /* transient message */
    char         banner[96];
    uint32_t     banner_until_ms;

    /* stats for the panel footer and the pitch */
    uint16_t     ghosts_released;
    uint32_t     minutes_recovered;

    /* a person confirmed presence (button / booker check-in), room s */
    uint32_t     confirmed_s;
    uint32_t     released_at_s;

    /* on-board vision (person detector on the NPU + scene change) */
    bool         camera_on;       /* vision frames are arriving             */
    uint8_t      persons;         /* people the detector sees right now     */
    uint32_t     last_person_s;
    uint16_t     change_pm;       /* scene change vs. the empty-room view   */
    uint32_t     change_since_ms; /* LOUD_NONE-style sentinel: 0xFFFFFFFF   */
    uint32_t     calm_since_ms;
    uint32_t     last_person_ms;

    /* forgotten item: an overlay, never a room state */
    bool         item_pending;
    bool         item_escalated;
    uint32_t     item_since_s;
    char         item_owner[40];
    uint32_t     session_end_s;   /* when the last group/walk-in left       */
    char         session_who[40];
    uint16_t     items_reported;

    /* check-in code shown on the door: proves the person is at the room */
    uint32_t     code_seed;

    /* outbound event queue for UART / Wi-Fi (JSON lines) */
    char         out[ROOM_OUT_Q][ROOM_OUT_LEN];
    uint8_t      out_head, out_count;
    char         out_last[ROOM_OUT_LEN];
} room_t;

void         room_init(room_t *r, const room_cfg_t *cfg, uint32_t now_ms);
/* Call often (>= 5 Hz). Advances timers and the state machine. */
void         room_tick(room_t *r, uint32_t now_ms);
/* One raw sound level sample 0..100 (mic RMS mapped to a 0..100 scale).
 * Feed at a steady rate (e.g. every 100 ms). */
void         room_sound(room_t *r, uint32_t now_ms, uint8_t level);
/* Discrete inputs: buttons, raw sensor pulses, booker messages. */
void         room_input(room_t *r, uint32_t now_ms, room_input_t in);
/* One vision frame from the on-board person detector (Ethos-U55 NPU):
 * persons = people in view, change_pm = share of the view (permille) that
 * differs from the last empty-room reference. */
void         room_vision(room_t *r, uint32_t now_ms, uint8_t persons, uint16_t change_pm);
/* True while the vision adapter may refresh its empty-room reference:
 * nobody seen for a while, no session running, no item pending. */
bool         room_vision_reference_ok(const room_t *r);
/* Analog dial 0..1000 (potentiometer). Selects the duration in PICK. */
void         room_dial(room_t *r, uint32_t now_ms, uint16_t permille);
/* Seed for the check-in codes (board: hardware entropy / timer noise). */
void         room_seed(room_t *r, uint32_t seed);
/* The 4-digit code on the door right now, or -1 when none is shown. */
int          room_checkin_code(const room_t *r);
/* A code typed into the booking app. The current or the previous code
 * checks the booker in. Anything else is rejected and logged. */
void         room_submit_code(room_t *r, uint32_t now_ms, int code);

uint32_t     room_now_s(const room_t *r);
/* Returns the next outbound JSON line, or NULL. The line stays valid until
 * the next call into the core. */
const char  *room_take_event(room_t *r);

const char  *room_state_name(room_state_t s);

/* ------------------------------------------------------- view model */

typedef struct
{
    room_state_t state;
    room_theme_t theme;
    char  clock[8];               /* "14:07"                      */
    char  room[16];               /* "Z.1.09"                     */
    char  title[40];              /* "Releasing at 14:12"         */
    char  subtitle[64];           /* "Tutoring group · 14:00-16:00"*/
    char  detail[96];             /* one plain-language sentence  */
    char  notice[80];             /* forgotten item, "" = none    */
    bool  show_code;
    char  code[8];                /* "4827" check-in code on the door */
    bool  show_countdown;
    char  countdown[8];           /* "2:31"                       */
    uint8_t countdown_pct;        /* remaining, 100 -> 0          */
    bool  show_options;
    char  options[ROOM_N_OPTIONS][20];
    uint8_t option_sel;
    char  btn1[32];               /* "" = hidden                  */
    char  btn2[32];
    char  banner[96];             /* "" = none                    */
    char  footer[96];
} room_view_t;

void room_view(const room_t *r, room_view_t *v);

/* LEDs: on/off for red, green, blue at this instant (handles blinking). */
typedef struct { bool red, green, blue; } room_leds_t;
room_leds_t room_leds(const room_t *r, uint32_t now_ms);

#ifdef __cplusplus
}
#endif
#endif /* ROOM_CORE_H */
