/* Private password-protected credential, stored only in the app NVS. */
#include "ms_vault.h"
#include "ms_private.h"
#include "esp_heap_caps.h"
#include "mbedtls/platform_util.h"
#include "nvs.h"
#include "psa/crypto.h"
#include <stddef.h>
#include <string.h>

#define VAULT_NAMESPACE "ms_glm_private"
#define VAULT_ITEM "credential"

/* The format version fixes the algorithm and cost. Never take an iteration
 * count from flash. Randomize both the salt and nonce on every save. */
static const uint8_t purpose[] = "ms_direct/glm/pw1";
enum { PBKDF2_ROUNDS = 120000, PIN_DIGITS = 4 };

typedef struct {
    uint8_t domain[sizeof(purpose)];
    uint8_t salt[16];
    uint8_t nonce[12];
    uint8_t sealed[MS_DIRECT_KEY_MAX + 16];
} vault_record;

static bool valid_password(const char *password)
{
    if (!password) return false;
    for (size_t i = 0; i < PIN_DIGITS; ++i) {
        if (password[i] < '0' || password[i] > '9') return false;
    }
    return password[PIN_DIGITS] == '\0';
}

static esp_err_t read_record(vault_record *record)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(VAULT_NAMESPACE, NVS_READONLY, &handle);
    if (err == ESP_OK) {
        size_t n = record ? sizeof(*record) : 0;
        err = nvs_get_blob(handle, VAULT_ITEM, record, &n);
        nvs_close(handle);
        if (record && err == ESP_OK && n != sizeof(*record)) return ESP_ERR_INVALID_SIZE;
    }
    return err == ESP_ERR_NVS_NOT_FOUND ? ESP_ERR_NOT_FOUND : err;
}

esp_err_t ms_vault_probe(void)
{
    return read_record(NULL);
}

static esp_err_t write_record(const vault_record *record)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(VAULT_NAMESPACE, NVS_READWRITE_PURGE, &handle);
    if (err != ESP_OK) return err;
    err = nvs_set_blob(handle, VAULT_ITEM, record, sizeof(*record));
    if (err == ESP_OK) err = nvs_commit(handle);
    nvs_close(handle);
    return err;
}

esp_err_t ms_vault_clear(void)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(VAULT_NAMESPACE, NVS_READWRITE_PURGE, &handle);
    if (err != ESP_OK) return err;
    err = nvs_erase_key(handle, VAULT_ITEM);
    if (err == ESP_OK) err = nvs_commit(handle);
    nvs_close(handle);
    return err == ESP_ERR_NVS_NOT_FOUND ? ESP_OK : err;
}

static esp_err_t derive(const vault_record *record, const char *password,
                        bool saving, mbedtls_svc_key_id_t *id)
{
    psa_key_derivation_operation_t op = PSA_KEY_DERIVATION_OPERATION_INIT;
    uint8_t aes[32] = {0};
    bool ok = psa_key_derivation_setup(&op, PSA_ALG_PBKDF2_HMAC(PSA_ALG_SHA_256)) == PSA_SUCCESS &&
        psa_key_derivation_input_integer(&op, PSA_KEY_DERIVATION_INPUT_COST,
                                         PBKDF2_ROUNDS) == PSA_SUCCESS &&
        psa_key_derivation_input_bytes(&op, PSA_KEY_DERIVATION_INPUT_SALT,
                                       record->salt, sizeof(record->salt)) == PSA_SUCCESS &&
        psa_key_derivation_input_bytes(&op, PSA_KEY_DERIVATION_INPUT_PASSWORD,
                                       (const uint8_t *)password, strlen(password)) == PSA_SUCCESS &&
        psa_key_derivation_output_bytes(&op, aes, sizeof(aes)) == PSA_SUCCESS;
    if (psa_key_derivation_abort(&op) != PSA_SUCCESS) ok = false;
    if (ok) {
        psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT;
        psa_set_key_type(&attr, PSA_KEY_TYPE_AES);
        psa_set_key_bits(&attr, 256);
        psa_set_key_algorithm(&attr, PSA_ALG_GCM);
        psa_set_key_usage_flags(&attr, PSA_KEY_USAGE_DECRYPT | (saving ? PSA_KEY_USAGE_ENCRYPT : 0));
        ok = psa_import_key(&attr, aes, sizeof(aes), id) == PSA_SUCCESS;
        psa_reset_key_attributes(&attr);
    }
    mbedtls_platform_zeroize(aes, sizeof(aes));
    return ok ? ESP_OK : ESP_FAIL;
}

typedef struct {
    vault_record record;
    vault_record persisted;
    uint8_t plain[MS_DIRECT_KEY_MAX + 1];
} vault_work;

/* Preserve the fixed-width, zero-padded plaintext and verify a freshly
 * committed blob by reopening NVS and authenticating with the same key.
 * Avoid a second password derivation on the save path. */
static esp_err_t save_and_verify(vault_work *work, mbedtls_svc_key_id_t id, const char *key)
{
    vault_record *r = &work->record;
    size_t n = 0;
    memcpy(work->plain, key, strlen(key));
    psa_status_t status = psa_aead_encrypt(id, PSA_ALG_GCM, r->nonce, sizeof(r->nonce),
        (const uint8_t *)r, offsetof(vault_record, nonce), work->plain, MS_DIRECT_KEY_MAX,
        r->sealed, sizeof(r->sealed), &n);
    mbedtls_platform_zeroize(work->plain, sizeof(work->plain));
    if (status != PSA_SUCCESS || n != sizeof(r->sealed)) return ESP_FAIL;
    esp_err_t err = write_record(r);
    if (err == ESP_OK) err = read_record(&work->persisted);
    if (err != ESP_OK) return err;
    if (memcmp(r, &work->persisted, sizeof(*r))) return ESP_ERR_INVALID_RESPONSE;
    return ESP_OK;
}

static esp_err_t process(vault_work *work, const char *password, const char *input)
{
    vault_record *r = &work->record;
    if (psa_crypto_init() != PSA_SUCCESS) return ESP_FAIL;
    if (input) {
        memcpy(r->domain, purpose, sizeof(purpose));
        if (psa_generate_random(r->salt, sizeof(r->salt)) != PSA_SUCCESS ||
            psa_generate_random(r->nonce, sizeof(r->nonce)) != PSA_SUCCESS) return ESP_FAIL;
    } else {
        esp_err_t err = read_record(r);
        if (err != ESP_OK) return err;
        if (memcmp(r->domain, purpose, sizeof(purpose))) return ESP_ERR_INVALID_RESPONSE;
    }
    mbedtls_svc_key_id_t id = MBEDTLS_SVC_KEY_ID_INIT;
    esp_err_t err = derive(r, password, input != NULL, &id);
    if (err != ESP_OK) return err;
    if (input) {
        err = save_and_verify(work, id, input);
        r = &work->persisted;
    }
    if (err == ESP_OK) {
        size_t n = 0;
        if (psa_aead_decrypt(id, PSA_ALG_GCM, r->nonce, sizeof(r->nonce),
                            (const uint8_t *)r, offsetof(vault_record, nonce),
                            r->sealed, sizeof(r->sealed), work->plain, MS_DIRECT_KEY_MAX,
                            &n) != PSA_SUCCESS || n != MS_DIRECT_KEY_MAX ||
            !ms_key_valid((const char *)work->plain) ||
            (input && strcmp(input, (const char *)work->plain))) err = ESP_ERR_INVALID_RESPONSE;
    }
    if (psa_destroy_key(id) != PSA_SUCCESS) return ESP_FAIL;
    return err;
}

static esp_err_t transfer(const char *password, const char *input, char *output)
{
    if (!valid_password(password)) return ESP_ERR_INVALID_ARG;
    vault_work *work = heap_caps_calloc(1, sizeof(*work), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!work) return ESP_ERR_NO_MEM;
    esp_err_t err = process(work, password, input);
    if (err == ESP_OK && output) memcpy(output, work->plain, sizeof(work->plain));
    mbedtls_platform_zeroize(work, sizeof(*work));
    heap_caps_free(work);
    return err;
}

esp_err_t ms_vault_save(const char *key, const char *password)
{
    if (!ms_key_valid(key)) return ESP_ERR_INVALID_ARG;
    return transfer(password, key, NULL);
}

esp_err_t ms_vault_load(char key[MS_DIRECT_KEY_MAX + 1], const char *password)
{
    if (!key) return ESP_ERR_INVALID_ARG;
    mbedtls_platform_zeroize(key, MS_DIRECT_KEY_MAX + 1);
    return transfer(password, NULL, key);
}
