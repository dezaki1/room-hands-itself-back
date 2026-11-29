/******************************************************************************
 * door_app.h - board glue for the PSOC Edge E84 (CM55).
 *
 * Build A, the door panel (on Infineon's "gfx-lvgl-demo"), two hooks in
 * proj_cm55/source/main.c:
 *   door_app_start()  instead of lv_demo_music()
 *   door_app_poll()   in the LVGL loop, before lv_timer_handler()
 *
 * Build B, on-board vision (on Infineon's "ml-aihub-deploy-vision"):
 *   DOOR_NO_UI=1, DOOR_USE_VISION=1, and door_app_task() runs as its own
 *   FreeRTOS task. The camera view with the NPU's person boxes is the screen,
 *   with the panel's status line drawn over it (door_vision.c).
 *****************************************************************************/
#ifndef DOOR_APP_H
#define DOOR_APP_H

#include <stdint.h>
#include <stdbool.h>

/* Set to 0 if the potentiometer (SAR ADC) init faults on the CM55. */
#ifndef DOOR_USE_POT
#define DOOR_USE_POT 1
#endif

/* 1 = read the real PDM microphone. 0 = level from UART (simulated). */
#ifndef DOOR_USE_MIC
#define DOOR_USE_MIC 0
#endif

/* 1 = build B: the person detector on the NPU feeds the room (door_vision.c) */
#ifndef DOOR_USE_VISION
#define DOOR_USE_VISION 0
#endif

/* 1 = no LVGL door panel (build B draws on the vision app's own screen) */
#ifndef DOOR_NO_UI
#define DOOR_NO_UI 0
#endif

void        door_app_start(void);
/* Returns the max ms the caller may sleep before calling again. */
uint32_t    door_app_poll(void);
/* FreeRTOS task body for build B: start, then poll forever. */
void        door_app_task(void *arg);

/* Vision results, from door_vision.c (real) or the console (simulated).
 * Safe to call from another task: only stores the values. */
void        door_app_vision(uint8_t persons, uint16_t change_pm, bool simulated);
bool        door_app_reference_ok(void);
/* One line with room, time and state for the vision overlay. */
const char *door_app_status_line(void);

#endif /* DOOR_APP_H */
