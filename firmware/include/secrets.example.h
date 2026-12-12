// Copy this file to secrets.h (same folder) and fill in your values.
// secrets.h is listed in .gitignore and must never be committed.
//
// These compile-time values are a development convenience. A production
// build should provision credentials per device (e.g. NVS written during
// manufacturing or a provisioning app) - see docs/SECURITY.md.
#pragma once

// Wi-Fi network the watch joins (2.4 GHz). Leave empty to run without Wi-Fi.
#define ELMA_WIFI_SSID ""
#define ELMA_WIFI_PASSWORD ""

// Control center base URL, e.g. "http://192.168.1.20:8710". Empty = disabled.
#define ELMA_HUB_URL ""
// Bearer token the watch presents to the control center.
#define ELMA_HUB_TOKEN ""
// Bearer token cameras must present to the watch. Empty = no camera auth
// (only acceptable on an isolated test network).
#define ELMA_CAMERA_TOKEN ""

// Optional fixed device id. Empty = derived from the Wi-Fi MAC address.
#define ELMA_DEVICE_ID ""

// Port of the watch API (the simulator uses 8711 too).
#define ELMA_API_PORT 8711

// Reporting-day offset from UTC in minutes (e.g. 60 for CET in winter).
#define ELMA_TZ_OFFSET_MIN 0

// NTP server used to set the wall clock.
#define ELMA_NTP_SERVER "pool.ntp.org"
