# Afore EMS control audit · 18 December 2026

## Follow-up · Firmware 5.3.2 and Companion 2.1.0

The findings below describe the **5.3.1 baseline**. In the 5.3.2 host rerun, all 46 rows were captured again. The 96% taper, 56 V taper, 50 V current limit and 400 W surplus cases now produce 1,280 W, 640 W, 2,500 W and 400 W respectively. Winter cases stay out of automatic Target SOC. The interrupted hold remains in Charge First. The continuous 300-second case enters Self Use.

The signed application was validated on slot app1. A 27-row on-device SHADOW replay preceded the native-mode preflight and restoration of continuous LIVE with Trainer off. The policy matched the pre-update snapshot. The Companion parser and API mapping were checked locally against both SHADOW and LIVE records. Real daytime charging and handoff at full SOC still require observation.

## Initial audit

**Finding.** Winter weather affects the controller, yet automatic Target SOC remains reachable in winter. The highest priority is a separate defect in the power filter. A simulated 1,280 W charge limit became a 2,310 W command.

This report separates device observations, host simulations and proposed behaviour. No firmware, inverter setting, Home Assistant configuration or operating policy was changed.

## Scope and evidence

The source reviewed was SmartEMS-ESP32 main at `5270c18458798c2b8a59b4886216be03eba2cf13`. The device reported `v5.3.1-live-ESP32`, matching the version string in [live_trial.h](../src/v51/live_trial.h#L8). Binary identity was not verified. All times below are local to Europe/Rome. The raw captures use UTC.

1. [main.cpp](../src/v51/main.cpp#L90) and [ems_runtime.cpp](../src/v51/ems_runtime.cpp#L669) collect telemetry, local time and predictive inputs. Predictive control requires a valid clock and usable voltage. NVS restores phase, discharge-cycle state and cycle day across boots. Elapsed full-charge hold time is lost.
2. [m5.cpp](../src/v51/m5.cpp#L265) handles input freshness and forecast windows. [shadow_core.h](../src/v51/shadow_core.h#L304) validates measurements and computes strategy, limits and setpoint.
3. [live_trial.cpp](../src/v51/live_trial.cpp#L589) synchronizes inverter settings and manages native delegation. [live_executor.h](../src/v51/live_executor.h#L114) applies the decision. Register readback verifies the stored setpoint. Physical battery current requires independent measurement.

### Overnight operation

| Signal | Observed value |
|---|---|
| Control | LIVE_ACTIVE, external EMS, Trainer off |
| Base and active strategy | SELF_USE → CHARGE_FIRST / CAPTURE |
| Season and flags | WINTER, low sun and fog protection active |
| Battery | 20% SOC, 52.3 V, 18.8 °C, 0 A |
| Power | PV 0 W, grid import 423 W, inverter −58 W, derived load 365 W |
| Candidate → limited → applied | 2,560 W → 0 W → 0 W |
| Policy | Surplus only, grid charging disabled, 50 A recommended, 2,560 W maximum |
| Communications | MQTT connected, 302,006 reads with zero reported errors |

The 50 A recommendation describes the controller request before power constraints. The actual current in this snapshot was zero.

- **Decision history.** Between 00:37:16 and 00:41:41 all 256 decisions reported `NO_PV_SURPLUS` with 0 W applied. Fifteen samples showed 19% SOC with positive battery power of 43–55 W across four intervals, sequences 102371–102374, 102442–102444, 102511–102514 and 102604–102607. The configured reserve was 20%.
- **Separate telemetry capture.** From 00:41:50 to 00:43:36, four of 95 readings showed 19% before returning to 20%. No faults or read errors were reported. Synchronize inverter state, BMS readings, SOC, current and command before attributing these dips to inverter maintenance, SOC rounding or timing. There is no evidence of an EMS grid-charge request in the decision sample. Keep the existing reserve pending investigation.
- **Evidence limits.** The status snapshot covers a slightly earlier history window. The device buffer could not establish the exact reason for the 15 December Target SOC session. Home Assistant (HA) responded over HTTP. SSH on port 8022 refused the connection, so the upstream sensor definitions remain unverified. HA values below come from the ESP receiver.

## Weather and energy model

See [forecast handling](../src/v51/m5.cpp#L332) and [weather and energy calculations](../src/v51/shadow_core.h#L523).

| Input | Current use | Observation |
|---|---|---|
| HA fog and local station | Either can trigger protection | HA false, ESP true, air 5.1 °C, dew point 5.0 °C, visibility 2.68 km |
| Current irradiance | Fog detection and clearing. Grid and battery power drive immediate regulation | 0 W/m² overnight. With dry air and equal surplus, 10 and 500 W/m² produced identical simulated requests |
| Solar forecast | PV energy through 15:30 and daily totals. The controller does not directly consume a future irradiance curve | 48 half-hour slots, 1.6624 kWh today and 4.894 kWh tomorrow |
| Actual-to-forecast ratio | Valid ratios are clamped to 0.35–1.00. Fog multiplies the result by 0.30 | Null ratio excluded overnight. Combined minimum factor 0.105 |
| Household load | Today's mean power multiplied by hours to 15:30 | 0.6 kW today. Defaults are 600 W weekdays and 900 W weekends. Tomorrow's load profile is unused in the 8 kWh comparison |

Expected surplus is the positive part of corrected remaining PV energy less estimated load. At 20% SOC, a 10.24 kWh battery needs 8.192 kWh stored to reach full. The model requires 8.192 / 0.90 × 1.15 ≈ **10.47 kWh** including efficiency and planning margin. Today's forecast falls short even before load. Charge First therefore makes sense in this snapshot even if fog is excluded. With grid charging disabled, discharge can remain blocked for days at intermediate SOC.

## Findings

### 1. The filter can raise a charge limit

Reproduced in [charge limits](../src/v51/shadow_core.h#L628) and [final filtering](../src/v51/shadow_core.h#L833). Under Charge First with surplus damping enabled, a positive bounded request below the previous command can cause `finalUpper` to increase `d.upper`. The configured ramp is 250 W/s with 50% damping. The executor receives the revised bound.

| Host case | Before filtering | Final command |
|---|---:|---:|
| SOC rises from 95% to 96% at 54 V | 1,280 W | 2,310 W |
| Voltage taper at 56 V | 640 W | 1,950 W |
| 50 V and 50 A limit | 2,500 W | 2,530 W |
| Surplus drops to 400 W | 400 W | 600 W |
| Surplus falls to zero | 0 W | 0 W |

This establishes a software limit violation. Physical overcurrent was not measured. Keep current, voltage, SOC and power bounds immutable and enforce them after damping and ramping, including downward transitions. Log the original limit. Separate surplus tolerance from equipment limits and remove the 200 W command allowance for strict surplus-only operation. Both additional policy voltage thresholds were zero. Independent BMS limits remain unknown.

### 2. Automatic Target SOC remains possible in winter

The [seasonal decision and transitions](../src/v51/shadow_core.h#L579) raise reserve from 10% to 20% from 25 October through 28 February. Winter low sun is triggered by missing forecast, fog, low positive daily production, a forecast deficit before deadline or an unfavourable tomorrow. A favourable winter day still permits GentleCharge. Even in low sun, entry is possible without fog at SOC ≥80%, with a valid forecast, over one hour remaining and expected surplus at least twice the requirement. Continuation thresholds are 78% and 1.6 times.

| Simulation | Outcome |
|---|---|
| Sunny winter, 25% | Target SOC, 1,900 W, 37 A recommendation |
| Poor tomorrow, winter, 85% | Target SOC, 380 W despite low sun |
| Foggy winter, 25% or cloudy winter, 50% | Charge First |
| Improving winter forecast | Charge First switches to Target |
| Summer to winter | Target remains active |

The [existing host test](../test/v51_shadow_core/main.cpp#L387) explicitly expects a sunny winter Target case. A fresh favourable winter start at 16:00 can enter Self Use at 50%. After full charge, a favourable later day can restart gentle charging above reserve. The configured calendar treats 29 February as summer.

In summer, missing forecasts without fog can permit Target. Fog with a favourable tomorrow can also leave Target active at zero surplus. At 15:30 an incomplete Target can enter Self Use at 40%, whereas Charge First continues. Decide explicitly whether incomplete summer charging should continue after the deadline.

The controller computes average charging power toward 15:10, 20 minutes ahead of 15:30. Recovery can begin earlier. Commands are in watts and amperes are estimates. Exact arrival time cannot be guaranteed.

### 3. Full-charge time accumulates across interruptions

[Hold logic](../src/v51/shadow_core.h#L661) counts SOC ≥99.5%, pauses at 98–99% and resets below 98%. In simulation 180 seconds at 100%, 120 seconds at 99% and another 120 seconds at 100% completed the cycle. After a stale sample, another case completed after 299 valid one-second samples. Elapsed time can include part of an invalid interval. The 600-second maintenance timer is separate from the 300-second full-charge hold.

[Native delegation](../src/v51/live_trial.cpp#L632) requires healthy LIVE control, Trainer off, native mode 0, zero grid target, acceptable safety state, reserve protection, at least two switches remaining and cooldown clearance. The configured cooldown is 1,800 seconds with eight switches per day. At completion with positive surplus, the simulated decision carried `SOC_CEILING`, which can delay delegation. Without surplus it cleared. No physical mode change was tested.

Require 300 consecutive valid seconds at full charge. Display the phase, remaining hold time, actual control owner and reason for any pending delegation. Preserve switching protections.

### 4. Fog at night and forecast freshness

Before noon, including midnight, a temperature–dew-point spread ≤1.5 °C with radiation below 100 W/m² can trigger local fog despite HA reporting false. Visibility is unused. When HA is negative, clearing requires either 250 W/m² or at least 180 W/m² with spread ≥2.5 °C and ratio absent or ≥75%. Protection can persist for an hour without valid weather. A day reset allows immediate retriggering. Actual atmospheric fog was not independently confirmed.

The Companion uses the HA flag in `apps/web/src/viewmodels/dashboardViewModel.ts` around line 412 and `EmeraldDecisionCard.tsx` around lines 106 and 188–197. Show the HA signal, ESP protection and trigger separately. Distinguish overnight humidity risk, possible dawn fog, confirmed fog and gradual clearing. Use daylight or meaningful expected generation, visibility and production ratio. Preserve missing radiation as unknown. Backtest whether the ratio and fog multiplier penalize the same loss twice.

The solar source last updated at 15:50 on 17 December, nearly nine hours before observation despite recent HA messages. Solar validity is 14 hours and load-profile validity 48 hours. Freshness is independent of the HA heartbeat. Recheck calendar date after midnight if updates stop. Validate actual slot duration, coverage and missing totals before using the forecast. Current processing assumes 1,800-second slots.

### 5. Stale data and inverter synchronization

The regulator enters SAFE_MODE when essential readings expire. The configured age limit is five seconds and maximum grid/battery skew two seconds. [Failsafe logic](../src/v51/live_failsafe.h) requires 45 seconds of healthy recovery and latches SHADOW after four events in 15 minutes or five minutes in a fault hold. Restoration depends on communication with the inverter.

In `summer_stale`, the decision returns UNKNOWN season and the default 20% floor instead of 10%. [Synchronization](../src/v51/live_trial.cpp#L589) can precede the decision usability check. Cached reserve and export settings do not prove continuous readback. No incorrect write was observed. Test invalid decisions, external setting changes, restart and hardware parameter ranges with a simulated inverter.

## Proposed seasonal operation

### Autumn and winter

Keep automatic Target SOC disabled across all transitions, including restart, seasonal changes, improving weather and reserve recovery. Preserve explicit maintenance and manual requests. Use fog, irradiance, forecast accuracy, today's and tomorrow's generation, household demand and energy deficit to estimate the chance and timing of reaching full. Capture real surplus even under a pessimistic forecast.

```mermaid
flowchart TD
    A[Winter cycle] --> B[Assess weather and energy]
    B --> C[Charge First]
    C --> D{PV surplus available?}
    D -->|No| E[Wait with discharge blocked]
    E --> D
    D -->|Yes| F[Capture surplus within limits]
    F --> G{SOC at 100%?}
    G -->|No| C
    G -->|Yes| H{300 consecutive valid seconds at full?}
    H -->|No| C
    H -->|Yes| I[Request native Self Use]
    I --> J{Delegation confirmed?}
    J -->|No| K[Show blocking reason and reassess]
    K --> J
    J -->|Yes| L[Native Self Use]
    L --> M{20% reserve reached?}
    M -->|No| L
    M -->|Yes| B
```

### Spring and summer

| Condition | Proposed action |
|---|---|
| Reliable forecast and ample surplus today | Target SOC with continuously adjusted power |
| Insufficient production, persistent fog, worsening or unavailable forecast | Charge First |
| Five continuous minutes at full | Request native Self Use and confirm delegation |
| Reserve reached | Reassess available energy |

For a 10.24 kWh battery at 30% at 09:00, reaching 100% by 15:30 requires 7.168 kWh stored over 6.5 hours. At 90% efficiency the initial estimate is 1,225 W or 23.4 A at 52.3 V, below the configured 50 A. This example excludes the planning margin and early recovery window. Recompute against actual SOC and surplus throughout the day.

## Remediation and acceptance criteria

| Priority | Work and evidence required |
|---|---|
| P0 | Enforce final limits under voltage, SOC and surplus steps. Verify that invalid decisions cannot synchronize inverter parameters. |
| P1 | Test winter exclusion under strong sun, restart and season changes. Verify summer eligibility with abundant and missing forecasts. |
| P1 | Require 300 uninterrupted valid seconds. Verify native control ownership and reserve return separately. |
| P2 | Replay humid nights, clear dawn, persistent fog, clearing, missing HA across midnight and stale forecasts. Compare load estimates with measurements. |
| P2 | Capture synchronized inverter and battery evidence during reserve dips before altering the floor. |
| P3 | Expose weather sources, decision rationale, timer and native delegation status in Companion. |

Run host tests and SHADOW validation before any LIVE change. Existing host suites `v51_shadow_core`, `v51_live_executor` and `test_rs485_failsafe` passed. Some current tests encode behaviour at odds with the requested seasonal rules. No board build or flash was performed.

## Reproduction

The appendix embeds the host probe and all 46 output rows. Some rows are successive steps in one cycle. The probe uses synthetic inputs with relevant policy overrides. Raw device captures remain in the local audit archive `Audit-EMS-2026-12-18.zip` outside the repository.

Save the C++ block as `scenarios.cpp` in the system temporary directory and run the following PowerShell commands from the repository root at the reviewed commit.

```powershell
g++ -std=c++17 -Isrc "$env:TEMP/scenarios.cpp" -o "$env:TEMP/ems-audit.exe"
& "$env:TEMP/ems-audit.exe"
```

### Host probe

<details>
<summary>scenarios.cpp</summary>

```cpp
// Host-only probe. No hardware, network, or Modbus driver.
#include "v51/shadow_core.h"
#include <iostream>
using namespace heliograph::v51;
struct Run {
    Policy p;
    StrategyManager m;
    PredictiveInputs ha;
    tm local{};
    unsigned ms=0;
    Run() {
        p.predictive=1; p.staleMs=5000; p.delegateNativeSelfUse=1;
        p.charge=p.discharge=p.targetW=p.chargeFirstW=p.trainerChargeW=p.trainerDischargeW=2560;
        p.chargeFirstSec=43200;
        local.tm_year=126;local.tm_mon=11;local.tm_mday=18;local.tm_yday=351;local.tm_wday=5;local.tm_hour=10;
        ha.forecastValid=ha.weatherValid=ha.loadProfileValid=true;
        ha.loadTodayKw=.6;ha.loadTomorrowKw=.9;ha.todayTotalKwh=18;ha.tomorrowTotalKwh=16;
        ha.remainingForecastKwh=16;ha.spreadC=4;ha.radiationWm2=500;
    }
    void summer(){local.tm_mon=6;local.tm_yday=198;}
    void cloudy(){ha.todayTotalKwh=1.6624;ha.tomorrowTotalKwh=4.894;ha.remainingForecastKwh=1.6624;}
    Decision tick(const char* label,double soc=40,double surplus=2500,double v=52,double battery=0,bool stale=false){
        ms+=1000;
        EnergyState e;
        e.goodReads=1;
        e.soc={soc,ms,Quality::Valid};
        e.grid={battery-surplus,ms,stale?Quality::Stale:Quality::Valid};
        e.battery={battery,ms,Quality::Valid};
        e.batteryVoltage={v,ms,Quality::Valid};
        auto d=m.tick(e,p,1,ms,&local,std::nullopt,&ha);
        auto val=[](auto x){return x?std::to_string(*x):"NA";};
        if(label) std::cout<<label<<","<<soc<<","<<d.seasonName<<","<<d.fogActive<<","<<d.lowSunMode<<","<<strategyName(d.strategy)<<","<<d.state<<","<<d.transition<<","<<val(d.candidate)<<","<<val(d.limited)<<","<<val(d.finalWatts)<<","<<val(d.upper)<<","<<d.recommendedChargeA<<","<<d.safetyReason<<","<<d.effectiveFloor<<std::endl;
        return d;
    }
};
int main(){
 std::cout<<"case,soc,season,fog,low_sun,strategy,state,transition,candidate,limited,final,upper,rec_A,safety,floor\n";
 Run night;night.cloudy();night.local.tm_hour=0;night.ha.spreadC=.1;night.ha.radiationWm2=0;
 night.tick("night_HA_false",20,-422,52.3);
 night.local.tm_hour=10;night.ha.spreadC=4;night.ha.radiationWm2=140;night.tick("sticky_140");
 night.ha.radiationWm2=250;night.tick("clear_250");
 Run sun;sun.tick("winter_sunny",25);sun.ha.fog=true;sun.tick("winter_HA_fog",25);
 Run high;high.ha.tomorrowTotalKwh=3;high.tick("winter_poor_tomorrow",85);
 Run winter;winter.cloudy();winter.tick("winter_cloud",50,1200);winter.local.tm_hour=16;winter.tick("winter_after_deadline",50,-500);
 Run summer;summer.summer();summer.tick("summer_sunny");
 summer.ha.fog=true;summer.ha.radiationWm2=20;summer.ha.remainingForecastKwh=.3;
 summer.tick("summer_fog_good_tomorrow",40,0);
 summer.local.tm_hour=15;summer.local.tm_min=30;summer.tick("deadline_partial",40,-500);
 Run noha;noha.summer();noha.ha={};noha.tick("summer_no_HA");
 Run low;low.summer();low.ha.fog=true;low.ha.tomorrowTotalKwh=1;low.tick("summer_low",55);
 low.local.tm_hour=15;low.local.tm_min=31;low.tick("summer_low_deadline",55,-500);
 Run recovery;recovery.summer();recovery.local.tm_hour=14;recovery.local.tm_min=29;recovery.tick("before_recovery",90);
 recovery.local.tm_min=30;recovery.tick("recovery",90);
 Run hold;hold.cloudy();hold.tick("hold_start",100);
 for(int i=0;i<180;i++) hold.tick(nullptr,100);
 for(int i=0;i<120;i++) hold.tick(nullptr,99);
 for(int i=0;i<119;i++) hold.tick(nullptr,100);
 hold.tick("hold_180_120gap_120",100);
 hold.tick("return_floor",20,-500);
 Run lim;lim.cloudy();lim.tick("before_taper",95,2560,54);lim.tick("taper_96",96,2560,54,2560);
 Run amp;amp.cloudy();amp.tick("prior_51V",40,2560,51.2);amp.tick("limit_50V",40,2560,50,2560);
 Run drop;drop.cloudy();drop.tick(nullptr,35,2200);drop.tick("surplus_drop_400",35,400,52,2200);
 drop.tick("surplus_zero",35,0,52,600);
 Run stale;stale.summer();stale.tick("summer_before_stale");stale.tick("summer_stale",40,0,52,0,true);
 Run cross;cross.summer();cross.tick(nullptr,45);cross.local.tm_mon=11;cross.local.tm_yday=351;cross.tick("summer_to_winter",45);
 Run ratio;ratio.ha.ratioValid=true;ratio.ha.ratio=.1;ratio.tick("ratio_10pct",45);
 Run sunLow;sunLow.ha.radiationWm2=10;sunLow.tick("winter_low_rad_dry",25);
 Run after;after.local.tm_hour=16;after.ha.remainingForecastKwh=0;after.tick("winter_sunny_boot_16",50,-500);

 Run normal;normal.cloudy(); normal.tick(nullptr,100,0);
 for(int i=1;i<300;i++) normal.tick(nullptr,100,0);
 normal.tick("hold_300s_no_surplus",100,0);
 normal.tick("selfuse_after_hold",90,-400);
 normal.tick("selfuse_floor",20,-400);
 Run abort;abort.cloudy();abort.tick(nullptr,100);abort.tick("abort_97",97);
 Run rebound;rebound.cloudy();rebound.tick(nullptr,60,2200);rebound.tick("voltage_taper_56V",60,2200,56,2100);
 Run h;h.summer();h.cloudy();h.tick(nullptr,100,0);
 h.tick("stale_during_hold",100,0,52,0,true);
 for(int i=0;i<298;i++) h.tick(nullptr,100,0);
 h.tick("hold_299_after_stale",100,0);
 Run wet;wet.ha.spreadC=.1;wet.ha.radiationWm2=0;wet.local.tm_hour=13;
 wet.tick("humid_after_noon",30,10);wet.ha.fog=true;wet.tick("HA_fog_after_noon",30,10);
 Run amb;amb.cloudy();amb.tick(nullptr,40,1200);amb.ha.remainingForecastKwh=15; amb.ha.todayTotalKwh=18;amb.ha.tomorrowTotalKwh=18;
 amb.tick("winter_forecast_improves",40,1200);
 Run late;late.summer();late.ha.fog=true;late.cloudy();late.local.tm_hour=15;late.local.tm_min=12;
 late.tick("summer_fog_1512",25,300);
 Run fallback;fallback.summer();fallback.ha={};fallback.tick("summer_reserve_no_ha",10,0);fallback.tick("summer_reserve_no_ha_2",10,0);
 Run edge;edge.local.tm_mon=1;edge.local.tm_mday=28;edge.tick("feb28",40);
 edge.local.tm_mday=29;edge.local.tm_year=128;edge.tick("feb29",40);
}
```

</details>

### Reference output

<details>
<summary>results.csv</summary>

```csv
case,soc,season,fog,low_sun,strategy,state,transition,candidate,limited,final,upper,rec_A,safety,floor
night_HA_false,20,WINTER,1,1,CHARGE_FIRST,CAPTURE,STRATEGY_OR_STATE_CHANGED,2560,0,0,0,50,NONE,20
sticky_140,40,WINTER,1,1,CHARGE_FIRST,CAPTURE,UNCHANGED,2560,2500,250,2500,50,NONE,20
clear_250,40,WINTER,0,1,CHARGE_FIRST,CAPTURE,UNCHANGED,2560,2500,500,2500,50,NONE,20
winter_sunny,25,WINTER,0,0,TARGET_SOC,GENTLE,STRATEGY_OR_STATE_CHANGED,1900,1900,1900,1900,37,NONE,20
winter_HA_fog,25,WINTER,1,1,CHARGE_FIRST,CAPTURE,CYCLE_CHARGE_FIRST,2560,2500,2500,2500,50,NONE,20
winter_poor_tomorrow,85,WINTER,0,1,TARGET_SOC,GENTLE,STRATEGY_OR_STATE_CHANGED,380,380,380,380,8,NONE,20
winter_cloud,50,WINTER,0,1,CHARGE_FIRST,CAPTURE,STRATEGY_OR_STATE_CHANGED,2560,1200,1200,1200,50,NONE,20
winter_after_deadline,50,WINTER,0,1,CHARGE_FIRST,CAPTURE,UNCHANGED,2560,0,0,0,50,NONE,20
summer_sunny,40,SUMMER,0,0,TARGET_SOC,GENTLE,STRATEGY_OR_STATE_CHANGED,1520,1520,1520,1520,30,NONE,10
summer_fog_good_tomorrow,40,SUMMER,1,0,TARGET_SOC,GENTLE,UNCHANGED,1520,0,0,0,30,NONE,10
deadline_partial,40,SUMMER,1,0,SELF_USE,RUN,DEADLINE_REACHED_SELF_USE,-500,-500,-500,0,50,NONE,10
summer_no_HA,40,SUMMER,0,0,TARGET_SOC,GENTLE,STRATEGY_OR_STATE_CHANGED,1520,1520,1520,1520,30,NONE,10
summer_low,55,SUMMER,1,1,CHARGE_FIRST,CAPTURE,STRATEGY_OR_STATE_CHANGED,2560,2500,2500,2500,50,NONE,10
summer_low_deadline,55,SUMMER,1,1,CHARGE_FIRST,CAPTURE,UNCHANGED,2560,0,0,0,50,NONE,10
before_recovery,90,SUMMER,0,0,TARGET_SOC,GENTLE,STRATEGY_OR_STATE_CHANGED,1915,1915,1915,1915,37,NONE,10
recovery,90,SUMMER,0,0,TARGET_SOC,RECOVERY,STRATEGY_OR_STATE_CHANGED,2560,2500,2165,2500,50,NONE,10
hold_start,100,WINTER,0,1,CHARGE_FIRST,HOLD_100,STRATEGY_OR_STATE_CHANGED,640,0,0,0,50,SOC_CEILING,20
hold_180_120gap_120,100,WINTER,0,1,SELF_USE,RUN,CALIBRATION_COMPLETE_SELF_USE,2500,0,0,0,50,SOC_CEILING,20
return_floor,20,WINTER,0,1,CHARGE_FIRST,CAPTURE,CYCLE_CHARGE_FIRST,2560,0,0,0,50,NONE,20
before_taper,95,WINTER,0,1,CHARGE_FIRST,CAPTURE,STRATEGY_OR_STATE_CHANGED,2560,2560,2560,2560,50,NONE,20
taper_96,96,WINTER,0,1,CHARGE_FIRST,CAPTURE,UNCHANGED,1280,1280,2310,2310,50,NONE,20
prior_51V,40,WINTER,0,1,CHARGE_FIRST,CAPTURE,STRATEGY_OR_STATE_CHANGED,2560,2560,2560,2560,50,NONE,20
limit_50V,40,WINTER,0,1,CHARGE_FIRST,CAPTURE,UNCHANGED,2500,2500,2530,2530,50,NONE,20
surplus_drop_400,35,WINTER,0,1,CHARGE_FIRST,CAPTURE,UNCHANGED,2560,400,600,600,50,NONE,20
surplus_zero,35,WINTER,0,1,CHARGE_FIRST,CAPTURE,UNCHANGED,2560,0,0,0,50,NONE,20
summer_before_stale,40,SUMMER,0,0,TARGET_SOC,GENTLE,STRATEGY_OR_STATE_CHANGED,1520,1520,1520,1520,30,NONE,10
summer_stale,40,UNKNOWN,0,0,SAFE_MODE,SAFE,ENTER_SAFE,NA,NA,NA,NA,0,ESSENTIAL_DATA_UNAVAILABLE,20
summer_to_winter,45,WINTER,0,0,TARGET_SOC,GENTLE,UNCHANGED,1393,1393,1393,1393,27,NONE,20
ratio_10pct,45,WINTER,0,1,CHARGE_FIRST,CAPTURE,STRATEGY_OR_STATE_CHANGED,2560,2500,2500,2500,50,NONE,20
winter_low_rad_dry,25,WINTER,0,0,TARGET_SOC,GENTLE,STRATEGY_OR_STATE_CHANGED,1900,1900,1900,1900,37,NONE,20
winter_sunny_boot_16,50,WINTER,0,0,SELF_USE,RUN,STRATEGY_OR_STATE_CHANGED,-500,-500,-500,0,50,NONE,20
hold_300s_no_surplus,100,WINTER,0,1,SELF_USE,RUN,CALIBRATION_COMPLETE_SELF_USE,0,0,0,0,50,NONE,20
selfuse_after_hold,90,WINTER,0,1,SELF_USE,RUN,UNCHANGED,-400,-400,-200,0,50,NONE,20
selfuse_floor,20,WINTER,0,1,CHARGE_FIRST,CAPTURE,CYCLE_CHARGE_FIRST,2560,0,0,0,50,NONE,20
abort_97,97,WINTER,0,1,CHARGE_FIRST,CAPTURE,HOLD_ABORTED_CHARGE,1280,1280,250,1280,50,NONE,20
voltage_taper_56V,60,WINTER,0,1,CHARGE_FIRST,CAPTURE,UNCHANGED,640,640,1950,1950,50,NONE,20
stale_during_hold,100,UNKNOWN,0,0,SAFE_MODE,SAFE,ENTER_SAFE,NA,NA,NA,NA,0,ESSENTIAL_DATA_UNAVAILABLE,20
hold_299_after_stale,100,SUMMER,0,1,SELF_USE,RUN,CALIBRATION_COMPLETE_SELF_USE,0,0,0,0,50,NONE,10
humid_after_noon,30,WINTER,0,0,TARGET_SOC,RECOVERY,STRATEGY_OR_STATE_CHANGED,2560,10,10,10,50,NONE,20
HA_fog_after_noon,30,WINTER,1,1,CHARGE_FIRST,CAPTURE,CYCLE_CHARGE_FIRST,2560,10,10,10,50,NONE,20
winter_forecast_improves,40,WINTER,0,0,TARGET_SOC,GENTLE,SWITCH_GENTLE_TARGET,1520,1200,1200,1200,30,NONE,20
summer_fog_1512,25,SUMMER,1,1,CHARGE_FIRST,CAPTURE,STRATEGY_OR_STATE_CHANGED,2560,300,300,300,50,NONE,10
summer_reserve_no_ha,10,SUMMER,0,0,CHARGE_FIRST,CAPTURE,STRATEGY_OR_STATE_CHANGED,2560,0,0,0,50,NONE,10
summer_reserve_no_ha_2,10,SUMMER,0,0,CHARGE_FIRST,CAPTURE,UNCHANGED,2560,0,0,0,50,NONE,10
feb28,40,WINTER,0,0,TARGET_SOC,GENTLE,STRATEGY_OR_STATE_CHANGED,1520,1520,1520,1520,30,NONE,20
feb29,40,SUMMER,0,0,TARGET_SOC,GENTLE,UNCHANGED,1520,1520,1520,1520,30,NONE,10
```

</details>
