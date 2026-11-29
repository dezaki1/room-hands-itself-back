/******************************************************************************
 * door_vision.h - on-board AI adapter for Infineon's "ML AI Hub deploy
 * vision" app: a person-segmentation model running on the Ethos-U55 NPU,
 * fed by the USB camera.
 *
 * Three hooks in that app's proj_cm55/source/lcd_task.c (added by
 * tools/install_vision.py):
 *   draw_rectangle()     -> door_vision_box()       one call per detected person
 *   draw(), after the YUYV->BGR blit -> door_vision_frame(yuyv, 320, 240)
 *   display_model_name() -> door_vision_overlay()   panel status line on screen
 *
 * Per frame it hands room_core two numbers: how many people the NPU saw, and
 * how much of the view differs from the last empty-room reference. Pixels are
 * reduced to a 16 x 12 grid of brightness means in place and never stored.
 *****************************************************************************/
#ifndef DOOR_VISION_H
#define DOOR_VISION_H

#include <stdint.h>

void door_vision_box(void);
void door_vision_frame(const uint8_t *yuyv, int width, int height);
void door_vision_overlay(void);

#endif /* DOOR_VISION_H */
