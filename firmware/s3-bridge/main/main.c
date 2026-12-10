// OEPL S3 bridge: turns an ESP32-S3 + ESP32-C6 access point board (Mini-AP v3 and similar) into a Wi-Fi hub
// for the OEPL Multihub addon. The C6 runs the hub firmware with the UART host link; this firmware passes
// the bytes between one TCP client (the addon) and the C6's UART, unchanged.
//
// The only thing it adds is the baud rate. The link starts in ASCII at 115200; after the host's FRM1 the C6
// answers ACK>, waits V2_SWITCH_DELAY_MS and switches to 2 Mbaud. Over TCP the host never changes speed, so
// the bridge does it here at the same moment. The C6 goes back to 115200 after V2_LINK_LOST_MS without host
// frames; the bridge follows. If the host starts again with RDY? while the bridge is at 2 Mbaud, the two sides
// disagree: the bridge resets the C6, which then starts at 115200.
#include <stdio.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "mdns.h"
#include "nvs_flash.h"
#include "bridge.h"

static const char *TAG = "BRIDGE";

#define C6_UART UART_NUM_1
#define ASCII_BAUD 115200
#define V2_BAUD 2000000
#define V2_SWITCH_DELAY_MS 20
#define V2_LINK_LOST_MS 5000
#define TX_TIMEOUT_MS 50

static SemaphoreHandle_t clientMutex;
static int clientSock = -1;
static char clientIp[16] = "";
static volatile uint64_t bytesToC6 = 0, bytesFromC6 = 0;

static SemaphoreHandle_t uartMutex;
static volatile bool c6Held = false;          // the C6 is being flashed
static volatile bool fast = false;           // the UART is at 2 Mbaud
static volatile bool frm1Sent = false;       // the host sent FRM1: the next ACK> from the C6 switches
static volatile int64_t lastHostByteUs = 0;  // for following the C6's fallback to ASCII

// --- C6 control and UART ----------------------------------------------------------------------------

static void setBaud(int baud) {
    xSemaphoreTake(uartMutex, portMAX_DELAY);
    uart_wait_tx_done(C6_UART, pdMS_TO_TICKS(20));
    uart_set_baudrate(C6_UART, baud);
    uart_flush_input(C6_UART);
    fast = baud == V2_BAUD;
    xSemaphoreGive(uartMutex);
    ESP_LOGW(TAG, "C6 link at %d baud", baud);
}

static void resetC6(void) {
    ESP_LOGW(TAG, "resetting the C6");
    gpio_set_level(CONFIG_BRIDGE_C6_BOOT, 1);  // GPIO9 high: normal boot
    gpio_set_level(CONFIG_BRIDGE_C6_EN, 0);
    vTaskDelay(pdMS_TO_TICKS(50));
    frm1Sent = false;
    setBaud(ASCII_BAUD);
    gpio_set_level(CONFIG_BRIDGE_C6_EN, 1);
}

static void c6Init(void) {
    const gpio_config_t io = {.pin_bit_mask = (1ULL << CONFIG_BRIDGE_C6_EN) | (1ULL << CONFIG_BRIDGE_C6_BOOT),
                              .mode = GPIO_MODE_OUTPUT};
    gpio_config(&io);
    const uart_config_t cfg = {.baud_rate = ASCII_BAUD, .data_bits = UART_DATA_8_BITS, .parity = UART_PARITY_DISABLE,
                               .stop_bits = UART_STOP_BITS_1, .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
                               .source_clk = UART_SCLK_DEFAULT};
    ESP_ERROR_CHECK(uart_driver_install(C6_UART, 8192, 4096, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(C6_UART, &cfg));
    ESP_ERROR_CHECK(uart_set_pin(C6_UART, CONFIG_BRIDGE_C6_TX, CONFIG_BRIDGE_C6_RX, UART_PIN_NO_CHANGE,
                                 UART_PIN_NO_CHANGE));
    // a short idle gap ends a read: frames go out to the host without waiting for a full buffer
    uart_set_rx_timeout(C6_UART, 2);
    resetC6();
}

static void sendToHost(const uint8_t *data, size_t len) {
    xSemaphoreTake(clientMutex, portMAX_DELAY);
    const int sock = clientSock;
    while (sock >= 0 && len) {
        const int n = send(sock, data, len, 0);
        if (n <= 0) break;  // timeout or error: the frame is lost, the protocol retransmits
        data += n;
        len -= n;
    }
    xSemaphoreGive(clientMutex);
}

static void c6_rx_task(void *arg) {
    static uint8_t buf[2048];
    char tail[4] = {0};
    for (;;) {
        const int n = uart_read_bytes(C6_UART, buf, sizeof(buf), pdMS_TO_TICKS(5));
        if (n <= 0) continue;
        bytesFromC6 += n;
        sendToHost(buf, n);
        if (!frm1Sent) continue;
        for (int i = 0; i < n; i++) {
            memmove(tail, tail + 1, 3);
            tail[3] = (char) buf[i];
            if (memcmp(tail, "ACK>", 4) == 0) {
                memset(tail, 0, sizeof(tail));
                frm1Sent = false;
                vTaskDelay(pdMS_TO_TICKS(V2_SWITCH_DELAY_MS));
                setBaud(V2_BAUD);
                lastHostByteUs = esp_timer_get_time();
                break;
            }
        }
    }
}

// The C6 drops to ASCII after V2_LINK_LOST_MS without frames from the host
static void watch_task(void *arg) {
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(100));
        if (fast && esp_timer_get_time() - lastHostByteUs > V2_LINK_LOST_MS * 1000LL) setBaud(ASCII_BAUD);
    }
}

// --- TCP server ---------------------------------------------------------------------------------------

static void setLed(int on) {
    if (CONFIG_BRIDGE_LED >= 0) gpio_set_level(CONFIG_BRIDGE_LED, on);
}

static void setClient(int sock) {
    xSemaphoreTake(clientMutex, portMAX_DELAY);
    if (clientSock >= 0) {
        shutdown(clientSock, SHUT_RDWR);
        close(clientSock);
    }
    clientSock = sock;
    xSemaphoreGive(clientMutex);
    setLed(sock >= 0);
}

static void client_rx_task(void *arg) {
    const int sock = (int) arg;
    uint8_t buf[1024];
    for (;;) {
        const int n = recv(sock, buf, sizeof(buf), 0);
        if (n <= 0) break;
        if (c6Held) continue;
        // The ASCII commands come alone: the host waits for each answer
        if (n == 4 && memcmp(buf, "RDY?", 4) == 0 && fast) {
            resetC6();
            vTaskDelay(pdMS_TO_TICKS(300));  // the C6 boots; the host repeats RDY?
            continue;
        }
        if (n == 4 && memcmp(buf, "FRM1", 4) == 0 && !fast) frm1Sent = true;
        lastHostByteUs = esp_timer_get_time();
        bytesToC6 += n;
        xSemaphoreTake(uartMutex, portMAX_DELAY);
        uart_write_bytes(C6_UART, buf, n);
        xSemaphoreGive(uartMutex);
    }
    xSemaphoreTake(clientMutex, portMAX_DELAY);
    if (clientSock == sock) {
        close(sock);
        clientSock = -1;
        clientIp[0] = 0;
        setLed(0);
        ESP_LOGW(TAG, "host disconnected");
    }
    xSemaphoreGive(clientMutex);
    vTaskDelete(NULL);
}

static void server_task(void *arg) {
    const int srv = socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
    const int one = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    struct sockaddr_in addr = {.sin_family = AF_INET, .sin_port = htons(CONFIG_BRIDGE_TCP_PORT),
                               .sin_addr.s_addr = htonl(INADDR_ANY)};
    if (bind(srv, (struct sockaddr *) &addr, sizeof(addr)) != 0 || listen(srv, 1) != 0) {
        ESP_LOGE(TAG, "can't listen on port %d", CONFIG_BRIDGE_TCP_PORT);
        vTaskDelete(NULL);
        return;
    }
    for (;;) {
        struct sockaddr_in peer;
        socklen_t plen = sizeof(peer);
        const int sock = accept(srv, (struct sockaddr *) &peer, &plen);
        if (sock < 0) continue;
        if (c6Held) {  // the C6 is being flashed
            close(sock);
            continue;
        }
        setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
        setsockopt(sock, SOL_SOCKET, SO_KEEPALIVE, &one, sizeof(one));
        const int idle = 5, intvl = 2, cnt = 3;
        setsockopt(sock, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof(idle));
        setsockopt(sock, IPPROTO_TCP, TCP_KEEPINTVL, &intvl, sizeof(intvl));
        setsockopt(sock, IPPROTO_TCP, TCP_KEEPCNT, &cnt, sizeof(cnt));
        const struct timeval tv = {.tv_sec = 0, .tv_usec = TX_TIMEOUT_MS * 1000};
        setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
        char ip[16];
        inet_ntoa_r(peer.sin_addr, ip, sizeof(ip));
        ESP_LOGW(TAG, "host connected from %s", ip);
        setClient(sock);
        strlcpy(clientIp, ip, sizeof(clientIp));
        xTaskCreate(client_rx_task, "host_rx", 4096, (void *) sock, 12, NULL);
    }
}

// --- Wi-Fi --------------------------------------------------------------------------------------------

#define WIFI_GOT_IP BIT0
static EventGroupHandle_t wifiEvents;
static esp_netif_t *staNetif;
static volatile bool scanning = false;
static volatile uint8_t lastReason = 0;

static void wifi_event(void *arg, esp_event_base_t base, int32_t id, void *data) {
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        wifi_config_t wc;
        if (esp_wifi_get_config(WIFI_IF_STA, &wc) == ESP_OK && wc.sta.ssid[0]) esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        const wifi_event_sta_disconnected_t *d = data;
        xEventGroupClearBits(wifiEvents, WIFI_GOT_IP);
        lastReason = d->reason;
        ESP_LOGW(TAG, "Wi-Fi disconnected (reason %d), reconnecting", d->reason);
        vTaskDelay(pdMS_TO_TICKS(500));
        if (!scanning) esp_wifi_connect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        xEventGroupSetBits(wifiEvents, WIFI_GOT_IP);
        const ip_event_got_ip_t *e = data;
        ESP_LOGW(TAG, "Wi-Fi up: " IPSTR, IP2STR(&e->ip_info.ip));
    }
}

void bridgeHostname(char *buf, size_t len) {
    if (strlen(CONFIG_BRIDGE_HOSTNAME)) {
        snprintf(buf, len, "%s", CONFIG_BRIDGE_HOSTNAME);
        return;
    }
    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    snprintf(buf, len, "oepl-hub-%02x%02x", mac[4], mac[5]);
}

static void wifiStart(void) {
    wifiEvents = xEventGroupCreate();
    ESP_ERROR_CHECK(esp_netif_init());
    staNetif = esp_netif_create_default_wifi_sta();
    char name[32];
    bridgeHostname(name, sizeof(name));
    esp_netif_set_hostname(staNetif, name);

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event, NULL));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));

    // Credentials from the build if given, otherwise what the Wi-Fi driver stored in NVS (also by the stock AP)
    wifi_config_t wc = {0};
    if (strlen(CONFIG_BRIDGE_WIFI_SSID)) {
        strlcpy((char *) wc.sta.ssid, CONFIG_BRIDGE_WIFI_SSID, sizeof(wc.sta.ssid));
        strlcpy((char *) wc.sta.password, CONFIG_BRIDGE_WIFI_PASSWORD, sizeof(wc.sta.password));
        wc.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
        wc.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wc));
    } else if (esp_wifi_get_config(WIFI_IF_STA, &wc) != ESP_OK || wc.sta.ssid[0] == 0) {
        ESP_LOGE(TAG, "no Wi-Fi credentials: set them with the installer (Improv Serial)");
    }
    ESP_ERROR_CHECK(esp_wifi_start());
    esp_wifi_set_ps(WIFI_PS_NONE);  // the host's ACKs must not wait for a DTIM beacon

    if (mdns_init() == ESP_OK) {
        mdns_hostname_set(name);
        mdns_instance_name_set("OpenEPaperLink hub");
        mdns_txt_item_t txt[] = {{"model", CONFIG_BRIDGE_MODEL}, {"fw", CONFIG_BRIDGE_FW_VERSION}};
        mdns_service_add(NULL, "_oepl-hub", "_tcp", CONFIG_BRIDGE_TCP_PORT, txt, 2);
    }
    ESP_LOGW(TAG, "hub %s, TCP port %d", name, CONFIG_BRIDGE_TCP_PORT);
}

bool bridgeWifiConnect(const char *ssid, const char *password, uint32_t timeoutMs) {
    wifi_config_t wc = {0};
    strlcpy((char *) wc.sta.ssid, ssid, sizeof(wc.sta.ssid));
    strlcpy((char *) wc.sta.password, password, sizeof(wc.sta.password));
    wc.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    wc.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    esp_wifi_disconnect();
    xEventGroupClearBits(wifiEvents, WIFI_GOT_IP);
    lastReason = 0;
    if (esp_wifi_set_config(WIFI_IF_STA, &wc) != ESP_OK) return false;
    esp_wifi_connect();
    return xEventGroupWaitBits(wifiEvents, WIFI_GOT_IP, pdFALSE, pdTRUE, pdMS_TO_TICKS(timeoutMs)) & WIFI_GOT_IP;
}

uint8_t bridgeWifiLastReason(void) { return lastReason; }

bool bridgeWifiScanStart(void) {
    scanning = true;
    if (!(xEventGroupGetBits(wifiEvents) & WIFI_GOT_IP)) esp_wifi_disconnect();
    for (int i = 0; i < 10; i++) {
        wifi_scan_config_t sc = {0};
        if (esp_wifi_scan_start(&sc, true) == ESP_OK) return true;
        vTaskDelay(pdMS_TO_TICKS(300));
    }
    return false;
}

void bridgeWifiScanDone(void) {
    scanning = false;
    wifi_config_t wc;
    if (!(xEventGroupGetBits(wifiEvents) & WIFI_GOT_IP) && esp_wifi_get_config(WIFI_IF_STA, &wc) == ESP_OK &&
        wc.sta.ssid[0])
        esp_wifi_connect();
}

bool bridgeWifiIp(char *buf, size_t len) {
    if (!(xEventGroupGetBits(wifiEvents) & WIFI_GOT_IP)) return false;
    if (buf) {
        esp_netif_ip_info_t ip;
        if (esp_netif_get_ip_info(staNetif, &ip) != ESP_OK) return false;
        snprintf(buf, len, IPSTR, IP2STR(&ip.ip));
    }
    return true;
}

void bridgeC6Hold(void) {
    c6Held = true;
    setClient(-1);
}

void bridgeC6Restart(void) {
    gpio_config_t io = {.pin_bit_mask = (1ULL << CONFIG_BRIDGE_C6_EN) | (1ULL << CONFIG_BRIDGE_C6_BOOT),
                        .mode = GPIO_MODE_OUTPUT};
    gpio_config(&io);
    resetC6();
    c6Held = false;
}

// --- start --------------------------------------------------------------------------------------------

void bridgeStatus(bridge_status_t *st) {
    memset(st, 0, sizeof(*st));
    bridgeHostname(st->hostname, sizeof(st->hostname));
    wifi_config_t wc;
    if (esp_wifi_get_config(WIFI_IF_STA, &wc) == ESP_OK) strlcpy(st->ssid, (const char *) wc.sta.ssid, sizeof(st->ssid));
    st->wifiUp = bridgeWifiIp(st->ip, sizeof(st->ip));
    wifi_ap_record_t ap;
    if (st->wifiUp && esp_wifi_sta_get_ap_info(&ap) == ESP_OK) st->rssi = ap.rssi;
    xSemaphoreTake(clientMutex, portMAX_DELAY);
    strlcpy(st->hostIp, clientIp, sizeof(st->hostIp));
    xSemaphoreGive(clientMutex);
    st->fast = fast;
    st->bytesToC6 = bytesToC6;
    st->bytesFromC6 = bytesFromC6;
}

void app_main(void) {
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    if (CONFIG_BRIDGE_LED >= 0) {
        const gpio_config_t led = {.pin_bit_mask = 1ULL << CONFIG_BRIDGE_LED, .mode = GPIO_MODE_OUTPUT};
        gpio_config(&led);
        setLed(0);
    }
    clientMutex = xSemaphoreCreateMutex();
    uartMutex = xSemaphoreCreateMutex();
    c6Init();
    xTaskCreate(c6_rx_task, "c6_rx", 4096, NULL, 13, NULL);
    xTaskCreate(watch_task, "watch", 2048, NULL, 5, NULL);

    wifiStart();
    improvStart();
    displayStart();
    otaStart();
    xTaskCreate(server_task, "host_srv", 4096, NULL, 10, NULL);
}
