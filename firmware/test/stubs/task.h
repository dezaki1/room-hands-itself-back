#pragma once
TickType_t xTaskGetTickCount(void);
void vTaskDelay(TickType_t t);
#define pdMS_TO_TICKS(ms) ((TickType_t)(ms))
