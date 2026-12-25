// ItemResolver.h - what each item on the ground is, read once per item.
//
// std-only (no PluginSDK): the plugin passes the reads as callables, so
// tests/UniqueCounterTests.cpp drives it with fakes. The plugin's reads are NinjaPricer's
// ground-item path: the WorldItem's inner item (Entities.GetWorldItemInner), its Path, its Mods
// component (Components.ReadMods: Valid, Rarity), its Stack, its names (Inventory.ReadItem*Name)
// and its identity by the host price service (Prices.LookupPriceByItem: the English name - the
// unidentified-unique art included - and the price).
//
// Outcomes per item; a failed read never settles an item:
//   * unreadable (no inner item yet, or Mods not valid yet): pending, read again after a pause
//     (the next scan, then 50 ms doubling up to 1 s) for as long as the item lies there;
//   * a currency path (Metadata/Items/Currency/...): stackable at once, Mods or not;
//   * a valid Mods component: its rarity decides at once (3 = unique, else nothing to track);
//   * no Mods component: stackable (runes, essences, ...) once two reads kNoModsConfirmSec
//     apart agree (a unique whose Mods arrive a moment late is never taken for one).
// A unique's identity (English name, price) is asked per item; a stackable's per PATH (every
// Divine Orb is the same item), again whenever the host's price list revision moves. The seed
// table (Currency.h) only names a path until the host answered: the host's name wins.
// Every unique and stackable is reported from the scan that knows what it is, with or without a
// position: whether to wait for one is the tracker's business (UniqueTracker.h).
#pragma once

#include "Currency.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace UniqueCounter {

inline constexpr int kRarityUnique = 3;

enum FindKind : int { kKindUnique = 0, kKindStackable = 1 };

// One item entity on the ground in this scan.
struct GroundItem {
    uint32_t id = 0;
    uintptr_t address = 0;      // the WorldItem entity
    bool hasPos = false;        // posX / posY are known (grid cells)
    float posX = 0.0f, posY = 0.0f;
    float distSq = 0.0f;        // from the player: the nearest items are read first (< 0: unknown)
};

// What one read of an item gave.
struct ItemRead {
    enum Outcome { kUnreadable = 0, kNoMods = 1, kRarity = 2 };
    Outcome outcome = kUnreadable;
    int rarity = 0;             // kRarity
    std::string path;           // the inner item's metadata path (ASCII), when readable
    std::string baseName;       // base type as the game shows it (uniques, stackables)
    std::string uniqueName;     // a unique's own name as the game shows it ("" unidentified)
    int stack = 1;              // stack size (1 when it has none)
    bool stackKnown = true;     // false: it has a Stack component that did not read (yet)
};

// What one identity request gave.
struct IdentityRead {
    bool done = false;          // false: not readable yet, ask again later
    std::string english;        // the English identity name ("" unknown)
    double chaos = 0.0;         // price in chaos (per unit), 0 = none
    // Read before the host's price list was loaded: "no price" means "not known yet", so a
    // price by name may follow. Read with the list loaded, no price is the answer.
    bool priceLater = false;
};

// A unique or a stackable on the ground in this scan: the tracker's input.
struct GroundFind {
    uint32_t id = 0;
    uintptr_t address = 0;      // the entity, to tell a leftover of the previous area
    float dist = -1.0f;         // cells from the player now, < 0 unknown
    double ageSec = 0.0;        // since the item was first seen on the ground
    int kind = kKindUnique;
    bool hasPos = false;
    int cellX = 0, cellY = 0;
    std::string path, baseName, uniqueName, english;
    double unitChaos = 0.0;
    int stack = 1;
    bool identityDone = false;  // english / unitChaos are final (read, or given up)
    bool priceLater = false;    // identityDone: a price by name may still follow (IdentityRead)
    bool nameFromHost = false;  // a stackable: english is the host's name for its path
};

// What is known of one stackable path.
struct PathInfo {
    std::string english;        // the best known English name ("" none)
    bool fromHost = false;      // english is the host's answer (not the seed or the saved file)
    std::string seed;           // the seed table's name ("" not seeded)
    double unitChaos = 0.0;     // the host's price per unit, at `revision`
    bool priceLater = false;
    bool answered = false;      // the host answered (or it was given up) at `revision`
    uint64_t revision = 0;
    int tries = 0;
    double retryAt = 0.0;
    uint64_t askedScan = 0;     // the scan that last asked (one request per path a scan)
};

struct ScanStats {
    int items = 0;              // item entities on the ground
    int resolved = 0;           // known: unique, stackable or nothing to track
    int pending = 0;            // not readable yet
    int uniques = 0;            // uniques among them
    int stackables = 0;         // stackables among them
    int noPos = 0;              // uniques / stackables whose position is not known yet
    int reads = 0;              // item reads this scan
    int identityReads = 0;      // identity requests this scan
};

class ItemResolver {
public:
    static constexpr int kReadsPerScan = 256;
    static constexpr int kReadsAtLeast = 16;
    static constexpr int kIdentityPerScan = 8;
    static constexpr int kIdentityMaxTries = 20;
    static constexpr double kNoModsConfirmSec = 0.25;
    static constexpr double kRetryFirstSec = 0.05;
    static constexpr double kRetryMaxSec = 1.0;
    static constexpr int kStackTries = 3;
    // A pile's size is read again while it lies there (it may arrive late, or grow when more of
    // the same drops onto it): often at first, then rarely.
    static constexpr double kStackFreshSec = 5.0;
    static constexpr double kStackEverySec = 0.25;
    static constexpr double kStackSlowSec = 2.0;
    static constexpr int kStackReadsPerScan = 24;

    ItemResolver() { Seed(); }

    // The pause after the n-th failed read (n >= 1): none after the first (the next scan),
    // then 50 ms doubling to 1 s.
    static double RetryDelay(int failures) {
        if (failures <= 1) return 0.0;
        const int shift = (std::min)(failures - 2, 8);
        return (std::min)(kRetryFirstSec * static_cast<double>(1 << shift), kRetryMaxSec);
    }

    // Item reads stop for this scan once they took `seconds` by `clock` (never before
    // kReadsAtLeast): a big pile is read in few scans, a slow host is not held up.
    void SetReadBudget(double (*clock)(), double seconds) {
        m_clock = clock;
        m_readSeconds = seconds;
    }

    // Forget the items (a disable). The paths' names stay.
    void Clear() {
        m_cache.clear();
        m_haveArea = false;
    }

    // A path's English name from an earlier session (the saved file): shown at once, its price
    // is still asked of the host.
    void SetKnownName(const std::string& path, const std::string& english) {
        if (path.empty() || english.empty()) return;
        PathInfo& p = PathFor(path);
        if (!p.fromHost) p.english = english;
    }

    const std::unordered_map<std::string, PathInfo>& Paths() const { return m_paths; }
    // Counts the host's answers for paths: moves when a path got a (new) price.
    uint64_t PathAnswers() const { return m_pathAnswers; }

    // One scan. items: every item entity on the ground now. readItem(const GroundItem&) ->
    // ItemRead; readIdentity(const GroundItem&, const GroundFind&) -> IdentityRead. Fills `out`
    // with the uniques and stackables among `items` (in their order).
    template <class ReadItem, class ReadIdentity>
    void Update(uint64_t areaCounter, uint64_t priceRevision, const std::vector<GroundItem>& items, double nowSec,
                ReadItem&& readItem, ReadIdentity&& readIdentity, std::vector<GroundFind>& out) {
        out.clear();
        if (!m_haveArea || areaCounter != m_area) {   // entity ids belong to the area they were read in
            m_cache.clear();
            m_area = areaCounter;
            m_haveArea = true;
        }
        if (!m_haveRevision || priceRevision != m_revision) {   // new prices: every path is asked again
            for (auto& kv : m_paths) {
                kv.second.answered = false;
                kv.second.tries = 0;
                kv.second.retryAt = 0.0;
            }
            m_revision = priceRevision;
            m_haveRevision = true;
        }
        const uint64_t epoch = ++m_epoch;
        m_stats = ScanStats{};
        m_stats.items = static_cast<int>(items.size());

        // Mark what lies here now; collect the items due for a read.
        m_work.clear();
        for (size_t i = 0; i < items.size(); ++i) {
            const GroundItem& g = items[i];
            auto [it, added] = m_cache.try_emplace(g.id);
            Entry& e = it->second;
            if (added || e.address != g.address) {   // a new item, or another entity under this id
                e = Entry{};
                e.address = g.address;
                e.firstSeen = nowSec;
            }
            e.epoch = epoch;
            e.index = i;
            e.info.id = g.id;
            e.info.address = g.address;
            e.info.dist = g.hasPos && g.distSq >= 0.0f ? std::sqrt(g.distSq) : -1.0f;
            e.info.ageSec = nowSec - e.firstSeen;
            if (g.hasPos) {
                e.info.hasPos = true;
                e.info.cellX = static_cast<int>(std::lround(g.posX));
                e.info.cellY = static_cast<int>(std::lround(g.posY));
            }
            if (e.kind == Kind::kPending && nowSec >= e.retryAt) m_work.emplace_back(g.distSq, g.id);
        }

        // Item reads within the budget: first the items never looked at, then the retries (a pile
        // that does not read yet must not hold up the rest), each nearest first.
        const double started = m_clock ? m_clock() : 0.0;
        std::sort(m_work.begin(), m_work.end());
        std::stable_partition(m_work.begin(), m_work.end(), [&](const auto& w) {
            const Entry& e = m_cache[w.second];
            return e.failures == 0 && e.noModsSince < 0.0;
        });
        for (const auto& [distSq, id] : m_work) {
            if (m_stats.reads >= kReadsPerScan) break;
            if (m_clock && m_stats.reads >= kReadsAtLeast && m_clock() - started >= m_readSeconds) break;
            Entry& e = m_cache[id];
            ++m_stats.reads;
            Apply(e, readItem(items[e.index]), nowSec);
        }

        // The sizes of known piles again, nearest first.
        m_work.clear();
        for (const GroundItem& g : items) {
            const Entry& e = m_cache[g.id];
            if (e.kind == Kind::kStackable && nowSec >= e.stackAt) m_work.emplace_back(g.distSq, g.id);
        }
        std::sort(m_work.begin(), m_work.end());
        if (m_work.size() > static_cast<size_t>(kStackReadsPerScan)) m_work.resize(static_cast<size_t>(kStackReadsPerScan));
        for (const auto& [distSq, id] : m_work) {
            Entry& e = m_cache[id];
            if (e.stackAt > 0.0) {   // 0: just read by this scan
                const ItemRead r = readItem(items[e.index]);
                if (r.outcome != ItemRead::kUnreadable && r.stackKnown && r.path == e.info.path)
                    e.info.stack = (std::max)(e.info.stack, r.stack);   // a part taken off is no smaller drop
            }
            e.stackAt = nowSec + (nowSec - e.firstSeen < kStackFreshSec ? kStackEverySec : kStackSlowSec);
        }

        // Identity requests, nearest first, within one budget: each unique, then one item per
        // stackable path still unanswered at this price revision.
        m_work.clear();
        for (const GroundItem& g : items) {
            const Entry& e = m_cache[g.id];
            if (e.kind == Kind::kUnique && !e.info.identityDone && nowSec >= e.identityRetryAt)
                m_work.emplace_back(g.distSq, g.id);
        }
        std::sort(m_work.begin(), m_work.end());
        for (const auto& [distSq, id] : m_work) {
            if (m_stats.identityReads >= kIdentityPerScan) break;
            Entry& e = m_cache[id];
            ++m_stats.identityReads;
            const IdentityRead r = readIdentity(items[e.index], e.info);
            if (r.done) {
                e.info.english = r.english;
                e.info.unitChaos = Positive(r.chaos);
                e.info.priceLater = r.priceLater;
                e.info.identityDone = true;
            } else if (++e.identityTries >= kIdentityMaxTries) {
                // Given up: the unique stays, without a name; the item itself could not be
                // read, so a price by the name the game shows may follow (FarmCounter's rule).
                e.info.identityDone = true;
                e.info.priceLater = true;
            } else {
                e.identityRetryAt = nowSec + RetryDelay(e.identityTries);
            }
        }
        m_work.clear();
        for (const GroundItem& g : items) {
            const Entry& e = m_cache[g.id];
            if (e.kind != Kind::kStackable) continue;
            const PathInfo& p = m_paths[e.info.path];
            if (!p.answered && nowSec >= p.retryAt) m_work.emplace_back(g.distSq, g.id);
        }
        std::sort(m_work.begin(), m_work.end());
        for (const auto& [distSq, id] : m_work) {
            if (m_stats.identityReads >= kIdentityPerScan) break;
            Entry& e = m_cache[id];
            PathInfo& p = m_paths[e.info.path];
            if (p.answered || nowSec < p.retryAt || p.askedScan == epoch) continue;   // asked this scan
            p.askedScan = epoch;
            ++m_stats.identityReads;
            const IdentityRead r = readIdentity(items[e.index], e.info);
            if (r.done) {
                if (!r.english.empty()) {
                    p.english = r.english;
                    p.fromHost = true;
                }
                p.unitChaos = Positive(r.chaos);
                p.priceLater = r.priceLater;
                p.answered = true;
                p.revision = m_revision;
                ++m_pathAnswers;
            } else if (++p.tries >= kIdentityMaxTries) {
                p.answered = true;   // given up at this revision: a price by name may follow
                p.priceLater = true;
                p.unitChaos = 0.0;
                p.revision = m_revision;
            } else {
                p.retryAt = nowSec + RetryDelay(p.tries);
            }
        }

        // Forget what is no longer on the ground (picked up, out of range). An item gone before
        // it could ever be read is lost to the count: the diagnostics say how many.
        for (auto it = m_cache.begin(); it != m_cache.end();) {
            if (it->second.epoch == epoch) {
                ++it;
                continue;
            }
            if (it->second.kind == Kind::kPending) ++m_lostUnread;
            it = m_cache.erase(it);
        }
        for (const GroundItem& g : items) {
            Entry& e = m_cache[g.id];
            if (e.kind == Kind::kPending) {
                ++m_stats.pending;
                continue;
            }
            ++m_stats.resolved;
            if (e.kind == Kind::kNotTracked) continue;
            if (e.kind == Kind::kUnique) ++m_stats.uniques;
            else ++m_stats.stackables;
            if (!e.info.hasPos) ++m_stats.noPos;
            out.push_back(Report(e));
        }
    }

    const ScanStats& Stats() const { return m_stats; }
    size_t CacheSize() const { return m_cache.size(); }
    // Items that left the ground before they could be read, this session.
    int LostUnread() const { return m_lostUnread; }

private:
    enum class Kind { kPending, kNotTracked, kUnique, kStackable };

    struct Entry {
        uintptr_t address = 0;
        Kind kind = Kind::kPending;
        int failures = 0;
        double retryAt = 0.0;
        double noModsSince = -1.0;   // the first read that found no Mods component (< 0: none)
        int identityTries = 0;
        double identityRetryAt = 0.0;
        double firstSeen = 0.0;
        double stackAt = 0.0;        // a stackable's next size read (0: not planned yet)
        uint64_t epoch = 0;
        size_t index = 0;            // into this scan's items
        GroundFind info;
    };

    static double Positive(double v) { return (std::isfinite(v) && v > 0.0) ? v : 0.0; }

    // A find as reported: a stackable takes its name and price from its path.
    GroundFind Report(const Entry& e) {
        GroundFind f = e.info;
        if (e.kind == Kind::kStackable) {
            const PathInfo& p = m_paths[e.info.path];
            f.english = p.english;
            f.nameFromHost = p.fromHost;
            f.unitChaos = p.answered ? p.unitChaos : 0.0;
            f.identityDone = p.answered;
            f.priceLater = p.priceLater;
        }
        return f;
    }

    void Seed() {
        for (const KnownItem& k : kKnownCurrency) {
            PathInfo& p = m_paths[k.path];
            p.seed = k.name;
            p.english = k.name;
        }
    }

    PathInfo& PathFor(const std::string& path) {
        PathInfo& p = m_paths[path];
        if (p.seed.empty()) {
            const char* seed = SeedName(path);
            if (seed[0]) {
                p.seed = seed;
                if (p.english.empty()) p.english = seed;
            }
        }
        return p;
    }

    void MakeStackable(Entry& e, const ItemRead& r) {
        e.kind = Kind::kStackable;
        e.info.kind = kKindStackable;
        e.info.path = r.path;
        e.info.baseName = r.baseName;
        e.info.stack = (std::max)(1, r.stack);
        PathFor(r.path);
    }

    void Apply(Entry& e, const ItemRead& r, double nowSec) {
        // No path, or a stack that did not read (a few times): not readable yet. A stack that
        // never reads is taken as 1 after kStackTries.
        const bool unreadable = r.outcome == ItemRead::kUnreadable || r.path.empty() ||
                                (!r.stackKnown && e.failures < kStackTries);
        if (unreadable) {
            e.noModsSince = -1.0;
            ++e.failures;
            e.retryAt = nowSec + RetryDelay(e.failures);
            return;
        }
        if (IsCurrencyPath(r.path)) {   // currency, Mods or not
            MakeStackable(e, r);
            return;
        }
        switch (r.outcome) {
        case ItemRead::kRarity:
            if (r.rarity == kRarityUnique) {
                e.kind = Kind::kUnique;
                e.info.kind = kKindUnique;
                e.info.path = r.path;
                e.info.baseName = r.baseName;
                e.info.uniqueName = r.uniqueName;
                e.info.stack = 1;
                e.identityRetryAt = nowSec;   // asked in this scan already
            } else {
                e.kind = Kind::kNotTracked;
            }
            return;
        case ItemRead::kNoMods:
            if (e.noModsSince < 0.0) {
                e.noModsSince = nowSec;
                e.retryAt = nowSec + kNoModsConfirmSec;
            } else if (nowSec - e.noModsSince >= kNoModsConfirmSec) {
                MakeStackable(e, r);
            } else {
                e.retryAt = e.noModsSince + kNoModsConfirmSec;
            }
            return;
        default:   // kUnreadable: handled above
            return;
        }
    }

    std::unordered_map<uint32_t, Entry> m_cache;
    std::unordered_map<std::string, PathInfo> m_paths;
    std::vector<std::pair<float, uint32_t>> m_work;
    uint64_t m_area = 0;
    bool m_haveArea = false;
    uint64_t m_revision = 0;
    bool m_haveRevision = false;
    uint64_t m_epoch = 0;
    uint64_t m_pathAnswers = 0;
    int m_lostUnread = 0;
    double (*m_clock)() = nullptr;
    double m_readSeconds = 0.0;
    ScanStats m_stats;
};

} // namespace UniqueCounter
