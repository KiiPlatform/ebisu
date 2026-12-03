#include "sample_log.h"

#include <stdarg.h>
#include <stdio.h>

#include <esp_log.h>

static const char* TAG = "ebisu";

static void logger_log(ebisu_logger_t* self, ebisu_log_level_t level, const char* fmt,
        va_list args)
{
    char message[200];
    esp_log_level_t esp_level;
    (void)self;
    vsnprintf(message, sizeof(message), fmt, args);
    switch (level) {
        case EBISU_LOG_ERROR: esp_level = ESP_LOG_ERROR; break;
        case EBISU_LOG_WARNING: esp_level = ESP_LOG_WARN; break;
        case EBISU_LOG_INFO: esp_level = ESP_LOG_INFO; break;
        default: esp_level = ESP_LOG_DEBUG; break;
    }
    ESP_LOG_LEVEL(esp_level, TAG, "%s", message);
}

static const ebisu_logger_ops_t logger_ops = { logger_log };
static ebisu_logger_t logger = { &logger_ops };

ebisu_logger_t* sample_logger(void)
{
    return &logger;
}
