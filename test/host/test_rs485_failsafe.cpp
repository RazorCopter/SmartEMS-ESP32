// SPDX-License-Identifier: MIT
#include <cassert>
#include <cstdio>
#include <cstring>

#include "v51/energy_state.h"
#include "v51/live_failsafe.h"
#include "v51/rs485_resilience.h"

using namespace heliograph::v51;

static void testRs485DrainWindowAndDebounce() {
    Rs485Resilience r;
    static_assert(Rs485Resilience::kResponseTimeoutMs >= 400);
    static_assert(Rs485Resilience::kPostTimeoutDrainMs == 300);
    static_assert(Rs485Resilience::kSecondMasterStrikeThreshold == 3);

    // 1. Timeout opens 300 ms drain window; late reply at +150 ms is drained, NOT idle traffic.
    r.onTimeout(1000);
    assert(r.inDrainWindow(1150));
    assert(r.onIdleObservation(1150, true) == Rs485Resilience::IdleCheck::LateFrameDrained);
    assert(r.lateFramesDiscarded() == 1);
    assert(r.idleTrafficStreak() == 0);

    // Another late chunk at +290 ms is still drained.
    assert(r.onIdleObservation(1290, true) == Rs485Resilience::IdleCheck::LateFrameDrained);
    assert(r.lateFramesDiscarded() == 2);
    assert(r.idleTrafficStreak() == 0);

    // 2. Outside drain window (+300 ms): requires 3 consecutive detections to halt.
    assert(!r.inDrainWindow(1300));
    assert(r.onIdleObservation(1300, true) == Rs485Resilience::IdleCheck::TrafficWarning);
    assert(r.idleTrafficStreak() == 1);
    assert(r.onIdleObservation(1320, true) == Rs485Resilience::IdleCheck::TrafficWarning);
    assert(r.idleTrafficStreak() == 2);
    // Clean idle check resets streak!
    assert(r.onIdleObservation(1340, false) == Rs485Resilience::IdleCheck::Clean);
    assert(r.idleTrafficStreak() == 0);

    // 3 consecutive spontaneous idle traffic detections -> HaltSecondMaster!
    assert(r.onIdleObservation(1400, true) == Rs485Resilience::IdleCheck::TrafficWarning);
    assert(r.onIdleObservation(1420, true) == Rs485Resilience::IdleCheck::TrafficWarning);
    assert(r.onIdleObservation(1440, true) == Rs485Resilience::IdleCheck::HaltSecondMaster);
    assert(r.idleTrafficStreak() == 0);
}

static void testRs485ExponentialBackoff() {
    Rs485Resilience r;
    // 2s -> 5s -> 15s -> 60s -> 60s
    assert(r.enterHalt(1000) == 2000);
    assert(!r.recoveryDue(2999));
    assert(r.recoveryDue(3000));

    assert(r.enterHalt(3000) == 5000);
    assert(!r.recoveryDue(7999));
    assert(r.recoveryDue(8000));

    assert(r.enterHalt(8000) == 15000);
    assert(r.enterHalt(23000) == 60000);
    assert(r.enterHalt(83000) == 60000);

    // Successful read resets backoff back to 2s
    r.onGoodRead();
    assert(r.recoveryAttempt() == 0);
    assert(r.enterHalt(150000) == 2000);
}

static void testChannelGracePeriod() {
    Sample soc{65.0, 10000, Quality::Valid};
    // Valid up to 6000 ms age
    assert(soc.usable(15999).has_value());
    assert(*soc.usable(16000) == 65.0);
    assert(*soc.age(16000) == 6000);
    // Beyond 6000 ms -> Stale (null)
    assert(soc.quality(16001) == Quality::Stale);
    assert(!soc.usable(16001).has_value());
}

static void testFailsafeAutoRecovery45s() {
    LiveFailsafeMachine fsm;
    fsm.setDesiredMode(DesiredMode::Live);
    fsm.onLiveArmed();
    assert(fsm.runtimeState() == RuntimeState::LiveActive);
    assert(fsm.desiredMode() == DesiredMode::Live);

    // Single transient fault -> LIVE_FAILSAFE_HOLD (NOT latched)
    assert(!fsm.enterFailsafeHold(10000, true));
    assert(fsm.runtimeState() == RuntimeState::LiveFailsafeHold);
    assert(fsm.faultCount15m(10000) == 1);
    assert(!fsm.faultLatched());

    // Bus halted for 10 s -> stays in hold
    assert(fsm.tickHold(15000, false, false, 5) == LiveFailsafeMachine::HoldAction::StayHold);
    assert(fsm.tickHold(20000, true, true, 5) == LiveFailsafeMachine::HoldAction::StayHold);

    // At +30s (t=50000), a new Modbus error resets the 45 s timer!
    assert(fsm.tickHold(50000, true, true, 6) == LiveFailsafeMachine::HoldAction::StayHold);
    // At t=65000 (only 15s since error=6), must NOT recover yet
    assert(fsm.tickHold(65000, true, true, 6) == LiveFailsafeMachine::HoldAction::StayHold);
    // At t=94999 (44.999s since error=6), must NOT recover yet
    assert(fsm.tickHold(94999, true, true, 6) == LiveFailsafeMachine::HoldAction::StayHold);
    // At t=95000 (45.000s continuous with 0 new errors), AUTO RECOVER!
    assert(fsm.tickHold(95000, true, true, 6) == LiveFailsafeMachine::HoldAction::AutoRecover);
    fsm.onLiveArmed();
    assert(fsm.runtimeState() == RuntimeState::LiveActive);
}

static void testCircuitBreakerFlappingAnd5MinTimeout() {
    // (a) >= 4 entries into LIVE_FAILSAFE_HOLD within 15 minutes -> LATCHED
    LiveFailsafeMachine fsm;
    fsm.setDesiredMode(DesiredMode::Live);
    fsm.onLiveArmed();
    assert(!fsm.enterFailsafeHold(100000, true)); // 1
    fsm.onLiveArmed();
    assert(!fsm.enterFailsafeHold(200000, true)); // 2
    fsm.onLiveArmed();
    assert(!fsm.enterFailsafeHold(300000, true)); // 3
    assert(fsm.faultCount15m(300000) == 3);
    fsm.onLiveArmed();
    assert(fsm.enterFailsafeHold(400000, true));  // 4 -> LATCH!
    assert(fsm.faultLatched());
    assert(fsm.desiredMode() == DesiredMode::Shadow);
    assert(fsm.runtimeState() == RuntimeState::Shadow);

    // Manual setDesiredMode(Live) clears latch and fault counter
    fsm.setDesiredMode(DesiredMode::Live);
    assert(!fsm.faultLatched());
    assert(fsm.faultCount15m(401000) == 0);
    fsm.onLiveArmed();

    // (b) Continuous hold > 5 minutes (300,000 ms) -> LATCHED
    assert(!fsm.enterFailsafeHold(500000, true));
    assert(fsm.tickHold(800000, false, false, 10) == LiveFailsafeMachine::HoldAction::StayHold);
    assert(fsm.tickHold(800001, false, false, 10) == LiveFailsafeMachine::HoldAction::LatchFault);
    assert(fsm.faultLatched());
    assert(fsm.desiredMode() == DesiredMode::Shadow);
    assert(fsm.runtimeState() == RuntimeState::Shadow);
}

int main() {
    testRs485DrainWindowAndDebounce();
    testRs485ExponentialBackoff();
    testChannelGracePeriod();
    testFailsafeAutoRecovery45s();
    testCircuitBreakerFlappingAnd5MinTimeout();
    std::printf("ALL RS485 + FAILSAFE TESTS PASSED\n");
    return 0;
}
