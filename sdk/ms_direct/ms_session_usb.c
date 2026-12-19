/* Private USB builds only. Trust the physical connection. The credential
 * policy belongs to the application. No readback or network calls here. */
#include "ms_session_usb.h"
#include "ms_direct.h"
#include "esp_iris.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "mbedtls/platform_util.h"
#include "psa/crypto.h"
#include "sdkconfig.h"
#include <string.h>

#if !defined(CONFIG_ESP_IRIS_TRANSPORT_USB) || defined(CONFIG_ESP_IRIS_TRANSPORT_TCP) || \
    defined(CONFIG_ESP_IRIS_TRANSPORT_USB_SERIAL_JTAG) || defined(CONFIG_ESP_IRIS_TRANSPORT_UART)
#error "Session import requires an exclusively USB Iris transport"
#endif

/* Force the release gate's marker to remain intact in optimized binaries. */
static const volatile uint8_t marker[] = "MS-GLM-USB-1";
enum {
    SERVICE = 0x4d53, BEGIN = 1, INSTALL = 2, STATUS = 3,
    PREFIX = sizeof(marker) - 1 + 16 + 8 + 4,
    PUBLIC = 65, HELLO = PREFIX + PUBLIC, NONCE = 12, TAG = 16,
    TIMEOUT_US = 60 * 1000000
};

typedef struct {
    mbedtls_svc_key_id_t key;
    uint8_t hello[HELLO];
    int64_t deadline;
    unsigned generation;
} challenge_t;

/* Iris serializes RPC handlers. The timer task can race a handler, so take
 * ownership of the key under a short lock before using or destroying it. */
static challenge_t pending;
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static esp_timer_handle_t timer;

static challenge_t take_challenge(bool expired_only)
{
    challenge_t c = {0};
    int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&lock);
    if (!expired_only || now >= pending.deadline) {
        c = pending;
        pending = (challenge_t){0};
    }
    portEXIT_CRITICAL(&lock);
    return c;
}

static void expire(void *arg)
{
    (void)arg;
    challenge_t old = take_challenge(true);
    if (!mbedtls_svc_key_id_is_null(old.key)) psa_destroy_key(old.key);
}

static bool usb_identity(uint8_t prefix[PREFIX])
{
    esp_iris_status_t s;
    if (esp_iris_get_status(&s) != ESP_OK || !s.started || !s.link_connected ||
        !s.session_ready || s.transport != ESP_IRIS_TRANSPORT_KIND_USB ||
        !s.session_id || !s.boot_id) return false;
    size_t i = 0;
    for (; i < sizeof(marker) - 1; ++i) prefix[i] = marker[i];
    memcpy(prefix + i, s.device_id, 16);
    i += 16;
    for (int j = 0; j < 8; ++j) prefix[i++] = (uint8_t)(s.boot_id >> (8*j));
    for (int j = 0; j < 4; ++j) prefix[i++] = (uint8_t)(s.session_id >> (8*j));
    return true;
}

static esp_err_t begin(const uint8_t prefix[PREFIX], uint8_t *response)
{
    challenge_t c = {0};
    if (!ms_session_empty(&c.generation) || psa_crypto_init() != PSA_SUCCESS)
        return ESP_ERR_INVALID_STATE;
    memcpy(c.hello, prefix, PREFIX);
    psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&attr, PSA_KEY_TYPE_ECC_KEY_PAIR(PSA_ECC_FAMILY_SECP_R1));
    psa_set_key_bits(&attr, 256);
    psa_set_key_usage_flags(&attr, PSA_KEY_USAGE_DERIVE);
    psa_set_key_algorithm(&attr, PSA_ALG_ECDH);
    psa_status_t status = psa_generate_key(&attr, &c.key);
    psa_reset_key_attributes(&attr);
    if (status != PSA_SUCCESS) return ESP_FAIL;
    size_t n = 0;
    if (psa_export_public_key(c.key, c.hello + PREFIX, PUBLIC, &n) != PSA_SUCCESS ||
        n != PUBLIC || c.hello[PREFIX] != 4) {
        psa_destroy_key(c.key);
        return ESP_FAIL;
    }
    c.deadline = esp_timer_get_time() + TIMEOUT_US;
    portENTER_CRITICAL(&lock);
    pending = c;
    portEXIT_CRITICAL(&lock);
    if (esp_timer_start_once_at(timer, c.deadline) != ESP_OK) {
        challenge_t old = take_challenge(false);
        psa_destroy_key(old.key);
        return ESP_FAIL;
    }
    memcpy(response, c.hello, HELLO);
    return ESP_OK;
}

static esp_err_t install(const challenge_t *c, const uint8_t *packet, size_t size)
{
    const size_t overhead = PUBLIC + NONCE + TAG;
    if (!packet || size <= overhead || size > overhead + MS_DIRECT_KEY_MAX ||
        packet[0] != 4 || esp_timer_get_time() >= c->deadline) return ESP_ERR_INVALID_ARG;

    /* One SHA-256 block of ConcatKDF: BE32(1) || ECDH || hello || host public.
     * Authenticate the same device, boot, USB session and both public keys. */
    uint8_t input[4 + 32 + HELLO + PUBLIC] = {0, 0, 0, 1};
    uint8_t *aad = input + 4 + 32;
    uint8_t aes[32], plain[MS_DIRECT_KEY_MAX + 1];
    mbedtls_svc_key_id_t key = MBEDTLS_SVC_KEY_ID_INIT;
    psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT;
    size_t n = 0;
    esp_err_t result = ESP_FAIL;
    memcpy(aad, c->hello, HELLO);
    memcpy(aad + HELLO, packet, PUBLIC);
    if (psa_raw_key_agreement(PSA_ALG_ECDH, c->key, packet, PUBLIC,
                              input + 4, 32, &n) != PSA_SUCCESS || n != 32) goto done;
    if (psa_hash_compute(PSA_ALG_SHA_256, input, sizeof(input), aes,
                         sizeof(aes), &n) != PSA_SUCCESS || n != sizeof(aes)) goto done;
    psa_set_key_type(&attr, PSA_KEY_TYPE_AES);
    psa_set_key_bits(&attr, 256);
    psa_set_key_usage_flags(&attr, PSA_KEY_USAGE_DECRYPT);
    psa_set_key_algorithm(&attr, PSA_ALG_GCM);
    if (psa_import_key(&attr, aes, sizeof(aes), &key) != PSA_SUCCESS) goto done;
    if (psa_aead_decrypt(key, PSA_ALG_GCM, packet + PUBLIC, NONCE, aad, HELLO + PUBLIC,
                         packet + PUBLIC + NONCE, size - PUBLIC - NONCE,
                         plain, MS_DIRECT_KEY_MAX, &n) != PSA_SUCCESS || n != size - overhead)
        goto done;
    for (size_t i = 0; i < n; ++i)
        if (plain[i] < 0x21 || plain[i] > 0x7e) goto done;
    plain[n] = 0;
    uint8_t current[PREFIX];
    if (usb_identity(current) && !memcmp(c->hello, current, PREFIX) &&
        esp_timer_get_time() < c->deadline)
        result = ms_session_install((const char *)plain, c->generation);
done:
    mbedtls_platform_zeroize(plain, sizeof(plain));
    mbedtls_platform_zeroize(aes, sizeof(aes));
    mbedtls_platform_zeroize(input, sizeof(input));
    psa_reset_key_attributes(&attr);
    psa_destroy_key(key);
    return result;
}

static esp_err_t session_rpc(const esp_iris_rpc_request_t *req, uint8_t *out,
                             size_t capacity, size_t *written, void *ctx)
{
    (void)ctx;
    *written = 0;
    uint8_t prefix[PREFIX];
    bool usb = usb_identity(prefix);
    if (req->method_id == STATUS && usb) {
        if (req->payload_size || capacity < 1) return ESP_ERR_INVALID_SIZE;
        out[0] = ms_direct_has_key() ? '1' : '0';
        *written = 1;
        return ESP_OK;
    }

    /* Every new challenge or import attempt consumes the previous one,
     * including malformed, unauthenticated and expired submissions. */
    esp_timer_stop(timer);
    challenge_t c = take_challenge(false);
    esp_err_t err = ESP_ERR_INVALID_STATE;
    if (usb && req->method_id == INSTALL && capacity >= 2 &&
        !mbedtls_svc_key_id_is_null(c.key) && !memcmp(c.hello, prefix, PREFIX)) {
        err = install(&c, req->payload, req->payload_size);
        if (err == ESP_OK) {
            memcpy(out, "OK", 2);
            *written = 2;
        }
    }
    if (!mbedtls_svc_key_id_is_null(c.key)) psa_destroy_key(c.key);
    if (usb && req->method_id == BEGIN && !req->payload_size && capacity >= HELLO) {
        err = begin(prefix, out);
        if (err == ESP_OK) *written = HELLO;
    }
    return err;
}

void ms_session_usb_register(void)
{
    const esp_timer_create_args_t args = {.callback = expire, .name = "ms_session"};
    if (timer || esp_timer_create(&args, &timer) != ESP_OK) return;
    for (unsigned method = BEGIN; method <= STATUS; ++method) {
        if (esp_iris_rpc_register(SERVICE, method, session_rpc, NULL) != ESP_OK) {
            while (method > BEGIN) esp_iris_rpc_unregister(SERVICE, --method);
            esp_timer_delete(timer);
            timer = NULL;
            return;
        }
    }
}
