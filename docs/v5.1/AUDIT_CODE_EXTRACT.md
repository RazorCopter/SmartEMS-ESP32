# Audit Code Extract — `afore-ems-v51-prototype`

> Estrazione fattuale as-built dal repository `c:\Users\gianv\Documents\Progetti\ESP\afore-ems-v51-prototype` (branch `v51-prototype`, commit base `3fdbe74`).
> Nessuna proposta di fix; solo fatti verificati, discrepanze documentali, tabelle registri/concorrenza e codice sorgente verbatim.

---

## 1. Delta Documentazione vs Codice Reale (As-Built Check)

### 1.1 Versione `V51_BUILD_ID` effettivamente compilata

| File / Ambiente | Valore dichiarato | Note as-built |
|---|---|---|
| `platformio.ini` (`[env:waveshare-1ch-v51]`, riga 473) | `-DV51_BUILD_ID=\"v5.1-console-8-m9b\"` | Usato direttamente nella build SHADOW-only (`waveshare-1ch-v51`). |
| `platformio.ini` (`[env:waveshare-1ch-v51-live-trial]`, righe 493–500) | Eredita `-DV51_BUILD_ID=\"v5.1-console-8-m9b\"` + `-DV51_LIVE_TRIAL=1` | Sovrascritto a preprocessore in `src/v51/live_trial.h`. |
| `src/v51/live_trial.h` (righe 6–8) | `#undef V51_BUILD_ID` → `#define V51_BUILD_ID "v5.2.4-live-ESP32"` | Versione effettivamente compilata in `waveshare-1ch-v51-live-trial`. |
| `platformio.ini` (`[env:waveshare-1ch-v51-ota-failure]`, riga 508) | `-DV51_BUILD_ID=\"v5.1-rollback-test\"` | Usato per test rollback OTA. |
| `docs/v5.1/EMS_ARCHITECTURE_AND_SPECIFICATION.md` (righe 3, 50) | `v5.1-live-trial-5` | **Discrepanza**: documento fermo a `v5.1-live-trial-5`; codice a `v5.2.4-live-ESP32`. |
| `docs/v5.1/IMPLEMENTATION_PLAN_PRIORITY_AND_NATIVE_SELFUSE.md` (riga 3, 99) | Base `v5.1-live-trial-7`, target `v5.1-live-trial-8` | **Discrepanza**: piano precedente allo stato attuale `v5.2.4-live-ESP32`. |

### 1.2 Stato implementazione di `IMPLEMENTATION_PLAN_PRIORITY_AND_NATIVE_SELFUSE.md`

| Voce del Piano | Stato nel Codice Reale | Evidenza puntuale |
|---|---|---|
| **Parte 1 — Polling `Priority.HIGH/LOW` in `v51_reader.cpp`** | **GIÀ IMPLEMENTATA** | `src/drivers/afore/v51_reader.cpp:150–153, 227–228`: sequenza `addresses[] = {507, 2000, 552, 2515}`, `gaps[] = {150, 350, 350}` (`kHighPairGapMs=150`, `kPostPairGapMs=350`, `kPostLowGapMs=350`), rotazione `phase_ = (phase_ + 1) % 3` e `lowIndex_ ^= 1`. Pubblicazione atomica della coppia `507` + `2000` (`gridWords_`, `gridStamp_` applicati in `state_` alla ricezione di `2000`, righe 170–181 e 203–210). |
| **Parte 1 — `grid_batt_skew_ms` in `main.cpp`** | **GIÀ IMPLEMENTATA** | `src/v51/main.cpp:110, 118–119`: log `EnergyState ... grid_batt_skew_ms=%u`. |
| **Parte 1 — Note discrepanza con `EMS_ARCHITECTURE_AND_SPECIFICATION.md`** | **Doc obsoleta** | `EMS_ARCHITECTURE_AND_SPECIFICATION.md:71, 107` dichiara ancora *"Polling FC04 ogni 400 ms"*; il codice reale usa `150 / 350 / 350 ms`. |
| **Parte 2 — Campi `Policy` (`delegateNativeSelfUse`, `nativeSwitchCooldownSec`, `maxModeSwitchesPerDay`)** | **GIÀ IMPLEMENTATA** | `src/v51/shadow_core.h` (`Policy`), `src/v51/ems_runtime.cpp` (campi NVS/REST), `src/v51/dashboard.html`. |
| **Parte 2 — `verifyNativeMode()` / `enterNativeMode()` in `external_ems_actuator.h`** | **GIÀ IMPLEMENTATA** | `src/drivers/afore/external_ems_actuator.h:41–43` (`verifyNativeMode()`), `107–114` (`release()` non scrive `0x09C4` se `mode != kExternalMode`). `enterNativeMode()` delega a `release()` in `LiveActuator`. |
| **Parte 2 — `LiveStatus::NativeDelegated`, `delegateNative()`, `resumeExternal()` in `live_executor.h`** | **GIÀ IMPLEMENTATA** | `src/v51/live_executor.h:11, 34–46, 60–76, 92–98, 119`. In più: `arm(..., bool startNative = false)` permette l'ingresso diretto in `NativeDelegated` senza scrivere `0x09C4` (0 scritture EEPROM). |
| **Parte 2 — Guardia EEPROM `nativeDelegationBudgetAllows` + `live_trial.cpp`** | **GIÀ IMPLEMENTATA (con delta su `nativeMode`)** | `src/v51/live_executor.h:20–24`: richiede `cooldownRemainingMs == 0 && writesToday < maximumWrites && maximumWrites - writesToday >= 2` (riserva almeno 1 cambio per il rientro). **Delta rispetto al piano**: in `src/v51/live_trial.cpp:183, 221` la delega è consentita solo quando `nativeMode == 0` (`0 = SelfUse` verificato su AF5K-SL), mentre il piano/spec citavano `0x09C4 = 1`. |
| **Parte 2 — Campi `/api/v1/manual`** | **GIÀ IMPLEMENTATA** | `src/v51/live_trial.cpp:119–123`: espone `live_delegated_native`, `native_mode`, `mode_switches_today`, `mode_switch_cooldown_remaining_s`. |
| **Extra post-piano presenti in `v5.2.4-live-ESP32`** | **Presenti nel codice, assenti nei 3 doc** | 1) `Policy::surplusDamping` (default `1`) con smorzamento simmetrico in discesa in `ChargeFirst (surplus_only=1)` e compensazione overshoot `+6%` Afore (`min(*priorW_, battery_w)`) in `shadow_core.h`. 2) `authorized()` in `src/v51/remote.cpp:169–174` ritorna sempre `true` (HTTP Basic Auth disabilitata; resta solo firma ECDSA-SHA256 OTA). 3) `writeAndReadBack()` in `external_ems_actuator.h:73–104` esegue fino a `maxReads = 3` tentativi FC03 (mentre `EMS_ARCHITECTURE_AND_SPECIFICATION.md:130–131` indica 1 solo retry su I/O e 0 su mismatch). |

### 1.3 Incongruenze tra `docs/API_SUMMARY.md` e i route handler reali in `src/v51/`

`docs/API_SUMMARY.md` descrive il firmware legacy multi-inverter basato su `ESPAsyncWebServer` + `AsyncTCP` + `espMqttClient` (`[env:waveshare-rs485-can]` / `[env:waveshare-relay-1ch]`). La build `waveshare-1ch-v51` / `waveshare-1ch-v51-live-trial` esclude completamente quei sorgenti (`build_src_filter = -<*> +<v51/...>`) e usa **`esp_http_server` (`httpd`)** + **`esp_mqtt_client` (ESP-IDF)**.

#### Confronto puntuale
- **Server HTTP**: `API_SUMMARY.md:4` dichiara `ESPAsyncWebServer 3.12.1 + AsyncTCP 3.5.0`; `src/v51/remote.cpp:587–595` usa ESP-IDF `httpd_start()` (`stack_size=10240`, `max_uri_handlers=32`, `recv/send_wait_timeout=5s`).
- **Rate limiting (`1 req/s`, HTTP 429)**: documentato in `API_SUMMARY.md:130, 237–241`; **ASSENTE** in tutti i handler `src/v51/` (nessuna occorrenza di `429` o rate limiter in `src/v51/`).
- **Autenticazione HTTP Basic**: documentata come obbligatoria con HTTP 401 in `API_SUMMARY.md:102–107, 126`; in `src/v51/remote.cpp:169–174` `authorized()` restituisce incondizionatamente `true`.
- **Endpoint documentati in `API_SUMMARY.md` ma ASSENTI in `src/v51/`**:
  - `GET /api/v1/status`, `/api/v1/devices`, `/api/v1/devices/<id>*`, `/api/v1/diagnostics`, `/api/v1/drivers`, `/api/v1/discovery`, `/api/v1/capture*`, `/api/v1/registers`
  - `GET/PATCH /api/v1/config`, `/api/v1/config/backup`, `/api/v1/config/restore`
  - `POST /api/v1/actions/*` (`discover`, `capture`, `read-registers`, `poll`, `reboot`, `clear-coredump`, `factory-reset`, `undo-restore`)
  - `POST /api/v1/relays/<n>`, `POST /api/v1/drm/set`
  - `POST /api/v1/provision`, `GET /api/v1/events` (SSE), `GET /api/v1/wifi/scan`, `GET /metrics` (Prometheus)
- **Endpoint REALMENTE registrati in `src/v51/` (29 handler su `max_uri_handlers = 32`)**:

| File | Metodo | URI | Handler |
|---|---|---|---|
| `src/v51/remote.cpp:596–605` | `GET` | `/` | `setupPage` |
| `src/v51/remote.cpp:596–605` | `GET` | `/wifi` | `setupPage` |
| `src/v51/remote.cpp:596–605` | `POST` | `/setup` | `saveStation` |
| `src/v51/remote.cpp:596–605` | `GET` | `/api/v1/health` | `health` |
| `src/v51/remote.cpp:596–605` | `GET` | `/api/v1/logs` | `logResponse` |
| `src/v51/remote.cpp:596–605` | `POST` | `/api/v1/ota` | `updateFirmware` |
| `src/v51/remote.cpp:596–605` | `POST` | `/api/v1/system/admin-password` | `changeAdminPassword` |
| `src/v51/ems_runtime.cpp:672–679` | `GET` | `/api/v1/ems/config` | `getPolicy` |
| `src/v51/ems_runtime.cpp:672–679` | `POST` | `/api/v1/ems/config` | `setPolicy` |
| `src/v51/ems_runtime.cpp:672–679` | `GET` | `/api/v1/ems/policy` | `getPolicy` |
| `src/v51/ems_runtime.cpp:672–679` | `POST` | `/api/v1/ems/policy` | `setPolicy` |
| `src/v51/ems_runtime.cpp:672–679` | `GET` | `/api/v1/ems/replay` | `replay` |
| `src/v51/ems_runtime.cpp:672–679` | `GET` | `/api/v1/ems/replay/m9b` | `replayM9b` |
| `src/v51/m4.cpp:992–1002` | `GET` | `/api/v1/telemetry` | `getTelemetry` |
| `src/v51/m4.cpp:992–1002` | `GET` | `/api/v1/ems/decision` | `getDecision` |
| `src/v51/m4.cpp:992–1002` | `GET` | `/api/v1/ems/decisions` | `getDecisions` |
| `src/v51/m4.cpp:992–1002` | `GET` | `/api/v1/mqtt` | `getBroker` |
| `src/v51/m4.cpp:992–1002` | `POST` | `/api/v1/mqtt` | `saveBroker` |
| `src/v51/m4.cpp:992–1002` | `GET` | `/api/v1/system` | `getSystem` |
| `src/v51/m4.cpp:992–1002` | `POST` | `/api/v1/reboot` | `reboot` |
| `src/v51/m4.cpp:992–1002` | `POST` | `/api/v1/mqtt/test` | `testBroker` |
| `src/v51/m4.cpp:992–1002` | `POST` | `/api/v1/system/wifi-test` | `testWifi` |
| `src/v51/m5.cpp:414–419` | `GET` | `/api/v1/manual` | `getManual` |
| `src/v51/m5.cpp:414–419` | `POST` | `/api/v1/manual` | `postManual` |
| `src/v51/m5.cpp:414–419` | `POST` | `/api/v1/manual/ui` | `postManual` |
| `src/v51/m5.cpp:414–419` | `GET` | `/api/v1/ha/inputs` | `getInputs` |
| `src/v51/clock_service.cpp:241–245` | `GET` | `/api/v1/time` | `getTime` |
| `src/v51/clock_service.cpp:241–245` | `POST` | `/api/v1/time` | `setTimeConfig` |
| `src/v51/clock_service.cpp:241–245` | `POST` | `/api/v1/time/sync` | `syncNow` |

---

## 2. Mappa Completa Registri Modbus (Lettura e Scrittura)

Parametri seriali: **RS485 half-duplex `9600 baud, 8N1`**, Unit ID `1` (`kUnit = 1`), response timeout **`350 ms`** (`kResponseTimeoutMs = 350` in `src/transport/v51_read_only.cpp:17`).

### 2.1 Blocchi e Registri in Lettura — Telemetria (FC04 — `readInputRegisters`)

Generati da `profiles/afore/af5k_sl.toml` → `.pio/build/waveshare-1ch-v51-live-trial/generated/v51_profile_generated.h` e letti da `src/drivers/afore/v51_reader.cpp`.

| Blocco / Registro (Hex) | Decimale | Count / Tipo / Scala | Segnale (`EnergyState`) | Funzione Modbus | Intervallo Polling (ms) | Condizione di attivazione | Memoria Inverter |
|---|---|---|---|---|---|---|---|
| `0x07D2` (probe) | `2002` | `1` / `U16` × `1.0` | `battery.soc` (`soc`) | FC04 | Una tantum al boot (`t >= 11000 ms + 5000 ms`, `otaState == VALID`), backoff `1000 ms` su errore | `!probed_` (`kSocProbe`, `v51_reader.cpp:19, 154`) | Volatile (RAM / Input) |
| **Blocco `0x01FB`** | **`507..530`** | **`24` reg** | — | **FC04** | **`~850 ms + TX/RX`** (Step 0 HIGH → gap `150 ms` prima di Step 1; `1000 ms` su errore) | `probed_ == true`, `phase_ == 0` (bufferizzato in `gridWords_`, pubblicato con Blocco `2000`) | Volatile (RAM / Input) |
| ↳ `0x01FB` | `507` | `U16` × `0.1` (V) | `ac.phase_l1.voltage` (`voltage`) | FC04 | idem Blocco `507` | idem | Volatile (RAM / Input) |
| ↳ `0x0201` | `513` | `U16` × `0.01` (Hz) | `ac.frequency` (`frequency`) | FC04 | idem Blocco `507` | idem | Volatile (RAM / Input) |
| ↳ `0x020A..0x020B` | `522..523` | `S32` × `1.0` (W) | `ac.power.total` (`inverter`) | FC04 | idem Blocco `507` | idem | Volatile (RAM / Input) |
| ↳ `0x0211..0x0212` | `529..530` | `S32` × `1.0` (W) | `grid.power` (`grid`) | FC04 | idem Blocco `507` | idem | Volatile (RAM / Input) |
| **Blocco `0x07D0`** | **`2000..2008`** | **`9` reg** | — | **FC04** | **`~850 ms + TX/RX`** (Step 1 HIGH → gap `350 ms` prima di Step 2; `1000 ms` su errore) | `probed_ == true`, `phase_ == 1` | Volatile (RAM / Input) |
| ↳ `0x07D1` | `2001` | `S16` × `0.1` (°C) | `battery.temperature` (`batteryTemp`) | FC04 | idem Blocco `2000` | idem | Volatile (RAM / Input) |
| ↳ `0x07D2` | `2002` | `U16` × `1.0` (%) | `battery.soc` (`soc`) | FC04 | idem Blocco `2000` | idem | Volatile (RAM / Input) |
| ↳ `0x07D3` | `2003` | `U16` × `1.0` (%) | `battery.soh` (`soh`) | FC04 | idem Blocco `2000` | **Hardcoded** in `v51_reader.cpp:185–194` (`words[3]`), NON presente in `af5k_sl.toml` | Volatile (RAM / Input) |
| ↳ `0x07D4` | `2004` | `U16` × `0.1` (V) | `battery.voltage` (`batteryVoltage`) | FC04 | idem Blocco `2000` | idem | Volatile (RAM / Input) |
| ↳ `0x07D5` | `2005` | `S16` × `-0.01` (A) | `battery.current` (`batteryCurrent`) | FC04 | idem Blocco `2000` | idem | Volatile (RAM / Input) |
| ↳ `0x07D7..0x07D8` | `2007..2008` | `S32` × `-1.0` (W) | `battery.power` (`battery`) | FC04 | idem Blocco `2000` | idem (`scale = -1` per convenzione positiva = carica) | Volatile (RAM / Input) |
| **Blocco `0x0228`** | **`552..560`** | **`9` reg** | — | **FC04** | **`~1700 ms + TX/RX`** (Step 2 LOW, cicli pari `lowIndex_ == 0`; gap `350 ms`) | `probed_ == true`, `phase_ == 2`, `lowIndex_ == 0` | Volatile (RAM / Input) |
| ↳ `0x0229..0x022A` | `553..554` | `U32` × `1.0` (W) | `dc.power.total` (`pv`) | FC04 | idem Blocco `552` | idem | Volatile (RAM / Input) |
| ↳ `0x022B` | `555` | `U16` × `0.1` (V) | `dc.mppt_1.voltage` (`pv1v`) | FC04 | idem Blocco `552` | idem | Volatile (RAM / Input) |
| ↳ `0x022C` | `556` | `U16` × `0.01` (A) | `dc.mppt_1.current` (`pv1a`) | FC04 | idem Blocco `552` | idem | Volatile (RAM / Input) |
| ↳ `0x022D` | `557` | `U16` × `1.0` (W) | `dc.mppt_1.power` (`pv1w`) | FC04 | idem Blocco `552` | idem | Volatile (RAM / Input) |
| ↳ `0x022E` | `558` | `U16` × `0.1` (V) | `dc.mppt_2.voltage` (`pv2v`) | FC04 | idem Blocco `552` | idem | Volatile (RAM / Input) |
| ↳ `0x022F` | `559` | `U16` × `0.01` (A) | `dc.mppt_2.current` (`pv2a`) | FC04 | idem Blocco `552` | idem | Volatile (RAM / Input) |
| ↳ `0x0230` | `560` | `U16` × `1.0` (W) | `dc.mppt_2.power` (`pv2w`) | FC04 | idem Blocco `552` | idem | Volatile (RAM / Input) |
| **Blocco `0x09D3`** | **`2515`** | **`1` reg (`S16` × `0.1` °C)** | `inverter.temperature` (`temperature`) | **FC04** | **`~1700 ms + TX/RX`** (Step 2 LOW, cicli dispari `lowIndex_ == 1`; gap `350 ms`) | `probed_ == true`, `phase_ == 2`, `lowIndex_ == 1` | Volatile (RAM / Input) |

### 2.2 Registri di Controllo External EMS — Lettura (FC03) e Scrittura (FC10)

Definiti in `src/drivers/afore/external_ems_actuator.h` e `src/drivers/afore/external_ems_frame.h`. Compilati **solo** con `-DV51_LIVE_TRIAL=1`. Nessuna funzione FC06 è usata (`buildWriteMultipleRegisters` usa sempre **FC10**, `0x10`).

| Registro (Hex) | Decimale | Count / Tipo | Funzione Modbus | Intervallo / Frequenza | Condizioni di attivazione | Memoria Inverter |
|---|---|---|---|---|---|---|
| `0x09C4` (`kMode`) | `2500` | `1` / `U16` (`0`=SelfUse, `1`=ChgFst, `5`=ExtEms) | **FC03** (lettura) | Su `PREFLIGHT`, `Start`, `enterExternalBatteryControl()`, `isExternalBatteryControl()` (prima di ogni scrittura `0x0A09`), `release()`, e ogni **`30000 ms`** (`kHeartbeatMs`) in `NativeDelegated` | `V51_LIVE_TRIAL` attivo (`ownsBus() == true`) | **Persistente (EEPROM)** |
| `0x09C4` (`kMode`) | `2500` | `1` / `U16` (`5` o `nativeMode_`) | **FC10** (scrittura, 11 byte) | Solo su transizioni di stato: `Start` (`!safeForNative`), `delegateNative()` (protetto da cooldown `nativeSwitchCooldownSec` default `1800 s` e budget `maxModeSwitchesPerDay` default `8`), `resumeExternal()`, `release()` (solo se `mode == 5`) | `V51_LIVE_TRIAL` attivo; `release()` salta la scrittura se `0x09C4 != 5` | **Persistente (EEPROM)** |
| `0x0A08` (`kControlType`) | `2568` | `1` / `U16` (atteso `0` = battery power) | **FC03** (sola lettura, mai scritto) | Su `enterExternalBatteryControl()` e in `isExternalBatteryControl()` prima di ogni scrittura `0x0A09` | `V51_LIVE_TRIAL` attivo | Config / Holding (sola lettura) |
| `0x0A09..0x0A0A` (`kPower`) | `2569..2570` | `2` / `S32` big-endian (unità `1 W`, segno invertito `wireWatts = -watts` con `invertSign_ = true`) | **FC10** (scrittura, 13 byte) | Ogni **`1000 ms`** se `watts != confirmed_`, oppure ogni **`30000 ms`** (`kHeartbeatMs`) se `watts == confirmed_` (stato `Holding`) | `LIVE` attivo e `!nativeDelegated()` | **Volatile (RAM)** |
| `0x0A09..0x0A0A` (`kPower`) | `2569..2570` | `2` / `S32` big-endian | **FC03** (readback immediato) | Subito dopo ogni FC10 su `0x0A09`; fino a **`3` tentativi** (`maxReads = 3`) in `writeAndReadBack()` | `LIVE` attivo e `!nativeDelegated()` | **Volatile (RAM)** |
| `0x0BC1`, `0x0BC2` | `3009`, `3010` | — | **MAI LETTI / MAI SCRITTI** | — | Esplicitamente esclusi (`EEPROM HAZARD` in `af5k_sl.toml:17, 293–294`) | **Persistente (EEPROM)** |

---

## 3. Concorrenza FreeRTOS, Mutex e Memoria Dinamica

### 3.1 Task FreeRTOS applicativi

| Task | Stack allocato | Priorità | File creazione | Responsabilità |
|---|---|---|---|---|
| `loopTask` | `12288 B` (`SET_LOOP_TASK_STACK_SIZE(12288)`) | 1 (Arduino default) | `src/v51/main.cpp:7` | Unico proprietario bus RS485 (`reader.tick()`), `serviceAux()`, tick `1000 ms` (`tickEms`, `serviceLiveTrial`, `recordEmsDecision`), `tickRemote()`, `esp_task_wdt_reset()` (`10 s`), `delay(20)`. |
| `httpd` | `10240 B` | 5 (ESP-IDF default) | `src/v51/remote.cpp:589` | Tutti i 29 handler HTTP REST/UI/OTA (`max_uri_handlers=32`, timeout 5 s). |
| `v51_mqtt` | `10240 B` | 1 | `src/v51/m4.cpp:1006` | Ciclo `brokerTask`: riconnessione client MQTT, pubblicazione telemetria/decisioni/diagnostica/HA discovery. |
| `mqtt_task` | `8192 B` (ESP-IDF default) | 5 (ESP-IDF default) | `esp_mqtt_client_start()` in `src/v51/m4.cpp` | Callback eventi ESP-MQTT (`mqttEventHandler`: `MQTT_EVENT_DATA`, `SUBSCRIBED`, `CONNECTED`, `DISCONNECTED`). |
| Task temporanei one-shot | — | — | `src/v51/m4.cpp:923, 954` | `testWifi` (`POST /api/v1/system/wifi-test`) e `reboot` (`POST /api/v1/reboot`). |

### 3.2 Mutex, `std::atomic` e Variabili Condivise (Ordine di Lock)

Non sono usate code FreeRTOS (`xQueueCreate`) né semafori espliciti in `src/v51/`; tutta la sincronizzazione usa `std::mutex` + `std::lock_guard` e `std::atomic`.

| File | Primitiva | Dati protetti | Task acquisitori | Acquisizioni annidate (Lock Ordering) |
|---|---|---|---|---|
| `src/v51/live_trial.cpp:19–20` | `trialMutex`, `std::atomic<bool> active` | `pending`, `nativeMode`, `actuator`, `executor`, `confirmedWatts`, `trainer`, `response`, `sampleSeconds`, `started`, `lastWrite`, `confirmedCount`, `lastTrace`, `lastModeSwitch`, `dailyModeSwitches`, `accountedModeWrites`, `switchDay`, `status`, `trialPolicy` | `loopTask` (`serviceLiveTrial`, `liveTrialExecuted`, `liveTrialAppliedWatts`), `httpd` (`requestLiveTrial`, `configureLiveTrainer`, `appendLiveTrialStatus`), `v51_mqtt` (`liveTrialActive` atomico) | **ATTENZIONE**: `serviceLiveTrial()` (riga 141) tiene `trialMutex` per **tutta la durata** del tick LIVE, incluse transazioni bloccanti RS485 (`enterExternalBatteryControl`, `writeAndReadBack`, `release`, fino a `>1 s`) E chiamate a: `clockStamp()` (`syncLock`), `activePolicy()` (`ems_runtime::lock`), `recordLog()` (`remote::logMutex`). `appendLiveTrialStatus()` (su `httpd`) blocca su `trialMutex` e dentro chiama `clockStamp()` (`syncLock`). Ordine osservato: `trialMutex` → `syncLock`, `trialMutex` → `ems_runtime::lock`, `trialMutex` → `logMutex`. Nessun percorso inverso trovato. |
| `src/v51/ems_runtime.cpp:60` | `lock` (`std::mutex`) | `current`, `revision`, `overridePolicy`, `leaseStart`, `leaseDuration`, `storage` (NVS), `savedCycleState` | `loopTask` (`tickEms`, `activePolicy`, `recordEmsDecision`), `httpd` (`getPolicy`, `setPolicy`), `mqtt_task` (`applyPolicy`) | Dentro `applyPolicy` / `tickEms` scrive NVS (`Preferences::putBytes`) sotto `lock`. Non acquisisce `trialMutex`. |
| `src/v51/clock_service.cpp:33–35` | `configLock`, `syncLock`, `std::atomic<TimeSource> source`, `std::atomic<bool> listening` | `settings`, `active`, `requested` (`configLock`); `lastSyncUtc`, `lastSyncUptime`, `rtcStatus` (`syncLock`) | `loopTask` (`serviceClock`, `clockStamp`), `httpd` (`getTime`, `setTimeConfig`, `syncNow`), `sntp` callback (`onSync` → `syncLock`) | `clock_service.cpp:112–116` e `255–271`: ordine costante **`configLock` → `syncLock`**. Nessun percorso `syncLock` → `configLock`. |
| `src/v51/m4.cpp:70–77, 916` | `stateLock`, `brokerLock`, `eventLock`, `std::atomic` (`connected`, `availabilityPublished`, `inputSubMsgId`, `linkedAt`, `publishedAt`, `reconnectCount`, `connectedOnce`, `lastError`, `wifiTesting`) | `snapshot`, `sampleAt`, `latest`, `history` (PSRAM ring), `cursor` (`stateLock`); `configured`, `active`, `brokerDirty` (`brokerLock`); `lastAck`, `lastCommand`, `ids` (`eventLock`) | `loopTask` (`recordDecision` → `stateLock`), `v51_mqtt` (`brokerLock`, `stateLock`), `mqtt_task` (`eventLock`, `stateLock`), `httpd` (`stateLock`, `brokerLock`, `eventLock`) | Lock separati e brevi, nessun annidamento tra i 3 mutex di `m4.cpp`. `mqttEventHandler` chiama `applyPolicy()` (`ems_runtime::lock`) e `ingestHaInput()` (`m5::inputMutex`) **fuori** da `eventLock`/`stateLock`. |
| `src/v51/m5.cpp:20–21` | `auxMutex`, `inputMutex`, `std::atomic<uint8_t> lastUsageMask` | Stato AUX1 (`auxMutex`); array `inputs` HA (`inputMutex`) | `loopTask` (`serviceAux` → `auxMutex`, `readPredictiveInputs` / `haSummary` → `inputMutex`), `httpd` (`getManual`, `postManual`, `getInputs`), `mqtt_task` (`ingestHaInput` → `inputMutex`) | `postManual()` su `httpd` può chiamare `requestLiveTrial()` (`trialMutex`) o `configureLiveTrainer()` (`trialMutex`) **senza** tenere `auxMutex`/`inputMutex`. |
| `src/v51/remote.cpp:115–127, 765` | `adminMutex`, `logMutex`, `resMutex`, `std::atomic` (`sawHealth`, `restartRequested`, `bootState`) | `adminPassword` (`adminMutex`); ring log (`logMutex`); cache risorse sistema (`resMutex`) | `loopTask` (`recordLog`, `tickRemote`), `httpd` (`health`, `logResponse`, `changeAdminPassword`, `updateFirmware`) | `logMutex` è sempre foglia (non chiama altri moduli). |
| `src/transport/v51_read_only.cpp:19` | `std::atomic<unsigned> writeCount` | Contatore scritture FC10 | `loopTask` (scrittura), `httpd` / `v51_mqtt` (lettura via `modbusWriteCount()`) | Lock-free. |

### 3.3 Allocazioni Dinamiche nel Loop Critico (`loopTask` e tick `1000 ms`)

| Punto di esecuzione | Frequenza | Allocazioni dinamiche osservate |
|---|---|---|
| `src/v51/main.cpp:121` → `tickEms()` (`ems_runtime.cpp:617–660`) | Ogni `1000 ms` su `loopTask` | **0 allocazioni** in `StrategyManager::tick()` e `readPredictiveInputs()` (solo tipi POD/stack). |
| `src/v51/main.cpp:129` → `recordEmsDecision()` (`ems_runtime.cpp:661–669`) | **Ogni `1000 ms` su `loopTask`** | 1. `audit()` (`ems_runtime.cpp:75–110`): costruisce `std::ostringstream out` + ritorna `std::string` (~600–800 B su heap).<br>2. Concatenazioni `line += ...` + chiamata a `haSummary(false)` (`m5.cpp:370–411`): alloca **`JsonDocument d`** (ArduinoJson v7, heap dinamico) + `encode(d)` (`std::string data`) + ritorna `std::string` concatenata a `line`.<br>3. `recordDecision(state, now, line)` (`m4.cpp:964–973`): copia `latest = record;` (`std::string` su heap). |
| `src/v51/main.cpp:107, 120` → `recordLog()` (`remote.cpp:946–954`) | **>= 2 volte / `1000 ms` su `loopTask`** | Nessuna allocazione heap nel ring buffer fisso (`char` array statico protetto da `logMutex`). *(Nota: `logResponse()` su `httpd` alloca `new LogEntry()` + `new char[940]` solo su richiesta GET `/api/v1/logs`.)* |
| `src/v51/m4.cpp:618–650` (`brokerTask` su `v51_mqtt`) | Ogni `telemetry_s` / `diagnostics_s` (tipicamente `1–5 s`) | Alloca `std::string decision`, **`JsonDocument doc`** (x2), `std::string` da `encode(doc)`, `std::string topic` in `publish()` ad ogni ciclo di pubblicazione. |
| `src/drivers/afore/v51_reader.cpp:124–243` (`reader.tick()`) | Ogni `150–350 ms` su `loopTask` | **0 allocazioni heap** (solo `std::array<uint16_t, 125>` e buffer `char[]` su stack). |
| `src/v51/live_trial.cpp:140–346` (`serviceLiveTrial()`) | Ogni `1000 ms` su `loopTask` | **0 allocazioni heap** (solo buffer `char[]` su stack e `std::optional` in-place). |

---

## 4. Edge Case & Fail-Safe della Macchina a Stati LIVE/SHADOW

### 4.1 Perdita connettività Wi-Fi/MQTT o stop input predittivi HA durante `LIVE` o `NativeDelegated`

- **Wi-Fi / MQTT offline**:
  - In `src/v51/main.cpp:126–128`, il flag `healthy` passato a `serviceLiveTrial()` è:
    `readsStarted && watchdogReady && !state.readHalted && (!needsClock || clock.utc) && state.batteryVoltage.usable(lastHeartbeat).has_value()`.
  - `healthy` **non dipende** da `WiFi.status()` né da `mqttConnected()`. La perdita Wi-Fi/MQTT **non** disarma `LIVE` né `NativeDelegated`.
  - In `src/v51/remote.cpp:660–663`, dopo `15000 ms` senza Wi-Fi avvia l'AP di fallback (`startFallback()`), e tenta riconnessione STA ogni `12000 ms`.
- **Stop degli input predittivi HA (`forecast_solar`, `forecast_ratio`, `weather`, `load_profile`)**:
  - In `src/v51/m5.cpp:326–368` (`readPredictiveInputs`), ciascun input HA ha `validityMs = (until - now) * 1000` (scadenza esplicita del payload). Quando scade (`nowMs - inp.acceptedAt >= inp.validityMs`), i relativi flag diventano `false` (`forecastValid = false`, `ratioValid = false`, `weatherValid = false`, `loadProfileValid = false`).
  - In `src/v51/shadow_core.h:584–587`: `!ha.forecastValid` imposta `poorSolar = true` → in inverno `lowSunMode = true` (e in estate `lowSunMode = true` perché `tomorrowFavorable = false`).
  - Se in `NativeDelegated` (`Strategy::SelfUse`) la fase predittiva commuta a `CaptureChargeFirst` (`Strategy::ChargeFirst`), in `src/v51/live_trial.cpp:225–230` `mustResumeExternal` diventa `true` (`decision.strategy != Strategy::SelfUse`) → `executor->resumeExternal(now)` (riga 244) esegue `verifyNativeMode()` + `enterExternalBatteryControl()` (`0x09C4 = 5`) **immediatamente, bypassando il cooldown EEPROM**.
  - Per i carichi di fallback, `shadow_core.h` usa `p.weekdayLoadW` (`600 W`) / `p.weekendLoadW` (`900 W`) quando `!ha.loadProfileValid`.

### 4.2 Reset/rollback del contatore giornaliero scritture EEPROM (`dailyModeSwitches`) al cambio giorno, DST o riavvio NTP/RTC

- Implementazione esatta in `src/v51/live_trial.cpp:35–51` (`accountModeWrites(uint32_t now)`):
  ```cpp
  const auto utc = clockStamp().utc;
  std::tm local{};
  const int day = utc && localtime_r(&utc, &local)
      ? (local.tm_year + 1900) * 366 + local.tm_yday
      : int(now / 86400000u);
  if (switchDay != day) {
      if (switchDay >= 0 && (switchDay < 366) == (day < 366) && day > switchDay)
          dailyModeSwitches = 0;
      switchDay = day;
  }
  ```
- **Comportamento verificato sui casi limite**:
  1. **Cambio giorno locale normale** (`day > switchDay`, entrambi `>= 366`): `dailyModeSwitches` viene azzerato a `0` e `switchDay = day`.
  2. **Cambio ora legale (DST)**: `day` dipende solo da `(tm_year + 1900) * 366 + tm_yday`. A cavallo di DST (02:00/03:00 locali), `tm_yday` non cambia → nessun reset spurio.
  3. **Acquisizione NTP/RTC dopo boot senza orologio**: al boot senza RTC `day = int(now / 86400000u) < 366`; quando NTP sincronizza, `day >= 366`. La guardia `(switchDay < 366) == (day < 366)` è **`false`**, quindi **non** azzera `dailyModeSwitches` (evita reset fraudolento/accidentale al primo sync NTP) e aggiorna `switchDay = day`.
  4. **Salto indietro dell'orologio (NTP rollback)** (`day < switchDay`): `day > switchDay` è `false` → **non** azzera `dailyModeSwitches`, ma aggiorna comunque `switchDay = day` (quindi al giorno successivo `day > switchDay` tornerà ad azzerarlo).
  5. **Riavvio ESP32**: `dailyModeSwitches` e `lastModeSwitch` sono **solo in RAM** (non persistiti in NVS) → si azzerano ad ogni reboot.
  6. **Wrap-around `uint32_t now` (49,7 giorni)**: in `cooldownRemaining(now)` (riga 55), `now - lastModeSwitch` usa aritmetica unsigned (sicura al wrap se aggiornato entro 49,7 giorni); se `lastModeSwitch == 0` al boot e `now < cooldown` (es. primi 30 min dal boot), `cooldownRemaining(now)` vale `cooldown - now > 0`, bloccando la prima delega `delegateNative()` durante i primi `nativeSwitchCooldownSec` dall'avvio (ma **non** `safeForNative` al momento di `Request::Start`, riga 182–188, che non controlla `cooldownRemaining` perché non scrive `0x09C4`).

### 4.3 Collisioni o timeout RS485 durante `release()` / `enterExternalBatteryControl()`

- **Guardia bus a livello transport** (`src/transport/v51_read_only.cpp:42–45, 64–93, 96–156`):
  - Ogni `readHoldingRegisters`, `readInputRegisters` e `writeMultipleFrame` chiama `observeBus()` (`uart_get_buffered_data_len == 0`). Se ci sono byte inattesi sul bus (collisione / secondo master), rifiuta immediatamente (`Result::Traffic` o `false`) senza trasmettere.
  - Timeout risposta singolo frame: `kResponseTimeoutMs = 350 ms`. Nessun retry a livello transport.
  - In `v51_reader.cpp:140–145, 234–235`: se `observeBus()` fallisce o `result == Traffic` o `failures_ >= 3`, `state_.readHalted = true` (`ownsBus()` diventa `false`), con tentativo automatico di recovery dopo `60000 ms` (`kRecoveryCooldownMs`, `transport_.flushInput()` + `nextPoll_ = now + 5000`).
- **Durante `enterExternalBatteryControl()`** (`external_ems_actuator.h:45–51`):
  - Sequenza: `observedNativeMode()` (FC03 `0x09C4`) → `readHolding(0x0A08)` == `0` → `writeMode(5)` (FC10 `0x09C4 = 5`) → `isExternalBatteryControl()` (FC03 `0x09C4 == 5` && FC03 `0x0A08 == 0`).
  - Se fallisce in `Request::Start` (`live_trial.cpp:187–190`): chiama `actuator->release()`; se `release()` riesce → `LIVE_TRIAL_START_REFUSED`, se fallisce → `LIVE_TRIAL_RELEASE_FAILED`.
  - Se fallisce in `resumeExternal()` (`live_executor.h:69–76`): chiama `stop(LiveStatus::ReadbackFailed)` che tenta `actuator_.release()`; se `release()` riesce → `LIVE_TRIAL_FAULT_STOPPED`, se fallisce → `LIVE_TRIAL_RELEASE_FAILED` (e `LiveExecutor::arm()` rifiuta riarmi finché `status_ == ReleaseFailed`, anche se `releaseSession()` in `live_trial.cpp:62` distrugge e ricrea `executor` al successivo `Start`).
- **Durante `release()`** (`external_ems_actuator.h:107–114`):
  - Sequenza: `hasControl()` → FC03 `0x09C4`. Se `mode != 5`, ritorna `mode == nativeMode_` (0 scritture). Se `mode == 5`, esegue `writeMode(nativeMode_)` (1 singolo tentativo FC10, **nessun retry**) → FC03 `0x09C4 == nativeMode_`.
  - Se una collisione o timeout RS485 interrompe FC03 o FC10 in `release()`, `release()` ritorna `false` → `LiveExecutor::stop()` imposta `LiveStatus::ReleaseFailed` → `live_trial.cpp` registra `LIVE_TRIAL_RELEASE_FAILED` e distrugge `executor` e `actuator` (`releaseSession()`). Non esiste un retry automatico successivo di `release()` dopo l'uscita da `releaseSession()`.

---

## 5. Estratti di Codice Critico (Verbatim, senza tagli)

### 5.1 `src/drivers/afore/v51_reader.cpp` (integrale, righe 1–244)

```cpp
// SPDX-License-Identifier: MIT
#include "drivers/afore/v51_reader.h"

#include <Arduino.h>
#include "v51/remote.h"
#include <array>
#include <cmath>
#include <cstring>

namespace heliograph::v51 {
namespace {
enum class WordType { U16, S16, U32, S32 };
struct Block { uint16_t address, count; };
struct Field { const char* id; uint16_t address; WordType type; double scale; };

#include "v51_profile_generated.h"

constexpr uint8_t kUnit = 1;
constexpr Block kSocProbe{2002, 1};
constexpr auto kBlockCount = sizeof(kBlocks) / sizeof(*kBlocks);

Sample* matchField(EnergyState& state, const char* id) {
    if (strcmp(id, "battery.soc") == 0) return &state.soc;
    if (strcmp(id, "dc.power.total") == 0) return &state.pv;
    if (strcmp(id, "grid.power") == 0) return &state.grid;
    if (strcmp(id, "battery.power") == 0) return &state.battery;
    if (strcmp(id, "ac.power.total") == 0) return &state.inverter;
    if (strcmp(id, "inverter.temperature") == 0) return &state.temperature;
    if (strcmp(id, "ac.phase_l1.voltage") == 0) return &state.voltage;
    if (strcmp(id, "ac.frequency") == 0) return &state.frequency;
    if (strcmp(id, "battery.voltage") == 0) return &state.batteryVoltage;
    if (strcmp(id, "battery.current") == 0) return &state.batteryCurrent;
    if (strcmp(id, "battery.temperature") == 0) return &state.batteryTemp;
    if (strcmp(id, "battery.soh") == 0) return &state.soh;
    if (strcmp(id, "dc.mppt_1.voltage") == 0) return &state.pv1v;
    if (strcmp(id, "dc.mppt_1.current") == 0) return &state.pv1a;
    if (strcmp(id, "dc.mppt_1.power") == 0) return &state.pv1w;
    if (strcmp(id, "dc.mppt_2.voltage") == 0) return &state.pv2v;
    if (strcmp(id, "dc.mppt_2.current") == 0) return &state.pv2a;
    if (strcmp(id, "dc.mppt_2.power") == 0) return &state.pv2w;
    return nullptr;
}

void update(EnergyState& state, Block block, const uint16_t* words, uint32_t stamp, bool success) {
    for (const auto& field : kFields) {
        const bool wide = field.type == WordType::S32 || field.type == WordType::U32;
        if (field.address < block.address ||
            uint32_t(field.address) + (wide ? 2 : 1) > uint32_t(block.address) + block.count) {
            continue;
        }
        auto* sample = matchField(state, field.id);
        if (!sample) {
            continue;
        }
        if (!success) {
            sample->status = Quality::ReadError;
            continue;
        }
        const auto offset = field.address - block.address;
        const auto upper = words[offset];
        double raw = upper;
        if (wide) {
            const auto joined = (uint32_t(upper) << 16) | words[offset + 1];
            raw = field.type == WordType::S32 ? double(static_cast<int32_t>(joined)) : double(joined);
        } else if (field.type == WordType::S16) {
            raw = static_cast<int16_t>(upper);
        }
        const double value = raw * field.scale;
        const bool validSoc = std::isfinite(value) && std::abs(value) <= 30000 &&
                              ((sample != &state.soc && sample != &state.soh) || (value >= 0 && value <= 100)) &&
                              (sample != &state.batteryTemp || (value >= -40 && value <= 100)) &&
                              (sample != &state.pv || value >= 0);
        if (state.goodReads <= kBlockCount) {
            char line[220];
            if (validSoc) snprintf(line, sizeof(line), "FC04_FIELD id=%s addr=%u scale=%.5g value=%.4g quality=valid age_ms=0", field.id, field.address, field.scale, value);
            else snprintf(line, sizeof(line), "FC04_FIELD id=%s addr=%u scale=%.5g value=null quality=invalid", field.id, field.address, field.scale);
            recordLog(line);
        }
        *sample = {validSoc ? std::optional<double>(value) : std::nullopt, stamp,
                   validSoc ? Quality::Valid : Quality::Invalid};
    }

    const auto inverter = state.inverter.usable(stamp);
    const auto grid = state.grid.usable(stamp);
    if (inverter && grid && state.inverter.stamp == state.grid.stamp) {
        const double derived = *inverter + *grid;
        if (derived >= 0.0) {
            state.load = {derived, state.grid.stamp, Quality::Valid};
        } else if (derived >= -30.0) {
            // Absorb minor CT measurement skew near 0 W load
            state.load = {0.0, state.grid.stamp, Quality::Valid};
        } else {
            state.load = {};
        }
    } else {
        state.load = {};
    }
}
}

#ifdef V51_LIVE_TRIAL
uint8_t AforeReader::unit() const { return kUnit; }

bool AforeReader::readHolding(uint8_t unit, uint16_t address, uint16_t* words, uint16_t count) {
    return ownsBus() && unit == kUnit &&
           transport_.readHoldingRegisters(unit, address, count, words) ==
               ReadOnlyModbusTransport::Result::Ok;
}

bool AforeReader::writeFrame(const uint8_t* frame, size_t size) {
    return ownsBus() && size && frame[0] == kUnit && transport_.writeMultipleFrame(frame, size);
}
#endif

void AforeReader::start(uint32_t now) {
    if (!started_) {
        started_ = true;
        state_.readHalted = !transport_.begin(kBaud);
        nextPoll_ = now + 5000;
        recordLog(state_.readHalted ? "RS485_INIT_FAILED" : "RS485_LISTEN_ONLY");
    }
}

void AforeReader::tick(uint32_t now) {
    if (!started_) {
        return;
    }
    if (state_.readHalted) {
        constexpr uint32_t kRecoveryCooldownMs = 60000;
        if (now - haltedAt_ >= kRecoveryCooldownMs) {
            transport_.flushInput();
            state_.readHalted = false;
            failures_ = 0;
            phase_ = 0;
            nextPoll_ = now + 5000;
            recordLog("RS485_RECOVERY_ATTEMPT");
        }
        return;
    }
    if (!transport_.observeBus()) {
        state_.readHalted = true;
        haltedAt_ = now;
        recordLog("RS485_HALTED unexpected traffic while idle; possible second master");
        return;
    }
    if (static_cast<int32_t>(now - nextPoll_) < 0) {
        return;
    }

    constexpr uint32_t kHighPairGapMs = 150, kPostPairGapMs = 350, kPostLowGapMs = 350;
    constexpr uint16_t addresses[]{507, 2000, 552, 2515};
    constexpr uint32_t gaps[]{kHighPairGapMs, kPostPairGapMs, kPostLowGapMs};
    const auto address = addresses[phase_ < 2 ? phase_ : 2 + lowIndex_];
    auto block = kSocProbe;
    if (probed_) {
        for (const auto& candidate : kBlocks) {
            if (candidate.address == address) { block = candidate; break; }
        }
        if (block.address != address) {
            state_.readHalted = true;
            recordLog("FC04_PRIORITY_PROFILE_BLOCK_MISSING");
            return;
        }
    }
    const auto gap = probed_ ? gaps[phase_] : kPostLowGapMs;
    std::array<uint16_t, 125> words{};
    const auto result = transport_.readInputRegisters(kUnit, block.address, block.count, words.data());
    bool ok = result == ReadOnlyModbusTransport::Result::Ok;
    const auto stamp = millis();
    if (block.address == 507 && ok) {
        // Validate the grid block now, but publish the high-priority pair together.
        EnergyState decoded = state_;
        update(decoded, block, words.data(), stamp, true);
        ok = decoded.grid.status == Quality::Valid;
        if (ok) {
            gridWords_ = words;
            gridStamp_ = stamp;
        } else {
            state_.grid.status = Quality::Invalid;
            recordLog("FC04_DECODE_INVALID");
        }
    } else {
        update(state_, block, words.data(), stamp, ok);
    }
    if (block.address == 2000 && block.count >= 4) {
        if (!ok) {
            state_.soh.status = Quality::ReadError;
        } else {
            const double sohVal = double(words[3]);
            const bool validSoh = sohVal >= 0.0 && sohVal <= 100.0;
            state_.soh = {validSoh ? std::optional<double>(sohVal) : std::nullopt, stamp,
                          validSoh ? Quality::Valid : Quality::Invalid};
        }
    }
    if (ok && ((block.address == 2002 || block.address == 2000) &&
               (state_.soc.status != Quality::Valid ||
                (block.address == 2000 && state_.battery.status != Quality::Valid)) ||
               (block.address == 552 && state_.pv.status != Quality::Valid))) {
        recordLog("FC04_DECODE_INVALID");
        ok = false;
    }
    if (ok) {
        if (block.address == 2000) {
            for (const auto& candidate : kBlocks) {
                if (candidate.address == 507) {
                    update(state_, candidate, gridWords_.data(), gridStamp_, true);
                    break;
                }
            }
        }
        if (state_.goodReads <= kBlockCount) {
            char line[220];
            int used = snprintf(line, sizeof(line), "FC04_BLOCK addr=%u count=%u raw_hex=", block.address, block.count);
            for (unsigned i = 0; i < block.count && used + 6 < int(sizeof(line)); ++i) {
                used += snprintf(line + used, sizeof(line) - used, "%04x ", words[i]);
            }
            recordLog(line);
        }
        ++state_.goodReads;
        failures_ = 0;
        if (!probed_) {
            probed_ = true;
            char line[96];
            snprintf(line, sizeof(line), "FC04_SOC_PROBE addr=2002 valid=%d raw=%u", state_.soc.status == Quality::Valid, words[0]);
            recordLog(line);
        } else {
            if (phase_ == 2) lowIndex_ ^= 1;
            phase_ = (phase_ + 1) % 3;
        }
    } else {
        ++state_.errors;
        ++failures_;
        if (probed_ && phase_ == 1) phase_ = 0;
        state_.readHalted = result == ReadOnlyModbusTransport::Result::Traffic || failures_ >= 3;
        if (state_.readHalted) haltedAt_ = stamp;
        char line[128];
        snprintf(line, sizeof(line), "FC04_ERROR addr=%u count=%u result=%d failures=%u%s",
                      block.address, block.count, int(result), failures_,
                      state_.readHalted ? " RS485_HALTED" : "");
        recordLog(line);
    }
    nextPoll_ = stamp + (ok ? gap : 1000);
}
}

```

### 5.2 `src/drivers/afore/external_ems_actuator.h` (integrale, righe 1–146)

```cpp
// SPDX-License-Identifier: MIT
#pragma once

#include "external_ems_frame.h"
#include "device/live_actuator.h"

#include <limits>
#include <cstdio>

namespace heliograph::afore {

class ExternalEmsBus {
public:
    virtual ~ExternalEmsBus() = default;
    virtual bool ownsBus() const = 0;
    virtual bool readHolding(uint8_t unit, uint16_t address, uint16_t* words, uint16_t count) = 0;
    // Success requires validated FC10 echo, including unit, address and quantity.
    // The bus owner must reject a transaction if ownership has lapsed.
    virtual bool writeFrame(const uint8_t* frame, size_t size) = 0;
};

// Its settings remain fixed for the lifetime of the session.
class ExternalEmsActuator final : public v51::LiveActuator {
public:
    ExternalEmsActuator(ExternalEmsBus& bus, uint8_t unit, uint16_t nativeMode, bool invertSign,
                        void (*log)(const char*) = nullptr)
        : bus_(bus), unit_(unit), nativeMode_(nativeMode), invertSign_(invertSign), log_(log) {}

    bool hasControl() const override {
        return unit_ >= 1 && unit_ <= 247 && nativeMode_ != kExternalMode && bus_.ownsBus();
    }

    static std::optional<uint16_t> observedNativeMode(ExternalEmsBus& bus, uint8_t unit) {
        uint16_t mode = 0;
        if (unit < 1 || unit > 247 || !bus.ownsBus() ||
            !bus.readHolding(unit, kMode, &mode, 1) || mode == kExternalMode)
            return std::nullopt;
        return mode;
    }

    bool verifyNativeMode() override {
        return observedNativeMode(bus_, unit_) == nativeMode_;
    }

    bool enterExternalBatteryControl() override {
        uint16_t type = 0;
        const auto current = observedNativeMode(bus_, unit_);
        return hasControl() && current == nativeMode_ &&
               bus_.readHolding(unit_, kControlType, &type, 1) && type == 0 &&
               writeMode(kExternalMode) && isExternalBatteryControl();
    }

    const char* lastError() const { return lastError_; }
    unsigned modeWriteAttempts() const { return modeWriteAttempts_; }

    std::optional<int> writeAndReadBack(int watts) override {
        lastError_ = "NONE";
        const int64_t wireWatts = invertSign_ ? -int64_t(watts) : int64_t(watts);
        if (!isExternalBatteryControl()) {
            lastError_ = "MODE_OR_CONTROL_LOST";
            return std::nullopt;
        }
        if (wireWatts < std::numeric_limits<int32_t>::min() ||
            wireWatts > std::numeric_limits<int32_t>::max()) {
            lastError_ = "RANGE_ERROR";
            return std::nullopt;
        }
        const auto frame = externalPowerFrame(unit_, static_cast<int32_t>(wireWatts));
        if (!frame || !bus_.writeFrame(frame->data(), frame->size())) {
            lastError_ = "WRITE_FAILED";
            return std::nullopt;
        }
        constexpr unsigned maxReads = 3;
        const auto expected = static_cast<uint32_t>(wireWatts);
        for (unsigned attempt = 1; attempt <= maxReads; ++attempt) {
            if (!hasControl()) {
                lastError_ = "MODE_OR_CONTROL_LOST";
                return std::nullopt;
            }
            uint16_t words[2]{};
            const bool ok = bus_.readHolding(unit_, kPower, words, 2);
            const auto bits = (uint32_t(words[0]) << 16) | words[1];
            const bool matched = ok && bits == expected;
            lastError_ = matched ? "NONE" : ok ? "READBACK_MISMATCH" : "READBACK_IO_FAILED";
            if (log_ && (!matched || attempt > 1)) {
                char line[256]{};
                const auto actual = int64_t(bits) - (bits & 0x80000000u ? 0x100000000LL : 0LL);
                if (ok) {
                    std::snprintf(line, sizeof(line),
                        "LIVE_READBACK attempt=%u/%u result=%s ems_w=%d expected_wire_w=%ld expected_raw=%04X:%04X actual_wire_w=%ld actual_raw=%04X:%04X",
                        attempt, maxReads, matched ? "RECOVERED" : lastError_, watts,
                        long(wireWatts), unsigned(expected >> 16), unsigned(expected & 0xffff),
                        long(actual), unsigned(words[0]), unsigned(words[1]));
                } else {
                    std::snprintf(line, sizeof(line),
                        "LIVE_READBACK attempt=%u/%u result=%s ems_w=%d expected_wire_w=%ld expected_raw=%04X:%04X actual_wire_w=NA actual_raw=NA",
                        attempt, maxReads, lastError_, watts, long(wireWatts),
                        unsigned(expected >> 16), unsigned(expected & 0xffff));
                }
                log_(line);
            }
            if (matched) return watts;
        }
        return std::nullopt;
    }

    bool release() override {
        uint16_t mode = 0;
        if (!hasControl() || !bus_.readHolding(unit_, kMode, &mode, 1)) return false;
        if (mode != kExternalMode) return mode == nativeMode_;

        writeMode(nativeMode_);
        return bus_.readHolding(unit_, kMode, &mode, 1) && mode == nativeMode_;
    }

private:
    bool writeMode(uint16_t mode) {
        ++modeWriteAttempts_;
        std::array<uint8_t, 11> frame{};
        size_t length = 0;
        return modbus::buildWriteMultipleRegisters(unit_, kMode, &mode, 1,
                   frame.data(), frame.size(), length) == modbus::BuildResult::Ok &&
               bus_.writeFrame(frame.data(), length);
    }

    static constexpr uint16_t kMode = 0x09C4;
    static constexpr uint16_t kControlType = 0x0A08;
    static constexpr uint16_t kPower = 0x0A09;
    static constexpr uint16_t kExternalMode = 5;

    bool isExternalBatteryControl() {
        uint16_t mode = 0, type = 0;
        return hasControl() && bus_.readHolding(unit_, kMode, &mode, 1) &&
               mode == kExternalMode && bus_.readHolding(unit_, kControlType, &type, 1) && type == 0;
    }

    ExternalEmsBus& bus_;
    uint8_t unit_;
    uint16_t nativeMode_;
    bool invertSign_;
    void (*log_)(const char*);
    const char* lastError_ = "NONE";
    unsigned modeWriteAttempts_ = 0;
};

}

```

### 5.3 `src/v51/live_executor.h` (integrale, righe 1–133)

```cpp
// SPDX-License-Identifier: MIT
#pragma once

#include "shadow_core.h"
#include "device/live_actuator.h"

namespace heliograph::v51 {

enum class LiveStatus {
    Shadow, Armed, Applied, Holding, LeaseExpired, DecisionInvalid,
    OwnershipLost, WatchdogExpired, ReadbackFailed, ReleaseFailed, NativeDelegated
};

struct LiveResult {
    LiveStatus status = LiveStatus::Shadow;
    // Present only for a setpoint confirmed by this tick, in EMS watts.
    std::optional<int> confirmedWatts;
};

inline bool nativeDelegationBudgetAllows(uint32_t cooldownRemainingMs, unsigned writesToday,
                                         unsigned maximumWrites) {
    return cooldownRemainingMs == 0 && writesToday < maximumWrites &&
           maximumWrites - writesToday >= 2;
}

// One instance belongs to the task that owns the actuator. SHADOW is the boot
// state. Arming is volatile and always requires an explicit request.
class LiveExecutor {
public:
    explicit LiveExecutor(LiveActuator& actuator) : actuator_(actuator) {}
    LiveExecutor(const LiveExecutor&) = delete;
    LiveExecutor& operator=(const LiveExecutor&) = delete;

    bool arm(uint32_t now, std::optional<uint32_t> leaseMs, bool startNative = false) {
        if (armed_ || status_ == LiveStatus::ReleaseFailed ||
            (leaseMs && (!*leaseMs || *leaseMs > INT32_MAX)) || !actuator_.hasControl())
            return false;
        if (startNative && !actuator_.verifyNativeMode()) return false;
        armed_ = true;
        delegated_ = startNative;
        confirmedAt_ = now;
        leaseStarted_ = now;
        leaseMs_ = leaseMs;
        status_ = LiveStatus::Armed;
        return true;
    }

    LiveResult disarm() {
        if (!armed_) return {status_, {}};
        return stop(LiveStatus::Shadow);
    }

    bool nativeDelegated() const { return armed_ && delegated_; }

    void updateLease(std::optional<uint32_t> leaseMs) {
        if (!armed_) return;
        if (!leaseMs || (*leaseMs > 0 && *leaseMs <= INT32_MAX)) leaseMs_ = leaseMs;
    }

    LiveResult delegateNative(uint32_t now) {
        if (!armed_ || delegated_) return {status_, {}};
        if (!actuator_.enterNativeMode()) return stop(LiveStatus::ReleaseFailed, false);
        confirmed_.reset();
        delegated_ = true;
        confirmedAt_ = now;
        return {status_ = LiveStatus::NativeDelegated, {}};
    }

    LiveResult resumeExternal(uint32_t now) {
        if (!nativeDelegated()) return {status_, {}};
        if (!actuator_.verifyNativeMode()) return stop(LiveStatus::OwnershipLost, false);
        delegated_ = false;
        if (!actuator_.enterExternalBatteryControl()) return stop(LiveStatus::ReadbackFailed);
        confirmedAt_ = now;
        return {status_ = LiveStatus::Armed, {}};
    }

    LiveResult tick(const Decision& decision, uint32_t decisionAt, uint32_t now,
                    uint32_t maxDecisionAgeMs) {
        if (!armed_) return {status_, {}};
        if (!actuator_.hasControl()) return stop(LiveStatus::OwnershipLost, false);
        if (leaseMs_ && now - leaseStarted_ >= *leaseMs_) return stop(LiveStatus::LeaseExpired);
        if ((confirmed_ || delegated_) && now - confirmedAt_ >= kWatchdogMs)
            return stop(LiveStatus::WatchdogExpired);
        if (!maxDecisionAgeMs || maxDecisionAgeMs >= kHeartbeatMs ||
            now - decisionAt > maxDecisionAgeMs ||
            decision.strategy == Strategy::Safe || decision.strategy == Strategy::Native ||
            !decision.finalWatts || !decision.lower || !decision.upper ||
            *decision.finalWatts < *decision.lower || *decision.finalWatts > *decision.upper)
            return stop(LiveStatus::DecisionInvalid);

        if (delegated_) {
            if (now - confirmedAt_ >= kHeartbeatMs) {
                if (!actuator_.verifyNativeMode()) return stop(LiveStatus::OwnershipLost, false);
                confirmedAt_ = now;
            }
            return {LiveStatus::NativeDelegated, {}};
        }
        const int watts = *decision.finalWatts;
        if (confirmed_ == watts && now - confirmedAt_ < kHeartbeatMs)
            return {LiveStatus::Holding, {}};

        // A write with no matching readback might still have reached the device.
        const auto readback = actuator_.writeAndReadBack(watts);
        if (readback != watts) return stop(LiveStatus::ReadbackFailed);
        confirmed_ = readback;
        confirmedAt_ = now;
        status_ = LiveStatus::Applied;
        return {status_, readback};
    }

private:
    static constexpr uint32_t kHeartbeatMs = 30000;
    static constexpr uint32_t kWatchdogMs = 120000;

    LiveResult stop(LiveStatus status, bool release = true) {
        armed_ = false;
        confirmed_.reset();
        const bool restored = !release || (delegated_ ? actuator_.verifyNativeMode() : actuator_.release());
        delegated_ = false;
        status_ = restored ? status : LiveStatus::ReleaseFailed;
        return {status_, {}};
    }

    LiveActuator& actuator_;
    bool armed_ = false, delegated_ = false;
    uint32_t leaseStarted_ = 0, confirmedAt_ = 0;
    std::optional<uint32_t> leaseMs_;
    std::optional<int> confirmed_;
    LiveStatus status_ = LiveStatus::Shadow;
};

}

```

### 5.4 `src/v51/shadow_core.h` (`StrategyManager::tick`, `tickPredictive` e `clampAndFinalize`, righe 251–892)

```cpp
  Decision tick(const EnergyState &e, const Policy &p, uint32_t revision,
                uint32_t now, const tm *local = nullptr,
                std::optional<int> dailyRemaining = {},
                const PredictiveInputs *pred = nullptr) {
    if (revision_ != revision) {
      const uint32_t prevRevision = revision_;
      revision_ = revision;
      start_ = now;
      day_ = -1;
      holdSince_.reset();
      priorW_.reset();
      done_ = false;
      nearTarget_ = false;
      exit_ = "UNCHANGED";
      fullHoldAccumMs_ = 0;
      fullHoldLastTick_ = now;
      const bool initialRestore = (prevRevision == 0) && predInit_ &&
                                  p.predictive == 1 &&
                                  (p.strategy == 0 || p.strategy == 1);
      if (!initialRestore &&
          (!hasLastPolicy_ || p.predictive != lastPredictive_ ||
           p.strategy != lastStrategy_)) {
        predInit_ = false;
        dischargingCycle_ = false;
        cycleDay_ = -1;
        fogSticky_ = false;
        fogDay_ = -1;
        fogLastWeatherMs_ = now;
      }
      hasLastPolicy_ = true;
      lastPredictive_ = p.predictive;
      lastStrategy_ = p.strategy;
    }
    Decision d;
    d.configured = static_cast<Strategy>(p.strategy);
    d.previous = effective_;
    const auto soc = essential(e.soc, now, p.staleMs);
    const auto grid = essential(e.grid, now, p.staleMs);
    const auto batt = essential(e.battery, now, p.staleMs);
    const bool healthy =
        !e.readHalted && e.goodReads && soc && grid && batt && *soc >= 0 &&
        *soc <= 100 && std::abs(*grid) <= 30000 && std::abs(*batt) <= 30000 &&
        std::abs(double(int32_t(e.grid.stamp - e.battery.stamp))) <=
            std::min(p.staleMs, 2000);
    const bool temporary = p.strategy == 1 || p.strategy >= 4;
    if (!healthy && temporary) {
      holdSince_.reset();
      const auto fault = [](const Sample &sample) {
        return sample.status == Quality::ReadError ||
               sample.status == Quality::Invalid;
      };
      if (p.strategy == 5 &&
          (e.readHalted || fault(e.soc) || fault(e.grid) || fault(e.battery)))
        finish("MAINTENANCE_FAULT_ABORT");
    }
    if (!healthy) {
      fullHoldAccumMs_ = 0;
      const auto stale = `[&](const Sample &sample)` {
        return sample.status == Quality::Valid &&
               now - sample.stamp > uint32_t(p.staleMs);
      };
      d.safetyReason = stale(e.soc) || stale(e.grid) || stale(e.battery)
                           ? "STALE_TELEMETRY"
                           : "ESSENTIAL_DATA_UNAVAILABLE";
      d.disposition = "INPUT_UNAVAILABLE";
      return complete(d, now);
    }

    const auto volt = essential(e.batteryVoltage, now, p.staleMs);
    const auto invSample = essential(e.inverter, now, p.staleMs);
    const auto pvSample = essential(e.pv, now, p.staleMs);
    const bool invAligned = invSample && std::abs(*invSample) <= 30000 &&
                            std::abs(double(int32_t(e.inverter.stamp - e.battery.stamp))) <=
                                std::min(p.staleMs, 2000);
    // Use true AC-side feedback (min(priorW_, batt) + inverter_w while in ChargeFirst)
    // to cancel both DC MPPT sensor offsets and Afore's ~+6% internal charge overshoot,
    // driving inverter_w -> 0 W (grid_w == house_load) instead of rectifying AC from grid.
    const int baseChargeW = (priorW_ && effective_ == Strategy::ChargeFirst)
        ? std::min(*priorW_, int(std::lround(*batt)))
        : int(std::lround(*batt));
    const int pvAvailableW = invAligned ? std::max(0, baseChargeW + int(std::lround(*invSample)))
                           : (pvSample ? std::max(0, int(std::lround(*pvSample))) : -1);
    const bool haveVoltage = volt && *volt > 0 && *volt <= 1000;
    const bool voltageSafe =
        (!p.minVolt && !p.maxVolt) || (haveVoltage && *volt >= p.minVolt &&
                                       (!p.maxVolt || *volt <= p.maxVolt));
    const int effBattW =
        (p.surplusDamping == 1 && priorW_ && *priorW_ > 0 &&
         effective_ == Strategy::ChargeFirst)
            ? std::min(*priorW_, int(std::lround(*batt)))
            : int(std::lround(*batt));
    const int surplus = effBattW - int(std::lround(*grid));

    const int balance = surplus + p.gridTarget;

    // Predictive & seasonal autonomous layer (ACTIVE in SHADOW when
    // p.predictive==1 and mode is SelfUse or ChargeFirst)
    if (p.predictive && (p.strategy == 0 || p.strategy == 1)) {
      return tickPredictive(*soc, surplus, balance, pvAvailableW, volt, haveVoltage,
                            voltageSafe, p, now, local, pred, d);
    }

    uint32_t elapsed = (now - start_) / 1000;
    int limit = p.strategy == 1   ? p.chargeFirstSec
                : p.strategy == 4 ? p.deadlineSec
                                  : p.maintenanceSec;
    if (p.strategy == 4 && p.daily && local) {
      const int day = local->tm_year * 366 + local->tm_yday;
      if (day_ >= 0 && day > day_) {
        done_ = false;
        exit_ = "UNCHANGED";
      }
      day_ = std::max(day_, day);
      const int localSeconds =
          local->tm_hour * 3600 + local->tm_min * 60 + local->tm_sec;
      elapsed = 0;
      limit = day < day_ ? 0
                         : dailyRemaining.value_or(std::max(
                               0, p.deadlineMinute * 60 - localSeconds));
    }
    const int goal = p.strategy == 5 ? p.maintenanceSoc : p.target;
    if (temporary && !done_) {
      if (elapsed >= uint32_t(limit))
        finish("DEADLINE_EXPIRED");
      else if (p.strategy != 5 && *soc >= goal)
        finish("TARGET_REACHED");
      else if (p.strategy == 1) {
        if (*soc >= goal - p.hysteresis)
          nearTarget_ = true;
        else if (*soc < goal - 2 * p.hysteresis)
          nearTarget_ = false;
      } else if (p.strategy == 5) {
        if (*soc >= goal && !holdSince_)
          holdSince_ = now;
        if (holdSince_ && *soc < goal - p.hysteresis)
          holdSince_.reset();
        if (holdSince_ &&
            (now - *holdSince_) / 1000 >= uint32_t(p.maintenanceHoldSec))
          finish("MAINTENANCE_COMPLETE");
      }
    }
    d.strategy = done_ ? (p.strategy == 1 ? Strategy::SelfUse
                                          : static_cast<Strategy>(p.fallback))
                       : d.configured;
    d.transition = done_ ? exit_ : "UNCHANGED";
    if (d.strategy == Strategy::Native || d.strategy == Strategy::Safe) {
      d.state = d.strategy == Strategy::Native ? "OBSERVE" : "SAFE";
      d.safetyReason =
          d.strategy == Strategy::Native ? "OBSERVATION" : "SAFE_MODE";
      d.reason = d.strategy == Strategy::Native ? "NATIVE_OBSERVATION"
                                                : "SAFE_REQUESTED";
      d.disposition =
          d.strategy == Strategy::Native ? "OBSERVATION_ONLY" : "SAFE_MODE";
      return complete(d, now);
    }

    d.effectiveFloor = p.floor;
    if (*soc <= p.floor)
      reserve_ = true;
    else if (*soc > std::max(p.floor, p.resumeSoc))
      reserve_ = false;
    const bool charging = d.strategy != Strategy::SelfUse;
    const bool holding =
        d.strategy == Strategy::Maintenance && holdSince_.has_value();
    const bool permitGrid =
        charging && p.gridCharge &&
        !(d.strategy == Strategy::ChargeFirst && p.surplusOnly);
    const int cap =
        std::min(p.charge, d.strategy == Strategy::ChargeFirst ? p.chargeFirstW
                           : charging                          ? p.targetW
                                                               : p.charge);
    d.lower = reserve_ || charging ? 0 : -p.discharge;
    if (p.dischargeA)
      d.lower =
          std::max(*d.lower, haveVoltage ? -int(p.dischargeA * *volt) : 0);
    const int nonGridUpper = (d.strategy == Strategy::ChargeFirst && !p.surplusOnly && pvAvailableW >= 0)
        ? std::max(std::max(0, surplus), pvAvailableW)
        : std::max(0, surplus);
    d.upper = *soc >= p.ceiling
                  ? 0
                  : std::min(cap, permitGrid ? cap : nonGridUpper);
    d.surplusW = surplus;
    d.gridPermitted = permitGrid;
    if (p.chargeA)
      d.upper = std::min(*d.upper, haveVoltage ? int(p.chargeA * *volt) : 0);
    if (p.exportLimit)
      d.lower = std::min(*d.upper, std::max(*d.lower, surplus - p.exportLimit));
    if (!voltageSafe) {
      d.lower = 0;
      d.upper = 0;
    }
    d.state = holding                                              ? "HOLD"
              : d.strategy == Strategy::ChargeFirst && nearTarget_ ? "TAPER"
                                                                   : "RUN";
    d.recommendedChargeA = p.chargeA;
    if (d.strategy == Strategy::Target || d.strategy == Strategy::Maintenance) {
      d.missingWh = std::max(0.0, goal - *soc) * p.capacityWh / p.efficiencyPct;
      const uint32_t reserve =
          d.strategy == Strategy::Maintenance ? p.maintenanceHoldSec : 0;
      const uint32_t remaining = uint32_t(limit) - elapsed;
      const uint32_t available = remaining > reserve ? remaining - reserve : 0;
      if (available)
        d.averageW = int(
            std::min(100000000., std::ceil(*d.missingWh * 3600 / available)));
      d.unreachable =
          *d.missingWh > 0 && (!d.averageW || *d.averageW > *d.upper);
      d.candidate =
          holding ? (*soc < goal ? cap : 0) : d.averageW.value_or(cap);
    } else {
      d.candidate = charging ? (nearTarget_ ? std::min(cap, 250) : cap) : balance;
    }
    return clampAndFinalize(*soc, d, p, voltageSafe, now);
  }

private:
  static bool isWinterDate(const Policy &p, const tm *local) {
    if (!local)
      return p.floor >= 20;
    const int mmdd = (local->tm_mon + 1) * 100 + local->tm_mday;
    if (p.winterStart <= p.winterEnd)
      return mmdd >= p.winterStart && mmdd <= p.winterEnd;
    return mmdd >= p.winterStart || mmdd <= p.winterEnd;
  }

  Decision tickPredictive(double soc, int surplus, int balance, int pvAvailableW,
                          std::optional<double> volt, bool haveVoltage,
                          bool voltageSafe, const Policy &p, uint32_t now,
                          const tm *local, const PredictiveInputs *pred,
                          Decision d) {
    const PredictiveInputs emptyPred{};
    const PredictiveInputs &ha = pred ? *pred : emptyPred;

    // 1. Seasonal minimum SOC: 20% autumn/winter, 10% spring/summer
    const bool isWinter = isWinterDate(p, local);
    const int effectiveFloor =
        p.autoSeason ? (isWinter ? p.winterFloor : p.summerFloor) : p.floor;
    d.effectiveFloor = effectiveFloor;
    d.winterSeason = isWinter;
    d.seasonName = isWinter ? "WINTER" : "SUMMER";

    const int resumeDelta =
        std::max(p.hysteresis, std::max(0, p.resumeSoc - p.floor));
    const int resumeThreshold = std::min(
        p.ceiling - 1,
        p.autoSeason ? (effectiveFloor + resumeDelta)
                     : std::max(effectiveFloor + p.hysteresis, p.resumeSoc));
    if (soc <= effectiveFloor)
      reserve_ = true;
    else if (soc > resumeThreshold)
      reserve_ = false;

    const int currentDay = local ? (local->tm_year * 366 + local->tm_yday) : -1;

    // 2. Fog / weather / ratio correction (midnight rollover + 1h stale decay)
    if (local && fogDay_ >= 0 && currentDay != fogDay_) {
      fogSticky_ = false;
      fogDay_ = currentDay;
    }
    if (ha.weatherValid) {
      d.usedWeather = true;
      fogLastWeatherMs_ = now;
      fogDay_ = currentDay;
      if (ha.fog)
        fogSticky_ = true;
      else if (ha.spreadC <= 1.5 && ha.radiationWm2 < 100.0 &&
               (!local || local->tm_hour < 12))
        fogSticky_ = true;
      else if (!fogSticky_)
        fogSticky_ = false;
      else if ((!ha.fog && ha.radiationWm2 >= 250.0) ||
               (ha.spreadC >= 2.5 && ha.radiationWm2 >= 180.0 &&
                (!ha.ratioValid || ha.ratio >= 0.75))) {
        fogSticky_ = false;
      }
    } else if (fogSticky_ &&
               uint32_t(now - fogLastWeatherMs_) >= 3600u * 1000u) {
      fogSticky_ = false;
    }
    const bool fogActive = fogSticky_;
    d.fogActive = fogActive;

    double factor = 1.0;
    if (ha.ratioValid) {
      d.usedRatio = true;
      factor = std::clamp(ha.ratio, 0.35, 1.0);
    }
    if (fogActive)
      factor *= 0.30;

    // 3. Weekday vs Weekend load profile
    const bool isWeekend =
        local ? (local->tm_wday == 0 || local->tm_wday == 6) : false;
    double loadKw =
        isWeekend ? (p.weekendLoadW / 1000.0) : (p.weekdayLoadW / 1000.0);
    if (ha.loadProfileValid && ha.loadTodayKw > 0.0) {
      loadKw = ha.loadTodayKw;
      d.usedLoadProfile = true;
    }

    // 4. Target deadline window (default 15:30 - 20 min = 15:10, keeping
    // 15:10-15:30 as anticipation recovery)
    const int localMin =
        local ? (local->tm_hour * 60 + local->tm_min) : 12 * 60;
    const int effTargetMin = std::max(0, p.deadlineMinute - p.anticipationMin);
    const bool pastDeadline = local && localMin >= p.deadlineMinute;
    const bool inAnticipationWindow =
        local && localMin >= effTargetMin && localMin < p.deadlineMinute;
    const double remainingHours = local && localMin < effTargetMin
                                      ? (effTargetMin - localMin) / 60.0
                                      : 0.0;

    double expectedPvKwh = 0.0;
    if (ha.forecastValid) {
      d.usedForecast = true;
      expectedPvKwh = ha.remainingForecastKwh * factor;
    }
    const double forecastWindowHours =
        local && !pastDeadline
            ? std::max(0.0, (p.deadlineMinute - localMin) / 60.0)
            : 0.0;
    const double expectedSurplusKwh =
        std::max(0.0, expectedPvKwh - loadKw * forecastWindowHours);
    const double deficitFullKwh =
        std::max(0.0, (double(p.target) - soc) * p.capacityWh / 100000.0);
    const double requiredInputKwh = deficitFullKwh * (100.0 / p.efficiencyPct) *
                                    (p.safetyMarginPct / 100.0);

    const bool tomorrowFavorable =
        ha.forecastValid && ha.tomorrowTotalKwh >= double(p.lowSunKwh);
    const bool todayLowTotal =
        (ha.todayTotalKwh > 0.0 && ha.todayTotalKwh < double(p.lowSunKwh));
    const bool forecastDeficit =
        !pastDeadline && (expectedSurplusKwh < requiredInputKwh);
    const bool poorSolar =
        !ha.forecastValid || fogActive || todayLowTotal || forecastDeficit;
    const bool lowSunMode = isWinter ? (poorSolar || !tomorrowFavorable)
                                     : (poorSolar && !tomorrowFavorable);
    d.lowSunMode = lowSunMode;
    const bool allowLowSunGentle = !fogActive && ha.forecastValid &&
                                   soc >= 80.0 && remainingHours > 1.0 &&
                                   expectedSurplusKwh >= requiredInputKwh * 2.0;
    const bool keepLowSunGentle = !fogActive && ha.forecastValid &&
                                  soc >= 78.0 && remainingHours > 1.0 &&
                                  expectedSurplusKwh >= requiredInputKwh * 1.6;

    const double refVolt = haveVoltage ? *volt : (p.nominalMv / 1000.0);
    const int maxAmpW =
        p.chargeA ? (haveVoltage ? int(p.chargeA * *volt)
                                 : int(p.chargeA * (p.nominalMv / 1000.0)))
                  : p.charge;
    int fullChargeCap = p.charge;
    if (p.chargeA)
      fullChargeCap = std::min(fullChargeCap, maxAmpW);
    if (soc >= 98.0 || (haveVoltage && *volt >= 56.0))
      fullChargeCap = std::min(fullChargeCap, std::max(400, fullChargeCap / 4));
    else if (soc >= 96.0 || (haveVoltage && *volt >= 55.5))
      fullChargeCap = std::min(fullChargeCap, std::max(800, fullChargeCap / 2));

    // 5. Closed-loop phase transitions
    if (!predInit_) {
      predInit_ = true;
      if (soc >= double(p.target) - 0.5) {
        cyclePhase_ = CyclePhase::FullHold;
        fullHoldAccumMs_ = 0;
        fullHoldLastTick_ = now;
      } else if ((lowSunMode && !allowLowSunGentle) || soc <= effectiveFloor) {
        cyclePhase_ = CyclePhase::CaptureChargeFirst;
      } else if (remainingHours > 0.0 || inAnticipationWindow) {
        cyclePhase_ = CyclePhase::GentleCharge;
      } else {
        cyclePhase_ = CyclePhase::SelfUse;
      }
    }

    if (soc <= effectiveFloor) {
      dischargingCycle_ = false;
      cycleDay_ = -1;
    }

    bool justCompleted5MinHold = false;
    const uint32_t dtMs =
        now >= fullHoldLastTick_
            ? std::min<uint32_t>(now - fullHoldLastTick_, 5000u)
            : 0u;
    fullHoldLastTick_ = now;

    switch (cyclePhase_) {
    case CyclePhase::FullHold:
      if (soc < double(p.target - p.hysteresis)) {
        fullHoldAccumMs_ = 0;
        cyclePhase_ = CyclePhase::CaptureChargeFirst;
        d.transition = "HOLD_ABORTED_CHARGE";
      } else {
        if (soc >= double(p.target) - 0.5) {
          fullHoldAccumMs_ += dtMs;
        }
        if (fullHoldAccumMs_ >= uint32_t(p.fullHoldSec) * 1000u) {
          fullHoldAccumMs_ = 0;
          dischargingCycle_ = true;
          cycleDay_ = currentDay;
          cyclePhase_ = CyclePhase::SelfUse;
          d.transition = "CALIBRATION_COMPLETE_SELF_USE";
          justCompleted5MinHold = true;
        }
      }
      break;

    case CyclePhase::CaptureChargeFirst:
      if (soc >= double(p.target) - 0.5) {
        cyclePhase_ = CyclePhase::FullHold;
        fullHoldAccumMs_ = 0;
        d.transition = "FULL_HOLD_STARTED";
      } else if ((!lowSunMode && soc > effectiveFloor + p.hysteresis &&
                  remainingHours > 1.0 && ha.forecastValid &&
                  expectedSurplusKwh >= requiredInputKwh * 1.15) ||
                 allowLowSunGentle) {
        cyclePhase_ = CyclePhase::GentleCharge;
        d.transition = "SWITCH_GENTLE_TARGET";
      }
      break;

    case CyclePhase::GentleCharge:
      if (soc >= double(p.target) - 0.5) {
        cyclePhase_ = CyclePhase::FullHold;
        fullHoldAccumMs_ = 0;
        d.transition = "FULL_HOLD_STARTED";
      } else if (pastDeadline) {
        dischargingCycle_ = true;
        cycleDay_ = currentDay;
        cyclePhase_ = CyclePhase::SelfUse;
        d.transition = "DEADLINE_REACHED_SELF_USE";
      } else if (lowSunMode && !inAnticipationWindow && !keepLowSunGentle) {
        cyclePhase_ = CyclePhase::CaptureChargeFirst;
        d.transition = "CYCLE_CHARGE_FIRST";
      }
      break;

    case CyclePhase::SelfUse:
      if (soc <= effectiveFloor) {
        dischargingCycle_ = false;
        cycleDay_ = -1;
        if ((lowSunMode && !allowLowSunGentle) || !ha.forecastValid || remainingHours <= 0.0) {
          cyclePhase_ = CyclePhase::CaptureChargeFirst;
          d.transition = "CYCLE_CHARGE_FIRST";
        } else {
          cyclePhase_ = CyclePhase::GentleCharge;
          d.transition = "CYCLE_GENTLE_TARGET";
        }
      } else if (!dischargingCycle_) {
        if (lowSunMode && !allowLowSunGentle && !inAnticipationWindow) {
          cyclePhase_ = CyclePhase::CaptureChargeFirst;
          d.transition = "CYCLE_CHARGE_FIRST";
        } else if (soc < double(p.target) &&
                   (remainingHours > 0.0 || inAnticipationWindow)) {
          cyclePhase_ = CyclePhase::GentleCharge;
          d.transition = "CYCLE_GENTLE_TARGET";
        }
      } else if (!lowSunMode && ha.forecastValid && remainingHours > 0.0 &&
                 soc < double(p.target - p.hysteresis) && local &&
                 cycleDay_ >= 0 && currentDay > cycleDay_) {
        dischargingCycle_ = false;
        cycleDay_ = -1;
        cyclePhase_ = CyclePhase::GentleCharge;
        d.transition = "CYCLE_GENTLE_TARGET";
      }
      break;
    }

    // 6. Execute phase policy bounds & candidate
    if (cyclePhase_ == CyclePhase::CaptureChargeFirst ||
        cyclePhase_ == CyclePhase::FullHold) {
      d.strategy = Strategy::ChargeFirst;
      const bool holding100 = (cyclePhase_ == CyclePhase::FullHold);
      d.phase = holding100 ? "FULL_HOLD_5M" : "CAPTURE_CHARGE_FIRST";
      d.state = holding100 ? "HOLD_100" : "CAPTURE";
      const int cap = std::min(fullChargeCap, p.chargeFirstW);
      const bool permitGrid = p.gridCharge && !p.surplusOnly;
      const int nonGridUpper = (!p.surplusOnly && pvAvailableW >= 0)
          ? std::max(std::max(0, surplus), pvAvailableW)
          : std::max(0, surplus);
      d.lower = 0; // Block battery discharge strictly while capturing solar /
                   // holding 100%
      d.upper = soc >= p.ceiling
                    ? 0
                    : std::min(cap, permitGrid ? cap : nonGridUpper);
      d.surplusW = surplus;
      d.gridPermitted = permitGrid;
      d.candidate = cap;
      d.missingWh = deficitFullKwh * 1000.0;
      d.recommendedChargeA = p.chargeA;
      d.reason = holding100 ? "FULL_SOC_HOLD_5M" : "CAPTURE_CHARGE_FIRST";
    } else if (cyclePhase_ == CyclePhase::GentleCharge) {
      d.strategy = Strategy::Target;
      d.phase = "GENTLE_TARGET";
      const int cap = std::min(fullChargeCap, p.targetW);
      const double effHours = std::max(0.25, remainingHours);
      const int rawGentleW =
          int(std::ceil(requiredInputKwh * 1000.0 / effHours));
      const int minGentleW =
          std::min(cap, std::max(200, int(std::lround(refVolt * 4.0))));
      const int gentleW = std::clamp(rawGentleW, minGentleW, cap);
      const bool inRecovery = inAnticipationWindow ||
                              (local && localMin < p.deadlineMinute &&
                               (p.deadlineMinute - localMin) <= 60) ||
                              rawGentleW >= int(cap * 0.9);
      const int targetCapW = inRecovery ? cap : gentleW;
      const bool permitGrid = p.gridCharge;

      d.state = inRecovery ? "RECOVERY" : "GENTLE";
      d.missingWh = deficitFullKwh * 1000.0;
      d.averageW = gentleW;
      d.unreachable = deficitFullKwh > 0.0 && rawGentleW > cap;
      d.recommendedChargeA =
          std::max(1, int(std::ceil(targetCapW / std::max(10.0, refVolt))));
      d.lower = 0;
      d.upper = soc >= p.ceiling
                    ? 0
                    : std::min(targetCapW,
                               permitGrid ? targetCapW : std::max(0, surplus));
      d.surplusW = surplus;
      d.gridPermitted = permitGrid;
      d.candidate = targetCapW;
      d.reason = "GENTLE_TARGET_CHARGE";
    } else {
      // SelfUse phase in tickPredictive â€” apply dynamic threshold & prediction
      d.strategy = Strategy::SelfUse;
      d.phase = "SELF_USE";
      d.state = "RUN";
      d.lower = reserve_ ? 0 : -p.discharge;
      if (p.dischargeA)
        d.lower =
            std::max(*d.lower, haveVoltage ? -int(p.dischargeA * *volt) : 0);

      d.upper =
          soc >= p.ceiling ? 0 : std::min(fullChargeCap, std::max(0, surplus));
      d.surplusW = surplus;
      d.gridPermitted = false;
      if (p.exportLimit)
        d.lower =
            std::min(*d.upper, std::max(*d.lower, surplus - p.exportLimit));
      d.candidate = balance;
      d.recommendedChargeA = p.chargeA;
      if (justCompleted5MinHold)
        d.reason = "FULL_SOC_5MIN_COMPLETE";
    }

    return clampAndFinalize(soc, d, p, voltageSafe, now,
                            justCompleted5MinHold ||
                                (cyclePhase_ != CyclePhase::SelfUse));
  }

  Decision clampAndFinalize(double soc, Decision d, const Policy &p,
                            bool voltageSafe, uint32_t now,
                            bool keepCustomReason = false) {
    if (!voltageSafe) {
      d.lower = 0;
      d.upper = 0;
    }
    int selected = std::clamp(*d.candidate, *d.lower, *d.upper);
    const int bounded = selected;
    d.limited = bounded;
    if (!voltageSafe)
      d.safetyReason = "VOLTAGE_LIMIT";
    else if (*d.candidate < 0 && reserve_)
      d.safetyReason = "SOC_RESERVE";
    else if (*d.candidate > 0 && soc >= p.ceiling)
      d.safetyReason = "SOC_CEILING";
    else if (!keepCustomReason && bounded != *d.candidate)
      d.safetyReason = "POWER_LIMIT";

    if (priorW_ && effective_ == d.strategy) {
      const bool dampedCfDrop = d.strategy == Strategy::ChargeFirst &&
                                !d.gridPermitted &&
                                (!p.surplusOnly || p.surplusDamping == 1) &&
                                selected > 0;
      if (d.strategy == Strategy::SelfUse ||
          ((d.strategy == Strategy::ChargeFirst || d.strategy == Strategy::Target) &&
           !d.gridPermitted && (selected > *priorW_ || dampedCfDrop) &&
           std::string_view(state_) != "TAPER")) {
        const int delta = selected - *priorW_;
        selected =
            *priorW_ +
            (std::abs(delta) <= p.dampingW ? 0 : delta * p.dampingPct / 100);
      }
      const int step =
          int(p.ramp * std::min(now - last_, uint32_t(4000)) / 1000);
      selected = std::abs(selected - *priorW_) < p.deadband
                     ? *priorW_
                     : std::clamp(selected, *priorW_ - step, *priorW_ + step);
    }
    const int finalUpper =
        (voltageSafe && soc < p.ceiling && priorW_ &&
         effective_ == d.strategy && d.strategy == Strategy::ChargeFirst &&
         !d.gridPermitted && p.surplusOnly && p.surplusDamping == 1 &&
         bounded < *priorW_)
            ? std::min(p.charge, std::max(*d.upper, selected))
            : *d.upper;
    if (finalUpper > *d.upper)
      d.upper = finalUpper;
    d.finalWatts = std::clamp(selected, *d.lower, *d.upper);
    if (!keepCustomReason && selected != *d.finalWatts &&
        d.safetyReason == std::string_view("NONE"))
      d.safetyReason = "POWER_LIMIT";

    // Explicit disposition: never leave a modified or cancelled candidate
    // without a cause.
    const int cand = *d.candidate, fin = *d.finalWatts;
    if (fin == cand) {
      d.disposition = "APPLICABLE";
    } else if (!voltageSafe ||
               d.safetyReason == std::string_view("SOC_RESERVE") ||
               d.safetyReason == std::string_view("SOC_CEILING")) {
      d.disposition = fin == 0 ? "SAFETY_LIMIT" : "PARTIAL_SAFETY_LIMIT";
    } else if (bounded != cand) {
      if (cand > 0 && *d.upper == 0 && d.surplusW <= 0 && !d.gridPermitted) {
        d.disposition = (!p.gridCharge && !p.surplusOnly)
                            ? "GRID_CHARGE_DISABLED"
                            : "NO_PV_SURPLUS";
      } else if (fin == 0) {
        d.disposition = "AVAILABLE_POWER_ZERO";
      } else if (cand > 0 && !d.gridPermitted &&
                 *d.upper == std::max(0, d.surplusW)) {
        d.disposition = "PARTIAL_PV_SURPLUS";
      } else {
        d.disposition = "PARTIAL_POWER_LIMIT";
      }
    } else {
      d.disposition = "RAMP_OR_DEADBAND";
    }

    if (!keepCustomReason || d.unreachable) {
      const bool charging = d.strategy != Strategy::SelfUse;
      const bool holding =
          d.strategy == Strategy::Maintenance && holdSince_.has_value();
      d.reason = d.unreachable               ? "UNREACHABLE_AT_CURRENT_LIMIT"
                 : holding                   ? "MAINTENANCE_HOLD"
                 : selected != *d.finalWatts ? "SAFETY_RECLAMP"
                 : bounded != *d.candidate   ? "SAFETY_LIMIT"
                 : bounded != *d.finalWatts  ? "DEADBAND_OR_RAMP"
                 : charging                  ? "CHARGE_REQUEST"
                                             : "GRID_BALANCE";
    }
```

### 5.5 `src/v51/live_trial.cpp` (integrale, righe 1–347)

```cpp
// SPDX-License-Identifier: MIT
#include "live_trial.h"
#include "drivers/afore/v51_reader.h"
#include "live_executor.h"
#include "ems_runtime.h"
#include "clock_service.h"
#include "trainer_response.h"
#include "remote.h"

#include <cstdio>
#include <atomic>
#include <mutex>

namespace heliograph::v51 {
namespace {
Policy trialPolicy;
uint32_t durationMs = 1800000;
enum class Request { None, Preflight, Start, Stop };
std::mutex trialMutex;
std::atomic<bool> active{false};
Request pending = Request::None;
std::optional<uint16_t> nativeMode;
std::optional<afore::ExternalEmsActuator> actuator;
std::optional<LiveExecutor> executor;
std::optional<int> confirmedWatts;
bool trainer = true;
TrainerResponse response;
unsigned sampleSeconds = 2;
uint32_t started = 0, lastWrite = 0, confirmedCount = 0, lastTrace = 0;
uint32_t lastModeSwitch = 0;
unsigned dailyModeSwitches = 0, accountedModeWrites = 0;
int switchDay = -1;
const char* status = "PREFLIGHT_REQUIRED";

void accountModeWrites(uint32_t now) {
    const auto utc = clockStamp().utc;
    std::tm local{};
    const int day = utc && localtime_r(&utc, &local)
        ? (local.tm_year + 1900) * 366 + local.tm_yday
        : int(now / 86400000u);
    if (switchDay != day) {
        if (switchDay >= 0 && (switchDay < 366) == (day < 366) && day > switchDay)
            dailyModeSwitches = 0;
        switchDay = day;
    }
    if (actuator && actuator->modeWriteAttempts() > accountedModeWrites) {
        dailyModeSwitches += actuator->modeWriteAttempts() - accountedModeWrites;
        accountedModeWrites = actuator->modeWriteAttempts();
        lastModeSwitch = now;
    }
}

uint32_t cooldownRemaining(uint32_t now) {
    const auto cooldown = uint32_t(trialPolicy.nativeSwitchCooldownSec) * 1000;
    return cooldown - std::min(cooldown, now - lastModeSwitch);
}

void releaseSession(const char* reason) {
    accountModeWrites(clockStamp().uptime);
    status = reason;
    active.store(false);
    executor.reset();
    actuator.reset();
    nativeMode.reset();
    recordLog(reason);
}
}

bool liveTrialActive() { return active.load(); }

bool liveTrialExecuted() {
    const std::lock_guard guard(trialMutex);
    return active.load() && executor && !executor->nativeDelegated() && confirmedWatts.has_value();
}

std::optional<int> liveTrialAppliedWatts() {
    const std::lock_guard guard(trialMutex);
    if (active.load() && executor && !executor->nativeDelegated()) return confirmedWatts;
    return std::nullopt;
}

bool configureLiveTrainer(bool enabled, unsigned interval) {
    const std::lock_guard guard(trialMutex);
    if (executor || pending != Request::None || interval < 1 || interval > 30) return false;
    trainer = enabled;
    sampleSeconds = interval;
    return true;
}

bool requestLiveTrial(const char* action) {
    const std::lock_guard guard(trialMutex);
    if (strcmp(action, "SHADOW") == 0) {
        pending = Request::Stop;
        return true;
    }
    if (pending != Request::None || executor) return false;
    if (strcmp(action, "PREFLIGHT") == 0) {
        pending = Request::Preflight;
        return true;
    }
    if (strcmp(action, "LIVE") != 0) return false;
    pending = Request::Start;
    return true;
}

void appendLiveTrialStatus(JsonObject out) {
    const std::lock_guard guard(trialMutex);
    out["operating_mode"] = executor ? "LIVE" : "SHADOW";
    out["live_lock"] = status;
    out["live_trial_available"] = true;
    out["live_trainer"] = trainer;
    out["live_trainer_sample_s"] = sampleSeconds;
    out["live_trial_max_w"] = nullptr;
    out["live_trial_duration_s"] = nullptr;
    if (trainer) {
        out["live_trial_duration_s"] = durationMs / 1000;
    }
    out["live_trial_pending"] = pending != Request::None;
    out["live_delegated_native"] = executor && executor->nativeDelegated();
    out["native_mode"] = nullptr;
    if (nativeMode) out["native_mode"] = *nativeMode;
    out["mode_switches_today"] = dailyModeSwitches;
    out["mode_switch_cooldown_remaining_s"] = (cooldownRemaining(clockStamp().uptime) + 999) / 1000;
    out["live_trial_confirmed_count"] = confirmedCount;
    out["modbus_write_count"] = modbusWriteCount();
    out["live_trial_last_confirmed_uptime_ms"] = lastWrite;
    out["live_trial_w"] = nullptr;
    if (confirmedWatts) out["live_trial_w"] = *confirmedWatts;
    const auto& debug = response.diagnostic();
    out["trainer_sample_state"] = debug.sample;
    out["trainer_deadline"] = debug.deadline;
    out["trainer_verification"] = response.verificationState();
    out["trainer_command_age_ms"] = debug.commandAgeMs;
    out["trainer_pending_age_ms"] = debug.pendingAgeMs;
    out["trainer_sample_age_ms"] = debug.sampleAgeMs;
    out["trainer_physical_age_ms"] = nullptr;
    if (debug.physicalAgeMs) out["trainer_physical_age_ms"] = *debug.physicalAgeMs;
}

void serviceLiveTrial(AforeReader& reader, Decision decision, uint32_t now, bool healthy) {
    const std::lock_guard guard(trialMutex);
    accountModeWrites(now);
    const Request request = pending;
    pending = Request::None;
    if (request == Request::Stop && executor) {
        const auto result = executor->disarm();
        releaseSession(result.status == LiveStatus::Shadow ? "LIVE_TRIAL_ABORTED_NATIVE_RESTORED"
                                                          : "LIVE_TRIAL_RELEASE_FAILED");
        return;
    }
    if (request == Request::Stop && !executor) {
        nativeMode.reset();
        status = "PREFLIGHT_REQUIRED";
        return;
    }
    if (request == Request::Preflight) {
        nativeMode = healthy ? afore::ExternalEmsActuator::observedNativeMode(reader, reader.unit())
                             : std::nullopt;
        status = nativeMode ? "LIVE_PREFLIGHT_OK" : "LIVE_PREFLIGHT_FAILED";
        if (nativeMode) {
            char line[64]{};
            snprintf(line, sizeof(line), "LIVE_PREFLIGHT_OK native_mode=%u", unsigned(*nativeMode));
            recordLog(line);
        } else {
            recordLog(status);
        }
    }
    if (request == Request::Start) {
        nativeMode = healthy ? afore::ExternalEmsActuator::observedNativeMode(reader, reader.unit())
                             : std::nullopt;
        if (!nativeMode || !decision.finalWatts || !decision.lower || !decision.upper) {
            releaseSession("LIVE_TRIAL_START_REFUSED");
            return;
        }
        accountedModeWrites = 0;
        actuator.emplace(reader, reader.unit(), *nativeMode, true, recordLog);
        executor.emplace(*actuator);
        trialPolicy = activePolicy();
        durationMs = uint32_t(trialPolicy.trainerSec) * 1000;
        const auto lease = trainer ? std::optional<uint32_t>{durationMs} : std::nullopt;
        const auto socNow = reader.state().soc.usable(now);
        const bool safeForNative = !trainer && trialPolicy.delegateNativeSelfUse == 1 &&
            nativeMode == 0 && decision.strategy == Strategy::SelfUse &&
            trialPolicy.gridTarget == 0 &&
            std::string_view(decision.safetyReason) == "NONE" &&
            socNow && *socNow >= decision.effectiveFloor + std::max(trialPolicy.hysteresis, 3);
        if ((!safeForNative && !actuator->enterExternalBatteryControl()) ||
            !executor->arm(now, lease, safeForNative)) {
            releaseSession(actuator->release() ? "LIVE_TRIAL_START_REFUSED" : "LIVE_TRIAL_RELEASE_FAILED");
            return;
        }
        confirmedCount = lastWrite = 0;
        confirmedWatts.reset();
        lastTrace = now - sampleSeconds * 1000;
        response = TrainerResponse{trialPolicy};
        started = now;
        active.store(true);
        accountModeWrites(now);
        status = trainer ? "LIVE_TRIAL_RUNNING" : "LIVE_RUNNING";
        recordLog(status);
        if (safeForNative) recordLog("LIVE_NATIVE_DELEGATED");
    }
    if (!executor) return;

    if (trainer && now - started >= durationMs) {
        const auto result = executor->disarm();
        releaseSession(result.status == LiveStatus::Shadow ? "LIVE_TRAINER_COMPLETE_NATIVE_RESTORED"
                                                          : "LIVE_TRIAL_RELEASE_FAILED");
        return;
    }
    trialPolicy = activePolicy();
    durationMs = uint32_t(trialPolicy.trainerSec) * 1000;
    executor->updateLease(trainer ? std::optional<uint32_t>{durationMs} : std::nullopt);
    response.updatePolicy(trialPolicy);
    if (!healthy) decision.finalWatts.reset();
    const bool usable = decision.finalWatts && decision.lower && decision.upper &&
        *decision.finalWatts >= *decision.lower && *decision.finalWatts <= *decision.upper &&
        decision.strategy != Strategy::Safe && decision.strategy != Strategy::Native;
    const auto socNow = reader.state().soc.usable(now);
    const bool canDelegateNative = !trainer && trialPolicy.delegateNativeSelfUse == 1 &&
        nativeMode == 0 && decision.strategy == Strategy::SelfUse &&
        trialPolicy.gridTarget == 0 &&
        std::string_view(decision.safetyReason) == "NONE" &&
        socNow && *socNow >= decision.effectiveFloor + std::max(trialPolicy.hysteresis, 3);
    const bool mustResumeExternal = !canDelegateNative &&
        (trainer || !socNow || *socNow <= decision.effectiveFloor + 1 ||
         decision.strategy != Strategy::SelfUse ||
         trialPolicy.delegateNativeSelfUse == 0 ||
         trialPolicy.gridTarget != 0 ||
         std::string_view(decision.safetyReason) != "NONE");
    if (usable && canDelegateNative && !executor->nativeDelegated()) {
        if (nativeDelegationBudgetAllows(cooldownRemaining(now), dailyModeSwitches,
                                         unsigned(trialPolicy.maxModeSwitchesPerDay))) {
            if (executor->delegateNative(now).status != LiveStatus::NativeDelegated) {
                releaseSession("LIVE_TRIAL_RELEASE_FAILED");
                return;
            }
            accountModeWrites(now);
            confirmedWatts.reset();
            response = TrainerResponse{trialPolicy};
            recordLog("LIVE_NATIVE_DELEGATED");
        }
    } else if (usable && mustResumeExternal && executor->nativeDelegated()) {
        const auto resumed = executor->resumeExternal(now);
        if (resumed.status != LiveStatus::Armed) {
            releaseSession(resumed.status == LiveStatus::ReleaseFailed ? "LIVE_TRIAL_RELEASE_FAILED"
                                                                     : "LIVE_TRIAL_FAULT_STOPPED");
            return;
        }
        accountModeWrites(now);
        recordLog("LIVE_NATIVE_RESUMED_EXTERNAL");
    }
    if (trainer && !executor->nativeDelegated() && confirmedWatts && usable) {
        const auto& sample = reader.state().battery;
        const auto measured = sample.usable(now);
        const auto battV = reader.state().batteryVoltage.usable(now);
        const bool physicalChargeLimited = (*confirmedWatts > 0) &&
            ((socNow && *socNow >= 95.0) || (battV && *battV >= 55.4));
        const auto result = response.observe(measured.value_or(NAN), sample.stamp, now, physicalChargeLimited);
        const auto& debug = response.diagnostic();
        if (result != TrainerResponse::Result::Waiting || now - lastTrace >= sampleSeconds * 1000) {
            lastTrace = now;
            char trace[480]{};
            snprintf(trace, sizeof(trace),
                     "TRAINER_DEBUG tick_ms=%u strategy=%s phase=%s disposition=%s safety=%s candidate_w=%d request_w=%d lower_w=%d upper_w=%d expected_w=%d measured_w=%.1f tolerance_w=%.1f sample=%s deadline=%s sample_age_ms=%u command_age_ms=%u pending_age_ms=%u physical_age_ms=%d healthy=%d",
                     unsigned(now), strategyName(decision.strategy), decision.phase, decision.disposition,
                     decision.safetyReason, decision.candidate.value_or(INT32_MIN),
                     decision.finalWatts.value_or(INT32_MIN), decision.lower.value_or(INT32_MIN),
                     decision.upper.value_or(INT32_MIN), *confirmedWatts, measured.value_or(NAN),
                     debug.toleranceW, debug.sample, debug.deadline, unsigned(debug.sampleAgeMs),
                     unsigned(debug.commandAgeMs), unsigned(debug.pendingAgeMs),
                     debug.physicalAgeMs ? int(*debug.physicalAgeMs) : -1, healthy);
            recordLog(trace);
            const auto& energy = reader.state();
            char powerTrace[320]{};
            snprintf(powerTrace, sizeof(powerTrace),
                     "TRAINER_POWER tick_ms=%u grid_w=%.1f grid_ms=%u pv_w=%.1f pv_ms=%u "
                     "inverter_w=%.1f inverter_ms=%u battery_w=%.1f battery_ms=%u "
                     "battery_v=%.2f battery_v_ms=%u battery_a=%.2f battery_a_ms=%u",
                     unsigned(now), energy.grid.usable(now).value_or(NAN), unsigned(energy.grid.stamp),
                     energy.pv.usable(now).value_or(NAN), unsigned(energy.pv.stamp),
                     energy.inverter.usable(now).value_or(NAN), unsigned(energy.inverter.stamp),
                     measured.value_or(NAN), unsigned(sample.stamp),
                     energy.batteryVoltage.usable(now).value_or(NAN), unsigned(energy.batteryVoltage.stamp),
                     energy.batteryCurrent.usable(now).value_or(NAN), unsigned(energy.batteryCurrent.stamp));
            recordLog(powerTrace);
        }
        if (result != TrainerResponse::Result::Waiting) {
            char line[120]{};
            using Result = TrainerResponse::Result;
            const char* event = "MATCH";
            switch (result) {
                case Result::Warning: event = "WARNING"; break;
                case Result::Recover: event = "ERROR"; break;
                case Result::Recovered: event = "RECOVERED"; break;
                case Result::Mismatch: event = "CRITICAL"; break;
                default: break;
            }
            snprintf(line, sizeof(line), "TRAINER %s expected_w=%d measured_w=%.1f reason=%s",
                     event, *confirmedWatts, measured.value_or(NAN), debug.deadline);
            recordLog(line);
            if (result == TrainerResponse::Result::Mismatch) {
                const auto stop = executor->disarm();
                releaseSession(stop.status == LiveStatus::Shadow ? "LIVE_TRAINER_MISMATCH_NATIVE_RESTORED"
                                                                 : "LIVE_TRIAL_RELEASE_FAILED");
                return;
            }
        }
    }
    if (trainer && !executor->nativeDelegated() && usable) {
        const int lower = std::max(*decision.lower, -trialPolicy.trainerDischargeW);
        const int upper = std::min(*decision.upper, trialPolicy.trainerChargeW);
        if (lower > upper) decision.finalWatts.reset();
        else {
            const int requested = std::clamp(*decision.finalWatts, lower, upper);
            const int selected = response.verificationSetpoint(requested, lower, upper, now);
            decision.finalWatts = selected;
            if (selected != requested && now == lastTrace) {
                char line[160]{};
                snprintf(line, sizeof(line),
                         "TRAINER_VERIFY_HOLD tick_ms=%u requested_w=%d held_w=%d lower_w=%d upper_w=%d",
                         unsigned(now), requested, selected, lower, upper);
                recordLog(line);
            }
        }
    }
    const auto result = executor->tick(decision, now, now, 1000);
    if (result.status == LiveStatus::Holding || result.status == LiveStatus::NativeDelegated) return;
    if (result.status != LiveStatus::Applied) {
        char errLine[96]{};
        snprintf(errLine, sizeof(errLine), "LIVE_TRIAL stop status=%d actuator=%s",
                 static_cast<int>(result.status), actuator ? actuator->lastError() : "NONE");
        recordLog(errLine);
        releaseSession(result.status == LiveStatus::ReleaseFailed ? "LIVE_TRIAL_RELEASE_FAILED"
                                                                 : "LIVE_TRIAL_FAULT_STOPPED");
        return;
    }
    confirmedWatts = result.confirmedWatts;
    if (trainer) response.confirmed(*confirmedWatts, now);
    lastWrite = now;
    ++confirmedCount;
    char line[100]{};
    snprintf(line, sizeof(line), "LIVE_TRIAL confirmed=%u ems_w=%d",
             static_cast<unsigned>(confirmedCount), *confirmedWatts);
    recordLog(line);
}
}

```
