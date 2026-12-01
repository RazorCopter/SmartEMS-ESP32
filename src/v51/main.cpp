// SPDX-License-Identifier: MIT
#include <Arduino.h>
#include <Wire.h>
#include <driver/gpio.h>
#include <esp_task_wdt.h>

SET_LOOP_TASK_STACK_SIZE(12288);

#include "boards/waveshare_esp32_s3_relay_1ch.h"
#include "clock_service.h"
#include "remote.h"
#include "ems_runtime.h"
#include "m5.h"
#include "live_trial.h"
#include "drivers/afore/v51_reader.h"
#include <esp_ota_ops.h>

namespace {
using namespace heliograph;
static_assert(board::kRelayCount == 1 && board::kRelayPins[0] == 47 && board::kRelayActiveHigh);
constexpr auto kAux = static_cast<gpio_num_t>(board::kRelayPins[0]);

void disableAux() {
    gpio_set_level(kAux, 0);
    gpio_set_direction(kAux, GPIO_MODE_INPUT_OUTPUT);
}

bool watchdogReady = false;
bool remoteReady = false;
v51::AforeReader reader;
bool readsStarted = false;

const char* sampleValue(const v51::Sample& sample, uint32_t now, char (&out)[20]) {
    const auto value = sample.usable(now);
    if (!value) return "null";
    snprintf(out, sizeof(out), "%.5g", *value);
    return out;
}


void serialSetup() {
    static char command[20]{};
    static size_t length = 0;
    for (int bytes = 0; bytes < 32 && Serial.available(); ++bytes) {
        const int input = Serial.read();
        if (input == '\n') {
            if (length == 9 && memcmp(command, "SETUP KEY", 9) == 0) {
                char admin[65]{};
                v51::copyManagementPassword(admin);
                Serial.printf("setup_admin_password=%s\n", admin);
            }
            length = 0;
        } else if (input != '\r' && length < sizeof(command)) {
            command[length++] = static_cast<char>(input);
        }
    }
}
}

// Arduino invokes this before setup and before any application service is created.
extern "C" void initVariant() {
    disableAux();
}

void setup() {
    disableAux();
    Serial.begin(115200);
    Serial.setTxTimeoutMs(0);
    Wire.begin(board::kRtcSda, board::kRtcScl, 100000);
    Wire.setTimeOut(50);

    if (esp_task_wdt_status(nullptr) == ESP_ERR_INVALID_STATE) {
        const esp_task_wdt_config_t config{10000, 0, true};
        esp_task_wdt_init(&config);
    }
    watchdogReady = esp_task_wdt_status(nullptr) == ESP_OK || esp_task_wdt_add(nullptr) == ESP_OK;
    remoteReady = v51::beginRemote();
    v51::recordLog(remoteReady ? "HTTP service started" : "HTTP service unavailable");
}

void loop() {
    static uint32_t sequence = 0;
    static uint32_t lastHeartbeat = millis() - 1000;
    serialSetup();
    if (!readsStarted && millis() >= 11000) {
        esp_ota_img_states_t otaState{};
        const auto* running = esp_ota_get_running_partition();
        if (running && esp_ota_get_state_partition(running, &otaState) == ESP_OK &&
            otaState == ESP_OTA_IMG_VALID) {
            readsStarted = true;
            reader.start(millis());
        }
    }
    reader.tick(millis());
    v51::serviceAux(readsStarted && watchdogReady && !reader.state().readHalted);
    if (millis() - lastHeartbeat >= 1000) {
        lastHeartbeat = millis();
        const auto clock=v51::clockStamp();
        char row[320]{};
        snprintf(row, sizeof(row), "%s heartbeat=%lu reset=%d heap=%u min_heap=%u "
                 "psram=%u psram_free=%u time_source=%s watchdog=%s AUX1=%s gpio47=%d "
                 "modbus_write_count=%u",
                 v51::liveTrialActive() ? "LIVE" : "SHADOW", static_cast<unsigned long>(++sequence),
                 int(esp_reset_reason()), ESP.getFreeHeap(), ESP.getMinFreeHeap(), ESP.getPsramSize(),
                 ESP.getFreePsram(), v51::timeSourceName(clock.source), watchdogReady ? "on" : "error",
                 v51::auxOn() ? "ON" : "OFF", gpio_get_level(kAux), v51::modbusWriteCount());
        v51::recordLog(row);
        const auto& state = reader.state();
        char soc[20], grid[20], pv[20], battery[20], load[20], temperature[20], voltage[20], frequency[20];
        snprintf(row, sizeof(row), "EnergyState reads=%u errors=%u halted=%d soc=%s grid_w=%s pv_w=%s battery_w=%s load_w=%s temp_c=%s grid_v=%s hz=%s ages_ms=%u/%u/%u/%u grid_batt_skew_ms=%u",
                 state.goodReads, state.errors, state.readHalted,
                 sampleValue(state.soc, lastHeartbeat, soc), sampleValue(state.grid, lastHeartbeat, grid),
                 sampleValue(state.pv, lastHeartbeat, pv), sampleValue(state.battery, lastHeartbeat, battery),
                 sampleValue(state.load, lastHeartbeat, load), sampleValue(state.temperature, lastHeartbeat, temperature),
                 sampleValue(state.voltage, lastHeartbeat, voltage), sampleValue(state.frequency, lastHeartbeat, frequency),
                 state.soc.age(lastHeartbeat).value_or(0), state.grid.age(lastHeartbeat).value_or(0),
                 state.pv.age(lastHeartbeat).value_or(0), state.battery.age(lastHeartbeat).value_or(0),
                 state.grid.value && state.battery.value
                     ? std::min(state.grid.stamp - state.battery.stamp, state.battery.stamp - state.grid.stamp) : UINT32_MAX);
        v51::recordLog(row);
        const auto decision = v51::tickEms(state,lastHeartbeat,sequence,false);
#ifdef V51_LIVE_TRIAL
        const auto pol = v51::activePolicy();
        const bool needsClock = (pol.predictive == 1 && (pol.strategy == 0 || pol.strategy == 1)) ||
                                (pol.strategy == 4 && pol.daily == 1);
        v51::serviceLiveTrial(reader, decision, lastHeartbeat,
            readsStarted && watchdogReady && !state.readHalted && (!needsClock || clock.utc) &&
            state.batteryVoltage.usable(lastHeartbeat).has_value());
        v51::recordEmsDecision(state, decision, lastHeartbeat, sequence,
                               v51::liveTrialExecuted(), v51::liveTrialAppliedWatts());
#else
        v51::recordEmsDecision(state, decision, lastHeartbeat, sequence, false, std::nullopt);
#endif
    }
    v51::tickRemote(remoteReady && watchdogReady &&
                    ESP.getPsramSize() == 8 * 1024 * 1024);
    if (watchdogReady) esp_task_wdt_reset();
    delay(20);
}
