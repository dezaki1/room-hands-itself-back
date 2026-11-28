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
