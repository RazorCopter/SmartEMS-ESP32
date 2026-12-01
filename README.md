<div align="center">

# ⚡ SmartEMS-ESP32

**Autonomous Edge Energy Management System (EMS) Firmware for ESP32-S3 & Afore Hybrid Inverters**

[![Firmware](https://img.shields.io/badge/firmware-v5.2.7--live--ESP32-00d4aa?style=for-the-badge)](https://github.com/RazorCopter/SmartEMS-ESP32)
[![Platform](https://img.shields.io/badge/ESP32--S3-Waveshare%201CH%20Relay-3b82f6?style=for-the-badge&logo=espressif&logoColor=white)](https://www.waveshare.com/esp32-s3-relay-1ch.htm)
[![Protocol](https://img.shields.io/badge/RS485-Modbus%20RTU-f59e0b?style=for-the-badge)](#rs485-resilience--failsafe-architecture)
[![Companion](https://img.shields.io/badge/Dashboard-SmartEMS--Companion-10b981?style=for-the-badge)](https://github.com/RazorCopter/SmartEMS-Companion)
[![License](https://img.shields.io/badge/license-MIT-64748b?style=for-the-badge)](LICENSE)

*100% local, deterministic, zero-cloud inverter control with predictive solar scheduling, hardware failsafe auto-recovery, ECDSA-signed OTA, and native Home Assistant MQTT Auto-Discovery.*

</div>

---

## ✨ Highlights

| Capability | Details |
| :--- | :--- |
| **Deterministic 1 Hz EMS Core** | Runs entirely on the ESP32-S3 with zero cloud dependency: `SELF_USE`, `CHARGE_FIRST` (Surplus-only / All-PV / Grid), `TARGET_SOC`, `MAINTENANCE`, `NATIVE_INVERTER`, and `SAFE_MODE`. |
| **Predictive & Weather-Aware** | Consumes Home Assistant solar forecasts, forecast ratio, load profiles, and configurable **Fog Protection** (`spread_c`, radiation, sticky hysteresis) to dynamically raise minimum SOC and modulate charge current. |
| **Native Self-Use Delegation** | Automatically delegates idle Self-Use to the inverter's native loop (`0x09C4 = 0`) with daily switch-budget & cooldown guards to preserve EEPROM/relay longevity. |
| **Industrial RS485 Resilience** | `500 ms` RTU timeout, `300 ms` post-timeout drain window (`late_frame_discarded`), 3-strike second-master debounce, exponential recovery backoff (`2s → 5s → 15s → 60s`), and `6000 ms` channel grace period. |
| **Failsafe Auto-Recovery & Breaker** | Separates NVS-persisted `desired_mode` from `runtime_state` (`LIVE_ACTIVE` / `LIVE_FAILSAFE_HOLD` / `SHADOW`). Auto-recovers after `45 s` of clean telemetry; latches `LIVE_FAULT_LATCHED` only on `≥ 4` faults/15m or `> 5 min` continuous outage. |
| **Signed OTA & Dual Build Targets** | ECDSA P-256 signed OTA with automatic rollback protection (`ota_state: valid`), plus a strict compile-time **read-only** target (`waveshare-1ch-v51`) verified to contain **0 Modbus write symbols**. |

---

## 🏗️ System Architecture

```mermaid
flowchart LR
    INV["Afore Hybrid Inverter<br/>(AF5K-SL · RS485 Modbus RTU)"]
    ESP["Waveshare ESP32-S3<br/>SmartEMS Firmware v5.2.7"]
    MQTT["MQTT Broker<br/>(Mosquitto)"]
    HA["Home Assistant<br/>(Auto-Discovery + Forecasts)"]
    COMP["SmartEMS-Companion<br/>(Emerald Control Dashboard)"]

    INV <-->|"FC04 Poll (1 Hz)<br/>FC03/FC10 Control"| ESP
    ESP <-->|"Telemetry · EMS State<br/>Manual · Diagnostics"| MQTT
    MQTT <--> HA
    MQTT <--> COMP
    COMP <-->|"REST /api/v1/*<br/>(Basic Auth + CSRF)"| ESP
```

---

## 🛡️ RS485 Resilience & Failsafe State Machine

```mermaid
stateDiagram-v2
    [*] --> SHADOW: Boot (desired_mode=SHADOW)
    [*] --> LIVE_ACTIVE: Boot Auto-Resume (NVS desired_mode=LIVE)

    SHADOW --> LIVE_ACTIVE: POST /api/v1/manual (mode=LIVE)
    LIVE_ACTIVE --> SHADOW: POST /api/v1/manual (mode=SHADOW)

    LIVE_ACTIVE --> LIVE_FAILSAFE_HOLD: Bus Halted / Stale Telemetry / Write Fault
    LIVE_FAILSAFE_HOLD --> LIVE_ACTIVE: 45s Clean Telemetry & 0 New Modbus Errors (LIVE_AUTO_RECOVERED)
    LIVE_FAILSAFE_HOLD --> SHADOW: >=4 Faults in 15m OR >5m Hold (LIVE_FAULT_LATCHED)
```

- **Safe Fallback:** Entering `LIVE_FAILSAFE_HOLD` immediately suspends setpoint writes and releases the inverter to native Self-Use (`0x09C4 = 0`) as soon as the bus is free.
- **Persistent Mode:** `desired_mode` is stored in NVS (`afore-v51/live-mode-v1`), surviving reboots and OTA updates cleanly.

---

## 🔌 Hardware Target

| Component | Specification |
| :--- | :--- |
| **Board** | Waveshare ESP32-S3-Relay-1CH (8 MB PSRAM, 16 MB Flash, DIN-rail enclosure) |
| **RS485 Transceiver** | Onboard isolated half-duplex RS485 (`9600 8N1`, Slave ID `1`) |
| **AUX1 Relay** | GPIO 47 (active-high, safety-gated with configurable TTL auto-off) |
| **RTC** | Onboard I2C RTC synced with NTP |

---

## 🚀 Build, Test & OTA Deployment

### Prerequisites
- [PlatformIO CLI](https://platformio.org/)
- Python 3.10+ (`cryptography` for signed OTA)
- `g++` (C++20) for host unit tests

### 1. Run Host Unit Tests
```powershell
g++ -std=c++20 -Wall -Wextra -Werror -Isrc test\host\test_rs485_failsafe.cpp -o test_rs485_failsafe.exe
.\test_rs485_failsafe.exe
```

### 2. Build Firmware Targets
```powershell
# Read-only shadow target (verified 0 Modbus write symbols)
pio run -e waveshare-1ch-v51

# Full LIVE control target (v5.2.7-live-ESP32)
pio run -e waveshare-1ch-v51-live-trial
```

### 3. Deploy Signed OTA Update
```powershell
python -u tools\v51_ota.py 10.0.0.110 .pio\build\waveshare-1ch-v51-live-trial\firmware.bin
```
The OTA script signs the binary with `%LOCALAPPDATA%\AforeEMS\v51-prototype\ota-signing-key.pem`, uploads to `/api/v1/ota`, and waits for the device to reboot and confirm `ota_state: valid`.

---

## 🌐 REST & MQTT API Reference

All state-changing REST requests require HTTP Basic Auth (`admin`) and the anti-CSRF header `X-Requested-With: AforeEMS`.

| Endpoint / Topic | Purpose |
| :--- | :--- |
| `GET /api/v1/health` | Firmware version, OTA slot/state, heap/PSRAM, CPU %, per-task stack watermarks |
| `GET /api/v1/telemetry` | Live FC04 inverter metrics, channel freshness (`age_ms`), `late_frame_discarded`, `telemetry_valid` |
| `GET /api/v1/manual` | `operating_mode`, `desired_mode`, `runtime_state`, `fault_count_15m`, `live_lock`, `aux1` |
| `POST /api/v1/manual` | Switch mode (`{"action":"mode","payload":{"mode":"LIVE"\|"SHADOW"}}`) or toggle `aux` |
| `GET / POST /api/v1/policy` | Read/update EMS policy, seasonal SOC floors, Fog Protection, and overrides |
| `afore/afore-ems/v1/telemetry` | Periodic MQTT telemetry + HA Auto-Discovery entities |
| `afore/afore-ems/v1/system/manual` | Retained MQTT operating mode & failsafe status |

---

## 🔗 Ecosystem

- **[SmartEMS-Companion](https://github.com/RazorCopter/SmartEMS-Companion)** — Emerald Control real-time dashboard, historical analytics, Telegram alerts, MQTT energy publisher, and remote EMS Settings UI.
