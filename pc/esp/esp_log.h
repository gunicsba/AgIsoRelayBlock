#pragma once
#include "esp_err.h"
// One line per call, also from several threads at once
void pc_log(char level, const char* tag, const char* format, ...);
#define ESP_LOGE(tag, ...) pc_log('E', tag, __VA_ARGS__)
#define ESP_LOGW(tag, ...) pc_log('W', tag, __VA_ARGS__)
#define ESP_LOGI(tag, ...) pc_log('I', tag, __VA_ARGS__)
#define ESP_LOGD(tag, ...) ((void)0)
