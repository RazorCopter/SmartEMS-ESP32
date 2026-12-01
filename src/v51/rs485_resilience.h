// SPDX-License-Identifier: MIT
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

namespace heliograph::v51 {

// Pure, host-testable RS485 resilience state machine:
//  - 500 ms Modbus RTU response timeout (configured in transport)
//  - 300 ms post-timeout quiet/drain window to absorb late Afore replies
//  - 3-strike debounce on spontaneous idle traffic before halting the bus
//  - Exponential recovery backoff: 2s -> 5s -> 15s -> 60s
class Rs485Resilience {
public:
    static constexpr uint32_t kResponseTimeoutMs = 500;
    static constexpr uint32_t kPostTimeoutDrainMs = 300;
    static constexpr uint8_t kSecondMasterStrikeThreshold = 3;
    static constexpr std::array<uint32_t, 4> kRecoveryBackoffMs{2000, 5000, 15000, 60000};

    enum class IdleCheck { Clean, LateFrameDrained, TrafficWarning, HaltSecondMaster };

    void onTimeout(uint32_t now) {
        drainActive_ = true;
        drainUntil_ = now + kPostTimeoutDrainMs;
    }

    bool inDrainWindow(uint32_t now) const {
        return drainActive_ && static_cast<int32_t>(now - drainUntil_) < 0;
    }

    IdleCheck onIdleObservation(uint32_t now, bool busHasBytes) {
        if (!busHasBytes) {
            if (drainActive_ && static_cast<int32_t>(now - drainUntil_) >= 0) {
                drainActive_ = false;
            }
            idleTrafficStreak_ = 0;
            return IdleCheck::Clean;
        }
        if (inDrainWindow(now)) {
            ++lateFramesDiscarded_;
            return IdleCheck::LateFrameDrained;
        }
        drainActive_ = false;
        ++idleTrafficStreak_;
        if (idleTrafficStreak_ >= kSecondMasterStrikeThreshold) {
            idleTrafficStreak_ = 0;
            return IdleCheck::HaltSecondMaster;
        }
        return IdleCheck::TrafficWarning;
    }

    void recordLateFrameDiscarded() { ++lateFramesDiscarded_; }

    uint32_t enterHalt(uint32_t now) {
        haltedAt_ = now;
        const size_t idx = std::min<size_t>(recoveryAttempt_, kRecoveryBackoffMs.size() - 1);
        activeCooldownMs_ = kRecoveryBackoffMs[idx];
        if (recoveryAttempt_ < kRecoveryBackoffMs.size() - 1) {
            ++recoveryAttempt_;
        }
        idleTrafficStreak_ = 0;
        drainActive_ = false;
        return activeCooldownMs_;
    }

    bool recoveryDue(uint32_t now) const {
        return (now - haltedAt_) >= activeCooldownMs_;
    }

    void onGoodRead() {
        idleTrafficStreak_ = 0;
        recoveryAttempt_ = 0;
        drainActive_ = false;
    }

    uint32_t lateFramesDiscarded() const { return lateFramesDiscarded_; }
    uint8_t idleTrafficStreak() const { return idleTrafficStreak_; }
    uint8_t recoveryAttempt() const { return recoveryAttempt_; }
    uint32_t activeCooldownMs() const { return activeCooldownMs_; }

private:
    bool drainActive_ = false;
    uint32_t drainUntil_ = 0;
    uint32_t lateFramesDiscarded_ = 0;
    uint8_t idleTrafficStreak_ = 0;
    uint8_t recoveryAttempt_ = 0;
    uint32_t haltedAt_ = 0;
    uint32_t activeCooldownMs_ = kRecoveryBackoffMs[0];
};

} // namespace heliograph::v51
