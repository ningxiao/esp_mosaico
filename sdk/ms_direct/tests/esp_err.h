#pragma once
/* Size-independent stand-in. The host test never links IDF or accesses the network. */
typedef int esp_err_t;
enum { ESP_OK, ESP_ERR_INVALID_ARG, ESP_ERR_NO_MEM, ESP_ERR_INVALID_RESPONSE,
       ESP_ERR_INVALID_SIZE, ESP_ERR_INVALID_STATE, ESP_ERR_TIMEOUT };
