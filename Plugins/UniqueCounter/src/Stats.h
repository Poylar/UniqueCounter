// Stats.h - statistics over the map history: a period, its totals, per map type, sorting and
// the chart series. std-only.
#pragma once

#include "Currency.h"
#include "Tiers.h"
#include "UniqueTracker.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace UniqueCounter {

enum Period : int { kPeriodToday = 0, kPeriodWeek = 1, kPeriodMonth = 2, kPeriodAll = 3, kPeriodCount = 4 };

// The earliest endUnix a period keeps (0: everything). todayStart: the local midnight.
inline int64_t PeriodSince(int period, int64_t nowUnix, int64_t todayStart) {
    switch (period) {
    case kPeriodToday: return todayStart;
    case kPeriodWeek: return nowUnix - 7LL * 86400;
    case kPeriodMonth: return nowUnix - 30LL * 86400;
    default: return 0;
    }
}

// The maps of a period, oldest first.
inline std::vector<const MapRun*> InPeriod(const std::vector<MapRun>& history, int64_t since) {
    std::vector<const MapRun*> out;
    out.reserve(history.size());
    for (const MapRun& run : history)
        if (run.endUnix >= since) out.push_back(&run);
    return out;
}

struct Summary {
    struct Item {
        std::string name;
        int count = 0;        // units
        double value = 0.0;
    };
    struct Unique {
        const Drop* sample = nullptr;   // one of them (in the history): its name and icon
        int tier = kTierUnpriced;
        int count = 0;
        double value = 0.0;
    };

    int maps = 0;
    double hours = 0.0;       // time in the maps
    int uniques = 0;
    double value = 0.0;       // everything that dropped
    double uniqueValue = 0.0;
    std::array<int, kTierCount> tiers{};   // uniques per tier
    std::array<double, kTierCount> tierValues{};
    std::vector<Unique> uniqueItems;       // per name and tier, best tier first, then most valuable
    std::vector<Item> stackables;          // most valuable first

    double PerMap(double v) const { return maps > 0 ? v / maps : 0.0; }
    // Per hour of map time; none below a minute of it (no meaningful rate).
    double PerHour(double v) const { return hours >= 1.0 / 60.0 ? v / hours : 0.0; }
};

inline Summary Summarize(const std::vector<const MapRun*>& runs, const TierThresholds& thresholds, const Rates& rates) {
    Summary s;
    std::unordered_map<std::string, size_t> items;   // lower-case name -> index
    std::unordered_map<std::string, size_t> uniques; // tier + name -> index
    for (const MapRun* run : runs) {
        ++s.maps;
        s.hours += run->seconds / 3600.0;
        for (const Drop& d : run->drops) {
            s.value += d.Value();
            if (d.IsUnique()) {
                ++s.uniques;
                s.uniqueValue += d.Value();
                const int tier = TierOf(d.unitChaos, thresholds, rates);
                ++s.tiers[static_cast<size_t>(tier)];
                s.tierValues[static_cast<size_t>(tier)] += d.Value();
                const std::string& shown = !d.name.empty() ? d.name : !d.shown.empty() ? d.shown : d.base;
                const auto [it, added] = uniques.try_emplace(std::to_string(tier) + LowerAscii(shown), s.uniqueItems.size());
                if (added) s.uniqueItems.push_back({ &d, tier, 0, 0.0 });
                ++s.uniqueItems[it->second].count;
                s.uniqueItems[it->second].value += d.Value();
                continue;
            }
            const std::string& name = d.name.empty() ? d.base : d.name;
            const auto [it, added] = items.try_emplace(LowerAscii(name), s.stackables.size());
            if (added) s.stackables.push_back({ name, 0, 0.0 });
            Summary::Item& item = s.stackables[it->second];
            item.count += d.stack;
            item.value += d.Value();
        }
    }
    std::stable_sort(s.uniqueItems.begin(), s.uniqueItems.end(), [](const Summary::Unique& a, const Summary::Unique& b) {
        if (a.tier != b.tier) return a.tier < b.tier;
        if (a.value != b.value) return a.value > b.value;
        return a.count > b.count;
    });
    std::sort(s.stackables.begin(), s.stackables.end(), [](const Summary::Item& a, const Summary::Item& b) {
        if (a.value != b.value) return a.value > b.value;
        if (a.count != b.count) return a.count > b.count;
        return a.name < b.name;
    });
    return s;
}

struct AreaRow {
    std::string areaId;
    int maps = 0;
    double seconds = 0.0;
    int uniques = 0;
    double value = 0.0;
    int rarityMaps = 0;       // maps whose rarity is known
    double raritySum = 0.0;

    double AvgSeconds() const { return maps > 0 ? seconds / maps : 0.0; }
    double UniquesPerMap() const { return maps > 0 ? static_cast<double>(uniques) / maps : 0.0; }
    double ValuePerMap() const { return maps > 0 ? value / maps : 0.0; }
    double AvgRarity() const { return rarityMaps > 0 ? raritySum / rarityMaps : -1.0; }
};

// Per map type (areaId), most played first.
inline std::vector<AreaRow> ByArea(const std::vector<const MapRun*>& runs) {
    std::unordered_map<std::string, size_t> index;
    std::vector<AreaRow> out;
    for (const MapRun* run : runs) {
        const auto [it, added] = index.try_emplace(run->areaId, out.size());
        if (added) {
            out.emplace_back();
            out.back().areaId = run->areaId;
        }
        AreaRow& row = out[it->second];
        ++row.maps;
        row.seconds += run->seconds;
        row.uniques += run->Uniques();
        row.value += run->Value();
        const int rarity = run->RarityPct();
        if (rarity >= 0) {
            ++row.rarityMaps;
            row.raritySum += rarity;
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const AreaRow& a, const AreaRow& b) {
        if (a.maps != b.maps) return a.maps > b.maps;
        return a.areaId < b.areaId;
    });
    return out;
}

inline constexpr const char* kDivineName = "Divine Orb";

enum class RunKey : int { Date = 0, Map, Level, Rarity, Pack, Time, Uniques, Divines, Value };

// Sorts maps by a column; ties keep the newest first.
inline void SortRuns(std::vector<const MapRun*>& runs, RunKey key, bool ascending) {
    const auto value = [key](const MapRun* r) -> double {
        switch (key) {
        case RunKey::Date: return static_cast<double>(r->startUnix);
        case RunKey::Level: return r->areaLevel;
        case RunKey::Rarity: return r->RarityPct();
        case RunKey::Pack: return r->PackPct();
        case RunKey::Time: return r->seconds;
        case RunKey::Uniques: return r->Uniques();
        case RunKey::Divines: return r->Count(kDivineName);
        case RunKey::Value: return r->Value();
        default: return 0.0;
        }
    };
    std::stable_sort(runs.begin(), runs.end(), [&](const MapRun* a, const MapRun* b) {
        if (key == RunKey::Map && a->areaId != b->areaId) return ascending ? a->areaId < b->areaId : a->areaId > b->areaId;
        if (key != RunKey::Map) {
            const double va = value(a), vb = value(b);
            if (va != vb) return ascending ? va < vb : va > vb;
        }
        return a->startUnix > b->startUnix;
    });
}

enum class AreaKey : int { Map = 0, Maps, Time, Uniques, Value, Rarity };

inline void SortAreas(std::vector<AreaRow>& rows, AreaKey key, bool ascending) {
    const auto value = [key](const AreaRow& r) -> double {
        switch (key) {
        case AreaKey::Maps: return r.maps;
        case AreaKey::Time: return r.AvgSeconds();
        case AreaKey::Uniques: return r.UniquesPerMap();
        case AreaKey::Value: return r.ValuePerMap();
        case AreaKey::Rarity: return r.AvgRarity();
        default: return 0.0;
        }
    };
    std::stable_sort(rows.begin(), rows.end(), [&](const AreaRow& a, const AreaRow& b) {
        if (key == AreaKey::Map) return ascending ? a.areaId < b.areaId : a.areaId > b.areaId;
        const double va = value(a), vb = value(b);
        if (va != vb) return ascending ? va < vb : va > vb;
        return a.areaId < b.areaId;
    });
}

struct ChartPoint {
    const MapRun* run = nullptr;
    double value = 0.0;
    int uniques = 0;
};

// The last `maxPoints` maps of a period (oldest first, as `runs` is).
inline std::vector<ChartPoint> ChartSeries(const std::vector<const MapRun*>& runs, size_t maxPoints) {
    std::vector<ChartPoint> out;
    const size_t first = runs.size() > maxPoints ? runs.size() - maxPoints : 0;
    for (size_t i = first; i < runs.size(); ++i) out.push_back({ runs[i], runs[i]->Value(), runs[i]->Uniques() });
    return out;
}

} // namespace UniqueCounter
