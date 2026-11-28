/******************************************************************************
 * door_ui.h - LVGL v9 door panel for the 800x480 display.
 * Pure rendering of a room_view_t, plus touch buttons that feed the same
 * inputs as the physical USER buttons.
 *****************************************************************************/
#ifndef DOOR_UI_H
#define DOOR_UI_H

#include "room_core.h"

/* Called from LVGL event handlers (same task as lv_timer_handler). */
typedef void (*door_ui_input_cb_t)(room_input_t in);
typedef void (*door_ui_option_cb_t)(uint8_t option);

void door_ui_create(door_ui_input_cb_t on_input, door_ui_option_cb_t on_option);
/* Update the widgets. Cheap when nothing changed. */
void door_ui_render(const room_view_t *v);

#endif /* DOOR_UI_H */
