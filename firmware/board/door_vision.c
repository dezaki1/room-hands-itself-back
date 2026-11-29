/******************************************************************************
 * door_vision.c - see door_vision.h.
 *
 * AI part (on the NPU, Infineon's model): who is in the room.
 * Our part (on the CM55): count the detections per frame, and compare a tiny
 * brightness grid of the frame with the empty-room reference to find things
 * that stayed behind when nobody is in view. room_core decides what it means.
 *****************************************************************************/
#include "door_vision.h"
#include "door_app.h"

#if DOOR_USE_VISION

#include "ifx_gui_render.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#define GRID_W        16
#define GRID_H        12
#define CELL_DIFF     18      /* brightness steps (0..255) that count as changed */
#define REF_BLEND     8       /* reference follows slow light changes: 1/8 per frame */

static volatile uint8_t s_boxes;          /* detections drawn for the last frame */
static uint8_t          s_ref[GRID_W * GRID_H];
static bool             s_have_ref;

void door_vision_box(void)
{
    if (s_boxes < 255u) { s_boxes++; }
}

void door_vision_frame(const uint8_t *yuyv, int width, int height)
{
    if (yuyv == NULL || width < GRID_W || height < GRID_H) { return; }

    /* persons: the NPU's detections drawn since the previous frame */
    uint8_t persons = s_boxes;
    s_boxes = 0u;

    /* 16 x 12 grid of mean luma (Y is every even byte in YUYV 4:2:2) */
    uint8_t  grid[GRID_W * GRID_H];
    int      cw = width / GRID_W, ch = height / GRID_H;
    for (int gy = 0; gy < GRID_H; gy++)
    {
        for (int gx = 0; gx < GRID_W; gx++)
        {
            uint32_t sum = 0u, n = 0u;
            for (int y = gy * ch; y < (gy + 1) * ch; y += 2)
            {
                const uint8_t *row = yuyv + (size_t)y * (size_t)width * 2u;
                for (int x = gx * cw; x < (gx + 1) * cw; x += 2)
                {
                    sum += row[x * 2];
                    n++;
                }
            }
            grid[gy * GRID_W + gx] = (uint8_t)(n ? sum / n : 0u);
        }
    }

    if (!s_have_ref)
    {
        memcpy(s_ref, grid, sizeof s_ref);
        s_have_ref = true;
    }

    uint32_t changed = 0u;
    for (int i = 0; i < GRID_W * GRID_H; i++)
    {
        if (abs((int)grid[i] - (int)s_ref[i]) > CELL_DIFF) { changed++; }
    }
    uint16_t change_pm = (uint16_t)((changed * 1000u) / (GRID_W * GRID_H));

    /* refresh the empty-room reference only while the room is settled and clean */
    if (door_app_reference_ok())
    {
        for (int i = 0; i < GRID_W * GRID_H; i++)
        {
            s_ref[i] = (uint8_t)((int)s_ref[i] + ((int)grid[i] - (int)s_ref[i]) / REF_BLEND);
        }
    }

    door_app_vision(persons, change_pm, false);
}

void door_vision_overlay(void)
{
    /* the door panel's state, drawn over the camera view (Camera 2 sees it) */
    ifx_print_to_buffer(10, 438, "%s", door_app_status_line());
}

#endif /* DOOR_USE_VISION */
