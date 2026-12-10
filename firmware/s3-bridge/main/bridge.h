#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool bridgeWifiConnect(const char *ssid, const char *password, uint32_t timeoutMs);  // stores them in NVS
bool bridgeWifiIp(char *buf, size_t len);  // true when connected; the IP address in buf if buf is given
void bridgeHostname(char *buf, size_t len);
bool bridgeWifiScanStart(void);  // pauses reconnecting while it scans; false if the scan can't start
void bridgeWifiScanDone(void);
uint8_t bridgeWifiLastReason(void);  // reason of the last disconnect (wifi_err_reason_t), 0 if none
void improvStart(void);
void displayStart(void);
void otaStart(void);
void bridgeC6Hold(void);     // before flashing the C6: drop the host and stop using the C6 link
void bridgeC6Restart(void);  // after: reset the C6 into its firmware, link back to 115200

typedef struct {
    char hostname[32];
    char ssid[33];
    char ip[16];
    char hostIp[16];  // the connected host, "" if none
    int rssi;
    bool wifiUp;
    bool fast;  // C6 link at 2 Mbaud (protocol v2)
    uint64_t bytesToC6, bytesFromC6;
} bridge_status_t;

void bridgeStatus(bridge_status_t *st);
