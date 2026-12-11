#include "led_task.h"

void vLED_GREENTask(void *pvParameters)
{
	for(;;)
	{
		HAL_GPIO_WritePin(LED_GREEN_GPIO_Port, LED_GREEN_Pin, GPIO_PIN_SET);
		vTaskDelay(pdMS_TO_TICKS(500));
		HAL_GPIO_WritePin(LED_GREEN_GPIO_Port, LED_GREEN_Pin, GPIO_PIN_RESET);
		vTaskDelay(pdMS_TO_TICKS(500));
	}
}

