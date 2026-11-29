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

static void test_late_booker_after_claim(void)
{
    puts("booker too late after a claim: booking stays cancelled, walk-in keeps the room");
    room_t r = fresh();
    until_state(&r, RS_RELEASED, 300000);
    claim_now(&r);
    CHECK_STATE(&r, RS_CLAIMED);
    uint32_t end_before = r.claim_end_s;
    drain(&r);
    room_input(&r, now, IN_BOOKER);
    CHECK_STATE(&r, RS_LATE_BOOKER);
    CHECK(has_event(&r, "late_booker"));
    room_view_t v; room_view(&r, &v);
    CHECK(strstr(v.subtitle, "cancelled") != NULL);
    CHECK(v.btn2[0] == '\0');                         /* no way to take the room back */
    room_input(&r, now, IN_BTN1);                     /* OK */
    CHECK_STATE(&r, RS_CLAIMED);
    CHECK(r.claim_end_s == end_before);
    CHECK(!r.booking_live);
    uint32_t left_real_ms = (r.claim_end_s - room_now_s(&r)) * 100u + 500u;
    run(&r, left_real_ms, 15);
    CHECK_STATE(&r, RS_FREE);                          /* the old booking never comes back */
    run(&r, 10000, 15);
    CHECK_STATE(&r, RS_FREE);
}

static void test_late_booker_info_times_out(void)
{
    puts("late-booker info goes back to the walk-in's screen by itself");
    room_t r = fresh();
    until_state(&r, RS_RELEASED, 300000);
    claim_now(&r);
    room_input(&r, now, IN_BOOKER);
    run(&r, 16000, 15);
    CHECK_STATE(&r, RS_CLAIMED);
}

static void test_late_booker_before_claim_must_rebook(void)
{
    puts("booker too late but nobody claimed: no restore, they book again like anyone");
    room_t r = fresh();
    until_state(&r, RS_RELEASED, 300000);
    drain(&r);
    room_input(&r, now, IN_BOOKER);
    CHECK_STATE(&r, RS_RELEASED);
    CHECK(!r.booking_live);
    CHECK(has_event(&r, "late_booker"));
    room_view_t v; room_view(&r, &v);
    CHECK(strstr(v.banner, "cancelled") != NULL);
    claim_now(&r);                                    /* the booker books it again at the panel */
    CHECK_STATE(&r, RS_CLAIMED);
}

static void test_booker_within_grace_keeps_booking(void)
{
    puts("booker arriving during the grace or the hold keeps the booking");
    room_t r = fresh();
    until_state(&r, RS_GRACE, 300000);
    room_input(&r, now, IN_HOLD);
    run(&r, 30000, 15);
    CHECK_STATE(&r, RS_HELD);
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
    puts("walk-in leaves early: room is free again");
    room_t r = fresh();
    until_state(&r, RS_RELEASED, 300000);
    claim_now(&r);
    room_input(&r, now, IN_BTN2);
    CHECK_STATE(&r, RS_FREE);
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

/* ---- realistic level patterns (what the PDM mic produces every 100 ms) ---- */
static uint32_t rng = 12345u;
static int noise(int amp) { rng = rng * 1103515245u + 12345u; return (int)((rng >> 16) % (2u * amp + 1u)) - amp; }

static void feed(room_t *r, int level)
{
    if (level < 0) level = 0;
    if (level > 100) level = 100;
    now += 100; room_sound(r, now, (uint8_t)level); room_tick(r, now);
}

/* speech: syllables 200-400 ms at 55-75, pauses 100-300 ms back near the floor */
static void speech(room_t *r, uint32_t ms, int floor)
{
    uint32_t end = now + ms;
    while (now < end)
    {
        int syl = 2 + (noise(1) + 1);            /* 1..3 samples loud */
        for (int i = 0; i <= syl && now < end; i++) feed(r, 65 + noise(10));
        int gap = 1 + (noise(1) + 1);            /* 1..3 samples quiet */
        for (int i = 0; i < gap && now < end; i++) feed(r, floor + noise(3));
    }
}

static void test_speech_pattern_detected(void)
{
    puts("realistic speech (syllables + pauses) is detected within 3 s");
    room_t r = fresh();
    for (int i = 0; i < 100; i++) feed(&r, 28 + noise(3));   /* lab ambient ~ -60 dBFS */
    uint32_t t0 = now;
    speech(&r, 5000, 28);
    CHECK(r.voice_now || r.last_voice_s > cfg.clock_start_s);
    CHECK(r.state == RS_IN_USE || r.state == RS_FREE);
    room_t r2 = fresh();
    for (int i = 0; i < 100; i++) feed(&r2, 28 + noise(3));
    t0 = now;
    while (!r2.voice_now && now - t0 < 5000) speech(&r2, 100, 28);
    printf("  voice detected after %.1f s of speech\n", (now - t0) / 1000.0);
    CHECK(r2.voice_now && now - t0 <= 3000);
}

static void test_slam_and_typing_not_voice(void)
{
    puts("a door slam or keyboard clicks are not voices");
    room_t r = fresh();
    for (int i = 0; i < 50; i++) feed(&r, 28 + noise(3));
    feed(&r, 95);                                            /* slam */
    for (int i = 0; i < 30; i++) feed(&r, 28 + noise(3));
    CHECK(!r.voice_now);
    for (int k = 0; k < 20; k++)                              /* typing: click every 0.8 s */
    {
        feed(&r, 60);
        for (int i = 0; i < 7; i++) feed(&r, 28 + noise(3));
    }
    CHECK(!r.voice_now);
}

static void test_floor_follows_quiet_room(void)
{
    puts("noise floor adapts to a louder quiet room (e.g. ventilation at 40)");
    room_t r = fresh();
    for (int i = 0; i < 600; i++) feed(&r, 40 + noise(2));
    CHECK(r.noise_floor_q8 / 256 >= 35);
    CHECK(!r.voice_now);
    room_t r2 = fresh();
    for (int i = 0; i < 600; i++) feed(&r2, 40 + noise(2));
    uint32_t t0 = now;
    while (!r2.voice_now && now - t0 < 5000) speech(&r2, 100, 40);
    CHECK(r2.voice_now);
}

/* ---- on-board vision: person detector (NPU) + scene change ---- */
static void vis(room_t *r, uint32_t ms, uint8_t persons, uint16_t change_pm)
{
    for (uint32_t i = 0; i < ms; i += 100) { now += 100; room_sound(r, now, 15); room_vision(r, now, persons, change_pm); room_tick(r, now); }
}

static void test_camera_sees_quiet_reader(void)
{
    puts("NPU sees a silent reader: no release even with no sound at all");
    room_t r = fresh();
    vis(&r, 7000, 1, 0);                          /* one person in view, silent */
    CHECK_STATE(&r, RS_IN_USE);                   /* auto check-in by camera */
    vis(&r, 120000, 1, 0);                        /* 20 room minutes of silence */
    CHECK_STATE(&r, RS_IN_USE);
    CHECK(r.empty_pct < 60);
}

static void test_camera_empty_still_releases(void)
{
    puts("camera on and nobody in view: ghost booking still released");
    room_t r = fresh();
    vis(&r, 7000, 0, 0);
    uint32_t t0 = now;
    while (r.state != RS_RELEASED && now - t0 < 300000) vis(&r, 100, 0, 0);
    CHECK_STATE(&r, RS_RELEASED);
}

static void test_item_left_after_walkin(void)
{
    puts("walk-in leaves a bag: item flagged, owner told, room state unchanged");
    room_t r = fresh();
    until_state(&r, RS_RELEASED, 300000);
    claim_now(&r);
    CHECK_STATE(&r, RS_CLAIMED);
    vis(&r, 3000, 1, 0);                           /* Lena studying */
    vis(&r, 2000, 1, 80);                          /* bag on the chair while she's there: nothing */
    CHECK(!r.item_pending);
    drain(&r);
    room_input(&r, now, IN_BTN2);                  /* Lena ends early and leaves */
    CHECK_STATE(&r, RS_FREE);
    vis(&r, 2000, 0, 80);                          /* nobody in view, scene still changed */
    CHECK(!r.item_pending);                        /* not yet: needs 3 s */
    vis(&r, 1500, 0, 80);
    CHECK(r.item_pending);
    CHECK(strcmp(r.item_owner, "Walk-in booking") == 0);
    CHECK(has_event(&r, "item_left"));
    CHECK_STATE(&r, RS_FREE);                      /* a bag is not an occupant */
    room_view_t v; room_view(&r, &v);
    CHECK(strstr(v.notice, "Item left behind") != NULL);
    CHECK(strcmp(v.title, "Free") == 0);
    vis(&r, 2000, 1, 80);                          /* someone comes in... */
    vis(&r, 2500, 0, 5);                           /* ...and the bag is gone */
    CHECK(!r.item_pending);
    CHECK(has_event(&r, "item_collected"));
}

static void test_item_does_not_block_release(void)
{
    puts("an item in a booked room does not keep the booking alive");
    room_t r = fresh();
    vis(&r, 5000, 0, 90);                          /* something there from before */
    CHECK(r.item_pending);
    uint32_t t0 = now;
    while (r.state != RS_RELEASED && now - t0 < 300000) vis(&r, 100, 0, 90);
    CHECK_STATE(&r, RS_RELEASED);
    CHECK(r.item_pending);
}

static void test_item_escalates(void)
{
    puts("unclaimed item escalates to the porters' lodge after an hour");
    room_t r = fresh();
    vis(&r, 5000, 0, 90);
    CHECK(r.item_pending);
    drain(&r);
    vis(&r, 365000, 0, 90);                        /* > 60 room minutes */
    CHECK(r.item_escalated);
    CHECK(has_event(&r, "item_unclaimed"));
}

static void test_reference_rules(void)
{
    puts("empty-room reference only refreshes when the room is settled and clean");
    room_t r = fresh();
    vis(&r, 12000, 0, 0);
    CHECK(room_vision_reference_ok(&r));
    vis(&r, 1000, 1, 0);
    CHECK(!room_vision_reference_ok(&r));          /* someone in view */
}

/* ---- check-in code on the door ---- */
static void test_checkin_code(void)
{
    puts("check-in code: shown while booked, rotates, right code checks in, wrong one is rejected");
    room_t r = fresh();
    room_seed(&r, 0xC0FFEEu);
    CHECK(room_checkin_code(&r) < 0);                 /* FREE: no code */
    run(&r, 7000, 15);
    CHECK_STATE(&r, RS_BOOKED);
    int c1 = room_checkin_code(&r);
    CHECK(c1 >= 0 && c1 <= 9999);
    room_view_t v; room_view(&r, &v);
    CHECK(v.show_code && strlen(v.code) == 4);
    run(&r, 30000, 15);
    int c2 = room_checkin_code(&r);
    CHECK(c2 != c1);                                  /* rotated (new 30 s slot) */
    drain(&r);
    room_submit_code(&r, now, (c2 + 1) % 10000);      /* wrong */
    CHECK(r.state == RS_BOOKED || r.state == RS_SUSPECT);
    CHECK(has_event(&r, "checkin_rejected"));
    room_submit_code(&r, now, c1);                    /* previous code still valid */
    CHECK_STATE(&r, RS_IN_USE);
    room_view(&r, &v);
    CHECK(!v.show_code);                              /* nothing to show once in use */
}

static void test_old_code_expires(void)
{
    puts("a code read more than a minute ago no longer works");
    room_t r = fresh();
    room_seed(&r, 42u);
    run(&r, 7000, 15);
    int old = room_checkin_code(&r);
    run(&r, 61000, 15);
    if (room_checkin_code(&r) != old && r.state != RS_IN_USE)
    {
        room_submit_code(&r, now, old);
        CHECK(r.state != RS_IN_USE);
    }
}

static void test_code_after_release_is_late(void)
{
    puts("a code typed after the release does not bring the booking back");
    room_t r = fresh();
    room_seed(&r, 7u);
    until_state(&r, RS_RELEASED, 300000);
    room_submit_code(&r, now, 1234);
    CHECK_STATE(&r, RS_RELEASED);
    CHECK(!r.booking_live);
}

int main(void)
{
    test_checkin_code();
    test_old_code_expires();
    test_code_after_release_is_late();
    test_camera_sees_quiet_reader();
    test_camera_empty_still_releases();
    test_item_left_after_walkin();
    test_item_does_not_block_release();
    test_item_escalates();
    test_reference_rules();
    test_speech_pattern_detected();
    test_slam_and_typing_not_voice();
    test_floor_follows_quiet_room();
    test_ghost_release();
    test_voice_cancels_grace();
    test_motion_cancels_suspect();
    test_door_alone_is_weak();
    test_hold_once();
    test_claim_with_undo();
    test_pick_timeout();
    test_late_booker_after_claim();
    test_late_booker_info_times_out();
    test_late_booker_before_claim_must_rebook();
    test_booker_within_grace_keeps_booking();
    test_checkin_button_keeps_room();
    test_leave_early();
    test_stationary_noise_is_not_people();
    test_booking_end_frees();
    test_leds();
    test_views_fit();
    printf("\n%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
