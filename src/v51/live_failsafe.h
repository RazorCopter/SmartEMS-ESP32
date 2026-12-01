// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace heliograph::v51 {

enum class DesiredMode : uint8_t { Shadow = 0, Live = 1 };
enum class RuntimeState : uint8_t { Shadow = 0, LiveActive = 1, LiveFailsafeHold = 2 };

inline constexpr const char* desiredModeName(DesiredMode mode) {
    return mode == DesiredMode::Live ? "LIVE" : "SHADOW";
}

inline constexpr const char* runtimeStateName(RuntimeState state) {
    switch (state) {
        case RuntimeState::LiveActive: return "LIVE_ACTIVE";
        case RuntimeState::LiveFailsafeHold: return "LIVE_FAILSAFE_HOLD";
        default: return "SHADOW";
    }
}

// Pure, host-testable EMS Failsafe + Auto-Recovery + Circuit Breaker state machine:
//  - Separates persisted desired_mode (SHADOW | LIVE) from runtime_state
//    (SHADOW | LIVE_ACTIVE | LIVE_FAILSAFE_HOLD).
//  - Enters LIVE_FAILSAFE_HOLD on transient telemetry/bus faults instead of permanently
//    dropping to SHADOW.
//  - Auto-recovers LIVE_FAILSAFE_HOLD -> LIVE_ACTIVE after 45 s continuous healthy
//    telemetry with 0 new Modbus errors.
//  - Circuit breaker latches to SHADOW (LIVE_FAULT_LATCHED) only when:
//      (a) >= 4 entries into LIVE_FAILSAFE_HOLD within a rolling 15-minute window, OR
//      (b) LIVE_FAILSAFE_HOLD persists uninterrupted for > 5 minutes.
class LiveFailsafeMachine {
public:
    static constexpr uint32_t kAutoRecoveryStableMs = 45000;
    static constexpr uint32_t kFlappingWindowMs = 900000;     // 15 minutes
    static constexpr uint32_t kFlappingThreshold = 4;
    static constexpr uint32_t kMaxContinuousHoldMs = 300000;  // 5 minutes

    enum class HoldAction { StayHold, AutoRecover, LatchFault };

    void restoreDesiredMode(DesiredMode mode) {
        desired_ = mode;
        runtime_ = RuntimeState::Shadow;
        faultLatched_ = false;
        fallbackReleased_ = false;
        recoveryClockRunning_ = false;
        faultCount_ = 0;
    }

    void setDesiredMode(DesiredMode mode) {
        desired_ = mode;
        faultLatched_ = false;
        faultCount_ = 0;
        recoveryClockRunning_ = false;
        fallbackReleased_ = false;
        if (mode == DesiredMode::Shadow) {
            runtime_ = RuntimeState::Shadow;
        }
    }

    void onLiveArmed() {
        runtime_ = RuntimeState::LiveActive;
        faultLatched_ = false;
        fallbackReleased_ = false;
        recoveryClockRunning_ = false;
    }

    void onSessionStoppedToShadow() {
        runtime_ = RuntimeState::Shadow;
        recoveryClockRunning_ = false;
        fallbackReleased_ = false;
    }

    // Returns true if entering failsafe immediately tripped the 15-minute flapping breaker.
    bool enterFailsafeHold(uint32_t now, bool countAsFault = true) {
        if (runtime_ == RuntimeState::LiveFailsafeHold) {
            return false;
        }
        runtime_ = RuntimeState::LiveFailsafeHold;
        failsafeEnteredAt_ = now;
        fallbackReleased_ = false;
        recoveryClockRunning_ = false;
        if (countAsFault) {
            pruneFaults(now);
            if (faultCount_ < faultTimes_.size()) {
                faultTimes_[faultCount_++] = now;
            } else {
                for (size_t i = 1; i < faultTimes_.size(); ++i) {
                    faultTimes_[i - 1] = faultTimes_[i];
                }
                faultTimes_[faultTimes_.size() - 1] = now;
            }
            if (faultCount_ >= kFlappingThreshold) {
                latchFault();
                return true;
            }
        }
        return false;
    }

    HoldAction tickHold(uint32_t now, bool busNotHalted, bool telemetryCompleteAndFresh,
                        uint32_t currentModbusErrors) {
        pruneFaults(now);
        if (runtime_ != RuntimeState::LiveFailsafeHold) {
            return HoldAction::StayHold;
        }
        if ((now - failsafeEnteredAt_) > kMaxContinuousHoldMs) {
            latchFault();
            return HoldAction::LatchFault;
        }
        if (!busNotHalted || !telemetryCompleteAndFresh) {
            recoveryClockRunning_ = false;
            return HoldAction::StayHold;
        }
        if (!recoveryClockRunning_) {
            recoveryClockRunning_ = true;
            recoveryStableSince_ = now;
            recoveryStartErrors_ = currentModbusErrors;
            return HoldAction::StayHold;
        }
        if (currentModbusErrors != recoveryStartErrors_) {
            recoveryStableSince_ = now;
            recoveryStartErrors_ = currentModbusErrors;
            return HoldAction::StayHold;
        }
        if ((now - recoveryStableSince_) >= kAutoRecoveryStableMs) {
            recoveryClockRunning_ = false;
            return HoldAction::AutoRecover;
        }
        return HoldAction::StayHold;
    }

    void markFallbackReleased() { fallbackReleased_ = true; }
    bool fallbackReleased() const { return fallbackReleased_; }

    uint32_t faultCount15m(uint32_t now) const {
        uint32_t count = 0;
        for (size_t i = 0; i < faultCount_; ++i) {
            if ((now - faultTimes_[i]) <= kFlappingWindowMs) {
                ++count;
            }
        }
        return count;
    }

    DesiredMode desiredMode() const { return desired_; }
    RuntimeState runtimeState() const { return runtime_; }
    bool faultLatched() const { return faultLatched_; }
    uint32_t failsafeEnteredAt() const { return failsafeEnteredAt_; }

private:
    void latchFault() {
        faultLatched_ = true;
        desired_ = DesiredMode::Shadow;
        runtime_ = RuntimeState::Shadow;
        recoveryClockRunning_ = false;
    }

    void pruneFaults(uint32_t now) {
        size_t keep = 0;
        for (size_t i = 0; i < faultCount_; ++i) {
            if ((now - faultTimes_[i]) <= kFlappingWindowMs) {
                faultTimes_[keep++] = faultTimes_[i];
            }
        }
        faultCount_ = keep;
    }

    DesiredMode desired_ = DesiredMode::Shadow;
    RuntimeState runtime_ = RuntimeState::Shadow;
    bool faultLatched_ = false;
    bool fallbackReleased_ = false;
    uint32_t failsafeEnteredAt_ = 0;
    bool recoveryClockRunning_ = false;
    uint32_t recoveryStableSince_ = 0;
    uint32_t recoveryStartErrors_ = 0;
    std::array<uint32_t, 16> faultTimes_{};
    size_t faultCount_ = 0;
};

} // namespace heliograph::v51
