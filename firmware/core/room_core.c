/******************************************************************************
 * room_core.c - the door-panel brain. See room_core.h.
 * Plain C99, no dynamic memory, no floating point.
 *****************************************************************************/
#include "room_core.h"

#include <stdio.h>
#include <string.h>

#define HM(h, m)   ((uint32_t)(h) * 3600u + (uint32_t)(m) * 60u)
#define VOICE_GAP_MS        600u    /* pause inside speech that still counts  */
#define LOUD_NONE    0xFFFFFFFFu
#define STATIONARY_MS     60000u    /* loud this long = machine noise, adapt  */

/* ================================================================ helpers */

static uint32_t clamp_pct(uint32_t v) { return v > 100u ? 100u : v; }

uint32_t room_now_s(const room_t *r)
{
    return r->cfg.clock_start_s +
           (uint32_t)(((uint64_t)r->now_ms * r->cfg.speed) / 1000u);
}

static void fmt_hm(char *dst, size_t n, uint32_t s)
{
    s %= 24u * 3600u;
    snprintf(dst, n, "%02u:%02u", (unsigned)(s / 3600u), (unsigned)((s / 60u) % 60u));
}

static uint32_t max_u32(uint32_t a, uint32_t b) { return a > b ? a : b; }

const char *room_state_name(room_state_t s)
{
    static const char *const names[RS_COUNT] = {
        "FREE", "BOOKED", "IN_USE", "SUSPECT", "GRACE", "HELD",
        "RELEASED", "PICK", "UNDO", "CLAIMED", "LATE_BOOKER"
    };
    return (s < RS_COUNT) ? names[s] : "?";
}

static void emit(room_t *r, const char *ev, const char *extra)
{
    char t[8];
    fmt_hm(t, sizeof t, room_now_s(r));
    uint8_t slot = (uint8_t)((r->out_head + r->out_count) % ROOM_OUT_Q);
    if (r->out_count == ROOM_OUT_Q)            /* full: drop the oldest */
    {
        r->out_head = (uint8_t)((r->out_head + 1u) % ROOM_OUT_Q);
        r->out_count--;
    }
    snprintf(r->out[slot], ROOM_OUT_LEN,
             "{\"ev\":\"%s\",\"room\":\"%s\",\"t\":\"%s\",\"state\":\"%s\",\"empty\":%u%s%s}",
             ev, r->cfg.room_name, t, room_state_name(r->state), (unsigned)r->empty_pct,
             (extra && extra[0]) ? "," : "", extra ? extra : "");
    r->out_count++;
}

const char *room_take_event(room_t *r)
{
    if (r->out_count == 0u) { return NULL; }
    memcpy(r->out_last, r->out[r->out_head], ROOM_OUT_LEN);
    r->out_head = (uint8_t)((r->out_head + 1u) % ROOM_OUT_Q);
    r->out_count--;
    return r->out_last;
}

static void banner(room_t *r, const char *text)
{
    snprintf(r->banner, sizeof r->banner, "%s", text);
    r->banner_until_ms = r->now_ms + r->cfg.banner_ms;
}

static bool in_session(room_state_t s)
{
    return s == RS_IN_USE || s == RS_CLAIMED || s == RS_LATE_BOOKER;
}

/* Every state change goes through here, so the end of a session (a group or
 * a walk-in leaving) is recorded once, for forgotten-item attribution. */
static void set_state(room_t *r, room_state_t s)
{
    if (in_session(r->state) && !in_session(s))
    {
        r->session_end_s = room_now_s(r);
        snprintf(r->session_who, sizeof r->session_who, "%s",
                 r->state == RS_IN_USE ? r->cfg.booking_name : "Walk-in booking");
    }
    r->state = s;
}

static bool booking_running(const room_t *r, uint32_t t)
{
    return t >= r->cfg.booking_start_s && t < r->cfg.booking_end_s;
}

/* duration of an option, in room seconds, from time t */
static uint32_t option_duration(const room_t *r, uint8_t opt, uint32_t t)
{
    bool until_end = r->cfg.booking_end_s > t + 3600u;
    switch (opt)
    {
        case 0:  return 1800u;
        case 1:  return 3600u;
        default: return until_end ? (r->cfg.booking_end_s - t) : 7200u;
    }
}

static void option_label(const room_t *r, uint8_t opt, uint32_t t, char *dst, size_t n)
{
    if (opt == 0u)      { snprintf(dst, n, "30 min"); }
    else if (opt == 1u) { snprintf(dst, n, "1 hour"); }
    else if (r->cfg.booking_end_s > t + 3600u)
    {
        char hm[8];
        fmt_hm(hm, sizeof hm, r->cfg.booking_end_s);
        snprintf(dst, n, "Until %s", hm);
    }
    else                { snprintf(dst, n, "2 hours"); }
}

/* ======================================================= evidence fusion */

static uint32_t channel_empty(uint32_t t, uint32_t last_s, uint32_t full_s)
{
    uint32_t dt = (t > last_s) ? (t - last_s) : 0u;
    return clamp_pct(full_s ? (dt * 100u) / full_s : 100u);
}

static void update_empty(room_t *r)
{
    uint32_t t = room_now_s(r);
    /* A person who checked in by hand counts as evidence on every channel
     * until the sensors have had time to see them again. */
    uint32_t v = channel_empty(t, max_u32(r->last_voice_s,  r->confirmed_s), r->cfg.t_voice_s);
    uint32_t m = channel_empty(t, max_u32(r->last_motion_s, r->confirmed_s), r->cfg.t_motion_s);
    uint32_t d = channel_empty(t, max_u32(r->last_door_s,   r->confirmed_s), r->cfg.t_door_s);
    if (r->voice_now) { v = 0u; }
    uint32_t sum;
    if (r->camera_on)
    {
        uint32_t p = channel_empty(t, max_u32(r->last_person_s, r->confirmed_s), r->cfg.t_person_s);
        if (r->persons > 0u) { p = 0u; }
        sum = r->cfg.wc_person * p + r->cfg.wc_voice * v + r->cfg.wc_motion * m + r->cfg.wc_door * d;
    }
    else
    {
        sum = r->cfg.w_voice * v + r->cfg.w_motion * m + r->cfg.w_door * d;
    }
    r->empty_pct = (uint8_t)clamp_pct(sum / 100u);
}

/* Strong evidence that a person is in the room (voice or motion). */
static void presence_seen(room_t *r, const char *why)
{
    char extra[48];
    snprintf(extra, sizeof extra, "\"by\":\"%s\"", why);
    switch (r->state)
    {
        case RS_BOOKED:
            set_state(r, RS_IN_USE);
            banner(r, "Welcome! Checked in automatically.");
            emit(r, "checkin", extra);
            break;
        case RS_SUSPECT:
        case RS_GRACE:
        case RS_HELD:
            set_state(r, RS_IN_USE);
            r->deadline_s = 0u;
            banner(r, "Someone's here - keeping the booking.");
            emit(r, "release_cancelled", extra);
            break;
        default:
            break;
    }
}

/* ============================================================ lifecycle */

void room_cfg_default(room_cfg_t *c)
{
    memset(c, 0, sizeof *c);
    c->room_name        = "Z.1.09";
    c->booking_name     = "Tutoring group";
    c->clock_start_s    = HM(13, 59);
    c->speed            = 10u;
    c->booking_start_s  = HM(14, 0);
    c->booking_end_s    = HM(16, 0);
    c->t_voice_s        = 8u * 60u;
    c->t_motion_s       = 10u * 60u;
    c->t_door_s         = 15u * 60u;
    c->w_voice          = 45u;
    c->w_motion         = 40u;
    c->w_door           = 15u;
    c->suspect_pct      = 60u;
    c->grace_pct        = 85u;
    c->grace_s          = 5u * 60u;
    c->hold_s           = 10u * 60u;
    c->voice_margin     = 12u;
    c->voice_min_ms     = 1500u;
    c->undo_ms          = 10000u;
    c->pick_timeout_ms  = 15000u;
    c->late_info_ms = 15000u;
    c->banner_ms        = 5000u;
    c->t_person_s       = 8u * 60u;
    c->wc_person        = 50u;
    c->wc_voice         = 30u;
    c->wc_motion        = 10u;
    c->wc_door          = 10u;
    c->item_change_pm   = 40u;          /* 4 % of the view */
    c->item_confirm_ms  = 3000u;
    c->item_window_s    = 30u * 60u;
    c->item_unclaimed_s = 60u * 60u;
    c->code_period_ms   = 30000u;
}

void room_init(room_t *r, const room_cfg_t *cfg, uint32_t now_ms)
{
    memset(r, 0, sizeof *r);
    r->cfg            = *cfg;
    r->now_ms         = now_ms;
    uint32_t t        = room_now_s(r);
    r->last_voice_s   = t;
    r->last_motion_s  = t;
    r->last_door_s    = t;
    r->noise_floor_q8 = 20 * 256;
    r->loud_since_ms  = LOUD_NONE;
    r->warm_until_ms  = now_ms + 2000u;
    r->change_since_ms = LOUD_NONE;
    r->calm_since_ms   = LOUD_NONE;
    r->booking_live   = true;
    r->option         = 1u;
    set_state(r, booking_running(r, t) ? RS_BOOKED : RS_FREE);
    update_empty(r);
    emit(r, "boot", NULL);
}

static void do_release(room_t *r, uint32_t t, const char *ev)
{
    r->booking_live  = false;
    r->released_at_s = t;
    r->deadline_s    = 0u;
    if (t < r->cfg.booking_end_s)
    {
        r->minutes_recovered += (r->cfg.booking_end_s - t) / 60u;
    }
    set_state(r, RS_RELEASED);
    emit(r, ev, NULL);
}

/* The walk-in's booking ends. The released booking is gone for good, so the
 * room is simply free again. */
static void end_claim(room_t *r, uint32_t t, bool early)
{
    (void)t;
    set_state(r, RS_FREE);
    banner(r, early ? "Thanks for releasing it early." : "Your time is up. The room is free.");
    emit(r, "claim_end", early ? "\"early\":true" : "\"early\":false");
}

void room_tick(room_t *r, uint32_t now_ms)
{
    if (now_ms >= r->now_ms) { r->now_ms = now_ms; }
    uint32_t t = room_now_s(r);

    if (r->voice_now) { r->last_voice_s = t; }
    update_empty(r);

    if (r->banner[0] && r->now_ms >= r->banner_until_ms) { r->banner[0] = '\0'; }

    if (r->item_pending && !r->item_escalated && t - r->item_since_s >= r->cfg.item_unclaimed_s)
    {
        r->item_escalated = true;
        emit(r, "item_unclaimed", "\"action\":\"porters_lodge\"");
    }

    /* booking ends: everything that belongs to the booking goes FREE */
    if (t >= r->cfg.booking_end_s)
    {
        switch (r->state)
        {
            case RS_BOOKED: case RS_IN_USE: case RS_SUSPECT:
            case RS_GRACE:  case RS_HELD:   case RS_RELEASED:
                set_state(r, RS_FREE);
                r->booking_live = false;
                emit(r, "booking_end", NULL);
                break;
            default: break;
        }
    }

    switch (r->state)
    {
        case RS_FREE:
            if (r->booking_live && booking_running(r, t))
            {
                set_state(r, RS_BOOKED);
                emit(r, "booking_start", NULL);
            }
            break;

        case RS_BOOKED:
        case RS_IN_USE:
            if (r->empty_pct >= r->cfg.suspect_pct)
            {
                set_state(r, RS_SUSPECT);
                emit(r, "suspect", NULL);
            }
            break;

        case RS_SUSPECT:
            if (r->empty_pct >= r->cfg.grace_pct)
            {
                char extra[40], hm[8];
                r->deadline_s        = t + r->cfg.grace_s;
                r->countdown_total_s = r->cfg.grace_s;
                fmt_hm(hm, sizeof hm, r->deadline_s);
                snprintf(extra, sizeof extra, "\"until\":\"%s\",\"notify\":true", hm);
                set_state(r, RS_GRACE);
                emit(r, "grace", extra);
            }
            break;

        case RS_GRACE:
        case RS_HELD:
            if (t >= r->deadline_s)
            {
                r->ghosts_released++;
                do_release(r, t, "released");
                banner(r, "Booking cancelled. The room is free");
            }
            break;

        case RS_PICK:
            if (r->now_ms >= r->ux_deadline_ms)
            {
                set_state(r, r->before_pick);
                banner(r, "No choice made - nothing changed.");
            }
            break;

        case RS_UNDO:
            if (r->now_ms >= r->ux_deadline_ms)
            {
                char extra[32], hm[8];
                fmt_hm(hm, sizeof hm, r->claim_end_s);
                snprintf(extra, sizeof extra, "\"until\":\"%s\"", hm);
                set_state(r, RS_CLAIMED);
                emit(r, "claimed", extra);
            }
            break;

        case RS_CLAIMED:
            if (t >= r->claim_end_s) { end_claim(r, t, false); }
            break;

        case RS_LATE_BOOKER:
            if (t >= r->claim_end_s)
            {
                end_claim(r, t, false);
            }
            else if (r->now_ms >= r->ux_deadline_ms)
            {
                /* info screen for the late booker times out: back to the walk-in */
                set_state(r, RS_CLAIMED);
            }
            break;

        default:
            break;
    }
}

void room_sound(room_t *r, uint32_t now_ms, uint8_t level)
{
    if (now_ms >= r->now_ms) { r->now_ms = now_ms; }
    if (level > 100u) { level = 100u; }
    r->sound_level = level;

    int32_t x     = (int32_t)level * 256;

    /* warm-up: the first seconds only learn what this room sounds like */
    if (r->now_ms < r->warm_until_ms)
    {
        r->noise_floor_q8 += (x - r->noise_floor_q8) / 4;
        return;
    }

    int32_t floor = r->noise_floor_q8 / 256;
    bool loud     = (int32_t)level >= floor + (int32_t)r->cfg.voice_margin;

    /* track the quiet room: fast down, slow up; very slow up while loud */
    if (x < r->noise_floor_q8) { r->noise_floor_q8 = x; }
    else if (!loud)            { r->noise_floor_q8 += (x - r->noise_floor_q8) / 32; }
    else                       { r->noise_floor_q8 += (x - r->noise_floor_q8) / 256; }

    if (loud)
    {
        if (r->loud_since_ms == LOUD_NONE) { r->loud_since_ms = r->now_ms; }
        r->last_loud_ms = r->now_ms;
        uint32_t dur = r->now_ms - r->loud_since_ms;
        if (dur >= STATIONARY_MS)
        {
            /* a minute of constant sound is a fan or a projector, not people */
            r->noise_floor_q8 += (x - r->noise_floor_q8) / 16;
        }
        if (dur >= r->cfg.voice_min_ms && !r->voice_now)
        {
            r->voice_now    = true;
            r->last_voice_s = room_now_s(r);
            update_empty(r);
            presence_seen(r, "voice");
        }
    }
    else if (r->loud_since_ms != LOUD_NONE && (r->now_ms - r->last_loud_ms) > VOICE_GAP_MS)
    {
        r->loud_since_ms = LOUD_NONE;
        if (r->voice_now)
        {
            r->voice_now    = false;
            r->last_voice_s = room_now_s(r);
        }
    }
    if (r->voice_now) { r->last_voice_s = room_now_s(r); }
}

/* ===================================================== on-board vision */

/* States in which a changed scene with nobody in view can be a forgotten item.
 * During a session belongings are normal, so nothing is flagged then. */
static bool item_watch_state(room_state_t s)
{
    return s == RS_FREE || s == RS_RELEASED || s == RS_BOOKED ||
           s == RS_SUSPECT || s == RS_GRACE || s == RS_HELD;
}

bool room_vision_reference_ok(const room_t *r)
{
    uint32_t t = room_now_s(r);
    bool quiet_for_a_while = r->persons == 0u && (r->now_ms - r->last_person_ms) > 10000u;
    bool after_session     = r->session_who[0] && (t - r->session_end_s) < r->cfg.item_window_s;
    return quiet_for_a_while && !in_session(r->state) && !r->item_pending && !after_session;
}

void room_vision(room_t *r, uint32_t now_ms, uint8_t persons, uint16_t change_pm)
{
    if (now_ms >= r->now_ms) { r->now_ms = now_ms; }
    uint32_t t = room_now_s(r);
    bool was_on = r->camera_on;
    r->camera_on = true;
    r->persons   = persons;
    r->change_pm = change_pm;
    if (!was_on) { r->last_person_s = t; }   /* channel starts neutral */

    if (persons > 0u)
    {
        r->last_person_s  = t;
        r->last_person_ms = r->now_ms;
        update_empty(r);
        presence_seen(r, "camera");
        r->change_since_ms = LOUD_NONE;       /* people in view: not an item */
        return;
    }

    /* nobody in view: a changed scene that stays changed is a forgotten item */
    bool changed = change_pm >= r->cfg.item_change_pm;
    if (changed)
    {
        r->calm_since_ms = LOUD_NONE;
        if (r->change_since_ms == LOUD_NONE) { r->change_since_ms = r->now_ms; }
        if (!r->item_pending && item_watch_state(r->state) &&
            (r->now_ms - r->change_since_ms) >= r->cfg.item_confirm_ms)
        {
            bool recent = r->session_who[0] && (t - r->session_end_s) < r->cfg.item_window_s;
            char extra[96], hm[8];
            r->item_pending   = true;
            r->item_escalated = false;
            r->item_since_s   = t;
            r->items_reported++;
            snprintf(r->item_owner, sizeof r->item_owner, "%s", recent ? r->session_who : "");
            fmt_hm(hm, sizeof hm, recent ? r->session_end_s : t);
            snprintf(extra, sizeof extra, "\"owner\":\"%s\",\"left\":\"%s\",\"area_pm\":%u",
                     recent ? r->session_who : "unknown", hm, (unsigned)change_pm);
            emit(r, "item_left", extra);
        }
    }
    else
    {
        r->change_since_ms = LOUD_NONE;
        if (r->item_pending && change_pm * 2u < r->cfg.item_change_pm)
        {
            if (r->calm_since_ms == LOUD_NONE) { r->calm_since_ms = r->now_ms; }
            if ((r->now_ms - r->calm_since_ms) >= 2000u)
            {
                r->item_pending = false;
                banner(r, "Item collected. Thanks.");
                emit(r, "item_collected", NULL);
            }
        }
    }
}

/* ===================================================== check-in code */

static bool code_state(room_state_t s)
{
    return s == RS_BOOKED || s == RS_SUSPECT || s == RS_GRACE || s == RS_HELD;
}

static uint32_t mix32(uint32_t x)
{
    x ^= x >> 16; x *= 0x7feb352du;
    x ^= x >> 15; x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

static int code_for_slot(const room_t *r, uint32_t slot)
{
    return (int)(mix32(r->code_seed ^ mix32(slot + 0x9e3779b9u)) % 10000u);
}

void room_seed(room_t *r, uint32_t seed) { r->code_seed = seed ? seed : 0x5eedu; }

int room_checkin_code(const room_t *r)
{
    if (!code_state(r->state) || r->cfg.code_period_ms == 0u) { return -1; }
    return code_for_slot(r, r->now_ms / r->cfg.code_period_ms);
}

void room_submit_code(room_t *r, uint32_t now_ms, int code)
{
    if (now_ms >= r->now_ms) { r->now_ms = now_ms; }
    if (!code_state(r->state))
    {
        /* after the release there is nothing to check in to: same as arriving late */
        room_input(r, now_ms, IN_BOOKER);
        return;
    }
    uint32_t slot = r->now_ms / r->cfg.code_period_ms;
    bool ok = code == code_for_slot(r, slot) || (slot > 0u && code == code_for_slot(r, slot - 1u));
    if (ok)
    {
        room_input(r, now_ms, IN_BOOKER);
    }
    else
    {
        banner(r, "That code is wrong or expired");
        emit(r, "checkin_rejected", "\"reason\":\"code\"");
    }
}

void room_dial(room_t *r, uint32_t now_ms, uint16_t permille)
{
    if (now_ms >= r->now_ms) { r->now_ms = now_ms; }
    if (permille > 1000u) { permille = 1000u; }
    uint8_t opt = (uint8_t)((permille * ROOM_N_OPTIONS) / 1001u);
    if (r->state == RS_PICK && opt != r->option)
    {
        r->option         = opt;
        r->ux_deadline_ms = r->now_ms + r->cfg.pick_timeout_ms;
    }
}

void room_input(room_t *r, uint32_t now_ms, room_input_t in)
{
    if (now_ms >= r->now_ms) { r->now_ms = now_ms; }
    uint32_t t = room_now_s(r);
    char extra[64], hm[8];

    switch (in)
    {
    case IN_MOTION:
        r->last_motion_s = t;
        update_empty(r);
        presence_seen(r, "motion");
        return;

    case IN_DOOR:
        r->last_door_s = t;            /* weak evidence: in or out? */
        update_empty(r);
        return;

    case IN_HOLD:
        if (r->state == RS_GRACE || r->state == RS_SUSPECT)
        {
            if (!r->hold_used)
            {
                r->hold_used         = true;
                r->deadline_s        = t + r->cfg.hold_s;
                r->countdown_total_s = r->cfg.hold_s;
                set_state(r, RS_HELD);
                fmt_hm(hm, sizeof hm, r->deadline_s);
                snprintf(extra, sizeof extra, "\"until\":\"%s\"", hm);
                banner(r, "Booker says: still coming. Holding the room.");
                emit(r, "held", extra);
            }
            else
            {
                banner(r, "Hold already used once - countdown continues.");
                emit(r, "hold_refused", NULL);
            }
        }
        return;

    case IN_BOOKER:
        r->booker_here = true;
        switch (r->state)
        {
            case RS_BOOKED: case RS_SUSPECT: case RS_GRACE:
            case RS_HELD:   case RS_IN_USE:
                r->confirmed_s = t;
                r->deadline_s  = 0u;
                set_state(r, RS_IN_USE);
                banner(r, "Welcome, the room is yours.");
                emit(r, "checkin", "\"by\":\"booker\"");
                break;
            /* Too late: the booking was released after the grace (and the one
             * hold). It is cancelled for good. The booker is now a walk-up
             * user like anyone else and has to book again. */
            case RS_RELEASED:
            case RS_FREE:
                r->booker_here = false;
                if (r->released_at_s != 0u)
                {
                    fmt_hm(hm, sizeof hm, r->released_at_s);
                    snprintf(r->banner, sizeof r->banner,
                             "Booking cancelled at %s (no-show). Book again below.", hm);
                    r->banner_until_ms = r->now_ms + r->cfg.banner_ms * 2u;
                    emit(r, "late_booker", "\"room_free\":true");
                }
                break;
            case RS_PICK: case RS_UNDO:
                r->booker_here = false;
                emit(r, "late_booker", "\"room_free\":false");
                break;
            case RS_CLAIMED:
                r->booker_here    = false;
                r->ux_deadline_ms = r->now_ms + r->cfg.late_info_ms;
                set_state(r, RS_LATE_BOOKER);
                emit(r, "late_booker", "\"room_free\":false");
                break;
            default:
                r->booker_here = false;
                break;
        }
        return;

    case IN_BTN1:
        switch (r->state)
        {
            case RS_FREE:
            case RS_RELEASED:
                r->before_pick    = r->state;
                r->option         = 1u;
                r->banner[0]      = '\0';
                r->ux_deadline_ms = r->now_ms + r->cfg.pick_timeout_ms;
                set_state(r, RS_PICK);
                break;
            case RS_BOOKED: case RS_SUSPECT: case RS_GRACE: case RS_HELD:
                r->confirmed_s = t;
                r->deadline_s  = 0u;
                set_state(r, RS_IN_USE);
                banner(r, "Checked in - the booking stays.");
                emit(r, "checkin", "\"by\":\"button\"");
                break;
            case RS_IN_USE:
                r->confirmed_s = t;
                banner(r, "You're checked in.");
                break;
            case RS_PICK:
                r->claim_end_s    = t + option_duration(r, r->option, t);
                r->ux_deadline_ms = r->now_ms + r->cfg.undo_ms;
                set_state(r, RS_UNDO);
                break;
            case RS_UNDO:
                r->ux_deadline_ms = r->now_ms;     /* commit on next tick */
                room_tick(r, r->now_ms);
                break;
            case RS_LATE_BOOKER:
                set_state(r, RS_CLAIMED);          /* "OK" on the late-booker info */
                break;
            default:
                break;
        }
        return;

    case IN_BTN2:
        switch (r->state)
        {
            case RS_PICK:
                r->option         = (uint8_t)((r->option + 1u) % ROOM_N_OPTIONS);
                r->ux_deadline_ms = r->now_ms + r->cfg.pick_timeout_ms;
                break;
            case RS_UNDO:
                set_state(r, r->before_pick);
                banner(r, "Undone - nothing was booked.");
                emit(r, "claim_undone", NULL);
                break;
            case RS_CLAIMED:
                end_claim(r, t, true);
                break;
            case RS_IN_USE:
                if (t < r->cfg.booking_end_s)
                {
                    do_release(r, t, "released_early");
                    banner(r, "Thanks for releasing early!");
                }
                break;
            default:
                break;
        }
        return;

    default:
        return;
    }
}

/* ============================================================ view model */
/* The panel shows decisions, not scores: what the room is, until when, and the
 * one thing a person can do. The confidence score stays internal (logs only). */

void room_view(const room_t *r, room_view_t *v)
{
    memset(v, 0, sizeof *v);
    uint32_t t = room_now_s(r);
    char hm[8], hm2[8], since[8];

    v->state = r->state;
    fmt_hm(v->clock, sizeof v->clock, t);
    snprintf(v->room, sizeof v->room, "%s", r->cfg.room_name);
    fmt_hm(hm, sizeof hm, r->cfg.booking_start_s);
    fmt_hm(hm2, sizeof hm2, r->cfg.booking_end_s);
    snprintf(v->subtitle, sizeof v->subtitle, "%s | %s-%s", r->cfg.booking_name, hm, hm2);
    snprintf(v->banner, sizeof v->banner, "%s", r->banner);
    snprintf(v->footer, sizeof v->footer, "Decided on this panel. No audio or images are stored.");

    /* the last time anyone was noticed, as one plain fact */
    uint32_t last = max_u32(max_u32(r->last_voice_s, r->last_motion_s),
                            max_u32(r->confirmed_s, r->camera_on ? r->last_person_s : 0u));
    if (last < r->cfg.booking_start_s && t >= r->cfg.booking_start_s) { last = r->cfg.booking_start_s; }
    fmt_hm(since, sizeof since, last);

    if (r->item_pending)
    {
        char at[8];
        fmt_hm(at, sizeof at, r->item_since_s);
        if (r->item_escalated)
        {
            snprintf(v->notice, sizeof v->notice, "Item left here since %s. Please hand it to the porters' lodge", at);
        }
        else if (r->item_owner[0])
        {
            snprintf(v->notice, sizeof v->notice, "Item left behind at %s. The last user has been told", at);
        }
        else
        {
            snprintf(v->notice, sizeof v->notice, "Item left behind at %s. Reported to lost and found", at);
        }
    }

    int code = room_checkin_code(r);
    if (code >= 0)
    {
        v->show_code = true;
        snprintf(v->code, sizeof v->code, "%04d", code);
    }

    if (r->state == RS_GRACE || r->state == RS_HELD)
    {
        uint32_t left = (r->deadline_s > t) ? r->deadline_s - t : 0u;
        v->show_countdown = true;
        snprintf(v->countdown, sizeof v->countdown, "%u:%02u",
                 (unsigned)(left / 60u), (unsigned)(left % 60u));
        v->countdown_pct = (uint8_t)(r->countdown_total_s ?
                                     clamp_pct(left * 100u / r->countdown_total_s) : 0u);
    }

    switch (r->state)
    {
    case RS_FREE:
        v->theme = THEME_GREEN;
        snprintf(v->title, sizeof v->title, "Free");
        if (r->booking_live && t < r->cfg.booking_start_s)
        {
            fmt_hm(hm, sizeof hm, r->cfg.booking_start_s);
            snprintf(v->subtitle, sizeof v->subtitle, "Until %s", hm);
        }
        else
        {
            snprintf(v->subtitle, sizeof v->subtitle, "For the rest of the day");
        }
        snprintf(v->btn1, sizeof v->btn1, "Book now");
        break;

    case RS_BOOKED:
        v->theme = THEME_RED;
        snprintf(v->title, sizeof v->title, "Booked");
        snprintf(v->btn1, sizeof v->btn1, "Check in");
        break;

    case RS_IN_USE:
        v->theme = THEME_RED;
        snprintf(v->title, sizeof v->title, "In use");
        snprintf(v->btn2, sizeof v->btn2, "End early");
        break;

    case RS_SUSPECT:
        v->theme = THEME_AMBER;
        snprintf(v->title, sizeof v->title, "Booked, nobody here");
        snprintf(v->detail, sizeof v->detail, "No one has been here since %s", since);
        snprintf(v->btn1, sizeof v->btn1, "Check in");
        break;

    case RS_GRACE:
        v->theme = THEME_AMBER;
        fmt_hm(hm, sizeof hm, r->deadline_s);
        snprintf(v->title, sizeof v->title, "Free at %s", hm);
        snprintf(v->detail, sizeof v->detail, "No one has been here since %s. The booker has been told", since);
        snprintf(v->btn1, sizeof v->btn1, "Check in");
        break;

    case RS_HELD:
        v->theme = THEME_AMBER;
        fmt_hm(hm, sizeof hm, r->deadline_s);
        snprintf(v->title, sizeof v->title, "Held until %s", hm);
        snprintf(v->detail, sizeof v->detail, "The booker is on the way");
        snprintf(v->btn1, sizeof v->btn1, "Check in");
        break;

    case RS_RELEASED:
        v->theme = THEME_GREEN;
        snprintf(v->title, sizeof v->title, "Free now");
        fmt_hm(hm2, sizeof hm2, r->cfg.booking_end_s);
        snprintf(v->subtitle, sizeof v->subtitle, "Until %s", hm2);
        fmt_hm(hm, sizeof hm, r->released_at_s);
        snprintf(v->detail, sizeof v->detail, "The %s booking was cancelled at %s. Nobody came",
                 r->cfg.booking_name, hm);
        snprintf(v->btn1, sizeof v->btn1, "Book now");
        break;

    case RS_PICK:
        v->theme = THEME_GREEN;
        snprintf(v->title, sizeof v->title, "For how long?");
        v->subtitle[0] = '\0';
        v->show_options = true;
        v->option_sel   = r->option;
        for (uint8_t i = 0; i < ROOM_N_OPTIONS; i++)
        {
            option_label(r, i, t, v->options[i], sizeof v->options[i]);
        }
        snprintf(v->btn1, sizeof v->btn1, "Book");
        snprintf(v->btn2, sizeof v->btn2, "Next");
        break;

    case RS_UNDO:
    {
        v->theme = THEME_GREEN;
        fmt_hm(hm, sizeof hm, r->claim_end_s);
        snprintf(v->title, sizeof v->title, "Yours until %s", hm);
        snprintf(v->subtitle, sizeof v->subtitle, "%s", r->cfg.room_name);
        uint32_t left_ms = (r->ux_deadline_ms > r->now_ms) ? r->ux_deadline_ms - r->now_ms : 0u;
        v->show_countdown = true;
        snprintf(v->countdown, sizeof v->countdown, "%u", (unsigned)((left_ms + 999u) / 1000u));
        v->countdown_pct = (uint8_t)(r->cfg.undo_ms ? clamp_pct(left_ms * 100u / r->cfg.undo_ms) : 0u);
        snprintf(v->btn1, sizeof v->btn1, "Done");
        snprintf(v->btn2, sizeof v->btn2, "Undo");
        break;
    }

    case RS_CLAIMED:
        v->theme = THEME_GREEN;
        fmt_hm(hm, sizeof hm, r->claim_end_s);
        snprintf(v->title, sizeof v->title, "In use until %s", hm);
        snprintf(v->subtitle, sizeof v->subtitle, "Booked at this panel");
        snprintf(v->btn2, sizeof v->btn2, "End early");
        break;

    case RS_LATE_BOOKER:   /* the original booker turned up after the release */
    {
        v->theme = THEME_BLUE;
        fmt_hm(hm, sizeof hm, r->released_at_s);
        fmt_hm(hm2, sizeof hm2, r->claim_end_s);
        snprintf(v->title, sizeof v->title, "Booked until %s", hm2);
        snprintf(v->subtitle, sizeof v->subtitle,
                 "%s: your booking was cancelled at %s", r->cfg.booking_name, hm);
        snprintf(v->detail, sizeof v->detail, "Nobody checked in. Z.1.10 is free now");
        uint32_t left_ms = (r->ux_deadline_ms > r->now_ms) ? r->ux_deadline_ms - r->now_ms : 0u;
        v->show_countdown = true;
        snprintf(v->countdown, sizeof v->countdown, "%u", (unsigned)((left_ms + 999u) / 1000u));
        v->countdown_pct = (uint8_t)(r->cfg.late_info_ms ?
                                     clamp_pct(left_ms * 100u / r->cfg.late_info_ms) : 0u);
        snprintf(v->btn1, sizeof v->btn1, "OK");
        break;
    }

    default:
        break;
    }
}

room_leds_t room_leds(const room_t *r, uint32_t now_ms)
{
    room_leds_t l = { false, false, false };
    bool slow = ((now_ms / 500u) & 1u) != 0u;   /* 1 Hz   */
    bool fast = ((now_ms / 150u) & 1u) != 0u;   /* ~3 Hz  */
    switch (r->state)
    {
        case RS_BOOKED:   l.red = true; l.blue = true;            break; /* reserved      */
        case RS_IN_USE:   l.red = true;                           break; /* occupied      */
        case RS_SUSPECT:  l.red = true; l.green = true;           break; /* amber         */
        case RS_GRACE:
        case RS_HELD:     l.red = slow; l.green = slow;           break; /* amber pulse   */
        case RS_FREE:
        case RS_RELEASED: l.green = true;                         break; /* free          */
        case RS_PICK:
        case RS_UNDO:     l.green = fast;                         break; /* deciding      */
        case RS_CLAIMED:  l.green = true; l.blue = true;          break; /* yours         */
        case RS_LATE_BOOKER: l.blue = slow; l.red = !slow;           break; /* attention     */
        default: break;
    }
    if (r->item_pending && !in_session(r->state) && r->state != RS_PICK && r->state != RS_UNDO)
    {
        l.blue = ((now_ms / 250u) % 4u) == 0u;      /* short blue blink: item here */
    }
    return l;
}
