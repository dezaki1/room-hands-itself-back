/******************************************************************************
 * video_main.c - scripted demo run of the real firmware logic + UI on the
 * laptop (room_core.c + door_ui.c on LVGL 9.5), dumping frames for a video.
 * Output: <dir>/f00000.bmp ... and <dir>/frames.csv (led r,g,b + caption).
 * Build + encode: python firmware/sim/build_video.py
 *****************************************************************************/
#include "lvgl.h"
#include "room_core.h"
#include "door_ui.h"

#include <stdio.h>
#include <string.h>

#define W 800
#define H 480

static uint32_t sim_ms;
static uint32_t fb[W * H];
static room_t room;
static room_cfg_t cfg;
static const char *outdir = "frames";
static FILE *csv;
static int frame_no;
static const char *caption = "";

static uint32_t tick_cb(void) { return sim_ms; }
static void flush_cb(lv_display_t *d, const lv_area_t *a, uint8_t *px) { (void)a; (void)px; lv_display_flush_ready(d); }
static void on_input(room_input_t in) { room_input(&room, sim_ms, in); }
static void on_option(uint8_t i) { room_dial(&room, sim_ms, (uint16_t)(i * 333u + 166u)); }

static void save_frame(void)
{
    room_view_t v;
    room_view(&room, &v);
    door_ui_render(&v);
    lv_obj_invalidate(lv_screen_active());
    lv_refr_now(NULL);

    char path[256];
    snprintf(path, sizeof path, "%s/f%05d.bmp", outdir, frame_no);
    FILE *f = fopen(path, "wb");
    if (!f) { return; }
    uint32_t row = W * 3, size = 54 + row * H;
    uint8_t hdr[54] = { 'B', 'M' };
    memcpy(hdr + 2, &size, 4);
    hdr[10] = 54; hdr[14] = 40;
    int32_t w = W, h = H;
    memcpy(hdr + 18, &w, 4); memcpy(hdr + 22, &h, 4);
    hdr[26] = 1; hdr[28] = 24;
    fwrite(hdr, 1, 54, f);
    for (int y = H - 1; y >= 0; y--)
    {
        for (int x = 0; x < W; x++)
        {
            uint32_t p = fb[y * W + x];
            uint8_t bgr[3] = { (uint8_t)(p & 0xFF), (uint8_t)((p >> 8) & 0xFF), (uint8_t)((p >> 16) & 0xFF) };
            fwrite(bgr, 1, 3, f);
        }
    }
    fclose(f);
    room_leds_t l = room_leds(&room, sim_ms);
    fprintf(csv, "%d,%d,%d,%d,%s\n", frame_no, l.red, l.green, l.blue, caption);
    frame_no++;
}

/* advance real (board) time by ms, saving a frame every `every` ms.
 * level = microphone level; persons/change = camera detector output (-1 = off) */
static int g_persons = -1, g_change = 0;
static void run(uint32_t ms, uint32_t every, uint8_t level)
{
    uint32_t since = 0;
    for (uint32_t i = 0; i < ms; i += 100)
    {
        sim_ms += 100;
        room_sound(&room, sim_ms, level);
        if (g_persons >= 0) { room_vision(&room, sim_ms, (uint8_t)g_persons, (uint16_t)g_change); }
        room_tick(&room, sim_ms);
        while (room_take_event(&room) != NULL) {}
        lv_timer_handler();
        since += 100;
        if (since >= every) { since = 0; save_frame(); }
    }
}

static void until(room_state_t s, uint32_t every)
{
    for (int i = 0; i < 4000 && room.state != s; i++) { run(100, every, 15); }
}

static void restart(uint32_t speed)
{
    cfg.speed = speed;
    room_init(&room, &cfg, sim_ms);
    room_seed(&room, 0xBEEFu);
    g_persons = 0; g_change = 0;
}

int main(int argc, char **argv)
{
    if (argc > 1) { outdir = argv[1]; }
    char p[256];
    snprintf(p, sizeof p, "%s/frames.csv", outdir);
    csv = fopen(p, "w");
    if (!csv) { printf("cannot write %s\n", p); return 1; }

    lv_init();
    lv_tick_set_cb(tick_cb);
    lv_display_t *d = lv_display_create(W, H);
    lv_display_set_color_format(d, LV_COLOR_FORMAT_XRGB8888);
    lv_display_set_buffers(d, fb, NULL, sizeof fb, LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(d, flush_cb);
    room_cfg_default(&cfg);
    restart(10);
    door_ui_create(on_input, on_option);

    const uint32_t SLOW = 1000, FAST = 250;   /* frame every n ms of board time */

    caption = "13:59 - Room Z.1.09. The tutoring group booked it for 14:00-16:00";
    run(9000, FAST, 15);
    caption = "Nobody comes. The board fuses camera (NPU person detector), mic, motion and door";
    until(RS_SUSPECT, SLOW);
    run(3000, FAST, 15);
    caption = "Still nobody: the booker is told and gets a 5-minute grace";
    until(RS_GRACE, SLOW);
    run(3000, FAST, 15);
    caption = "Checking in from the app needs the code shown on this door. A wrong code is rejected";
    room_submit_code(&room, sim_ms, (room_checkin_code(&room) + 1) % 10000);
    run(4000, FAST, 15);
    caption = "Grace over and nobody came: the booking is cancelled for good";
    until(RS_RELEASED, SLOW);
    run(4000, FAST, 15);

    caption = "Lena walks up: one button to book";
    room_input(&room, sim_ms, IN_BTN1); run(2500, FAST, 15);
    caption = "She turns the dial to 1 hour and confirms";
    room_dial(&room, sim_ms, 500); run(1500, FAST, 15);
    room_input(&room, sim_ms, IN_BTN1); run(2500, FAST, 15);
    caption = "Wrong button? 10 seconds to undo";
    room_input(&room, sim_ms, IN_BTN2); run(2500, FAST, 15);
    caption = "She books again";
    room_input(&room, sim_ms, IN_BTN1); run(1000, FAST, 15);
    room_input(&room, sim_ms, IN_BTN1); run(1000, FAST, 15);
    room_input(&room, sim_ms, IN_BTN1); run(3000, FAST, 15);
    caption = "Lena is studying. The detector sees her, so nothing is flagged";
    g_persons = 1; run(4000, FAST, 15);

    caption = "14:14 - the tutor arrives too late: their booking stays cancelled";
    room_input(&room, sim_ms, IN_BOOKER); run(6000, FAST, 15);
    room_input(&room, sim_ms, IN_BTN1); run(2000, FAST, 15);

    caption = "Lena leaves early. A bottle stays on the desk while nobody is in view";
    room_input(&room, sim_ms, IN_BTN2); g_persons = 0; g_change = 80; run(6000, FAST, 15);
    caption = "Item left behind: the last user is told. The room stays Free";
    run(5000, FAST, 15);
    caption = "Someone takes it: the notice clears by itself";
    g_change = 0; run(4000, FAST, 15);

    caption = "Another booking. Someone reads silently in the room...";
    restart(30); g_persons = 0;
    until(RS_GRACE, SLOW);
    run(2000, FAST, 15);
    caption = "...the NPU person detector sees them: the booking is kept, no sound needed";
    g_persons = 1; run(6000, FAST, 15);

    fclose(csv);
    printf("%d frames\n", frame_no);
    return 0;
}
