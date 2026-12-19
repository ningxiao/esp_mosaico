#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <turbojpeg.h>

typedef int esp_err_t;
enum {
    ESP_OK, ESP_FAIL, ESP_ERR_INVALID_ARG, ESP_ERR_INVALID_STATE,
    ESP_ERR_INVALID_SIZE, ESP_ERR_INVALID_RESPONSE, ESP_ERR_NO_MEM,
    ESP_ERR_NOT_FOUND, ESP_ERR_NOT_FINISHED, ESP_ERR_TIMEOUT
};

#include "sound.h"
#include "ms_direct.h"
#include "ms_keypad.h"

// Run the real LVGL timers and touch dispatch without starting ESP tasks or sockets.
#define ESP_ERROR_CHECK_WITHOUT_ABORT(...)
#define ESP_LOGE(tag, ...) fprintf(stderr, "LVGL device error: %s\n", tag)
#define ESP_LOGW(tag, ...) fprintf(stderr, "LVGL device warning: %s\n", tag)
#define nvs_flash_init() ESP_OK
#define iris_ota_support_start()
typedef struct { int task_stack_size; } bsp_display_config_t;
#define BSP_DISPLAY_DEFAULT_CONFIG() {0}
#define bsp_display_start_with_config(config) ((void)(config), true)
#define bsp_display_lock(...) true
#define bsp_display_unlock()
#define bsp_display_brightness_set(...)
static bool host_online;
#define ms_direct_online() host_online
#define ms_direct_ready() host_online
#ifdef MS_SESSION_USB
#include <string.h>
#include "ms_session_usb.h"
#include "ms_wire.c"
void ms_session_usb_register(void) {}
#define mbedtls_platform_zeroize(ptr, n) memset(ptr, 0, n)
#ifdef MS_DEVICE_VAULT
#include "ms_vault.h"
// Only model presence and storage errors. Never touch the key store on a host.
static bool saved, storage_fault;
esp_err_t ms_vault_probe(void)
{
    if (storage_fault) return ESP_FAIL;
    return saved ? ESP_OK : ESP_ERR_NOT_FOUND;
}
esp_err_t ms_vault_load(char key[MS_DIRECT_KEY_MAX+1], const char *password)
{
    if (!saved || storage_fault || strcmp(password, "0123")) return ESP_ERR_INVALID_RESPONSE;
    strcpy(key, "fixture");
    return ESP_OK;
}
esp_err_t ms_vault_save(const char *key, const char *password)
{
    if (storage_fault || strcmp(password, "0123")) return ESP_FAIL;
    saved = ms_key_valid(key);
    return saved ? ESP_OK : ESP_FAIL;
}
esp_err_t ms_vault_clear(void)
{
    if (storage_fault) return ESP_FAIL;
    saved = false;
    return ESP_OK;
}
#endif
typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(lock) ((void)(lock))
#define portEXIT_CRITICAL(lock) ((void)(lock))
#include "ms_credential_state.h"
#include "ms_keypad.c"
#else
#define ms_direct_has_key() host_online
#define ms_keypad_is_open() false
#define ms_keypad_open()
#endif
#define ms_direct_start() ESP_OK
#define ms_direct_weather(...) ESP_FAIL
typedef void *QueueHandle_t;
int host_send(QueueHandle_t queue, const void *item);
int host_receive(QueueHandle_t queue, void *item);
#define xQueueCreate(capacity, bytes) ((QueueHandle_t)(uintptr_t)(capacity))
#define xQueueSend(queue, item, wait) host_send(queue, item)
#define xQueueReceive(queue, item, wait) host_receive(queue, item)
#define xTaskCreate(fn, ...) ((void)(fn), pdPASS)
#define vQueueDelete(...)
#define pdTRUE 1
#define pdPASS 1
#define MALLOC_CAP_SPIRAM 0
#define MALLOC_CAP_8BIT 0
#define heap_caps_malloc(n, caps) malloc(n)
typedef struct { int pin_bit_mask, mode, pull_up_en; } gpio_config_t;
#define GPIO_MODE_INPUT 1
#define GPIO_PULLUP_ENABLE 1
#define BSP_BUTTON_AI_GPIO 7
#define gpio_config(...) ESP_OK
#define BSP_BUTTON_ACTIVE_LEVEL 0
static bool host_ai_down;
#define gpio_get_level(...) (!host_ai_down)
static time_t host_epoch = 1798117200;  // 2026-12-24 21:00:00 UTC+8.
#define time(unused) (host_epoch + lv_tick_get() / 1000)

typedef struct { size_t size; } esp_partition_t;
static esp_partition_t partition = {.size = 0x900000};
static FILE *media;
#define esp_partition_find_first(...) (&partition)
static esp_err_t esp_partition_read(const esp_partition_t *p, uint32_t offset,
                                    void *dst, size_t size)
{
    if (offset > p->size || size > p->size - offset || fseek(media, offset, SEEK_SET))
        return ESP_ERR_INVALID_SIZE;
    return fread(dst, 1, size, media) == size ? ESP_OK : ESP_FAIL;
}

// libjpeg-turbo stands in for the ESP32-S31 hardware decoder only.
typedef tjhandle jpeg_decoder_handle_t;
typedef struct { int width, height; } jpeg_decode_picture_info_t;
typedef struct { int timeout_ms; } jpeg_decode_engine_cfg_t;
typedef struct { int buffer_direction; } jpeg_decode_memory_alloc_cfg_t;
typedef struct { int output_format, rgb_order, conv_std; } jpeg_decode_cfg_t;
enum {
    JPEG_DEC_ALLOC_INPUT_BUFFER, JPEG_DEC_ALLOC_OUTPUT_BUFFER,
    JPEG_DECODE_OUT_FORMAT_RGB565, JPEG_DEC_RGB_ELEMENT_ORDER_BGR,
    JPEG_YUV_RGB_CONV_STD_BT601
};
// Fail on the second output allocation to exercise rollback of a partial pair.
static int reject_output_number;
static void *jpeg_alloc_decoder_mem(size_t n, const jpeg_decode_memory_alloc_cfg_t *cfg, size_t *size)
{
    if (cfg->buffer_direction == JPEG_DEC_ALLOC_OUTPUT_BUFFER &&
        reject_output_number && --reject_output_number == 0) return NULL;
    *size = n;
    return malloc(n);
}
#define jpeg_new_decoder_engine(cfg, handle) ((*(handle) = tjInitDecompress()) ? ESP_OK : ESP_FAIL)
#define jpeg_del_decoder_engine(handle) tjDestroy(handle)

static esp_err_t jpeg_decoder_get_info(uint8_t *src, uint32_t n, jpeg_decode_picture_info_t *info)
{
    tjhandle h = tjInitDecompress();
    if (!h) return ESP_FAIL;
    int sampling, color;
    int rc = tjDecompressHeader3(h, src, n, &info->width, &info->height, &sampling, &color);
    tjDestroy(h);
    return rc ? ESP_FAIL : ESP_OK;
}

static esp_err_t jpeg_decoder_process(tjhandle h, const jpeg_decode_cfg_t *cfg,
                                      uint8_t *src, uint32_t n, uint8_t *out,
                                      size_t size, uint32_t *actual)
{
    int w, height, sampling, color;
    if (tjDecompressHeader3(h, src, n, &w, &height, &sampling, &color)) return ESP_FAIL;
    if (cfg->output_format != JPEG_DECODE_OUT_FORMAT_RGB565 ||
        cfg->rgb_order != JPEG_DEC_RGB_ELEMENT_ORDER_BGR ||
        (size_t)w * height * 2 != size) return ESP_ERR_INVALID_ARG;
    uint8_t *buf = malloc((size_t)w * height * 3);
    if (!buf) return ESP_ERR_NO_MEM;
    int rc = tjDecompress2(h, src, n, buf, w, 0, height, TJPF_RGB, TJFLAG_FASTDCT);
    if (!rc) {
        for (int i = 0; i < w * height; i++) {
            ((uint16_t *)out)[i] = ((buf[i*3] >> 3) << 11) |
                                   ((buf[i*3+1] >> 2) << 5) | (buf[i*3+2] >> 3);
        }
        *actual = size;
    }
    free(buf);
    return rc ? ESP_FAIL : ESP_OK;
}
