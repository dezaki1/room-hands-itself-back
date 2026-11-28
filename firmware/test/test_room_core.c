/* Host unit tests for room_core. Run: sh firmware/test/run_tests.sh */
#include "room_core.h"
#include <stdio.h>
#include <string.h>

static int fails = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)
#define CHECK_STATE(r, s) do { checks++; if ((r)->state != (s)) { fails++; \
    printf("  FAIL %s:%d  state %s, expected %s\n", __FILE__, __LINE__, room_state_name((r)->state), room_state_name(s)); } } while (0)

static room_cfg_t cfg;
static uint32_t now;

/* advance real time in 100 ms steps, feeding a sound level */
static void run(room_t *r, uint32_t ms, uint8_t level)
{
    for (uint32_t i = 0; i < ms; i += 100) { now += 100; room_sound(r, now, level); room_tick(r, now); }
}
static void drain(room_t *r) { while (room_take_event(r)) {} }
static int has_event(room_t *r, const char *ev)
{
    const char *e; int found = 0; char key[48];
    snprintf(key, sizeof key, "\"ev\":\"%s\"", ev);
    while ((e = room_take_event(r)) != NULL) { if (strstr(e, key)) { found = 1; } }
    return found;
}
static room_t fresh(void) { room_t r; room_cfg_default(&cfg); now = 0; room_init(&r, &cfg, now); return r; }

static uint32_t until_state(room_t *r, room_state_t s, uint32_t max_ms)
{
    uint32_t start = now;
    while (r->state != s && now - start < max_ms) { run(r, 100, 15); }
    return now - start;
}

static void test_ghost_release(void)
{
    puts("ghost booking is released after suspect + grace");
    room_t r = fresh();
    CHECK_STATE(&r, RS_FREE);
    run(&r, 7000, 15);
    CHECK_STATE(&r, RS_BOOKED);
    CHECK(has_event(&r, "booking_start"));
    until_state(&r, RS_SUSPECT, 120000);
    CHECK_STATE(&r, RS_SUSPECT);
    CHECK(r.empty_pct >= 60);
    printf("  suspect at real %.1f s\n", now / 1000.0);
    until_state(&r, RS_GRACE, 120000);
    CHECK_STATE(&r, RS_GRACE);
    CHECK(has_event(&r, "grace"));
    printf("  grace at real %.1f s\n", now / 1000.0);
    uint32_t used = until_state(&r, RS_RELEASED, 120000);
    CHECK_STATE(&r, RS_RELEASED);
    CHECK(used >= 29000 && used <= 31000);
    CHECK(r.ghosts_released == 1);
    CHECK(r.booking_live == false);
    printf("  released at real %.1f s\n", now / 1000.0);
    room_view_t v; room_view(&r, &v);
    CHECK(strcmp(v.title, "Free now") == 0);
    CHECK(v.btn1[0] != 0);
}

static void test_voice_cancels_grace(void)
{
    puts("sustained voices during grace keep the booking");
    room_t r = fresh();
    until_state(&r, RS_GRACE, 200000);
    CHECK_STATE(&r, RS_GRACE);
    drain(&r);
    run(&r, 500, 70);                   /* a short bang is not a person */
    run(&r, 1000, 15);
    CHECK_STATE(&r, RS_GRACE);
    run(&r, 2500, 70);                  /* people talking */
    CHECK_STATE(&r, RS_IN_USE);
    CHECK(has_event(&r, "release_cancelled"));
    room_view_t v; room_view(&r, &v);
    CHECK(strstr(v.banner, "Someone's here") != NULL);
}

static void test_motion_cancels_suspect(void)
{
    puts("motion during 'looks empty' keeps the booking");
    room_t r = fresh();
    until_state(&r, RS_SUSPECT, 200000);
    room_input(&r, now, IN_MOTION);
    CHECK_STATE(&r, RS_IN_USE);
}

static void test_door_alone_is_weak(void)
{
    puts("a door event alone does not cancel the grace");
    room_t r = fresh();
    until_state(&r, RS_GRACE, 200000);
    room_input(&r, now, IN_DOOR);
    run(&r, 200, 15);
    CHECK_STATE(&r, RS_GRACE);
}

static void test_hold_once(void)
{
    puts("booker 'still coming' extends once, a second hold is refused");
    room_t r = fresh();
    until_state(&r, RS_GRACE, 200000);
    room_input(&r, now, IN_HOLD);
    CHECK_STATE(&r, RS_HELD);
    room_input(&r, now, IN_HOLD);
    CHECK_STATE(&r, RS_HELD);
    uint32_t used = until_state(&r, RS_RELEASED, 200000);
    CHECK_STATE(&r, RS_RELEASED);
    CHECK(used >= 59000 && used <= 61000);
}

static void test_claim_with_undo(void)
{
    puts("claim: pick duration, undo, claim again, commit after 10 s");
    room_t r = fresh();
    until_state(&r, RS_RELEASED, 300000);
    drain(&r);
    room_input(&r, now, IN_BTN1);
    CHECK_STATE(&r, RS_PICK);
    CHECK(r.option == 1);
    room_input(&r, now, IN_BTN2);
    CHECK(r.option == 2);
    room_dial(&r, now, 0);
    CHECK(r.option == 0);
    room_dial(&r, now, 500);
    CHECK(r.option == 1);
    room_input(&r, now, IN_BTN1);
    CHECK_STATE(&r, RS_UNDO);
    run(&r, 3000, 15);
    room_input(&r, now, IN_BTN2);
    CHECK_STATE(&r, RS_RELEASED);
    CHECK(has_event(&r, "claim_undone"));
    room_input(&r, now, IN_BTN1);
    room_input(&r, now, IN_BTN1);
    CHECK_STATE(&r, RS_UNDO);
    run(&r, 9800, 15);
    CHECK_STATE(&r, RS_UNDO);
    run(&r, 400, 15);
    CHECK_STATE(&r, RS_CLAIMED);
    CHECK(has_event(&r, "claimed"));
    uint32_t left = r.claim_end_s - room_now_s(&r);
    CHECK(left <= 3600 && left > 3400);
}

static void test_pick_timeout(void)
{
    puts("no input in the picker returns to the safe state");
    room_t r = fresh();
    until_state(&r, RS_RELEASED, 300000);
    room_input(&r, now, IN_BTN1);
    run(&r, 16000, 15);
    CHECK_STATE(&r, RS_RELEASED);
}

static void claim_now(room_t *r)
{
    room_input(r, now, IN_BTN1);
    room_input(r, now, IN_BTN1);
    room_input(r, now, IN_BTN1);
}

static void test_conflict_resume_after(void)
{
    puts("booker arrives after a claim: current user keeps it, booking resumes after");
    room_t r = fresh();
    until_state(&r, RS_RELEASED, 300000);
    claim_now(&r);
    CHECK_STATE(&r, RS_CLAIMED);
    drain(&r);
    room_input(&r, now, IN_BOOKER);
    CHECK_STATE(&r, RS_CONFLICT);
    CHECK(has_event(&r, "conflict"));
    room_view_t v; room_view(&r, &v);
    CHECK(strstr(v.detail, "Fair rule") != NULL);
    room_input(&r, now, IN_BTN1);
    CHECK_STATE(&r, RS_CLAIMED);
    CHECK(r.booker_here);
    uint32_t left_real_ms = (r.claim_end_s - room_now_s(&r)) * 100u + 500u;
    run(&r, left_real_ms, 15);
    CHECK_STATE(&r, RS_IN_USE);
    CHECK(has_event(&r, "booking_resumed"));
}

static void test_conflict_timeout_default(void)
{
    puts("conflict with no answer applies the default rule");
    room_t r = fresh();
    until_state(&r, RS_RELEASED, 300000);
    claim_now(&r);
    room_input(&r, now, IN_BOOKER);
    run(&r, 21000, 15);
    CHECK_STATE(&r, RS_CLAIMED);
}

static void test_booker_before_claim_restores(void)
{
    puts("booker arriving before anyone claims gets the booking back");
    room_t r = fresh();
    until_state(&r, RS_RELEASED, 300000);
    room_input(&r, now, IN_BOOKER);
    CHECK_STATE(&r, RS_IN_USE);
    CHECK(r.booking_live);
}

static void test_checkin_button_keeps_room(void)
{
    puts("button check-in keeps the room in use for a while");
    room_t r = fresh();
    run(&r, 7000, 15);
    room_input(&r, now, IN_BTN1);
    CHECK_STATE(&r, RS_IN_USE);
    run(&r, 20000, 15);
    CHECK_STATE(&r, RS_IN_USE);
}

static void test_leave_early(void)
{
    puts("walk-in leaves early: room goes back to free-to-use");
    room_t r = fresh();
    until_state(&r, RS_RELEASED, 300000);
    claim_now(&r);
    room_input(&r, now, IN_BTN2);
    CHECK_STATE(&r, RS_RELEASED);
}

static void test_stationary_noise_is_not_people(void)
{
    puts("a constant loud fan stops counting as voices after a minute");
    room_t r = fresh();
    run(&r, 3000, 15);
    run(&r, 120000, 60);
    CHECK(r.voice_now == false);
}

static void test_booking_end_frees(void)
{
    puts("booking end frees the room");
    room_t r = fresh();
    run(&r, 7000, 15);
    room_input(&r, now, IN_BTN1);
    for (int i = 0; i < 1000 && r.state != RS_FREE; i++) { room_input(&r, now, IN_MOTION); run(&r, 1000, 15); }
    CHECK_STATE(&r, RS_FREE);
    CHECK(room_now_s(&r) >= cfg.booking_end_s);
}

static void test_leds(void)
{
    puts("LED patterns");
    room_t r = fresh();
    run(&r, 7000, 15);
    room_leds_t l = room_leds(&r, now);
    CHECK(l.red && l.blue && !l.green);
    until_state(&r, RS_SUSPECT, 200000);
    l = room_leds(&r, now);
    CHECK(l.red && l.green);
}

static void test_views_fit(void)
{
    puts("every state renders non-empty title");
    room_t r = fresh();
    for (int s = 0; s < RS_COUNT; s++)
    {
        r.state = (room_state_t)s;
        room_view_t v; room_view(&r, &v);
        CHECK(v.title[0] != 0);
    }
}

int main(void)
{
    test_ghost_release();
    test_voice_cancels_grace();
    test_motion_cancels_suspect();
    test_door_alone_is_weak();
    test_hold_once();
    test_claim_with_undo();
    test_pick_timeout();
    test_conflict_resume_after();
    test_conflict_timeout_default();
    test_booker_before_claim_restores();
    test_checkin_button_keeps_room();
    test_leave_early();
    test_stationary_noise_is_not_people();
    test_booking_end_frees();
    test_leds();
    test_views_fit();
    printf("\n%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
