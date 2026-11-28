/* Host-only stubs mimicking the PDL/BSP names used by door_app.c (compile check). */
#pragma once
#include <stdint.h>
#include <stdbool.h>
typedef struct { int dummy; } GPIO_PRT_Type;
typedef struct { int dummy; } CySCB_Type;
extern GPIO_PRT_Type P1, P2, P3, P4, P5;
extern CySCB_Type SCB2;
#define CYBSP_USER_LED1_PORT (&P1)
#define CYBSP_USER_LED1_PIN 0U
#define CYBSP_USER_LED2_PORT (&P1)
#define CYBSP_USER_LED2_PIN 1U
#define CYBSP_USER_LED3_PORT (&P1)
#define CYBSP_USER_LED3_PIN 2U
#define CYBSP_USER_BTN1_PORT (&P2)
#define CYBSP_USER_BTN1_PIN 3U
#define CYBSP_USER_BTN2_PORT (&P3)
#define CYBSP_USER_BTN2_PIN 1U
#define CYBSP_LED_STATE_ON 1U
#define CYBSP_LED_STATE_OFF 0U
#define CYBSP_BTN_PRESSED 0U
#define CYBSP_DEBUG_UART_HW (&SCB2)
#define CY_SCB_UART_RX_NO_DATA 0xFFFFFFFFUL
uint32_t Cy_GPIO_Read(GPIO_PRT_Type const *base, uint32_t pin);
void Cy_GPIO_Write(GPIO_PRT_Type *base, uint32_t pin, uint32_t value);
uint32_t Cy_SCB_UART_Get(CySCB_Type const *base);
typedef enum { CY_AUTANALOG_SUCCESS = 0 } cy_en_autanalog_status_t;
typedef enum { CY_AUTANALOG_SAR_INPUT_GPIO = 0 } cy_en_autanalog_sar_input_t;
typedef struct { int dummy; } cy_stc_autanalog_t;
extern const cy_stc_autanalog_t autonomous_analog_init;
#define CY_AUTANALOG_INT_SAR0_RESULT 1U
cy_en_autanalog_status_t Cy_AutAnalog_Init(const cy_stc_autanalog_t *cfg);
void Cy_AutAnalog_SetInterruptMask(uint32_t mask);
void Cy_AutAnalog_StartAutonomousControl(void);
int32_t Cy_AutAnalog_SAR_ReadResult(uint8_t sarIdx, cy_en_autanalog_sar_input_t inputType, uint8_t chanIdx);
int16_t Cy_AutAnalog_SAR_CountsTo_mVolts(uint8_t sarIdx, bool isDiff, uint8_t seqStateIdx, cy_en_autanalog_sar_input_t inputType, uint8_t chanIdx, uint16_t vrefMv, int32_t counts);
/* PDM / interrupts */
typedef int IRQn_Type;
typedef struct { IRQn_Type intrSrc; uint32_t intrPriority; } cy_stc_sysint_t;
typedef enum { CY_SYSINT_SUCCESS = 0 } cy_en_sysint_status_t;
cy_en_sysint_status_t Cy_SysInt_Init(const cy_stc_sysint_t *cfg, void (*isr)(void));
void NVIC_EnableIRQ(IRQn_Type n); void NVIC_DisableIRQ(IRQn_Type n); void NVIC_ClearPendingIRQ(IRQn_Type n);
typedef struct { int dummy; } PDM_Type;
typedef struct { int dummy; } cy_stc_pdm_pcm_config_v2_t;
typedef struct { int dummy; } cy_stc_pdm_pcm_channel_config_t;
extern PDM_Type PDM0;
extern const cy_stc_pdm_pcm_config_v2_t CYBSP_PDM_config;
extern const cy_stc_pdm_pcm_channel_config_t channel_3_config;
#define CYBSP_PDM_HW (&PDM0)
#define CYBSP_PDM_CHANNEL_3_IRQ 42
typedef enum { CY_PDM_PCM_SUCCESS = 0 } cy_en_pdm_pcm_status_t;
typedef enum { CY_PDM_PCM_SEL_GAIN_5DB = 5 } cy_en_pdm_pcm_gain_sel_t;
#define CY_PDM_PCM_INTR_RX_TRIGGER 1U
#define CY_PDM_PCM_INTR_RX_FIR_OVERFLOW 2U
#define CY_PDM_PCM_INTR_RX_OVERFLOW 4U
#define CY_PDM_PCM_INTR_RX_IF_OVERFLOW 8U
#define CY_PDM_PCM_INTR_RX_UNDERFLOW 16U
#define CY_PDM_PCM_INTR_MASK 31U
cy_en_pdm_pcm_status_t Cy_PDM_PCM_Init(PDM_Type *base, cy_stc_pdm_pcm_config_v2_t const *cfg);
void Cy_PDM_PCM_Channel_Enable(PDM_Type *base, uint8_t ch);
cy_en_pdm_pcm_status_t Cy_PDM_PCM_Channel_Init(PDM_Type *base, cy_stc_pdm_pcm_channel_config_t const *cfg, uint8_t ch);
void Cy_PDM_PCM_SetGain(PDM_Type *base, uint8_t ch, cy_en_pdm_pcm_gain_sel_t g);
void Cy_PDM_PCM_Channel_ClearInterrupt(PDM_Type *base, uint8_t ch, uint32_t m);
void Cy_PDM_PCM_Channel_SetInterruptMask(PDM_Type *base, uint8_t ch, uint32_t m);
uint32_t Cy_PDM_PCM_Channel_GetInterruptStatusMasked(PDM_Type const *base, uint8_t ch);
uint32_t Cy_PDM_PCM_Channel_ReadFifo(PDM_Type const *base, uint8_t ch);
void Cy_PDM_PCM_Activate_Channel(PDM_Type *base, uint8_t ch);
