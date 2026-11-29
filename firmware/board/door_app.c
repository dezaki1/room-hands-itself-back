/******************************************************************************
 * door_app.c - board glue: buttons, LEDs, potentiometer, UART console,
 * (M2) microphone level, and the LVGL door panel. Runs in the CM55 LVGL task.
 *
 * Everything that decides lives in room_core.c. This file only turns hardware
 * into raw inputs and the core's outputs into LEDs, pixels and UART lines.
 *
 * UART console (Tera Term, COM4, 115200). Single keys act at once:
 *   1 / 2   press BTN1 / BTN2 (same as the Live Lab buttons)
 *   v / q   SIMULATED mic: people talking (level 70) / quiet room (level 15)
 *   m       SIMULATED raw motion pulse (PIR-like)
 *   d       SIMULATED raw door-contact pulse
 *   h       booking server: booker answered "still coming"
 *   b       booking server: booker checked in (app / badge)
 *   l       stream the mic level (calibration), again to stop
 *   p       SIMULATED person-detector output: toggle 1 person / nobody in view
 *   o       SIMULATED scene change: toggle "something left on the desk"
 *           (build B gets both from the camera and the NPU instead)
 *   s       print state      r  restart the demo      ?  help
 * Lines starting with '/' (finish with Enter):
 *   /snd N      raw mic level 0..100      /pot N   dial 0..1000
 *   /speed N    room seconds per real second (default 10)
 *   /margin N   voice threshold above the noise floor (default 12)
 * With the real mic (DOOR_USE_MIC=1) the SIMULATED level from v/q/snd is
 * combined with it (max of both) and every injection is printed as "sim".
 *****************************************************************************/
#include "door_app.h"
#if !DOOR_NO_UI
#include "door_ui.h"
#endif
#include "room_core.h"
#if DOOR_USE_MIC
#include "door_mic.h"
#endif

#include "cybsp.h"
#include "cy_pdl.h"
#include "FreeRTOS.h"
#include "task.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#define DEBOUNCE_MS     40u
#define SAMPLE_MS       100u    /* sound / dial sampling period      */
#define RENDER_MS       100u    /* UI refresh period                 */
#define HEARTBEAT_MS    5000u
#define SIM_TALK_LEVEL  70u
#define SIM_QUIET_LEVEL 15u
#define POT_VREF_MV     1800

static room_t   s_room;
#if DOOR_USE_MIC
#define SIM_IDLE_LEVEL  0u      /* real mic: no simulated sound by default */
#else
#define SIM_IDLE_LEVEL  SIM_QUIET_LEVEL
#endif
static uint8_t  s_sim_level = SIM_IDLE_LEVEL;
static bool     s_stream_mic;
static uint8_t  s_voice_margin = 12u;
static uint32_t s_last_sample, s_last_render, s_last_hb;
static char     s_line[48];
static uint8_t  s_line_len;
static bool     s_line_mode;
static uint32_t s_speed = 10u;
static int32_t  s_pot_permille = -1;
static uint32_t s_seed;                 /* check-in code seed, set at start */

/* vision results: written by the vision task (or the console), read here */
static volatile int16_t  s_vis_persons = -1;     /* -1 = no vision yet */
static volatile uint16_t s_vis_change;
static volatile bool     s_vis_ref_ok;
static int16_t           s_vis_last_persons = -1;
static char              s_status[2][64];
static volatile uint8_t  s_status_idx;

typedef struct
{
    GPIO_PRT_Type *port;
    uint32_t       pin;
    bool           pressed;
    uint32_t       changed_ms;
    room_input_t   input;
} button_t;

static button_t s_btn[2];

/* ------------------------------------------------------------ helpers */

static uint32_t now_ms(void)
{
    return (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
}

static void print_events(void)
{
    const char *e;
    while ((e = room_take_event(&s_room)) != NULL)
    {
        printf("%s\r\n", e);
    }
}

static void send_input(room_input_t in)
{
    room_input(&s_room, now_ms(), in);
    print_events();
    s_last_render = 0u;                    /* redraw now */
}

#if !DOOR_NO_UI
static void on_touch_input(room_input_t in) { send_input(in); }

static void on_touch_option(uint8_t option)
{
    room_dial(&s_room, now_ms(), (uint16_t)(option * 333u + 166u));
    s_last_render = 0u;
}
#endif

static void restart(void)
{
    room_cfg_t cfg;
    room_cfg_default(&cfg);
    cfg.speed        = s_speed;
    cfg.voice_margin = s_voice_margin;
    room_init(&s_room, &cfg, now_ms());
    room_seed(&s_room, s_seed ^ (now_ms() * 2654435761u));
    s_sim_level = SIM_IDLE_LEVEL;
    print_events();
}

static void print_state(void)
{
    room_view_t v;
    room_view(&s_room, &v);
    printf("{\"ev\":\"state\",\"room\":\"%s\",\"t\":\"%s\",\"state\":\"%s\",\"empty\":%u,"
           "\"sound\":%u,\"floor\":%ld,\"voice\":%s,\"pot\":%ld,\"speed\":%lu,\"mic\":%s}\r\n",
           v.room, v.clock, room_state_name(s_room.state), (unsigned)s_room.empty_pct,
           (unsigned)s_room.sound_level, (long)(s_room.noise_floor_q8 / 256),
           s_room.voice_now ? "true" : "false",
           (long)s_pot_permille, (unsigned long)s_speed, DOOR_USE_MIC ? "true" : "false");
}

static void print_help(void)
{
    printf("\r\n=== Z.1.09 door panel: 'the room that hands itself back' ===\r\n"
           " 1/2 = BTN1/BTN2 | v/q = SIMULATED mic talk/quiet | m = SIMULATED motion\r\n"
           " d = SIMULATED door | h = booker 'still coming' | b = booker checks in\r\n"
           " s = state | r = restart | l = stream mic level | /snd N | /pot N | /speed N | /margin N\r\n"
           " mic: %s\r\n\r\n",
           DOOR_USE_MIC ? "REAL PDM microphone (+ simulated level if injected)"
                        : "SIMULATED level only (v/q/snd)");
}

/* ------------------------------------------------------------ console */

static void run_line(const char *line)
{
    char cmd[16] = { 0 };
    long arg = 0;
    if (sscanf(line, "/%15s %ld", cmd, &arg) < 1) { return; }
    for (char *c = cmd; *c; c++) { *c = (char)tolower((unsigned char)*c); }

    if (strcmp(cmd, "snd") == 0)
    {
        s_sim_level = (uint8_t)(arg < 0 ? 0 : (arg > 100 ? 100 : arg));
        printf("{\"ev\":\"sim\",\"what\":\"sound\",\"level\":%u}\r\n", (unsigned)s_sim_level);
    }
    else if (strcmp(cmd, "pot") == 0)
    {
        room_dial(&s_room, now_ms(), (uint16_t)(arg < 0 ? 0 : (arg > 1000 ? 1000 : arg)));
    }
    else if (strcmp(cmd, "code") == 0 && arg >= 0 && arg <= 9999)
    {
        /* typed into the booking app by the booker, forwarded by the server */
        room_submit_code(&s_room, now_ms(), (int)arg);
        print_events();
    }
    else if (strcmp(cmd, "margin") == 0 && arg >= 2 && arg <= 60)
    {
        s_voice_margin          = (uint8_t)arg;
        s_room.cfg.voice_margin = s_voice_margin;
        printf("{\"ev\":\"cfg\",\"margin\":%u}\r\n", (unsigned)s_voice_margin);
    }
    else if (strcmp(cmd, "speed") == 0 && arg > 0 && arg <= 600)
    {
        s_speed = (uint32_t)arg;
        restart();
        printf("{\"ev\":\"sim\",\"what\":\"speed\",\"value\":%lu}\r\n", (unsigned long)s_speed);
    }
    else
    {
        printf("? unknown command '%s'\r\n", line);
    }
}

static void handle_char(char c)
{
    if (s_line_mode)
    {
        if (c == '\r' || c == '\n')
        {
            s_line[s_line_len] = '\0';
            printf("\r\n");
            run_line(s_line);
            s_line_mode = false;
            s_line_len  = 0u;
        }
        else if ((c == '\b' || c == 0x7F) && s_line_len > 0u)
        {
            s_line_len--;
            printf("\b \b");
        }
        else if (s_line_len < sizeof s_line - 1u && isprint((unsigned char)c))
        {
            s_line[s_line_len++] = c;
            printf("%c", c);
        }
        return;
    }

    switch (tolower((unsigned char)c))
    {
        case '/': s_line_mode = true; s_line_len = 0u; s_line[s_line_len++] = '/'; printf("/"); break;
        case '1': send_input(IN_BTN1); break;
        case '2': send_input(IN_BTN2); break;
        case 'm': printf("{\"ev\":\"sim\",\"what\":\"motion\"}\r\n"); send_input(IN_MOTION); break;
        case 'd': printf("{\"ev\":\"sim\",\"what\":\"door\"}\r\n");   send_input(IN_DOOR);   break;
        case 'h': send_input(IN_HOLD);   break;
        case 'b': send_input(IN_BOOKER); break;
        case 'v': s_sim_level = SIM_TALK_LEVEL;
                  printf("{\"ev\":\"sim\",\"what\":\"sound\",\"level\":%u}\r\n", SIM_TALK_LEVEL); break;
        case 'q': s_sim_level = SIM_IDLE_LEVEL;
                  printf("{\"ev\":\"sim\",\"what\":\"sound\",\"level\":%u}\r\n", SIM_IDLE_LEVEL); break;
        case 'l': s_stream_mic = !s_stream_mic; break;
        case 'p': door_app_vision(s_vis_persons > 0 ? 0u : 1u, s_vis_change, true); break;
        case 'o': door_app_vision(s_vis_persons > 0 ? (uint8_t)s_vis_persons : 0u,
                                  s_vis_change >= 40u ? 0u : 80u, true); break;
        case 's': print_state(); break;
        case 'r': restart(); break;
        case '?': print_help(); break;
        default:  break;
    }
}

static void poll_uart(void)
{
    for (int i = 0; i < 32; i++)
    {
        uint32_t ch = Cy_SCB_UART_Get(CYBSP_DEBUG_UART_HW);
        if (ch == CY_SCB_UART_RX_NO_DATA) { break; }
        handle_char((char)ch);
    }
}

/* ------------------------------------------------------------ buttons */

static void poll_buttons(uint32_t t)
{
    for (int i = 0; i < 2; i++)
    {
        button_t *b = &s_btn[i];
        bool down = (Cy_GPIO_Read(b->port, b->pin) == CYBSP_BTN_PRESSED);
        if (down != b->pressed && (t - b->changed_ms) >= DEBOUNCE_MS)
        {
            b->pressed    = down;
            b->changed_ms = t;
            if (down)                       /* act on press */
            {
                printf("{\"ev\":\"button\",\"btn\":%d}\r\n", i + 1);
                send_input(b->input);
            }
        }
    }
}

/* ------------------------------------------------------------ LEDs */

/* Start-up self-test: red, green, blue in turn, so Camera 1 shows that this
 * firmware (not the lab's demo) is running and every LED works. */
static void led_sweep(void)
{
    GPIO_PRT_Type *ports[3] = { CYBSP_USER_LED1_PORT, CYBSP_USER_LED2_PORT, CYBSP_USER_LED3_PORT };
    uint32_t       pins[3]  = { CYBSP_USER_LED1_PIN, CYBSP_USER_LED2_PIN, CYBSP_USER_LED3_PIN };
    for (int i = 0; i < 3; i++)
    {
        Cy_GPIO_Write(ports[i], pins[i], CYBSP_LED_STATE_ON);
        vTaskDelay(pdMS_TO_TICKS(300));
        Cy_GPIO_Write(ports[i], pins[i], CYBSP_LED_STATE_OFF);
    }
    printf("{\"ev\":\"selftest\",\"leds\":\"rgb\"}\r\n");
}

static void write_leds(uint32_t t)
{
    room_leds_t l = room_leds(&s_room, t);
    Cy_GPIO_Write(CYBSP_USER_LED1_PORT, CYBSP_USER_LED1_PIN, l.red   ? CYBSP_LED_STATE_ON : CYBSP_LED_STATE_OFF);
    Cy_GPIO_Write(CYBSP_USER_LED2_PORT, CYBSP_USER_LED2_PIN, l.green ? CYBSP_LED_STATE_ON : CYBSP_LED_STATE_OFF);
    Cy_GPIO_Write(CYBSP_USER_LED3_PORT, CYBSP_USER_LED3_PIN, l.blue  ? CYBSP_LED_STATE_ON : CYBSP_LED_STATE_OFF);
}

/* ------------------------------------------------------------ potentiometer */

#if DOOR_USE_POT
static bool s_pot_ok;

static void pot_init(void)
{
    printf("pot: init SAR ADC...\r\n");
    if (Cy_AutAnalog_Init(&autonomous_analog_init) == CY_AUTANALOG_SUCCESS)
    {
        Cy_AutAnalog_SetInterruptMask(CY_AUTANALOG_INT_SAR0_RESULT);
        Cy_AutAnalog_StartAutonomousControl();
        s_pot_ok = true;
        printf("pot: ok\r\n");
    }
    else
    {
        printf("pot: init failed, use BTN2 / '/pot N' instead\r\n");
    }
}

static void poll_pot(uint32_t t)
{
    if (!s_pot_ok) { return; }
    int32_t counts = Cy_AutAnalog_SAR_ReadResult(0U, CY_AUTANALOG_SAR_INPUT_GPIO, 0U);
    int16_t mv     = Cy_AutAnalog_SAR_CountsTo_mVolts(0U, false, 0U, CY_AUTANALOG_SAR_INPUT_GPIO,
                                                      0U, POT_VREF_MV, counts);
    int32_t pm     = (int32_t)mv * 1000 / POT_VREF_MV;
    if (pm < 0)    { pm = 0; }
    if (pm > 1000) { pm = 1000; }
    /* hysteresis so a noisy dial doesn't flicker between options */
    if (s_pot_permille < 0 || abs(pm - s_pot_permille) > 25)
    {
        s_pot_permille = pm;
        room_dial(&s_room, t, (uint16_t)pm);
    }
}
#endif

/* ------------------------------------------------------------ public */

void door_app_start(void)
{
    uint32_t t = now_ms();

    s_btn[0] = (button_t){ CYBSP_USER_BTN1_PORT, CYBSP_USER_BTN1_PIN, false, t, IN_BTN1 };
    s_btn[1] = (button_t){ CYBSP_USER_BTN2_PORT, CYBSP_USER_BTN2_PIN, false, t, IN_BTN2 };

#if DOOR_USE_POT
    pot_init();
#endif
#if DOOR_USE_MIC
    door_mic_init();
#endif

    led_sweep();
    /* seed for the check-in codes: boot timing plus (when present) dial noise.
     * Good enough for a door code, not a cryptographic secret. */
    s_seed = now_ms() * 2246822519u;
#if DOOR_USE_POT
    if (s_pot_ok) { s_seed ^= (uint32_t)Cy_AutAnalog_SAR_ReadResult(0U, CY_AUTANALOG_SAR_INPUT_GPIO, 0U) * 3266489917u; }
#endif
    print_help();
    restart();
#if !DOOR_NO_UI
    door_ui_create(on_touch_input, on_touch_option);
#endif
    s_last_render = 0u;
}

void door_app_task(void *arg)
{
    (void)arg;
    door_app_start();
    for (;;)
    {
        uint32_t wait = door_app_poll();
        vTaskDelay(pdMS_TO_TICKS(wait));
    }
}

void door_app_vision(uint8_t persons, uint16_t change_pm, bool simulated)
{
    if (simulated)
    {
        printf("{\"ev\":\"sim\",\"what\":\"vision\",\"persons\":%u,\"change_pm\":%u}\r\n",
               (unsigned)persons, (unsigned)change_pm);
    }
    s_vis_change  = change_pm;
    s_vis_persons = (int16_t)persons;
}

bool door_app_reference_ok(void) { return s_vis_ref_ok; }

const char *door_app_status_line(void) { return s_status[s_status_idx]; }

uint32_t door_app_poll(void)
{
    uint32_t t = now_ms();

    poll_uart();
    poll_buttons(t);

    if (t - s_last_sample >= SAMPLE_MS)
    {
        s_last_sample = t;
#if DOOR_USE_MIC
        uint8_t mic   = door_mic_level();
        uint8_t level = (mic > s_sim_level) ? mic : s_sim_level;
        if (s_stream_mic)
        {
            int32_t db = door_mic_last_dbfs_x10();
            printf("{\"ev\":\"mic\",\"level\":%u,\"dbfs_x10\":%ld,\"zcr\":%ld,\"floor\":%ld,\"voice\":%d}\r\n",
                   (unsigned)mic, (long)db, (long)door_mic_last_zcr_permille(),
                   (long)(s_room.noise_floor_q8 / 256), s_room.voice_now ? 1 : 0);
        }
#else
        uint8_t level = s_sim_level;
        if (s_stream_mic)
        {
            printf("{\"ev\":\"mic\",\"level\":%u,\"simulated\":true}\r\n", (unsigned)level);
        }
#endif
        room_sound(&s_room, t, level);
        int16_t persons = s_vis_persons;
        if (persons >= 0)
        {
            room_vision(&s_room, t, (uint8_t)persons, s_vis_change);
            if (persons != s_vis_last_persons)
            {
                printf("{\"ev\":\"vision\",\"persons\":%d,\"change_pm\":%u}\r\n",
                       (int)persons, (unsigned)s_vis_change);
                s_vis_last_persons = persons;
            }
            s_vis_ref_ok = room_vision_reference_ok(&s_room);
        }
#if DOOR_USE_POT
        poll_pot(t);
#endif
        room_tick(&s_room, t);
        print_events();
    }

    write_leds(t);

    if (s_last_render == 0u || t - s_last_render >= RENDER_MS)
    {
        s_last_render = t;
        room_view_t v;
        room_view(&s_room, &v);
#if !DOOR_NO_UI
        door_ui_render(&v);
#endif
        uint8_t next = (uint8_t)(s_status_idx ^ 1u);
        snprintf(s_status[next], sizeof s_status[next], "%s %s  %s%s", v.room, v.clock, v.title,
                 v.notice[0] ? "  | item left" : "");
        s_status_idx = next;
    }

    if (t - s_last_hb >= HEARTBEAT_MS)
    {
        s_last_hb = t;
        print_state();
    }
    return 20u;
}
