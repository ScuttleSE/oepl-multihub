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
