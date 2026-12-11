/*
 * led_task.h
 *
 *  Created on: Dec 11, 2026
 *      Author: ASUS
 */

#ifndef INC_LED_TASK_H_
#define INC_LED_TASK_H_

#include "FreeRTOS.h"
#include "task.h"
#include "main.h"

void vLED_GREENTask(void *pvParameters);

#endif /* INC_LED_TASK_H_ */
