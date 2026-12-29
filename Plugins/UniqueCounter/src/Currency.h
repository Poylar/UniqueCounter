// Currency.h - the stackable items the counter tracks (currency by default). std-only.
//
// A stackable item is known by its base item metadata path (the inner item's Path, the same in
// every game language). Its English name comes from the host (Prices.LookupPriceByItem), once
// per path; the table below only seeds the names of the default list, so they are known before
// the host answered. The host's name wins over the seed (ItemResolver).
#pragma once

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <initializer_list>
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

// One line of a list in the settings: a tracked stackable, or a unique the player waits for.
struct Listed {
    std::string name;
    bool show = true;    // a notification at the top of the game
    std::string sound;   // a file of config/sounds, "" none
};
inline constexpr const char* kDefaultSound = "chime.wav";
inline constexpr const char* kRarest[] = { "Mirror of Kalandra", "Hinekora's Lock" };   // with a sound by default

// The default tracked list, in display order.
inline std::vector<Listed> DefaultTracked() {
    std::vector<Listed> out;
    for (const char* name : kRarest) out.push_back({ name, true, kDefaultSound });
    for (const KnownItem& k : kKnownCurrency) out.push_back({ k.name, true, "" });
    return out;
}

// The line of a list with one of these names (any case), nullptr for none.
inline const Listed* FindListed(const std::vector<Listed>& list, std::initializer_list<std::string> names) {
    for (const std::string& raw : names) {
        const std::string name = LowerAscii(Trim(raw));
        if (name.empty()) continue;
        for (const Listed& l : list)
            if (LowerAscii(Trim(l.name)) == name) return &l;
    }
    return nullptr;
}

// The same for a unique, whose line may also carry its base type, as sites and the game copy it:
// "Andvarius Gold Ring". The base may be in another language than the game's, so only the name in
// front is compared. The exact name wins.
inline const Listed* FindListedUnique(const std::vector<Listed>& list, std::initializer_list<std::string> names) {
    if (const Listed* exact = FindListed(list, names)) return exact;
    const auto plain = [](std::string s) {   // copied text may bring no-break spaces and commas
        for (size_t at; (at = s.find("\xC2\xA0")) != std::string::npos;) s.replace(at, 2, " ");
        return LowerAscii(Trim(s));
    };
    for (const std::string& raw : names) {
        const std::string name = plain(raw);
        if (name.empty()) continue;
        for (const Listed& l : list) {
            const std::string line = plain(l.name);
            if (line.compare(0, name.size(), name) != 0) continue;
            if (line.size() == name.size() || std::string(" ,(\t").find(line[name.size()]) != std::string::npos) return &l;
        }
    }
    return nullptr;
}

// Both lists in settings.txt: a line per name, then its options.
struct Lists {
    std::vector<Listed> tracked, uniques;
};
inline std::string ListsText(const Lists& l) {
    std::string out = "TrackedSaved=2\n";
    const auto add = [&out](const char* key, const std::vector<Listed>& list) {
        for (const Listed& e : list)
            out += std::string(key) + "=" + e.name + "\nItemShow=" + (e.show ? "1" : "0") + "\nItemSound=" + e.sound + "\n";
    };
    add("Track", l.tracked);
    add("Unique", l.uniques);
    return out;
}
class ListsReader {
public:
    // Whether the line belongs to the lists.
    bool Line(const std::string& key, const std::string& val) {
        if (key == "TrackedSaved") m_version = val == "1" ? 1 : val == "2" ? 2 : 0;
        else if (key == "NotifyStackables") m_showOld = val == "1";   // before 1.4.0: one switch for all
        else if (key == "Track") { m_lists.tracked.push_back({ val, true, "" }); m_last = &m_lists.tracked; }
        else if (key == "Unique") { m_lists.uniques.push_back({ val, true, "" }); m_last = &m_lists.uniques; }
        else if (key == "ItemShow") { if (m_last) m_last->back().show = val == "1"; }
        else if (key == "ItemSound") { if (m_last) m_last->back().sound = val; }
        else return false;
        return true;
    }
    // An emptied list stays empty; a list of an older version gets the rarest currency once.
    Lists Take() {
        if (m_version == 0) m_lists.tracked = DefaultTracked();
        if (m_version == 1) {
            for (Listed& l : m_lists.tracked) l.show = m_showOld;
            if (!m_lists.tracked.empty()) {
                size_t at = 0;
                for (const char* name : kRarest) {
                    if (const Listed* has = FindListed(m_lists.tracked, { name })) {
                        m_lists.tracked[static_cast<size_t>(has - m_lists.tracked.data())].sound = kDefaultSound;
                        continue;
                    }
                    m_lists.tracked.insert(m_lists.tracked.begin() + static_cast<std::ptrdiff_t>(at++), Listed{ name, true, kDefaultSound });
                }
            }
        }
        return m_lists;
    }

private:
    Lists m_lists;
    std::vector<Listed>* m_last = nullptr;
    int m_version = 0;
    bool m_showOld = true;
};

// The tracked names (English, any case), looked up case-insensitively.
class TrackedSet {
public:
    void Assign(const std::vector<Listed>& list) {
        m_set.clear();
        for (const Listed& l : list) {
            const std::string t = Trim(l.name);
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
