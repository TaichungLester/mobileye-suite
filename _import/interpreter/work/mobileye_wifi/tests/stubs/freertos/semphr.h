#pragma once
typedef int SemaphoreHandle_t;
#define xSemaphoreCreateMutex() 1
#define xSemaphoreTake(a,b) ((void)0)
#define xSemaphoreGive(a) ((void)0)
