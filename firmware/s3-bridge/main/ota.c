// Updates over Wi-Fi: a small HTTP server on port 80.
//   GET  /             status as JSON (model, hub, firmware version, running slot); the addon reads the model
//   POST /update/s3    body = a bridge firmware (.bin): written to the other OTA slot, then reboot.
//   POST /update/c6    body = a merged C6 hub image for offset 0 (hub-uart.bin): flashed into the C6 through its
//                      UART0 (S3 RX GPIO19, TX GPIO20) with its boot pin and reset, like the stock AP's C6_OTA_FLASHING.
// With rollback on, a new firmware that doesn't get Wi-Fi up within a minute is rolled back on the next boot.
#include <stdio.h>
#include <string.h>

#include "driver/uart.h"
#include "esp_app_desc.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_loader.h"
#include "esp32_port.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "bridge.h"

static const char *TAG = "OTA";

static esp_err_t status_get(httpd_req_t *req) {
    bridge_status_t st;
    bridgeStatus(&st);
    const esp_partition_t *run = esp_ota_get_running_partition();
    char buf[384];
    snprintf(buf, sizeof(buf),
             "{\"model\":\"%s\",\"hostname\":\"%s\",\"fw\":\"%s\",\"build\":\"%s %s\",\"slot\":\"%s\",\"ip\":\"%s\",\"rssi\":%d,"
             "\"host\":\"%s\",\"c6link\":%s}",
             CONFIG_BRIDGE_MODEL, st.hostname, CONFIG_BRIDGE_FW_VERSION, esp_app_get_description()->date, esp_app_get_description()->time,
             run ? run->label : "?", st.ip, st.rssi, st.hostIp, st.fast ? "true" : "false");
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, buf);
}

static void reboot_task(void *arg) {
    vTaskDelay(pdMS_TO_TICKS(500));
    esp_restart();
}

static esp_err_t fail(httpd_req_t *req, const char *status, const char *msg) {
    ESP_LOGE(TAG, "%s", msg);
    httpd_resp_set_status(req, status);
    return httpd_resp_sendstr(req, msg);
}

static esp_err_t update_s3_post(httpd_req_t *req) {
    const esp_partition_t *part = esp_ota_get_next_update_partition(NULL);
    if (!part) return fail(req, "500 Internal Server Error", "no OTA slot");
    if (req->content_len == 0 || req->content_len > part->size) return fail(req, "400 Bad Request", "bad size");
    esp_ota_handle_t ota;
    if (esp_ota_begin(part, req->content_len, &ota) != ESP_OK) return fail(req, "500 Internal Server Error", "ota begin");
    ESP_LOGW(TAG, "S3 update: %u bytes to %s", (unsigned) req->content_len, part->label);
    static char buf[4096];
    size_t left = req->content_len;
    while (left) {
        const int n = httpd_req_recv(req, buf, left < sizeof(buf) ? left : sizeof(buf));
        if (n == HTTPD_SOCK_ERR_TIMEOUT) continue;
        if (n <= 0) {
            esp_ota_abort(ota);
            return fail(req, "400 Bad Request", "upload interrupted");
        }
        if (esp_ota_write(ota, buf, n) != ESP_OK) {
            esp_ota_abort(ota);
            return fail(req, "400 Bad Request", "not a valid firmware for this chip");
        }
        left -= n;
    }
    if (esp_ota_end(ota) != ESP_OK) return fail(req, "400 Bad Request", "image check failed");
    if (esp_ota_set_boot_partition(part) != ESP_OK) return fail(req, "500 Internal Server Error", "set boot slot");
    httpd_resp_sendstr(req, "OK, rebooting\n");
    xTaskCreate(reboot_task, "reboot", 2048, NULL, 5, NULL);
    return ESP_OK;
}

static volatile bool c6Busy = false;

static esp_err_t c6_fail(httpd_req_t *req, const char *msg, esp_loader_error_t err) {
    char m[96];
    snprintf(m, sizeof(m), "%s (error %d)", msg, err);
    loader_port_esp32_deinit();
    bridgeC6Restart();
    c6Busy = false;
    return fail(req, "500 Internal Server Error", m);
}

static esp_err_t update_c6_post(httpd_req_t *req) {
    static uint8_t buf[4096];
    if (c6Busy) return fail(req, "409 Conflict", "a C6 update is already running");
    if (req->content_len < 0x10000 || req->content_len > 4 * 1024 * 1024)
        return fail(req, "400 Bad Request", "bad size: send the merged image for offset 0");
    // check the first block before touching the C6: a merged image starts with the bootloader's header
    int got = 0;
    while (got < (int) sizeof(buf)) {
        const int n = httpd_req_recv(req, (char *) buf + got, sizeof(buf) - got);
        if (n == HTTPD_SOCK_ERR_TIMEOUT) continue;
        if (n <= 0) return fail(req, "400 Bad Request", "upload interrupted");
        got += n;
    }
    if (buf[0] != 0xE9) return fail(req, "400 Bad Request", "not an ESP image (send the merged image for offset 0)");

    c6Busy = true;
    ESP_LOGW(TAG, "C6 update: %u bytes", (unsigned) req->content_len);
    bridgeC6Hold();
    const loader_esp32_config_t cfg = {.baud_rate = 115200, .uart_port = UART_NUM_2,
                                       .uart_rx_pin = CONFIG_BRIDGE_C6_PROG_RX, .uart_tx_pin = CONFIG_BRIDGE_C6_PROG_TX,
                                       .reset_trigger_pin = CONFIG_BRIDGE_C6_EN,
                                       .gpio0_trigger_pin = CONFIG_BRIDGE_C6_BOOT};
    esp_loader_error_t err = loader_port_esp32_init(&cfg);
    if (err != ESP_LOADER_SUCCESS) return c6_fail(req, "flasher UART", err);
    esp_loader_connect_args_t conn = ESP_LOADER_CONNECT_DEFAULT();
    if ((err = esp_loader_connect(&conn)) != ESP_LOADER_SUCCESS) return c6_fail(req, "C6 bootloader not answering", err);
    if (esp_loader_get_target() != ESP32C6_CHIP) return c6_fail(req, "the radio chip is not an ESP32-C6", 0);
    if ((err = esp_loader_change_transmission_rate(460800)) == ESP_LOADER_SUCCESS) loader_port_change_transmission_rate(460800);
    if ((err = esp_loader_flash_start(0, req->content_len, sizeof(buf))) != ESP_LOADER_SUCCESS)
        return c6_fail(req, "erase", err);
    size_t left = req->content_len;
    for (;;) {
        if ((err = esp_loader_flash_write(buf, got)) != ESP_LOADER_SUCCESS) return c6_fail(req, "write", err);
        left -= got;
        if (!left) break;
        got = 0;
        const int want = left < sizeof(buf) ? left : sizeof(buf);
        while (got < want) {
            const int n = httpd_req_recv(req, (char *) buf + got, want - got);
            if (n == HTTPD_SOCK_ERR_TIMEOUT) continue;
            if (n <= 0) return c6_fail(req, "upload interrupted: the C6 has no firmware now, send it again", 0);
            got += n;
        }
    }
    if ((err = esp_loader_flash_verify()) != ESP_LOADER_SUCCESS) return c6_fail(req, "verify (MD5)", err);
    loader_port_esp32_deinit();
    bridgeC6Restart();
    c6Busy = false;
    ESP_LOGW(TAG, "C6 update done");
    return httpd_resp_sendstr(req, "OK, C6 updated and restarted\n");
}

// A new firmware is pending verification until Wi-Fi is up; without it the bootloader rolls back
static void verify_task(void *arg) {
    for (int i = 0; i < 60; i++) {
        if (bridgeWifiIp(NULL, 0)) {
            esp_ota_mark_app_valid_cancel_rollback();
            vTaskDelete(NULL);
            return;
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    ESP_LOGE(TAG, "no Wi-Fi with the new firmware: rolling back");
    esp_ota_mark_app_invalid_rollback_and_reboot();
    vTaskDelete(NULL);
}

void otaStart(void) {
    esp_ota_img_states_t state;
    if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK &&
        state == ESP_OTA_IMG_PENDING_VERIFY)
        xTaskCreate(verify_task, "ota_verify", 3072, NULL, 5, NULL);

    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.recv_wait_timeout = 10;
    httpd_handle_t srv;
    if (httpd_start(&srv, &cfg) != ESP_OK) {
        ESP_LOGE(TAG, "no HTTP server");
        return;
    }
    const httpd_uri_t status = {.uri = "/", .method = HTTP_GET, .handler = status_get};
    const httpd_uri_t s3 = {.uri = "/update/s3", .method = HTTP_POST, .handler = update_s3_post};
    httpd_register_uri_handler(srv, &status);
    const httpd_uri_t c6 = {.uri = "/update/c6", .method = HTTP_POST, .handler = update_c6_post};
    httpd_register_uri_handler(srv, &s3);
    httpd_register_uri_handler(srv, &c6);
}
