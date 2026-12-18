// SPDX-License-Identifier: MIT
#include "live_trial.h"
#include "drivers/afore/v51_reader.h"
#include "live_executor.h"
#include "live_failsafe.h"
#include "ems_runtime.h"
#include "clock_service.h"
#include "trainer_response.h"
#include "remote.h"

#include <Preferences.h>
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
bool pendingFromModeAction = false;
bool hasTrainerConfig = false;
bool reqTrainer = true;
unsigned reqSampleSeconds = 2;

struct LiveTrialSnapshot {
    bool operatingLive = false;
    DesiredMode desiredMode = DesiredMode::Shadow;
    RuntimeState runtimeState = RuntimeState::Shadow;
    uint32_t faultCount15m = 0;
    const char* liveLock = "PREFLIGHT_REQUIRED";
    bool trainer = true;
    unsigned sampleSeconds = 2;
    uint32_t durationMs = 1800000;
    bool delegatedNative = false;
    std::optional<uint16_t> nativeMode;
    unsigned dailyModeSwitches = 0;
    uint32_t cooldownRemainingMs = 0;
    uint32_t confirmedCount = 0;
    uint32_t lastWrite = 0;
    std::optional<int> confirmedWatts;
    const char* trainerSampleState = "UNINITIALIZED";
    const char* trainerDeadline = "NONE";
    const char* trainerVerification = "NORMAL";
    uint32_t trainerCommandAgeMs = 0;
    uint32_t trainerPendingAgeMs = 0;
    uint32_t trainerSampleAgeMs = 0;
    std::optional<uint32_t> trainerPhysicalAgeMs;
    std::optional<int> inverterSocMinPct;
    std::optional<int> inverterExportLimitW;
};
LiveTrialSnapshot snapshot;
LiveFailsafeMachine failsafe;
std::optional<uint16_t> nativeMode;
std::optional<afore::ExternalEmsActuator> actuator;
std::optional<LiveExecutor> executor;
std::optional<int> confirmedWatts;
bool trainer = true;
TrainerResponse response;
unsigned sampleSeconds = 2;
uint32_t started = 0, lastWrite = 0, confirmedCount = 0, lastTrace = 0;
std::optional<uint32_t> lastModeSwitch;
std::optional<uint32_t> powerLimitSince;
std::optional<int> syncedInverterSocMinPct;
std::optional<uint32_t> lastSocMinSyncAttemptMs;
std::optional<int> syncedInverterExportW;
std::optional<uint32_t> lastExportSyncAttemptMs;
constexpr uint16_t kInverterSocMinReg = 0x0BBE;      // Limite SOC (Scarica), scale 0.1 (%)
constexpr uint16_t kInverterExportLimitReg = 0x07FE; // Limite Potenza Immissione, scale 5 (W)
constexpr uint32_t kInverterSyncRetryMs = 300000u;   // 5 min readback interval and retry backoff
unsigned dailyModeSwitches = 0, accountedModeWrites = 0;
int switchDay = -1;
bool budgetLoaded = false;
bool desiredModeLoaded = false;
bool bootAutoResumePending = false;
bool bootOrphanChecked = false;
const char* status = "PREFLIGHT_REQUIRED";

struct SwitchBudgetNvs {
    int day;
    unsigned count;
};

void loadSwitchBudgetOnce() {
    if (budgetLoaded) return;
    budgetLoaded = true;
    Preferences prefs;
    if (prefs.begin("afore-v51", true)) {
        SwitchBudgetNvs saved{};
        if (prefs.getBytesLength("live-sw-v1") == sizeof(saved) &&
            prefs.getBytes("live-sw-v1", &saved, sizeof(saved)) == sizeof(saved)) {
            switchDay = saved.day;
            dailyModeSwitches = saved.count;
        }
        prefs.end();
    }
}

void saveSwitchBudget() {
    Preferences prefs;
    if (prefs.begin("afore-v51", false)) {
        const SwitchBudgetNvs rec{switchDay, dailyModeSwitches};
        prefs.putBytes("live-sw-v1", &rec, sizeof(rec));
        prefs.end();
    }
}

void loadDesiredModeOnce() {
    if (desiredModeLoaded) return;
    desiredModeLoaded = true;
    Preferences prefs;
    if (prefs.begin("afore-v51", true)) {
        const uint8_t stored = prefs.getUChar("live-mode-v1", 0);
        prefs.end();
        if (stored == 1) {
            failsafe.restoreDesiredMode(DesiredMode::Live);
            trainer = false;
            bootAutoResumePending = true;
            status = "LIVE_BOOT_RESUME_PENDING";
            recordLog("LIVE_DESIRED_MODE_RESTORED_FROM_NVS mode=LIVE");
        }
    }
}

void saveDesiredMode(DesiredMode mode) {
    Preferences prefs;
    if (prefs.begin("afore-v51", false)) {
        prefs.putUChar("live-mode-v1", mode == DesiredMode::Live ? 1 : 0);
        prefs.end();
    }
}

void accountModeWrites(uint32_t now) {
    loadSwitchBudgetOnce();
    const auto utc = clockStamp().utc;
    std::tm local{};
    const int day = utc && localtime_r(&utc, &local)
        ? (local.tm_year + 1900) * 366 + local.tm_yday
        : int(now / 86400000u);
    if (advanceSwitchDay(switchDay, dailyModeSwitches, day)) {
        saveSwitchBudget();
    }
    if (actuator && actuator->modeWriteAttempts() > accountedModeWrites) {
        dailyModeSwitches += actuator->modeWriteAttempts() - accountedModeWrites;
        accountedModeWrites = actuator->modeWriteAttempts();
        lastModeSwitch = now;
        saveSwitchBudget();
    }
}

uint32_t cooldownRemaining(uint32_t now) {
    return nativeSwitchCooldownRemaining(lastModeSwitch, now,
                                         uint32_t(trialPolicy.nativeSwitchCooldownSec));
}

bool telemetryCompleteAndFresh(const EnergyState& e, uint32_t now) {
    return !e.readHalted &&
           e.soc.usable(now).has_value() &&
           e.pv.usable(now).has_value() &&
           e.grid.usable(now).has_value() &&
           e.battery.usable(now).has_value();
}

void publishSnapshot(uint32_t now) {
    LiveTrialSnapshot s;
    s.operatingLive = failsafe.runtimeState() == RuntimeState::LiveActive && executor.has_value();
    s.desiredMode = failsafe.desiredMode();
    s.runtimeState = failsafe.runtimeState();
    s.faultCount15m = failsafe.faultCount15m(now);
    s.liveLock = status;
    s.trainer = trainer;
    s.sampleSeconds = sampleSeconds;
    s.durationMs = durationMs;
    s.delegatedNative = executor && executor->nativeDelegated();
    s.nativeMode = nativeMode;
    s.dailyModeSwitches = dailyModeSwitches;
    s.cooldownRemainingMs = cooldownRemaining(now);
    s.confirmedCount = confirmedCount;
    s.lastWrite = lastWrite;
    s.confirmedWatts = confirmedWatts;
    const auto& debug = response.diagnostic();
    s.trainerSampleState = debug.sample;
    s.trainerDeadline = debug.deadline;
    s.trainerVerification = response.verificationState();
    s.trainerCommandAgeMs = debug.commandAgeMs;
    s.trainerPendingAgeMs = debug.pendingAgeMs;
    s.trainerSampleAgeMs = debug.sampleAgeMs;
    s.trainerPhysicalAgeMs = debug.physicalAgeMs;
    s.inverterSocMinPct = syncedInverterSocMinPct;
    s.inverterExportLimitW = syncedInverterExportW;
    const std::lock_guard guard(trialMutex);
    if (hasTrainerConfig) {
        s.trainer = reqTrainer;
        s.sampleSeconds = reqSampleSeconds;
    }
    snapshot = s;
}

struct SnapshotGuard {
    uint32_t now;
    explicit SnapshotGuard(uint32_t t) : now(t) {}
    ~SnapshotGuard() { publishSnapshot(now); }
};

void releaseSession(const char* reason) {
    accountModeWrites(clockStamp().uptime);
    status = reason;
    active.store(false);
    executor.reset();
    actuator.reset();
    nativeMode.reset();
    failsafe.onSessionStoppedToShadow();
    recordLog(reason);
}

std::optional<uint16_t> observeOrRecoverNativeMode(AforeReader& reader, uint32_t now) {
    auto observed = afore::ExternalEmsActuator::observedNativeMode(reader, reader.unit());
    if (observed) return observed;
    uint16_t rawMode = 0;
    if (!reader.ownsBus() || !reader.readHolding(reader.unit(), 0x09C4, &rawMode, 1) ||
        rawMode != 5) {
        return std::nullopt;
    }
    recordLog("LIVE_ORPHAN_EXT_EMS_DETECTED mode=5 recovering_to_selfuse=0");
    const bool recovered = afore::ExternalEmsActuator::recoverOrphanExternalMode(reader, reader.unit(), 0);
    loadSwitchBudgetOnce();
    ++dailyModeSwitches;
    lastModeSwitch = now;
    saveSwitchBudget();
    if (!recovered) {
        recordLog("LIVE_ORPHAN_EXT_EMS_RECOVERY_FAILED");
        return std::nullopt;
    }
    recordLog("LIVE_ORPHAN_EXT_EMS_RECOVERED_TO_SELFUSE");
    return afore::ExternalEmsActuator::observedNativeMode(reader, reader.unit());
}

// Best-effort release of the inverter to native Self-Use (0 W / 0x09C4 = 0).
// Returns true once the inverter is confirmed in native mode.
bool bestEffortReleaseToSelfUse(AforeReader& reader, uint32_t now) {
    active.store(false);
    if (executor) {
        const auto res = executor->disarm();
        accountModeWrites(now);
        const bool ok = res.status == LiveStatus::Shadow;
        executor.reset();
        actuator.reset();
        nativeMode.reset();
        return ok;
    }
    if (!reader.ownsBus()) return false;
    return observeOrRecoverNativeMode(reader, now).has_value();
}

void enterFailsafeOrLatch(AforeReader& reader, uint32_t now, const char* trigger,
                          bool countAsFault = true) {
    active.store(false);
    const bool trippedFlapping = failsafe.enterFailsafeHold(now, countAsFault);
    const bool released = bestEffortReleaseToSelfUse(reader, now);
    if (released) {
        failsafe.markFallbackReleased();
    }
    if (trippedFlapping) {
        saveDesiredMode(DesiredMode::Shadow);
        status = "LIVE_FAULT_LATCHED";
        char line[144]{};
        snprintf(line, sizeof(line),
                 "LIVE_FAULT_LATCHED reason=flapping_15m count=%u trigger=%s fallback_released=%d",
                 unsigned(failsafe.faultCount15m(now)), trigger, released ? 1 : 0);
        recordLog(line);
    } else {
        status = "LIVE_FAILSAFE_HOLD";
        char line[144]{};
        snprintf(line, sizeof(line),
                 "LIVE_FAILSAFE_HOLD trigger=%s faults_15m=%u fallback_released=%d",
                 trigger, unsigned(failsafe.faultCount15m(now)), released ? 1 : 0);
        recordLog(line);
    }
}

bool tryArmLive(AforeReader& reader, Decision decision, uint32_t now, bool healthy,
                bool isAutoRecovery, bool isBootResume = false) {
    bootOrphanChecked = true;
    nativeMode = healthy ? observeOrRecoverNativeMode(reader, now) : std::nullopt;
    if (!nativeMode || !decision.finalWatts || !decision.lower || !decision.upper) {
        nativeMode.reset();
        return false;
    }
    if (*nativeMode != 0) {
        char warnLine[72]{};
        snprintf(warnLine, sizeof(warnLine), "LIVE_NATIVE_MODE_WARNING mode=%u expected=0_SelfUse",
                 unsigned(*nativeMode));
        recordLog(warnLine);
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
        (void)actuator->release();
        accountModeWrites(now);
        executor.reset();
        actuator.reset();
        nativeMode.reset();
        return false;
    }
    confirmedCount = lastWrite = 0;
    confirmedWatts.reset();
    lastTrace = now - sampleSeconds * 1000;
    response = TrainerResponse{trialPolicy};
    started = now;
    failsafe.onLiveArmed();
    active.store(true);
    accountModeWrites(now);
    status = trainer ? "LIVE_TRIAL_RUNNING" : "LIVE_RUNNING";
    if (isAutoRecovery) {
        recordLog("LIVE_AUTO_RECOVERED");
    } else if (isBootResume) {
        recordLog("LIVE_BOOT_RESUMED");
    } else {
        recordLog(status);
    }
    if (safeForNative) recordLog("LIVE_NATIVE_DELEGATED");
    return true;
}
}

bool liveTrialActive() { return active.load(); }

bool liveNativeDelegated() {
    const std::lock_guard guard(trialMutex);
    return active.load() && snapshot.operatingLive && snapshot.delegatedNative;
}
bool liveTrialExecuted() {
    const std::lock_guard guard(trialMutex);
    return active.load() && snapshot.operatingLive && !snapshot.delegatedNative && snapshot.confirmedWatts.has_value();
}

std::optional<int> liveTrialAppliedWatts() {
    const std::lock_guard guard(trialMutex);
    if (active.load() && snapshot.operatingLive && !snapshot.delegatedNative) return snapshot.confirmedWatts;
    return std::nullopt;
}

void disarmLiveTrialSync() {
    // Disarms inverter cleanly to native Self-Use on OTA/reboot WITHOUT erasing desired_mode in NVS.
    if (executor) {
        const auto result = executor->disarm();
        releaseSession(result.status == LiveStatus::Shadow ? "LIVE_TRIAL_ABORTED_NATIVE_RESTORED"
                                                          : "LIVE_TRIAL_RELEASE_FAILED");
        publishSnapshot(clockStamp().uptime);
    }
}

bool configureLiveTrainer(bool enabled, unsigned interval) {
    const std::lock_guard guard(trialMutex);
    if (snapshot.operatingLive || pending != Request::None || interval < 1 || interval > 30) return false;
    reqTrainer = enabled;
    reqSampleSeconds = interval;
    hasTrainerConfig = true;
    snapshot.trainer = enabled;
    snapshot.sampleSeconds = interval;
    return true;
}

bool requestLiveTrial(const char* action, bool fromModeAction) {
    const std::lock_guard guard(trialMutex);
    if (strcmp(action, "SHADOW") == 0) {
        pending = Request::Stop;
        pendingFromModeAction = fromModeAction;
        return true;
    }
    if (strcmp(action, "PREFLIGHT") == 0) {
        if (pending != Request::None || snapshot.operatingLive) return false;
        pending = Request::Preflight;
        pendingFromModeAction = false;
        return true;
    }
    if (strcmp(action, "LIVE") != 0) return false;
    if (pending != Request::None) return false;
    // Allow re-requesting LIVE when in SHADOW, LIVE_FAILSAFE_HOLD, or LIVE_FAULT_LATCHED
    if (snapshot.runtimeState == RuntimeState::LiveActive && snapshot.operatingLive) {
        return fromModeAction; // Idempotent OK for Companion Settings mode=LIVE
    }
    pending = Request::Start;
    pendingFromModeAction = fromModeAction;
    return true;
}

void appendLiveTrialStatus(JsonObject out) {
    LiveTrialSnapshot s;
    bool isPending = false;
    {
        const std::lock_guard guard(trialMutex);
        s = snapshot;
        isPending = pending != Request::None;
    }
    out["operating_mode"] = s.runtimeState == RuntimeState::LiveActive ? "LIVE" : "SHADOW";
    out["desired_mode"] = desiredModeName(s.desiredMode);
    out["runtime_state"] = runtimeStateName(s.runtimeState);
    out["fault_count_15m"] = s.faultCount15m;
    out["live_lock"] = s.liveLock;
    out["live_trial_available"] = true;
    out["live_trainer"] = s.trainer;
    out["live_trainer_sample_s"] = s.sampleSeconds;
    out["live_trial_max_w"] = nullptr;
    out["live_trial_duration_s"] = nullptr;
    if (s.trainer) {
        out["live_trial_duration_s"] = s.durationMs / 1000;
    }
    out["live_trial_pending"] = isPending;
    out["live_delegated_native"] = s.delegatedNative;
    out["native_mode"] = nullptr;
    if (s.nativeMode) out["native_mode"] = *s.nativeMode;
    out["mode_switches_today"] = s.dailyModeSwitches;
    out["mode_switch_cooldown_remaining_s"] = (s.cooldownRemainingMs + 999) / 1000;
    out["live_trial_confirmed_count"] = s.confirmedCount;
    out["modbus_write_count"] = modbusWriteCount();
    out["live_trial_last_confirmed_uptime_ms"] = s.lastWrite;
    out["live_trial_w"] = nullptr;
    if (s.confirmedWatts) out["live_trial_w"] = *s.confirmedWatts;
    out["trainer_sample_state"] = s.trainerSampleState;
    out["trainer_deadline"] = s.trainerDeadline;
    out["trainer_verification"] = s.trainerVerification;
    out["trainer_command_age_ms"] = s.trainerCommandAgeMs;
    out["trainer_pending_age_ms"] = s.trainerPendingAgeMs;
    out["trainer_sample_age_ms"] = s.trainerSampleAgeMs;
    out["trainer_physical_age_ms"] = nullptr;
    if (s.trainerPhysicalAgeMs) out["trainer_physical_age_ms"] = *s.trainerPhysicalAgeMs;
    out["inverter_soc_min_pct"] = nullptr;
    if (s.inverterSocMinPct) out["inverter_soc_min_pct"] = *s.inverterSocMinPct;
    out["inverter_export_limit_w"] = nullptr;
    if (s.inverterExportLimitW) out["inverter_export_limit_w"] = *s.inverterExportLimitW;
}

void serviceLiveTrial(AforeReader& reader, Decision decision, uint32_t now, bool healthy) {
    SnapshotGuard snapGuard(now);
    loadDesiredModeOnce();
    accountModeWrites(now);
    Request request = Request::None;
    bool fromModeAction = false;
    bool applyTrainerCfg = false;
    bool nextTrainer = false;
    unsigned nextSampleSeconds = 2;
    {
        const std::lock_guard guard(trialMutex);
        request = pending;
        fromModeAction = pendingFromModeAction;
        pending = Request::None;
        pendingFromModeAction = false;
        if (hasTrainerConfig && !executor) {
            applyTrainerCfg = true;
            nextTrainer = reqTrainer;
            nextSampleSeconds = reqSampleSeconds;
            hasTrainerConfig = false;
        }
    }
    if (applyTrainerCfg) {
        trainer = nextTrainer;
        sampleSeconds = nextSampleSeconds;
    }
    if (request == Request::Stop) {
        bootAutoResumePending = false;
        failsafe.setDesiredMode(DesiredMode::Shadow);
        saveDesiredMode(DesiredMode::Shadow);
        if (executor) {
            const auto result = executor->disarm();
            releaseSession(result.status == LiveStatus::Shadow ? "LIVE_TRIAL_ABORTED_NATIVE_RESTORED"
                                                              : "LIVE_TRIAL_RELEASE_FAILED");
            return;
        }
        if (reader.ownsBus()) {
            (void)observeOrRecoverNativeMode(reader, now);
        }
        nativeMode.reset();
        status = "PREFLIGHT_REQUIRED";
        return;
    }
    if (!executor && failsafe.runtimeState() == RuntimeState::Shadow && healthy &&
        !bootOrphanChecked && request != Request::Preflight && request != Request::Start) {
        bootOrphanChecked = true;
        (void)observeOrRecoverNativeMode(reader, now);
    }
    if (request == Request::Preflight) {
        bootOrphanChecked = true;
        nativeMode = healthy ? observeOrRecoverNativeMode(reader, now)
                             : std::nullopt;
        status = nativeMode ? "LIVE_PREFLIGHT_OK" : "LIVE_PREFLIGHT_FAILED";
        if (nativeMode) {
            char line[64]{};
            snprintf(line, sizeof(line), "LIVE_PREFLIGHT_OK native_mode=%u", unsigned(*nativeMode));
            recordLog(line);
            if (*nativeMode != 0) {
                snprintf(line, sizeof(line), "LIVE_NATIVE_MODE_WARNING mode=%u expected=0_SelfUse", unsigned(*nativeMode));
                recordLog(line);
            }
        } else {
            recordLog(status);
        }
    }
    if (request == Request::Start) {
        bootAutoResumePending = false;
        if (fromModeAction) {
            trainer = false;
        }
        failsafe.setDesiredMode(DesiredMode::Live);
        if (!trainer) {
            saveDesiredMode(DesiredMode::Live);
        }
        if (executor && failsafe.runtimeState() == RuntimeState::LiveActive) {
            return;
        }
        if (!tryArmLive(reader, decision, now, healthy, /*isAutoRecovery=*/false)) {
            if (!trainer) {
                enterFailsafeOrLatch(reader, now, "start_deferred", /*countAsFault=*/false);
            } else {
                failsafe.setDesiredMode(DesiredMode::Shadow);
                releaseSession("LIVE_TRIAL_START_REFUSED");
            }
            return;
        }
    }

    // Boot auto-resume when persisted desired_mode == LIVE
    if (bootAutoResumePending && !executor && failsafe.desiredMode() == DesiredMode::Live &&
        failsafe.runtimeState() == RuntimeState::Shadow) {
        if (healthy && telemetryCompleteAndFresh(reader.state(), now) &&
            decision.finalWatts && decision.lower && decision.upper) {
            bootAutoResumePending = false;
            if (!tryArmLive(reader, decision, now, healthy, /*isAutoRecovery=*/false,
                            /*isBootResume=*/true)) {
                enterFailsafeOrLatch(reader, now, "boot_resume_deferred", /*countAsFault=*/false);
            }
        }
        return;
    }

    // Handle transient LIVE_FAILSAFE_HOLD: safe fallback + 45s auto-recovery + 5m circuit breaker
    if (failsafe.runtimeState() == RuntimeState::LiveFailsafeHold) {
        if (!failsafe.fallbackReleased() && reader.ownsBus()) {
            if (bestEffortReleaseToSelfUse(reader, now)) {
                failsafe.markFallbackReleased();
                recordLog("LIVE_FAILSAFE_HOLD_SAFE_FALLBACK");
            }
        }
        const bool fullFresh = telemetryCompleteAndFresh(reader.state(), now) && healthy &&
                               decision.finalWatts && decision.lower && decision.upper;
        const auto holdAction = failsafe.tickHold(now, !reader.state().readHalted, fullFresh,
                                                  reader.state().errors);
        if (holdAction == LiveFailsafeMachine::HoldAction::LatchFault) {
            if (!failsafe.fallbackReleased()) {
                (void)bestEffortReleaseToSelfUse(reader, now);
            }
            saveDesiredMode(DesiredMode::Shadow);
            status = "LIVE_FAULT_LATCHED";
            recordLog("LIVE_FAULT_LATCHED reason=hold_timeout_5m");
            return;
        }
        if (holdAction == LiveFailsafeMachine::HoldAction::AutoRecover) {
            if (!tryArmLive(reader, decision, now, healthy, /*isAutoRecovery=*/true)) {
                recordLog("LIVE_AUTO_RECOVERY_ARM_FAILED retrying_in_hold");
            }
        }
        return;
    }

    if (!executor) return;

    if (trainer && now - started >= durationMs) {
        const auto result = executor->disarm();
        failsafe.setDesiredMode(DesiredMode::Shadow);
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
    // Read-before-write sync of inverter Control registers (0x0BBE SOC_min, 0x07FE Export Cap)
    if (!trainer && healthy && usable && socNow && !reader.state().readHalted && reader.ownsBus()) {
        const int targetSocPct = std::clamp(decision.effectiveFloor, 10, 50);
        if (!lastSocMinSyncAttemptMs || (now - *lastSocMinSyncAttemptMs >= kInverterSyncRetryMs)) {
            lastSocMinSyncAttemptMs = now;
            uint16_t obs = 0;
            bool wrote = false;
            if (afore::ExternalEmsActuator::syncHoldingRegister(
                    reader, reader.unit(), kInverterSocMinReg, uint16_t(targetSocPct * 10), &obs, &wrote)) {
                syncedInverterSocMinPct = targetSocPct;
                char msg[96]{};
                snprintf(msg, sizeof(msg), "INVERTER_SOC_MIN_SYNCED reg=0x0BBE pct=%d raw=%u wrote=%d",
                         targetSocPct, unsigned(obs), wrote ? 1 : 0);
                recordLog(msg);
            } else {
                syncedInverterSocMinPct.reset();
                recordLog("INVERTER_SOC_MIN_SYNC_FAILED reg=0x0BBE");
            }
        }
        if (trialPolicy.exportLimit > 0) {
            const int targetExportW = std::clamp((trialPolicy.exportLimit / 5) * 5, 0, 5000);
            if (!lastExportSyncAttemptMs || (now - *lastExportSyncAttemptMs >= kInverterSyncRetryMs)) {
                lastExportSyncAttemptMs = now;
                uint16_t obs = 0;
                bool wrote = false;
                if (afore::ExternalEmsActuator::syncHoldingRegister(
                        reader, reader.unit(), kInverterExportLimitReg, uint16_t(targetExportW / 5), &obs, &wrote)) {
                    syncedInverterExportW = targetExportW;
                    char msg[96]{};
                    snprintf(msg, sizeof(msg), "INVERTER_EXPORT_LIMIT_SYNCED reg=0x07FE w=%d raw=%u wrote=%d",
                             targetExportW, unsigned(obs), wrote ? 1 : 0);
                    recordLog(msg);
                } else {
                    syncedInverterExportW.reset();
                    recordLog("INVERTER_EXPORT_LIMIT_SYNC_FAILED reg=0x07FE");
                }
            }
        }
    }
    const bool inverterEnforcesFloor =
        syncedInverterSocMinPct.has_value() && *syncedInverterSocMinPct >= decision.effectiveFloor;
    const bool floorBreach = !inverterEnforcesFloor && socNow && *socNow <= decision.effectiveFloor + 1;
    const std::string_view safetyView(decision.safetyReason);
    const bool isPowerLimitOnly = safetyView == "POWER_LIMIT";
    if (executor->nativeDelegated() && isPowerLimitOnly) {
        if (!powerLimitSince) powerLimitSince = now;
    } else {
        powerLimitSince.reset();
    }
    const bool sustainedPowerLimit = isPowerLimitOnly && powerLimitSince && (now - *powerLimitSince >= 10000);
    const bool hardSafetyActive = safetyView != "NONE" && !isPowerLimitOnly;
    const bool socOkForNative = inverterEnforcesFloor ||
        (socNow && *socNow >= decision.effectiveFloor + std::max(trialPolicy.hysteresis, 3));
    const bool canDelegateNative = !trainer && trialPolicy.delegateNativeSelfUse == 1 &&
        nativeMode == 0 && decision.strategy == Strategy::SelfUse &&
        trialPolicy.gridTarget == 0 &&
        safetyView == "NONE" &&
        socOkForNative;
    const bool mustResumeExternal = !canDelegateNative &&
        (trainer || !socNow || floorBreach ||
         decision.strategy != Strategy::SelfUse ||
         trialPolicy.delegateNativeSelfUse == 0 ||
         trialPolicy.gridTarget != 0 ||
         hardSafetyActive || sustainedPowerLimit);

    // In permanent LIVE mode, telemetry/bus loss enters LIVE_FAILSAFE_HOLD instead of permanent SHADOW
    if (!trainer && (!healthy || reader.state().readHalted || (!usable && !floorBreach))) {
        const char* trigger = reader.state().readHalted ? "rs485_halted"
                            : !healthy                  ? "telemetry_unhealthy"
                                                        : "decision_unusable";
        enterFailsafeOrLatch(reader, now, trigger, /*countAsFault=*/true);
        return;
    }

    if (usable && canDelegateNative && !executor->nativeDelegated()) {
        if (nativeDelegationBudgetAllows(cooldownRemaining(now), dailyModeSwitches,
                                         unsigned(trialPolicy.maxModeSwitchesPerDay))) {
            if (executor->delegateNative(now).status != LiveStatus::NativeDelegated) {
                enterFailsafeOrLatch(reader, now, "delegate_native_failed", /*countAsFault=*/true);
                return;
            }
            accountModeWrites(now);
            confirmedWatts.reset();
            response = TrainerResponse{trialPolicy};
            recordLog("LIVE_NATIVE_DELEGATED");
        }
    } else if ((usable || floorBreach) && mustResumeExternal && executor->nativeDelegated()) {
        const auto resumed = executor->resumeExternal(now);
        if (resumed.status != LiveStatus::Armed) {
            if (!trainer) {
                enterFailsafeOrLatch(reader, now, "resume_external_failed", /*countAsFault=*/true);
            } else {
                failsafe.setDesiredMode(DesiredMode::Shadow);
                releaseSession(resumed.status == LiveStatus::ReleaseFailed ? "LIVE_TRIAL_RELEASE_FAILED"
                                                                         : "LIVE_TRIAL_FAULT_STOPPED");
            }
            return;
        }
        accountModeWrites(now);
        powerLimitSince.reset();
        char resumeLine[128]{};
        snprintf(resumeLine, sizeof(resumeLine),
                 "LIVE_NATIVE_RESUMED_EXTERNAL strategy=%s safety=%s floor_breach=%d",
                 strategyName(decision.strategy), decision.safetyReason, floorBreach ? 1 : 0);
        recordLog(resumeLine);
        if (!usable && floorBreach) {
            decision.strategy = Strategy::SelfUse;
            decision.lower = 0;
            decision.upper = 0;
            decision.finalWatts = 0;
        }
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
                failsafe.setDesiredMode(DesiredMode::Shadow);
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
        if (!trainer) {
            enterFailsafeOrLatch(reader, now, "actuator_write_fault", /*countAsFault=*/true);
        } else {
            failsafe.setDesiredMode(DesiredMode::Shadow);
            releaseSession(result.status == LiveStatus::ReleaseFailed ? "LIVE_TRIAL_RELEASE_FAILED"
                                                                     : "LIVE_TRIAL_FAULT_STOPPED");
        }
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
