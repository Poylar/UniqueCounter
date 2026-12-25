// UniqueTracker.h - counts the uniques and the tracked stackables that drop in each map instance.
//
// std-only (no PluginSDK) so tests/UniqueCounterTests.cpp can drive it without the game.
// The plugin turns each item scan into a FrameObs (ItemResolver gives its finds; the plugin
// keeps the uniques and the stackables on the tracked list) and calls OnFrame once per scan.
//
// A find counts when it is first seen on the ground in a run's area: it has dropped, whether
// the loot filter shows it or not, picked up later or not. It is known by its key, areaHash #
// entity id (a sub-zone is another instance: its ids are its own), for the whole run.
//   * Within one visit of an area the key alone decides: another id is another item, however
//     close it lies (two Divine Orbs from one monster start in the very same cell).
//   * After an area was left and entered again, a new id may be an item counted before, should
//     the ids have changed: it is matched with an item of an earlier visit of the same path,
//     stack and place. Each earlier item answers for one new id at most, and one that left the
//     ground beside the player (picked up) for none. A find without a position yet waits (up to
//     kHoldNoPosSec) only while such an earlier item is unmatched.
//   * An entity left over from the area just left (same id and address) is no item of the new one.
//   * What the player dropped from the backpack is no drop (NoteBackpack).
//
// The run lifecycle is PowerCounter's (PowerTracker): a run is a map instance (CurrentAreaHash);
// the hideout / town suspends it; the same instance resumes it; a pass-through sub-zone (Abyss
// depths, the Delirium boss) adds to it; a new map sends it to the history - also with nothing
// in it (that is a result too), once it lasted kMinHistorySeconds.
#pragma once

#include "ItemResolver.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace UniqueCounter {

// Where a drop's price stands. Only kPriceLater is ever priced by its name afterwards: an item
// the host read with its price list loaded and found no price for stays unpriced (a lookup by
// name could only find another item's price - FarmCounter's "never a guess").
enum PriceState : int {
    kPriceSettled = 0,   // priced, or read with the price list loaded: final
    kPriceLater = 1,     // read before the price list was loaded (or not readable): by name later
    kPricePending = 2,   // its identity is still being read (saved as kPriceLater)
};

struct Drop {
    int kind = kKindUnique;    // FindKind
    int64_t unix = 0;          // when it was first seen
    std::string areaId;        // the area it dropped in (a sub-zone too)
    std::string name;          // English identity name, "" unknown
    std::string shown;         // a unique's own name as the game shows it, "" unidentified
    std::string base;          // base type as the game shows it
    std::string path;          // inner item metadata path
    double unitChaos = 0.0;    // price per unit in chaos, 0 = none
    int priceState = kPriceSettled;
    int stack = 1;
    uint64_t serial = 0;       // this session's drop number (0: loaded from a file)
    double countedAt = -1e18;  // monotonic clock, this session only
    bool nearPlayer = false;   // it appeared within kOwnDropCells of the player (this session)

    bool IsUnique() const { return kind == kKindUnique; }
    double Value() const { return unitChaos > 0.0 ? unitChaos * stack : 0.0; }
    // The name a price is looked up by.
    const std::string& PriceName() const { return name.empty() ? shown : name; }
};

// One area / map modifier as the game listed it (GameService::GetAreaMods).
struct MapMod {
    std::string statId;        // Stats.dat Id, "" on an older host
    int value = 0;
    std::string text;
};

// Rarity / pack size of a map: the sum of its modifiers whose stat id holds `part`; -1 when
// unknown (no modifier read, or none with a stat id).
int ModTotal(const std::vector<MapMod>& mods, const char* part);

struct MapRun {
    std::string areaHash;
    std::string areaId;        // WorldAreas id
    int areaLevel = 0;
    bool isMap = false;        // a map goes to the history when the next map starts
    double seconds = 0.0;      // time spent in the run's areas
    int64_t startUnix = 0;     // when it started
    int64_t endUnix = 0;       // last frame spent in the run
    std::vector<Drop> drops;   // uniques and stackables, oldest first
    std::vector<MapMod> mods;  // the map's modifiers (raw), empty until read
    bool modsRead = false;

    int Uniques() const;
    // Units of the stackable `name` (English, any case) that dropped.
    int Count(const std::string& name) const;
    double Value() const;          // all drops
    double UniqueValue() const;
    int RarityPct() const { return ModTotal(mods, "item_drop_rarity"); }
    int PackPct() const { return ModTotal(mods, "pack_size"); }
};

// One scan as the tracker needs it.
struct FrameObs {
    bool inGame = false;       // attached and GameState::InGame
    bool isTown = false;
    bool isHideout = false;
    uint64_t areaChangeCounter = 0;
    std::string areaHash;      // identifies the map instance
    std::string areaName;      // WorldAreas id, e.g. "MapBluff"
    int areaLevel = 0;
    double nowSec = 0.0;       // monotonic clock, seconds
    int64_t unixNow = 0;       // wall clock, seconds since 1970
    std::vector<GroundFind> finds;   // the uniques and tracked stackables on the ground now
};

// What the tracker decided about a find, for the event log and the diagnostics.
struct TrackEvent {
    enum Kind { kCounted, kReturned, kReturnedNoPos, kHeld, kLeftover, kOwnDrop, kOwnDropLate, kIdReused, kKnown, kStackGrew, kNewRun, kResume, kPause };
    Kind kind = kCounted;
    double nowSec = 0.0;
    int64_t unix = 0;
    uint32_t id = 0;
    std::string name;          // the item, or the area
    int stack = 1;
    bool hasPos = false;
    int x = 0, y = 0;
    double ageSec = 0.0;       // from the first sighting of the entity to this decision
};
const char* EventName(TrackEvent::Kind kind);

// Writes of a file that changes often, at most every minGap seconds (forced ones at once).
struct SaveThrottle {
    double minGap = 2.0;
    double last = -1e18;
    bool dirty = false;

    void Mark() { dirty = true; }
    // True when the file should be written now (and records the write).
    bool Due(double nowSec, bool force) {
        if (!dirty) return false;
        if (!force && nowSec - last < minGap) return false;
        last = nowSec;
        dirty = false;
        return true;
    }
};

class UniqueTracker {
public:
    static constexpr size_t kMaxHistory = 500;
    // A map with nothing in it goes to the history once it lasted this long (a map entered by
    // mistake and left at once is no result).
    static constexpr double kMinHistorySeconds = 30.0;
    // A longer step between frames adds no map time (a freeze, the game minimized, the plugin
    // was off): scans come every 0.1 s while the game runs.
    static constexpr double kMaxTimeStepSec = 1.0;
    // A new area is classified once its id has held for this many in-game frames: the
    // snapshot's town / hideout flags may lag the area id.
    static constexpr int kSettleFrames = 3;
    static constexpr double kSettleSec = 0.19;
    // A find without a position waits this long for one while an earlier item could be it.
    static constexpr double kHoldNoPosSec = 2.0;
    // An item gone this long before the area was left, last seen within this many cells of the
    // player, was picked up. (On leaving, the list may empty a moment before the area changes.)
    static constexpr double kTakenSec = 1.0;
    static constexpr float kTakenCells = 60.0f;
    // Entities of the area before are skipped this long after an area change, then while present.
    static constexpr double kLeftoverSec = 2.0;
    // The player's own drop: the item left the backpack at most this long before (or
    // kOwnDropLateSec after) it appeared, at most this many cells from the player.
    static constexpr double kOwnDropSec = 6.0;
    static constexpr double kOwnDropLateSec = 3.0;
    static constexpr float kOwnDropCells = 40.0f;

    void OnFrame(const FrameObs& f);

    // The backpack now: units per item path. What leaves it on a map and turns up on the ground
    // next to the player was dropped by the player. Read it about once a second.
    void NoteBackpack(const std::unordered_map<std::string, int>& unitsByPath, double nowSec);
    void SetIgnoreOwnDrops(bool on) { m_ignoreOwn = on; }

    // The current map's modifiers, read in its own area (hash): a sub-zone never overwrites
    // them, and they are kept once read. True when they were taken.
    bool SetMapMods(const std::string& areaHash, const std::vector<MapMod>& mods);

    // Forget the timing between frames (enable / disable). Never the counted items.
    void ResetContinuity();
    // Zero the current run's drops and time. The items still on the ground stay counted-as-seen
    // (they are not counted again).
    void ResetCurrent();
    void ClearHistory();

    bool HasRun() const { return m_hasRun; }
    bool InRun() const { return m_hasRun && m_inRun; }
    const MapRun& Current() const { return m_cur; }
    const std::vector<MapRun>& History() const { return m_history; }   // oldest first
    size_t SeenCount() const { return m_seen.size(); }
    size_t HeldCount() const { return m_held.size(); }
    // What was decided since the last call (at most the last 256).
    std::vector<TrackEvent> TakeEvents();

    // Serials of the drops counted since the last call (for the notifications).
    std::vector<uint64_t> TakeNewDrops();
    // The current run's drop with this serial, nullptr when gone (reset, a new run).
    const Drop* FindDrop(uint64_t serial) const;

    // Prices the drops waiting for a later price (kPriceLater; current run and history):
    // lookup(const Drop&) -> std::optional<double> chaos per unit: a value is the answer (0 = no
    // price) and settles the drop; nullopt = not known yet, it keeps waiting (a stackable whose
    // path the host has not priced yet). True when one changed.
    template <class Lookup>
    bool RepricePending(Lookup&& lookup) {
        bool current = false, history = false;
        for (Drop& d : m_cur.drops) current |= Reprice(d, lookup);
        for (MapRun& run : m_history)
            for (Drop& d : run.drops) history |= Reprice(d, lookup);
        m_currentChanged |= current;
        m_historyChanged |= history;
        return current || history;
    }

    // True once after the history changed / after the current run should be written.
    bool ConsumeHistoryChanged();
    bool ConsumeCurrentChanged();

    // Tab-separated text files (history v2, current v3; v1 files of UniqueCounter 1.0 are read too, and copied to
    // "<file>.bak" before the first v2 write over them). Load* replace the in-memory state.
    bool SaveHistory(const std::filesystem::path& file);
    bool LoadHistory(const std::filesystem::path& file);
    bool SaveCurrent(const std::filesystem::path& file);
    // A restored run is suspended until the next area: the same area hash resumes it (its
    // counted items stay counted), another map pushes it to the history.
    bool LoadCurrent(const std::filesystem::path& file);

private:
    template <class Lookup>
    static bool Reprice(Drop& d, Lookup& lookup) {
        if (d.priceState != kPriceLater) return false;
        if (d.unitChaos > 0.0 || (d.PriceName().empty() && d.path.empty())) {
            d.priceState = kPriceSettled;
            return true;
        }
        const auto chaos = lookup(static_cast<const Drop&>(d));
        if (!chaos) return false;   // not known yet: keeps waiting
        d.priceState = kPriceSettled;   // answered once
        if (*chaos > 0.0) d.unitChaos = *chaos;
        return true;
    }

    void EnterArea(const FrameObs& f, bool townLike);
    void FinishCurrent();
    void StartRun(const FrameObs& f, bool isMap);
    // An entity known in this run.
    struct Seen {
        int drop = -1;             // index into m_cur.drops, -1: not counted (reset, own drop)
        std::string path;          // "" unknown (a file of 1.1)
        int stack = 1;
        bool hasPos = false;       // its last known cell
        int x = 0, y = 0;
        uint32_t visit = 0;        // the visit that saw it last
        double lastSeen = 0.0;
        float dist = -1.0f;        // from the player then, < 0 unknown
        bool taken = false;        // it left the ground: no candidate for a new id
    };
    struct Held {
        double since = 0.0;
        GroundFind find;
    };
    struct Left {                  // units of a path that left the backpack
        std::string path;
        int units = 0;
        double at = 0.0;
    };
    using SeenMap = std::unordered_map<std::string, Seen>;

    void UpdateLeftovers(const FrameObs& f, bool areaChanged);
    void CountFinds(const FrameObs& f);
    void CountNew(const FrameObs& f, const std::string& key, const GroundFind& u);
    void Remember(Seen& s, const GroundFind& u, double nowSec);
    bool Taken(const Seen& s) const;
    // The earlier-visit item a new entity may be: at its place, or (anyPlace) anywhere.
    SeenMap::iterator FindEarlier(const std::string& hash, const GroundFind& u, bool anyPlace);
    void Claim(const FrameObs& f, const std::string& key, const GroundFind& u, SeenMap::iterator old, TrackEvent::Kind kind);
    bool TakeOwnDrop(const GroundFind& u, double nowSec);
    void RemoveDrop(size_t index);
    void Note(TrackEvent::Kind kind, const FrameObs& f, const GroundFind& u);
    void NoteArea(TrackEvent::Kind kind, const FrameObs& f);
    void Enrich(int index, const GroundFind& u);

    double m_lastNow = -1.0;          // < 0: no previous observed frame
    bool m_haveAreaCounter = false;
    uint64_t m_lastAreaCounter = 0;
    std::string m_areaHash;           // area of the last in-game frame ("" = none yet)
    int m_settleFrames = 0;
    double m_settleSince = 0.0;
    uint32_t m_visit = 1;             // moves with every area change: an area entered again is a new visit
    bool m_areaEntered = false;
    bool m_areaTownLike = false;

    bool m_hasRun = false;
    bool m_inRun = false;
    MapRun m_cur;
    std::vector<MapRun> m_history;
    SeenMap m_seen;                   // by key
    std::unordered_map<std::string, Held> m_held;
    std::vector<std::pair<uint32_t, uintptr_t>> m_lastScan;    // the entities of the last scan
    std::vector<std::pair<uint32_t, uintptr_t>> m_leftovers;   // ... still there from the area before
    double m_leftoverUntil = 0.0;
    double m_lastRunFrame = 0.0;      // the last frame that counted
    bool m_ignoreOwn = false;
    bool m_haveBackpack = false;
    uint32_t m_backpackVisit = 0;
    std::unordered_map<std::string, int> m_backpack;
    std::vector<Left> m_left;
    std::vector<TrackEvent> m_events;
    uint64_t m_nextSerial = 1;
    std::vector<uint64_t> m_newDrops;
    bool m_historyChanged = false;
    bool m_currentChanged = false;
    bool m_historyFileV1 = false;     // the loaded history file is v1: back it up before writing
    bool m_currentFileV1 = false;
};

} // namespace UniqueCounter
