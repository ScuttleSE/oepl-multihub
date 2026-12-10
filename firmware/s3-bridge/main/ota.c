// Updates over Wi-Fi: a small HTTP server on port 80.
//   GET  /             status as JSON (model, hub, firmware version, running slot); the addon reads the model
//   POST /update/s3    body = a bridge firmware (.bin): written to the other OTA slot, then reboot.
// With rollback on, a new firmware that doesn't get Wi-Fi up within a minute is rolled back on the next boot.
#include <stdio.h>
#include <string.h>

#include "esp_app_desc.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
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
    httpd_register_uri_handler(srv, &s3);
}
