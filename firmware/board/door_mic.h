/******************************************************************************
 * door_mic.h - PDM microphone -> 0..100 sound level, on the CM55.
 * No audio is stored or sent: the ISR only accumulates energy and a
 * zero-crossing count, then the samples are gone.
 *****************************************************************************/
#ifndef DOOR_MIC_H
#define DOOR_MIC_H

#include <stdint.h>
#include <stdbool.h>

bool    door_mic_init(void);
/* Level of the sound since the previous call, 0..100 (about -80..-10 dBFS).
 * Call every ~100 ms. Returns 0 if the mic isn't running. */
uint8_t door_mic_level(void);
/* Diagnostics for the console: last RMS in dBFS*10 and zero crossings/sample*1000 */
int32_t door_mic_last_dbfs_x10(void);
int32_t door_mic_last_zcr_permille(void);

#endif /* DOOR_MIC_H */
