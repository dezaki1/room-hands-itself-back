/******************************************************************************
 * door_app.h - board glue for the PSOC Edge E84 (CM55 project of the
 * "gfx-lvgl-demo" code example). Two hooks in proj_cm55/source/main.c:
 *   door_app_start()  instead of lv_demo_music()
 *   door_app_poll()   in the LVGL loop, before lv_timer_handler()
 *****************************************************************************/
#ifndef DOOR_APP_H
#define DOOR_APP_H

#include <stdint.h>

/* Set to 0 if the potentiometer (SAR ADC) init faults on the CM55. */
#ifndef DOOR_USE_POT
#define DOOR_USE_POT 1
#endif

/* Set to 1 in M2 to read the real PDM microphone. 0 = level from UART. */
#ifndef DOOR_USE_MIC
#define DOOR_USE_MIC 0
#endif

void     door_app_start(void);
/* Returns the max ms the caller may sleep before calling again. */
uint32_t door_app_poll(void);

#endif /* DOOR_APP_H */
