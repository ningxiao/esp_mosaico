#include "ms_direct.h"

#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include "app_config.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "esp_wifi_default.h"
#include "mbedtls/platform_util.h"

/* One station for the lifetime of the firmware. Start from the app task only.
 * Network events are serialized by the default event loop. */
static atomic_bool online;
static esp_netif_t *station;
static esp_timer_handle_t retry;
static unsigned backoff;

bool ms_direct_online(void)
{
    return atomic_load(&online);
}

static void connect_station(void *arg)
{
    (void)arg;
    if (!ms_direct_online() && esp_wifi_connect() != ESP_OK) {
        (void)esp_timer_start_once(retry, 30000000);
    }
}

static void network_event(void *arg, esp_event_base_t base, int32_t event, void *data)
{
    (void)data;
    if (base == WIFI_EVENT && event == WIFI_EVENT_STA_START) {
        connect_station(arg);
    } else if (base == WIFI_EVENT && event == WIFI_EVENT_STA_DISCONNECTED) {
        atomic_store(&online, false);
        /* Up to 32 s between attempts, including incorrect passwords. */
        if (!esp_timer_is_active(retry)) {
            (void)esp_timer_start_once(retry, 1000000ULL << backoff);
            if (backoff < 5) {
                ++backoff;
            }
        }
    } else if (base == IP_EVENT && event == IP_EVENT_STA_GOT_IP) {
        backoff = 0;
        atomic_store(&online, true);
        (void)esp_timer_stop(retry);
        (void)esp_netif_sntp_start();
    } else if (base == IP_EVENT && event == IP_EVENT_STA_LOST_IP) {
        atomic_store(&online, false);
    }
}

static esp_err_t configure_station(const app_config_wifi_t *wifi)
{
    wifi_config_t *cfg = calloc(1, sizeof(*cfg));
    if (!cfg) {
        return ESP_ERR_NO_MEM;
    }
    /* app_config validates the complete pair. SSID/PSK can fill IDF arrays. */
    memcpy(cfg->sta.ssid, wifi->ssid, strlen(wifi->ssid));
    memcpy(cfg->sta.password, wifi->password, strlen(wifi->password));
    if (wifi->password[0]) {
        cfg->sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
    }
    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, cfg);
    mbedtls_platform_zeroize(cfg, sizeof(*cfg));
    free(cfg);
    return err;
}

static esp_err_t start_station(const app_config_wifi_t *wifi)
{
    esp_err_t err = esp_netif_init();
    if (err != ESP_OK) {
        return err;
    }
    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return err;
    }
    if (esp_netif_get_handle_from_ifkey("WIFI_STA_DEF")) {
        return ESP_ERR_INVALID_STATE;
    }
    esp_netif_config_t netif = ESP_NETIF_DEFAULT_WIFI_STA();
    station = esp_netif_new(&netif);
    if (!station) {
        return ESP_ERR_NO_MEM;
    }

    bool init = false, timer = false, events = false, ip_events = false, sync = false;
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    cfg.nvs_enable = 0;
    esp_timer_create_args_t args = {.callback = connect_station, .name = "ms-retry"};
    esp_sntp_config_t clock = ESP_NETIF_SNTP_DEFAULT_CONFIG("ntp.aliyun.com");
    clock.start = false;
    clock.wait_for_sync = false;
    if ((err = esp_netif_attach_wifi_station(station)) != ESP_OK ||
        (err = esp_wifi_set_default_wifi_sta_handlers()) != ESP_OK ||
        (err = esp_wifi_init(&cfg)) != ESP_OK) {
        goto fail;
    }
    init = true;
    if ((err = esp_wifi_set_storage(WIFI_STORAGE_RAM)) != ESP_OK ||
        (err = esp_wifi_set_mode(WIFI_MODE_STA)) != ESP_OK ||
        (err = configure_station(wifi)) != ESP_OK ||
        (err = esp_timer_create(&args, &retry)) != ESP_OK) {
        goto fail;
    }
    timer = true;
    if ((err = esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, network_event, NULL)) != ESP_OK) {
        goto fail;
    }
    events = true;
    if ((err = esp_event_handler_register(IP_EVENT, ESP_EVENT_ANY_ID, network_event, NULL)) != ESP_OK) {
        goto fail;
    }
    ip_events = true;
    if ((err = esp_netif_sntp_init(&clock)) != ESP_OK) {
        goto fail;
    }
    sync = true;
    if ((err = esp_wifi_start()) == ESP_OK) {
        return ESP_OK;
    }
fail:
    if (ip_events) {
        esp_event_handler_unregister(IP_EVENT, ESP_EVENT_ANY_ID, network_event);
    }
    if (events) {
        esp_event_handler_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID, network_event);
    }
    if (sync) {
        esp_netif_sntp_deinit();
    }
    if (timer) {
        esp_timer_stop(retry);
        esp_timer_delete(retry);
        retry = NULL;
    }
    if (init) {
        esp_wifi_deinit();
    }
    esp_netif_destroy_default_wifi(station);
    station = NULL;
    return err;
}

esp_err_t ms_direct_start(void)
{
    if (station) {
        return ESP_OK;
    }
    if (esp_log_level_get("wifi") > ESP_LOG_WARN) {
        esp_log_level_set("wifi", ESP_LOG_WARN);
    }
    app_config_wifi_t wifi;
    esp_err_t err = app_config_load_wifi(&wifi);
    if (err == ESP_OK) {
        err = start_station(&wifi);
    }
    mbedtls_platform_zeroize(&wifi, sizeof(wifi));
    return err;
}
