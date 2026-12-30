/**
 * @file esp_log.h
 * @brief Host stand-in for ESP-IDF logging so CastClient builds off-target
 */

#ifndef __HOST_ESP_LOG_H__
#define __HOST_ESP_LOG_H__

#include <cstdio>

#define ESP_LOGE(tag, fmt, ...) fprintf(stderr, "E (%s) " fmt "\n", tag, ##__VA_ARGS__)
#define ESP_LOGW(tag, fmt, ...) fprintf(stderr, "W (%s) " fmt "\n", tag, ##__VA_ARGS__)
#define ESP_LOGI(tag, fmt, ...) fprintf(stderr, "I (%s) " fmt "\n", tag, ##__VA_ARGS__)
#define ESP_LOGD(tag, fmt, ...) ((void) 0)

#endif // __HOST_ESP_LOG_H__
