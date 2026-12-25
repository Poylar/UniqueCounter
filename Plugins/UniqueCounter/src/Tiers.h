// Tiers.h - a unique's tier by its price. std-only.
//
// Prices are in chaos (the host price service's unit). Each threshold is set in Exalted or
// Divine Orbs and turned into chaos with the live rates, so a tier follows the market.
#pragma once

#include <array>
#include <cmath>

namespace UniqueCounter {

enum Tier : int { kTier1 = 0, kTier2 = 1, kTier3 = 2, kTier4 = 3, kTierUnpriced = 4, kTierCount = 5 };
enum PriceUnit : int { kUnitExalted = 0, kUnitDivine = 1 };
// How a value is shown: in the unit that suits it (Divine from one Divine up), or always one.
enum ValueMode : int { kValueAuto = 0, kValueExalted = 1, kValueDivine = 2 };

struct Threshold {
    float value = 0.0f;
    int unit = kUnitExalted;
};

// T1, T2, T3 lower bounds; below T3 is T4, no price is "unpriced".
using TierThresholds = std::array<Threshold, 3>;
inline constexpr TierThresholds kDefaultThresholds = { { { 1.0f, kUnitDivine }, { 20.0f, kUnitExalted }, { 2.0f, kUnitExalted } } };

struct Rates {
    double exaltedInChaos = 1.0;
    double divineInChaos = 1.0;
};

// Rates clamped as FarmCounter's PriceProvider does (never a division by zero while the
// host price list is still loading).
inline Rates MakeRates(double exaltedInChaos, double divineInChaos) {
    Rates r;
    r.exaltedInChaos = (std::isfinite(exaltedInChaos) && exaltedInChaos > 0.0001) ? exaltedInChaos : 1.0;
    r.divineInChaos = (std::isfinite(divineInChaos) && divineInChaos > 0.0001) ? divineInChaos : 1.0;
    return r;
}

inline double ThresholdChaos(const Threshold& t, const Rates& rates) {
    const double perUnit = t.unit == kUnitDivine ? rates.divineInChaos : rates.exaltedInChaos;
    return static_cast<double>(t.value) * perUnit;
}

inline int TierOf(double chaos, const TierThresholds& thresholds, const Rates& rates) {
    if (!std::isfinite(chaos) || chaos <= 0.0) return kTierUnpriced;
    for (int i = 0; i < 3; ++i)
        if (chaos >= ThresholdChaos(thresholds[i], rates)) return i;
    return kTier4;
}

// The amount and unit a chaos value is shown in.
struct ShownValue {
    double amount = 0.0;
    int unit = kUnitExalted;
};

inline ShownValue ShowValue(double chaos, int mode, const Rates& rates) {
    ShownValue v;
    const bool divine = mode == kValueDivine || (mode == kValueAuto && chaos >= rates.divineInChaos);
    v.unit = divine ? kUnitDivine : kUnitExalted;
    v.amount = chaos / (divine ? rates.divineInChaos : rates.exaltedInChaos);
    return v;
}

// A notification's minimum tier setting: 0 all (unpriced too), 1 T3 and better, 2 T2 and
// better, 3 T1 only.
inline bool TierPasses(int tier, int minSetting) {
    if (minSetting <= 0) return true;
    if (tier == kTierUnpriced) return false;
    return tier <= 3 - minSetting;
}

} // namespace UniqueCounter
