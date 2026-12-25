// Currency.h - the stackable items the counter tracks (currency by default). std-only.
//
// A stackable item is known by its base item metadata path (the inner item's Path, the same in
// every game language). Its English name comes from the host (Prices.LookupPriceByItem), once
// per path; the table below only seeds the names of the default list, so they are known before
// the host answered. The host's name wins over the seed (ItemResolver).
#pragma once

#include <algorithm>
#include <cctype>
#include <string>
#include <unordered_set>
#include <vector>

namespace UniqueCounter {

struct KnownItem {
    const char* path;
    const char* name;
};

// From poe2db (the "Type" of each item page).
inline constexpr KnownItem kKnownCurrency[] = {
    { "Metadata/Items/Currency/CurrencyModValues", "Divine Orb" },
    { "Metadata/Items/Currency/CurrencyAddSkillGemSocket5", "Perfect Jeweller's Orb" },
    { "Metadata/Items/Currency/CurrencyRerollRare3", "Perfect Chaos Orb" },
    { "Metadata/Items/Currency/CurrencyAddModToRare3", "Perfect Exalted Orb" },
    { "Metadata/Items/Currency/CurrencyRerollRare", "Chaos Orb" },
};

inline constexpr const char* kCurrencyPathPrefix = "Metadata/Items/Currency/";

inline bool IsCurrencyPath(const std::string& path) {
    return path.rfind(kCurrencyPathPrefix, 0) == 0;
}

// The seeded English name of a path, "" when the table does not know it.
inline const char* SeedName(const std::string& path) {
    for (const KnownItem& k : kKnownCurrency)
        if (path == k.path) return k.name;
    return "";
}

// The default tracked list, in display order.
inline std::vector<std::string> DefaultTracked() {
    std::vector<std::string> out;
    for (const KnownItem& k : kKnownCurrency) out.emplace_back(k.name);
    return out;
}

inline std::string LowerAscii(const std::string& s) {
    std::string out = s;
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

inline std::string Trim(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t");
    if (a == std::string::npos) return std::string();
    const size_t b = s.find_last_not_of(" \t");
    return s.substr(a, b - a + 1);
}

// The tracked names (English, any case), looked up case-insensitively.
class TrackedSet {
public:
    void Assign(const std::vector<std::string>& names) {
        m_set.clear();
        for (const std::string& n : names) {
            const std::string t = Trim(n);
            if (!t.empty()) m_set.insert(LowerAscii(t));
        }
    }
    bool Contains(const std::string& name) const {
        return !name.empty() && m_set.count(LowerAscii(Trim(name))) != 0;
    }
    size_t Size() const { return m_set.size(); }

private:
    std::unordered_set<std::string> m_set;
};

// Whether a stackable on the ground is on the tracked list: by the host's name once the host
// named its path (a wrong seed never decides then); before that by the best name known - the
// seed table's or an earlier session's - its seed name, or its base type as the game shows it.
inline bool IsTrackedStackable(const TrackedSet& set, const std::string& english, bool nameFromHost,
                               const std::string& path, const std::string& baseName) {
    if (nameFromHost) return set.Contains(english);
    return set.Contains(english) || set.Contains(SeedName(path)) || set.Contains(baseName);
}

} // namespace UniqueCounter
