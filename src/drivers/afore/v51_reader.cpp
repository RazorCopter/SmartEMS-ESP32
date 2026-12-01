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

void update(EnergyState& state, Block block, const uint16_t* words, uint32_t stamp, bool success,
            unsigned consecutiveFailures = 0) {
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
            const bool withinGrace = sample->status == Quality::Valid &&
                                     sample->value.has_value() &&
                                     consecutiveFailures < 3 &&
                                     (stamp - sample->stamp) <= kSampleStaleMs;
            if (!withinGrace) {
                sample->status = Quality::ReadError;
            }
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
    if (!ownsBus() || unit != kUnit) return false;
    const auto res = transport_.readHoldingRegisters(unit, address, count, words);
    state_.lateFramesDiscarded = transport_.lateFramesDiscarded();
    if (res == ReadOnlyModbusTransport::Result::Timeout ||
        res == ReadOnlyModbusTransport::Result::BadFrame) {
        resilience_.onTimeout(millis());
    }
    return res == ReadOnlyModbusTransport::Result::Ok;
}

bool AforeReader::writeFrame(const uint8_t* frame, size_t size) {
    if (!ownsBus() || !size || frame[0] != kUnit) return false;
    const bool ok = transport_.writeMultipleFrame(frame, size);
    state_.lateFramesDiscarded = transport_.lateFramesDiscarded();
    if (!ok) {
        resilience_.onTimeout(millis());
    }
    return ok;
}
#endif

void AforeReader::start(uint32_t now) {
    if (!started_) {
        started_ = true;
        state_.readHalted = !transport_.begin(kBaud);
        if (state_.readHalted) {
            resilience_.enterHalt(now);
        }
        nextPoll_ = now + 5000;
        recordLog(state_.readHalted ? "RS485_INIT_FAILED" : "RS485_LISTEN_ONLY");
    }
}

void AforeReader::tick(uint32_t now) {
    if (!started_) {
        return;
    }
    if (state_.readHalted) {
        if (resilience_.recoveryDue(now)) {
            transport_.flushInput();
            state_.readHalted = false;
            failures_ = 0;
            phase_ = 0;
            nextPoll_ = now + 500;
            char line[96];
            snprintf(line, sizeof(line), "RS485_RECOVERY_ATTEMPT attempt=%u cooldown_ms=%u",
                     unsigned(resilience_.recoveryAttempt()),
                     unsigned(resilience_.activeCooldownMs()));
            recordLog(line);
        }
        return;
    }
    if (transport_.drainIfInWindow()) {
        state_.lateFramesDiscarded = transport_.lateFramesDiscarded();
        char line[80];
        snprintf(line, sizeof(line), "RS485_LATE_FRAME_DISCARDED count=%u",
                 unsigned(state_.lateFramesDiscarded));
        recordLog(line);
        return;
    }
    const bool busHasBytes = transport_.hasBufferedBytes();
    const auto idle = resilience_.onIdleObservation(now, busHasBytes);
    if (idle == Rs485Resilience::IdleCheck::LateFrameDrained) {
        transport_.flushInput();
        state_.lateFramesDiscarded =
            std::max(state_.lateFramesDiscarded + 1, transport_.lateFramesDiscarded());
        char line[80];
        snprintf(line, sizeof(line), "RS485_LATE_FRAME_DISCARDED count=%u",
                 unsigned(state_.lateFramesDiscarded));
        recordLog(line);
        return;
    }
    if (idle == Rs485Resilience::IdleCheck::TrafficWarning) {
        transport_.flushInput();
        char line[96];
        snprintf(line, sizeof(line), "RS485_IDLE_TRAFFIC_IGNORED streak=%u/%u",
                 unsigned(resilience_.idleTrafficStreak()),
                 unsigned(Rs485Resilience::kSecondMasterStrikeThreshold));
        recordLog(line);
        return;
    }
    if (idle == Rs485Resilience::IdleCheck::HaltSecondMaster) {
        transport_.flushInput();
        state_.readHalted = true;
        const uint32_t backoffMs = resilience_.enterHalt(now);
        char line[144];
        snprintf(line, sizeof(line),
                 "RS485_HALTED unexpected traffic while idle; possible second master backoff_ms=%u",
                 unsigned(backoffMs));
        recordLog(line);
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
    state_.lateFramesDiscarded = std::max(state_.lateFramesDiscarded, transport_.lateFramesDiscarded());
    bool ok = result == ReadOnlyModbusTransport::Result::Ok;
    const auto stamp = millis();
    if (result == ReadOnlyModbusTransport::Result::Timeout ||
        result == ReadOnlyModbusTransport::Result::BadFrame) {
        resilience_.onTimeout(stamp);
    } else if (result == ReadOnlyModbusTransport::Result::Traffic) {
        transport_.flushInput();
    }
    if (block.address == 507 && ok) {
        // Validate the grid block now, but publish the high-priority pair together.
        EnergyState decoded = state_;
        update(decoded, block, words.data(), stamp, true, 0);
        ok = decoded.grid.status == Quality::Valid &&
             decoded.inverter.status == Quality::Valid;
        if (ok) {
            gridWords_ = words;
            gridStamp_ = stamp;
        } else {
            state_.grid.status = Quality::Invalid;
            state_.inverter.status = Quality::Invalid;
            recordLog("FC04_DECODE_INVALID");
        }
    } else {
        update(state_, block, words.data(), stamp, ok, ok ? 0 : failures_ + 1);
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
                    update(state_, candidate, gridWords_.data(), gridStamp_, true, 0);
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
        resilience_.onGoodRead();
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
        state_.readHalted = failures_ >= 3;
        uint32_t backoffMs = 0;
        if (state_.readHalted) {
            backoffMs = resilience_.enterHalt(stamp);
        }
        char line[144];
        if (state_.readHalted) {
            snprintf(line, sizeof(line),
                     "FC04_ERROR addr=%u count=%u result=%d failures=%u RS485_HALTED backoff_ms=%u",
                     block.address, block.count, int(result), failures_, unsigned(backoffMs));
        } else {
            snprintf(line, sizeof(line), "FC04_ERROR addr=%u count=%u result=%d failures=%u",
                     block.address, block.count, int(result), failures_);
        }
        recordLog(line);
    }
    nextPoll_ = stamp + (ok ? gap : 1000);
}
}
