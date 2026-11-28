/******************************************************************************
 * door_mic.c - PDM/PCM microphone level on the CM55. See door_mic.h.
 *
 * Setup is taken from Infineon's "ML DEEPCRAFT deploy audio" example (CM55,
 * PDM channel 3, FIFO trigger at half the 64-word FIFO). The LVGL demo's
 * design.modus already enables PDM receivers 2 and 3 (CYBSP_PDM), so the
 * generated CYBSP_PDM_config / channel_3_config exist in this app too.
 *****************************************************************************/
#include "door_mic.h"
#include "door_app.h"

#if DOOR_USE_MIC   /* whole file: compiled out unless the mic is enabled */

#include "cybsp.h"
#include "cy_pdl.h"

#include <math.h>
#include <stdio.h>

#define MIC_CHANNEL         (3u)
#define MIC_ISR_PRIORITY    (2u)
#define HW_FIFO_SIZE        (64u)
#define RX_FIFO_TRIG_LEVEL  (HW_FIFO_SIZE / 2u)
#define MIC_GAIN            (CY_PDM_PCM_SEL_GAIN_5DB)
#define DB_FLOOR            (-80.0f)    /* maps to level 0   */
#define DB_SPAN             (70.0f)     /* -10 dBFS -> 100   */

static const cy_stc_sysint_t mic_irq_cfg =
{
    .intrSrc      = (IRQn_Type)CYBSP_PDM_CHANNEL_3_IRQ,
    .intrPriority = MIC_ISR_PRIORITY
};

/* written by the ISR, read+reset by door_mic_level() */
static volatile uint64_t s_sumsq;
static volatile uint32_t s_count;
static volatile uint32_t s_zc;
static int16_t           s_prev;
static bool              s_ok;
static int32_t           s_last_db_x10 = -800;
static int32_t           s_last_zcr = 0;

static void mic_isr(void)
{
    uint32_t st = Cy_PDM_PCM_Channel_GetInterruptStatusMasked(CYBSP_PDM_HW, MIC_CHANNEL);
    if (st & CY_PDM_PCM_INTR_RX_TRIGGER)
    {
        uint64_t acc = 0;
        uint32_t zc  = 0;
        for (uint32_t i = 0; i < RX_FIFO_TRIG_LEVEL; i++)
        {
            int16_t x = (int16_t)Cy_PDM_PCM_Channel_ReadFifo(CYBSP_PDM_HW, MIC_CHANNEL);
            acc += (uint64_t)((int32_t)x * (int32_t)x);
            if ((x ^ s_prev) < 0) { zc++; }
            s_prev = x;
        }
        s_sumsq += acc;
        s_count += RX_FIFO_TRIG_LEVEL;
        s_zc    += zc;
        Cy_PDM_PCM_Channel_ClearInterrupt(CYBSP_PDM_HW, MIC_CHANNEL, CY_PDM_PCM_INTR_RX_TRIGGER);
    }
    if ((CY_PDM_PCM_INTR_RX_FIR_OVERFLOW | CY_PDM_PCM_INTR_RX_OVERFLOW |
         CY_PDM_PCM_INTR_RX_IF_OVERFLOW  | CY_PDM_PCM_INTR_RX_UNDERFLOW) & st)
    {
        Cy_PDM_PCM_Channel_ClearInterrupt(CYBSP_PDM_HW, MIC_CHANNEL, CY_PDM_PCM_INTR_MASK);
    }
}

bool door_mic_init(void)
{
    printf("mic: init PDM channel %u...\r\n", (unsigned)MIC_CHANNEL);
    if (Cy_PDM_PCM_Init(CYBSP_PDM_HW, &CYBSP_PDM_config) != CY_PDM_PCM_SUCCESS)
    {
        printf("mic: PDM init failed - using level 0\r\n");
        return false;
    }
    Cy_PDM_PCM_Channel_Enable(CYBSP_PDM_HW, MIC_CHANNEL);
    Cy_PDM_PCM_Channel_Init(CYBSP_PDM_HW, &channel_3_config, (uint8_t)MIC_CHANNEL);
    Cy_PDM_PCM_SetGain(CYBSP_PDM_HW, MIC_CHANNEL, MIC_GAIN);
    Cy_PDM_PCM_Channel_ClearInterrupt(CYBSP_PDM_HW, MIC_CHANNEL, CY_PDM_PCM_INTR_MASK);
    Cy_PDM_PCM_Channel_SetInterruptMask(CYBSP_PDM_HW, MIC_CHANNEL, CY_PDM_PCM_INTR_MASK);
    if (Cy_SysInt_Init(&mic_irq_cfg, &mic_isr) != CY_SYSINT_SUCCESS)
    {
        printf("mic: IRQ init failed - using level 0\r\n");
        return false;
    }
    NVIC_ClearPendingIRQ(mic_irq_cfg.intrSrc);
    NVIC_EnableIRQ(mic_irq_cfg.intrSrc);
    Cy_PDM_PCM_Activate_Channel(CYBSP_PDM_HW, MIC_CHANNEL);
    s_ok = true;
    printf("mic: ok\r\n");
    return true;
}

uint8_t door_mic_level(void)
{
    if (!s_ok) { return 0u; }

    NVIC_DisableIRQ(mic_irq_cfg.intrSrc);
    uint64_t sumsq = s_sumsq;
    uint32_t n     = s_count;
    uint32_t zc    = s_zc;
    s_sumsq = 0u;
    s_count = 0u;
    s_zc    = 0u;
    NVIC_EnableIRQ(mic_irq_cfg.intrSrc);

    if (n == 0u) { return 0u; }
    float rms = sqrtf((float)sumsq / (float)n);
    float db  = (rms > 0.5f) ? 20.0f * log10f(rms / 32768.0f) : DB_FLOOR;
    s_last_db_x10 = (int32_t)(db * 10.0f);
    s_last_zcr    = (int32_t)((zc * 1000u) / n);

    float lvl = (db - DB_FLOOR) * 100.0f / DB_SPAN;
    if (lvl < 0.0f)   { lvl = 0.0f; }
    if (lvl > 100.0f) { lvl = 100.0f; }
    return (uint8_t)(lvl + 0.5f);
}

int32_t door_mic_last_dbfs_x10(void)    { return s_last_db_x10; }
int32_t door_mic_last_zcr_permille(void) { return s_last_zcr; }

#endif /* DOOR_USE_MIC */
