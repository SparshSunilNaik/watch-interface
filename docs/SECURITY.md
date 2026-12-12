# Security notes

Scope: a demonstration-grade system for one orchard team on a private
network. This document states what is protected, what is not, and what a
production deployment must add.

## 1. What is in place

| Area | Measure |
|---|---|
| Authentication | Bearer tokens: camera → watch (`ELMA_CAMERA_TOKEN`), watch → control center (`ELMA_HUB_TOKEN`). Compared in constant time (C++ `const_time_equal`, Python `hmac.compare_digest`). |
| Secrets handling | No credentials in the repository. Simulator and services read tokens from environment variables only (never command-line flags, which other local users can see). The demo launcher generates random 192-bit tokens into `.demo\secrets.env` (git-ignored). Firmware secrets live in `firmware/include/secrets.h` (git-ignored; template `secrets.example.h`). |
| Network exposure | Every service binds to 127.0.0.1 by default. LAN exposure needs an explicit `-Lan` / `--host 0.0.0.0`. No firewall rules are created by any script. |
| Debug/demo controls | Simulator `/debug/*` endpoints answer 403 to non-loopback clients and can be disabled (`--no-debug-api`). The control center's `/admin/outage` switch is loopback-only. The camera console refuses non-loopback binding without `--lan`. |
| Input validation | Strict schemas on both sides: size limits (4 KB watch, 512 KB control center), JSON nesting limit, identifier pattern, typed fields, unknown fields rejected, timestamps with time zone, numeric ranges. Invalid input never changes state. |
| Resource limits | Bounded request bodies, bounded response reads (4 KB) and timeouts on the watch, bounded queues (decision ring 64, record cap, request log 2000 rows), batch size ≤ 20 (≤ 500 accepted). |
| Integrity | CRC-32 per stored record line, atomic state-file replacement, torn-write repair, idempotent ingestion. |
| Dependencies | Pinned versions; toolchain archives verified by SHA-256; C++ dependencies fetched with `URL_HASH`. |

## 2. Known gaps (must be addressed before production)

1. **No transport encryption.** All traffic is plain HTTP; anyone on the same
   network can read and replay requests and capture tokens. Production needs
   TLS (or an encrypted link layer such as WPA2/3 on a dedicated network plus
   application-level message authentication). On the ESP32,
   `esp_http_client` supports TLS with a pinned CA; `esp_http_server` supports
   HTTPS at a significant RAM cost.
2. **Static shared tokens.** One token per role, no rotation, no per-device
   identity. Production should provision per-device credentials (e.g. in NVS
   during manufacturing, or via a provisioning app) and support revocation.
3. **Compile-time Wi-Fi credentials** in the firmware (`secrets.h`).
   Production needs a provisioning flow (BLE / SoftAP / QR) and NVS encryption.
4. **Control-center query endpoints are unauthenticated** in the mock (the
   dashboard is same-origin). A real control center needs user
   authentication and authorisation.
5. **No replay protection beyond idempotency.** Re-sent events cannot double
   count, but a captured token allows new fake events.
6. **Firmware hardening not done:** secure boot, flash encryption, signed OTA
   updates, disabling the USB-serial console in production builds.
7. **Personal data:** the system stores no worker identity. `device_id` and
   `camera_id` may become personal data once assigned to people; define
   retention and access rules before that happens. Demo databases (`.demo/`)
   are git-ignored.

## 3. Reporting

Security questions about this code base: contact the Elma Labs engineering
lead (see [HANDOVER.md](HANDOVER.md)).
