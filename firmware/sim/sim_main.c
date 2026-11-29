/******************************************************************************
 * sim_main.c - host simulator: runs the real room_core + door_ui on LVGL with
 * an in-memory 800x480 display and writes screenshots (BMP) of each step of
 * the demo flow. Used to check the UI before spending board time, and for the
 * slides. Build: python firmware/sim/build_sim.py
 *****************************************************************************/
#include "lvgl.h"
#include "room_core.h"
#include "door_ui.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define W 800
#define H 480

static uint32_t sim_ms;
static uint32_t fb[W * H];
static room_t room;
static const char *outdir = "shots";

static uint32_t tick_cb(void) { return sim_ms; }

static void flush_cb(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
    (void)a; (void)px;
    lv_display_flush_ready(d);
}

static void on_input(room_input_t in) { room_input(&room, sim_ms, in); }
static void on_option(uint8_t i) { room_dial(&room, sim_ms, (uint16_t)(i * 333u + 166u)); }

static void save_bmp(const char *name)
{
    char path[256];
    snprintf(path, sizeof path, "%s/%s.bmp", outdir, name);
    FILE *f = fopen(path, "wb");
    if (!f) { printf("cannot write %s\n", path); return; }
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
}

static void frame(void)
{
    room_view_t v;
    room_view(&room, &v);
    door_ui_render(&v);
    lv_obj_invalidate(lv_screen_active());
    lv_refr_now(NULL);
}

/* advance the demo by ms of real time; level = simulated mic level */
static void run(uint32_t ms, uint8_t level)
{
    for (uint32_t i = 0; i < ms; i += 100)
    {
        sim_ms += 100;
        room_sound(&room, sim_ms, level);
        room_tick(&room, sim_ms);
        const char *e;
        while ((e = room_take_event(&room)) != NULL) { printf("  %6.1fs  %s\n", sim_ms / 1000.0, e); }
    }
    lv_timer_handler();
}

static void until(room_state_t s)
{
    for (int i = 0; i < 3000 && room.state != s; i++) { run(100, 15); }
}

static void shot(const char *name)
{
    frame();
    room_leds_t l = room_leds(&room, sim_ms);
    printf("[shot] %-14s state=%-9s leds R%d G%d B%d\n", name, room_state_name(room.state), l.red, l.green, l.blue);
    save_bmp(name);
}

int main(int argc, char **argv)
{
    if (argc > 1) { outdir = argv[1]; }
    lv_init();
    lv_tick_set_cb(tick_cb);
    lv_display_t *d = lv_display_create(W, H);
    lv_display_set_color_format(d, LV_COLOR_FORMAT_XRGB8888);
    lv_display_set_buffers(d, fb, NULL, sizeof fb, LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(d, flush_cb);

    room_cfg_t cfg;
    room_cfg_default(&cfg);
    room_init(&room, &cfg, sim_ms);
    door_ui_create(on_input, on_option);

    run(8000, 15);                      shot("01_booked");
    until(RS_SUSPECT); run(2000, 15);   shot("02_suspect");
    until(RS_GRACE);   run(6000, 15);   shot("03_grace");

    /* edge case A: a quiet person speaks up during the grace */
    room_t saved = room; uint32_t saved_ms = sim_ms;
    run(2500, 70);                      shot("04_someone_here");
    room = saved; sim_ms = saved_ms;

    until(RS_RELEASED); run(1000, 15);  shot("05_released");
    room_input(&room, sim_ms, IN_BTN1); run(300, 15);  shot("06_pick");
    room_dial(&room, sim_ms, 900);      run(300, 15);  shot("07_pick_dial");
    room_input(&room, sim_ms, IN_BTN1); run(2000, 15); shot("08_undo");
    room_input(&room, sim_ms, IN_BTN2); run(300, 15);  shot("09_undone");
    room_input(&room, sim_ms, IN_BTN1); room_input(&room, sim_ms, IN_BTN1);
    run(10500, 15);                     shot("10_claimed");
    room_input(&room, sim_ms, IN_BOOKER); run(2000, 15); shot("11_late_booker");
    room_input(&room, sim_ms, IN_BTN1); run(500, 15);   shot("12_back_to_walkin");

    /* forgotten item: the walk-in leaves, the camera still sees a change */
    room_input(&room, sim_ms, IN_BTN2); run(500, 15);
    for (int i = 0; i < 40; i++) { sim_ms += 100; room_vision(&room, sim_ms, 0, 80); room_tick(&room, sim_ms); }
    run(5500, 15);                      shot("13_item_left");
    return 0;
}
