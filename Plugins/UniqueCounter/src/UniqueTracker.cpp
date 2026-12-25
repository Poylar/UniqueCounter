// UniqueTracker.cpp - see UniqueTracker.h.
#include "UniqueTracker.h"
#include "ZoneClassify.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <system_error>

namespace UniqueCounter {

namespace {
// Town or hideout: the snapshot's flags or the zone catalog say so. Either is enough - the
// catalog does not mark every hideout (the guild hideout), and the flags may lag a frame.
bool IsTownLike(const FrameObs& f) {
    if (f.isTown || f.isHideout) return true;
    if (ClassifyZone(f.areaName).isHideout) return true;
    const ZoneCatalog::Entry* e = ZoneCatalog::Lookup(f.areaName);
    return e && (e->isTown || e->isHideout);
}

double Positive(double v) { return (std::isfinite(v) && v > 0.0) ? v : 0.0; }

bool PositionKnown(const GroundFind& u) { return u.hasPos && !(u.cellX == 0 && u.cellY == 0); }
} // namespace

int ModTotal(const std::vector<MapMod>& mods, const char* part) {
    bool anyId = false;
    int sum = 0;
    for (const MapMod& m : mods) {
        if (m.statId.empty()) continue;
        anyId = true;
        if (m.statId.find(part) != std::string::npos) sum += m.value;
    }
    return anyId ? sum : -1;
}

int MapRun::Uniques() const {
    int n = 0;
    for (const Drop& d : drops) n += d.IsUnique() ? 1 : 0;
    return n;
}

int MapRun::Count(const std::string& name) const {
    const std::string want = LowerAscii(name);
    int n = 0;
    for (const Drop& d : drops)
        if (!d.IsUnique() && LowerAscii(d.name.empty() ? d.base : d.name) == want) n += d.stack;
    return n;
}

double MapRun::Value() const {
    double v = 0.0;
    for (const Drop& d : drops) v += d.Value();
    return v;
}

double MapRun::UniqueValue() const {
    double v = 0.0;
    for (const Drop& d : drops)
        if (d.IsUnique()) v += d.Value();
    return v;
}

// ---------------------------------------------------------------------------------------------
// Frames
// ---------------------------------------------------------------------------------------------

void UniqueTracker::OnFrame(const FrameObs& f) {
    // Nothing to observe outside the game; an in-game frame without its area id (a loading
    // race) is no area either: treating it as one would end the current map.
    if (!f.inGame || f.areaHash.empty() || f.areaName.empty()) {
        ResetContinuity();
        return;
    }

    const bool counterChanged = !m_haveAreaCounter || f.areaChangeCounter != m_lastAreaCounter;
    if (counterChanged || f.areaHash != m_areaHash) {
        m_haveAreaCounter = true;
        m_lastAreaCounter = f.areaChangeCounter;
        ResetContinuity();
        for (auto& kv : m_seen) kv.second.taken = Taken(kv.second);   // before the visit moves on
        ++m_visit;
        m_held.clear();   // what waited for a position was an item of the visit before
        const bool newArea = f.areaHash != m_areaHash;
        UpdateLeftovers(f, newArea && !m_areaHash.empty());
        if (newArea) {
            m_areaHash = f.areaHash;
            m_settleFrames = 0;
            m_settleSince = f.nowSec;
            m_areaEntered = false;
        }
    } else {
        UpdateLeftovers(f, false);
    }

    // Classify the area once its id has held a few frames, and again whenever its town /
    // hideout reading changes (a flag that arrived late): never stuck "paused" in a map.
    const bool townLike = IsTownLike(f);
    if (!m_areaEntered) {
        if (++m_settleFrames < kSettleFrames || f.nowSec - m_settleSince < kSettleSec) {
            ResetContinuity();
            return;
        }
        m_areaEntered = true;
        m_areaTownLike = townLike;
        EnterArea(f, townLike);
    } else if (townLike != m_areaTownLike) {
        m_areaTownLike = townLike;
        ResetContinuity();
        EnterArea(f, townLike);
    }

    if (!InRun()) {   // town or hideout: the run (if any) is suspended, nothing counts
        ResetContinuity();
        return;
    }

    const double dt = m_lastNow >= 0.0 ? f.nowSec - m_lastNow : 0.0;
    m_lastNow = f.nowSec;
    if (dt > 0.0 && dt <= kMaxTimeStepSec) m_cur.seconds += dt;
    m_cur.endUnix = f.unixNow;

    CountFinds(f);
    m_lastRunFrame = f.nowSec;
}

const char* EventName(TrackEvent::Kind kind) {
    switch (kind) {
    case TrackEvent::kCounted: return "counted";
    case TrackEvent::kReturned: return "same item, new id";
    case TrackEvent::kReturnedNoPos: return "same item, new id, no position";
    case TrackEvent::kHeld: return "waits for its position";
    case TrackEvent::kLeftover: return "left over from the area before";
    case TrackEvent::kOwnDrop: return "own drop";
    case TrackEvent::kOwnDropLate: return "own drop, taken back";
    case TrackEvent::kIdReused: return "another item under a known id";
    case TrackEvent::kKnown: return "same item, same id";
    case TrackEvent::kStackGrew: return "bigger stack";
    case TrackEvent::kNewRun: return "area started";
    case TrackEvent::kResume: return "area resumed";
    case TrackEvent::kPause: return "paused in";
    }
    return "";
}

void UniqueTracker::Note(TrackEvent::Kind kind, const FrameObs& f, const GroundFind& u) {
    TrackEvent e;
    e.kind = kind;
    e.nowSec = f.nowSec;
    e.unix = f.unixNow;
    e.id = u.id;
    e.name = !u.english.empty() ? u.english : !u.uniqueName.empty() ? u.uniqueName : u.baseName;
    e.stack = u.stack;
    e.hasPos = PositionKnown(u);
    e.x = u.cellX;
    e.y = u.cellY;
    e.ageSec = u.ageSec;
    m_events.push_back(std::move(e));
    if (m_events.size() > 256) m_events.erase(m_events.begin());
}

void UniqueTracker::NoteArea(TrackEvent::Kind kind, const FrameObs& f) {
    GroundFind area;
    area.english = f.areaName + " " + f.areaHash;
    Note(kind, f, area);
}

std::vector<TrackEvent> UniqueTracker::TakeEvents() {
    std::vector<TrackEvent> out;
    out.swap(m_events);
    return out;
}

// The entities of the area just left may stay in the list for some scans under the new area's
// hash: they are skipped until they are gone. Same id at the same address: the same entity.
void UniqueTracker::UpdateLeftovers(const FrameObs& f, bool areaChanged) {
    std::vector<std::pair<uint32_t, uintptr_t>> scan;
    scan.reserve(f.finds.size());
    for (const GroundFind& u : f.finds)
        if (u.address != 0) scan.emplace_back(u.id, u.address);
    if (areaChanged) {
        m_leftovers = m_lastScan;
        m_leftoverUntil = f.nowSec + kLeftoverSec;
    }
    // One may be missing from the first scans and turn up again: absence counts only later.
    if (!m_leftovers.empty() && f.nowSec >= m_leftoverUntil)
        m_leftovers.erase(std::remove_if(m_leftovers.begin(), m_leftovers.end(), [&](const auto& e) {
            return std::find(scan.begin(), scan.end(), e) == scan.end();
        }), m_leftovers.end());
    if (areaChanged)
        for (const GroundFind& u : f.finds)
            if (std::find(m_leftovers.begin(), m_leftovers.end(), std::make_pair(u.id, u.address)) != m_leftovers.end())
                Note(TrackEvent::kLeftover, f, u);
    m_lastScan = std::move(scan);
}

// Picked up, as far as can be told: gone for a while before the last counting frame, and last
// seen beside the player (or never at a known place). Items far away only left the list.
bool UniqueTracker::Taken(const Seen& s) const {
    if (s.taken || s.visit != m_visit) return s.taken;
    if (m_lastRunFrame - s.lastSeen < kTakenSec) return false;
    return !s.hasPos || s.dist < 0.0f || s.dist <= kTakenCells;
}

void UniqueTracker::Remember(Seen& s, const GroundFind& u, double nowSec) {
    s.lastSeen = nowSec;
    s.dist = u.dist;
    s.taken = false;
    s.path = u.path;
    s.stack = (std::max)(1, u.stack);
    s.visit = m_visit;
    if (PositionKnown(u)) {
        s.hasPos = true;
        s.x = u.cellX;
        s.y = u.cellY;
    }
}

UniqueTracker::SeenMap::iterator UniqueTracker::FindEarlier(const std::string& hash, const GroundFind& u, bool anyPlace) {
    auto best = m_seen.end();
    int bestDistance = 2;   // within one cell (the position is rounded)
    for (auto it = m_seen.begin(); it != m_seen.end(); ++it) {
        const Seen& s = it->second;
        if (s.visit >= m_visit || s.taken || s.path.empty() || s.path != u.path || s.stack != (std::max)(1, u.stack)) continue;
        if (it->first.size() <= hash.size() || it->first[hash.size()] != '#' || it->first.compare(0, hash.size(), hash) != 0)
            continue;
        if (anyPlace) return it;
        if (!s.hasPos) {   // counted without a position: it may be this one, if none lies here
            if (best == m_seen.end()) best = it;
            continue;
        }
        const int d = (std::max)(std::abs(s.x - u.cellX), std::abs(s.y - u.cellY));
        if (d < bestDistance) {
            bestDistance = d;
            best = it;
        }
    }
    return best;
}

void UniqueTracker::Claim(const FrameObs& f, const std::string& key, const GroundFind& u, SeenMap::iterator old,
                          TrackEvent::Kind kind) {
    Seen s = old->second;
    m_seen.erase(old);   // it answers for one new id only
    Remember(s, u, f.nowSec);
    m_seen[key] = s;
    m_currentChanged = true;
    Note(kind, f, u);
    Enrich(s.drop, u);
}

void UniqueTracker::CountNew(const FrameObs& f, const std::string& key, const GroundFind& u) {
    Seen s;
    Remember(s, u, f.nowSec);
    m_currentChanged = true;
    if (TakeOwnDrop(u, f.nowSec)) {
        m_seen[key] = s;
        Note(TrackEvent::kOwnDrop, f, u);
        return;
    }
    Drop d;
    d.kind = u.kind;
    d.unix = f.unixNow;
    d.areaId = f.areaName;
    d.name = u.english;
    d.shown = u.uniqueName;
    d.base = u.baseName;
    d.path = u.path;
    d.stack = (std::max)(1, u.stack);
    d.unitChaos = Positive(u.unitChaos);
    if (d.unitChaos > 0.0) d.priceState = kPriceSettled;
    else if (!u.identityDone) d.priceState = kPricePending;
    else d.priceState = u.priceLater ? kPriceLater : kPriceSettled;
    d.serial = m_nextSerial++;
    d.countedAt = f.nowSec;
    d.nearPlayer = u.dist >= 0.0f && u.dist <= kOwnDropCells;
    s.drop = static_cast<int>(m_cur.drops.size());
    m_cur.drops.push_back(d);
    m_seen[key] = s;
    m_newDrops.push_back(d.serial);
    Note(TrackEvent::kCounted, f, u);
}

void UniqueTracker::CountFinds(const FrameObs& f) {
    // The known entities first, so that an earlier item seen again under its own id is never
    // taken for a new one's.
    std::vector<const GroundFind*> fresh;
    for (const GroundFind& u : f.finds) {
        if (!m_leftovers.empty() &&
            std::find(m_leftovers.begin(), m_leftovers.end(), std::make_pair(u.id, u.address)) != m_leftovers.end())
            continue;
        const std::string key = f.areaHash + "#" + std::to_string(u.id);
        const auto it = m_seen.find(key);
        if (it == m_seen.end()) {
            fresh.push_back(&u);
            continue;
        }
        if (!it->second.path.empty() && it->second.path != u.path) {
            Note(TrackEvent::kIdReused, f, u);
            m_seen.erase(it);
            fresh.push_back(&u);
            continue;
        }
        if (it->second.visit != m_visit) Note(TrackEvent::kKnown, f, u);
        const int before = it->second.stack;
        Remember(it->second, u, f.nowSec);
        Enrich(it->second.drop, u);
        if (u.stack > before) {
            Note(TrackEvent::kStackGrew, f, u);
            m_currentChanged = true;
        }
    }

    for (const GroundFind* p : fresh) {
        const GroundFind& u = *p;
        const std::string key = f.areaHash + "#" + std::to_string(u.id);
        if (PositionKnown(u)) {
            m_held.erase(key);
            const auto old = FindEarlier(f.areaHash, u, false);
            if (old != m_seen.end()) Claim(f, key, u, old, TrackEvent::kReturned);
            else CountNew(f, key, u);
            continue;
        }
        const auto old = FindEarlier(f.areaHash, u, true);
        if (old == m_seen.end()) {   // nothing it could be but a new drop
            m_held.erase(key);
            CountNew(f, key, u);
            continue;
        }
        const auto [held, added] = m_held.try_emplace(key);
        if (added) {
            held->second.since = f.nowSec;
            Note(TrackEvent::kHeld, f, u);
        }
        held->second.find = u;
        if (f.nowSec - held->second.since < kHoldNoPosSec) continue;
        m_held.erase(held);
        Claim(f, key, u, old, TrackEvent::kReturnedNoPos);
    }

    // Held and gone before its position came: the earlier item, picked up now.
    for (auto it = m_held.begin(); it != m_held.end();) {
        const uint32_t id = it->second.find.id;
        const bool here = std::any_of(f.finds.begin(), f.finds.end(), [id](const GroundFind& u) { return u.id == id; });
        if (here) {
            ++it;
            continue;
        }
        const GroundFind u = it->second.find;
        const std::string key = it->first;
        it = m_held.erase(it);
        const auto old = FindEarlier(f.areaHash, u, true);
        if (old != m_seen.end()) Claim(f, key, u, old, TrackEvent::kReturnedNoPos);
        else CountNew(f, key, u);
    }
}

// ---------------------------------------------------------------------------------------------
// The player's own drops
// ---------------------------------------------------------------------------------------------

void UniqueTracker::NoteBackpack(const std::unordered_map<std::string, int>& unitsByPath, double nowSec) {
    const bool comparable = m_haveBackpack && m_backpackVisit == m_visit && InRun();
    if (comparable && m_ignoreOwn) {
        for (const auto& [path, before] : m_backpack) {
            const auto now = unitsByPath.find(path);
            const int units = before - (now == unitsByPath.end() ? 0 : now->second);
            if (units > 0) m_left.push_back({ path, units, nowSec });
        }
        for (const auto& [path, units] : unitsByPath) {   // back in the backpack: not dropped
            const auto before = m_backpack.find(path);
            int back = units - (before == m_backpack.end() ? 0 : before->second);
            for (Left& l : m_left) {
                if (back <= 0) break;
                if (l.path != path) continue;
                const int taken = (std::min)(back, l.units);
                l.units -= taken;
                back -= taken;
            }
        }
    } else {
        m_left.clear();
    }
    m_left.erase(std::remove_if(m_left.begin(), m_left.end(), [nowSec](const Left& l) {
        return l.units <= 0 || nowSec - l.at > kOwnDropSec;
    }), m_left.end());
    m_backpack = unitsByPath;
    m_backpackVisit = m_visit;
    m_haveBackpack = true;

    // The backpack is read once a second: the ground may have shown the item first.
    for (size_t i = m_cur.drops.size(); i-- > 0;) {
        const Drop d = m_cur.drops[i];
        if (nowSec - d.countedAt > kOwnDropLateSec) break;
        if (!d.nearPlayer) continue;
        for (Left& l : m_left) {
            if (l.path != d.path || l.units < d.stack) continue;
            l.units -= d.stack;
            TrackEvent e;
            e.kind = TrackEvent::kOwnDropLate;
            e.nowSec = nowSec;
            e.unix = d.unix;
            e.name = d.name.empty() ? d.base : d.name;
            e.stack = d.stack;
            m_events.push_back(std::move(e));
            RemoveDrop(i);
            break;
        }
    }
}

bool UniqueTracker::TakeOwnDrop(const GroundFind& u, double nowSec) {
    if (!m_ignoreOwn || u.dist < 0.0f || u.dist > kOwnDropCells) return false;
    const int stack = (std::max)(1, u.stack);
    for (Left& l : m_left) {
        if (l.path != u.path || l.units < stack || nowSec - l.at > kOwnDropSec) continue;
        l.units -= stack;
        return true;
    }
    return false;
}

void UniqueTracker::RemoveDrop(size_t index) {
    m_cur.drops.erase(m_cur.drops.begin() + static_cast<std::ptrdiff_t>(index));
    const int i = static_cast<int>(index);
    for (auto& kv : m_seen) {
        if (kv.second.drop == i) kv.second.drop = -1;
        else if (kv.second.drop > i) --kv.second.drop;
    }
    m_currentChanged = true;
}

// A later scan may know more of a counted item: its name, its price, its stack.
void UniqueTracker::Enrich(int index, const GroundFind& u) {
    if (index < 0 || index >= static_cast<int>(m_cur.drops.size())) return;
    Drop& d = m_cur.drops[static_cast<size_t>(index)];
    bool changed = false;
    if (!u.english.empty() && d.name != u.english &&
        (d.name.empty() || (!d.IsUnique() && u.identityDone))) {   // the host's name beats a seed
        d.name = u.english;
        changed = true;
    }
    if (d.shown.empty() && !u.uniqueName.empty()) {
        d.shown = u.uniqueName;
        changed = true;
    }
    if (d.base.empty() && !u.baseName.empty()) {
        d.base = u.baseName;
        changed = true;
    }
    if (u.stack > d.stack) {
        d.stack = u.stack;
        changed = true;
    }
    if (!(d.unitChaos > 0.0) && Positive(u.unitChaos) > 0.0) {
        d.unitChaos = u.unitChaos;
        d.priceState = kPriceSettled;
        changed = true;
    }
    if (d.priceState == kPricePending && u.identityDone) {   // its identity has been read now
        d.priceState = (d.unitChaos > 0.0 || !u.priceLater) ? kPriceSettled : kPriceLater;
        changed = true;
    }
    if (changed) m_currentChanged = true;
}

bool UniqueTracker::SetMapMods(const std::string& areaHash, const std::vector<MapMod>& mods) {
    if (!m_hasRun || m_cur.modsRead || mods.empty() || areaHash != m_cur.areaHash) return false;
    m_cur.mods = mods;
    m_cur.modsRead = true;
    m_currentChanged = true;
    return true;
}

void UniqueTracker::EnterArea(const FrameObs& f, bool townLike) {
    const ZoneKind k = ClassifyZone(f.areaName);
    if (townLike) {
        if (m_inRun) m_currentChanged = true;   // just suspended: worth saving
        m_inRun = false;
        NoteArea(TrackEvent::kPause, f);
        return;
    }
    // Back in the same instance; or Abyss depths, the Delirium boss: part of the map.
    if (m_hasRun && (m_cur.areaHash == f.areaHash || k.isPassThrough)) {
        m_inRun = true;
        NoteArea(TrackEvent::kResume, f);
        return;
    }
    FinishCurrent();
    StartRun(f, k.isMap);
    NoteArea(TrackEvent::kNewRun, f);
}

void UniqueTracker::FinishCurrent() {
    if (m_hasRun && m_cur.isMap && (!m_cur.drops.empty() || m_cur.seconds >= kMinHistorySeconds)) {
        m_history.push_back(m_cur);
        if (m_history.size() > kMaxHistory)
            m_history.erase(m_history.begin(), m_history.begin() + static_cast<std::ptrdiff_t>(m_history.size() - kMaxHistory));
        m_historyChanged = true;
    }
    if (m_hasRun) m_currentChanged = true;
    m_hasRun = false;
    m_inRun = false;
    m_cur = MapRun{};
}

void UniqueTracker::StartRun(const FrameObs& f, bool isMap) {
    m_cur = MapRun{};
    m_cur.areaHash = f.areaHash;
    m_cur.areaId = f.areaName;
    m_cur.areaLevel = f.areaLevel;
    m_cur.isMap = isMap;
    m_cur.startUnix = f.unixNow;
    m_cur.endUnix = f.unixNow;
    m_seen.clear();   // the only place the counted items are forgotten
    m_held.clear();
    m_left.clear();
    m_newDrops.clear();
    m_hasRun = true;
    m_inRun = true;
    m_currentChanged = true;
}

void UniqueTracker::ResetContinuity() {
    m_lastNow = -1.0;
}

void UniqueTracker::ResetCurrent() {
    if (!m_hasRun) return;
    m_cur.drops.clear();
    m_cur.seconds = 0.0;
    for (auto& kv : m_seen) kv.second.drop = -1;   // still on the ground: not counted again
    m_newDrops.clear();
    m_currentChanged = true;
}

void UniqueTracker::ClearHistory() {
    if (m_history.empty()) return;
    m_history.clear();
    m_historyChanged = true;
}

std::vector<uint64_t> UniqueTracker::TakeNewDrops() {
    std::vector<uint64_t> out;
    out.swap(m_newDrops);
    return out;
}

const Drop* UniqueTracker::FindDrop(uint64_t serial) const {
    if (serial == 0) return nullptr;
    for (const Drop& d : m_cur.drops)
        if (d.serial == serial) return &d;
    return nullptr;
}

bool UniqueTracker::ConsumeHistoryChanged() {
    const bool changed = m_historyChanged;
    m_historyChanged = false;
    return changed;
}

bool UniqueTracker::ConsumeCurrentChanged() {
    const bool changed = m_currentChanged;
    m_currentChanged = false;
    return changed;
}

// ---------------------------------------------------------------------------------------------
// Files: one record per line, fields separated by tabs, a comment header line.
//   history.txt v2  M endUnix startUnix areaId level seconds        (a map)
//                   D kind unix areaId name shown base path unitChaos priceState stack
//                   X statId value text                             (its drops and mods, after it)
//   current.txt v3  R hash areaId level isMap seconds endUnix startUnix modsRead
//                   D ...   X ...   I key drop path stack hasPos x y taken   (the entities known)
//               v2  K key drop instead of I (its S lines, signatures, are not read any more)
// v1 (UniqueCounter 1.0): M endUnix areaId level seconds; R hash areaId level isMap seconds
// endUnix; D unix areaId name shown base path chaos priceState (a unique, stack 1).
// ---------------------------------------------------------------------------------------------

namespace {

constexpr const char* kHistoryHeader = "# UniqueCounter history v2";
constexpr const char* kCurrentHeader = "# UniqueCounter current v3";

std::string Clean(const std::string& s) {
    std::string out = s;
    for (char& c : out)
        if (c == '\t' || c == '\r' || c == '\n') c = ' ';
    return out;
}

std::vector<std::string> SplitTabs(const std::string& line) {
    std::vector<std::string> parts;
    size_t start = 0;
    for (;;) {
        const size_t tab = line.find('\t', start);
        if (tab == std::string::npos) {
            parts.push_back(line.substr(start));
            return parts;
        }
        parts.push_back(line.substr(start, tab - start));
        start = tab + 1;
    }
}

template <typename T>
bool ParseNum(const std::string& s, T& out) {
    const char* first = s.data();
    const char* last = s.data() + s.size();
    const auto res = std::from_chars(first, last, out);
    return res.ec == std::errc() && res.ptr == last;
}

std::string DoubleText(double v) {
    char buf[64];
    const auto res = std::to_chars(buf, buf + sizeof(buf), v);
    return std::string(buf, res.ptr);
}

std::string SecondsText(double seconds) {
    return std::to_string(static_cast<long long>(std::llround(seconds)));
}

std::string DropLine(const Drop& d) {
    // A drop whose identity is still being read is saved as waiting for a price by name: after
    // a restart its identity may never be read again.
    const int state = d.priceState == kPriceSettled ? kPriceSettled : kPriceLater;
    return std::string("D\t") + std::to_string(d.kind) + '\t' + std::to_string(d.unix) + '\t' + Clean(d.areaId) +
           '\t' + Clean(d.name) + '\t' + Clean(d.shown) + '\t' + Clean(d.base) + '\t' + Clean(d.path) + '\t' +
           DoubleText(d.unitChaos) + '\t' + std::to_string(state) + '\t' + std::to_string(d.stack) + '\n';
}

std::string ModLines(const std::vector<MapMod>& mods) {
    std::string out;
    for (const MapMod& m : mods)
        out += "X\t" + Clean(m.statId) + '\t' + std::to_string(m.value) + '\t' + Clean(m.text) + '\n';
    return out;
}

// v2: D kind unix areaId name shown base path unitChaos priceState stack (11 fields)
// v1: D unix areaId name shown base path chaos priceState (9 fields)
bool ParseDrop(const std::vector<std::string>& p, Drop& d) {
    if (p.empty() || p[0] != "D") return false;
    double chaos = 0.0;
    int state = kPriceSettled;
    if (p.size() == 11) {
        int kind = kKindUnique, stack = 1;
        if (!ParseNum(p[1], kind) || !ParseNum(p[2], d.unix) || !ParseNum(p[8], chaos) || !ParseNum(p[9], state) ||
            !ParseNum(p[10], stack))
            return false;
        d.kind = kind == kKindStackable ? kKindStackable : kKindUnique;
        d.areaId = p[3];
        d.name = p[4];
        d.shown = p[5];
        d.base = p[6];
        d.path = p[7];
        d.stack = (std::max)(1, stack);
    } else if (p.size() == 9) {
        if (!ParseNum(p[1], d.unix) || !ParseNum(p[7], chaos) || !ParseNum(p[8], state)) return false;
        d.kind = kKindUnique;
        d.areaId = p[2];
        d.name = p[3];
        d.shown = p[4];
        d.base = p[5];
        d.path = p[6];
        d.stack = 1;
    } else {
        return false;
    }
    d.unitChaos = Positive(chaos);
    d.priceState = (state == kPriceSettled || d.unitChaos > 0.0) ? kPriceSettled : kPriceLater;
    d.serial = 0;
    return true;
}

bool ParseMod(const std::vector<std::string>& p, MapMod& m) {
    if (p.size() != 4 || p[0] != "X") return false;
    if (!ParseNum(p[2], m.value)) return false;
    m.statId = p[1];
    m.text = p[3];
    return true;
}

bool ParseSeconds(const std::string& s, double& out) {
    long long seconds = 0;
    if (!ParseNum(s, seconds) || seconds < 0) return false;
    out = static_cast<double>(seconds);
    return true;
}

// Write to a temporary file, then replace the target: a crash never leaves half a file.
bool WriteFileAtomic(const std::filesystem::path& file, const std::string& text) {
    std::error_code ec;
    if (file.has_parent_path()) std::filesystem::create_directories(file.parent_path(), ec);
    std::filesystem::path tmp = file;
    tmp += L".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) return false;
        out << text;
        out.flush();
        if (!out) return false;
    }
    std::filesystem::rename(tmp, file, ec);
    if (ec) {
        std::filesystem::remove(tmp, ec);
        return false;
    }
    return true;
}

// The records of a file (comments and blank lines skipped) and its first comment line.
bool ReadLines(const std::filesystem::path& file, std::vector<std::string>& lines, std::string* header = nullptr) {
    std::ifstream in(file, std::ios::binary);
    if (!in.is_open()) return false;
    std::string line;
    bool first = true;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (first && header && !line.empty() && line[0] == '#') *header = line;
        first = false;
        if (line.empty() || line[0] == '#') continue;
        lines.push_back(line);
    }
    return true;
}

bool IsV1Header(const std::string& header) {
    return header.size() >= 3 && header.compare(header.size() - 3, 3, " v1") == 0;
}

// Once, before the first v2 write over a v1 file: keep the old file as "<file>.bak".
void BackUpV1(const std::filesystem::path& file, bool& v1) {
    if (!v1) return;
    v1 = false;
    std::error_code ec;
    std::filesystem::path bak = file;
    bak += L".bak";
    if (std::filesystem::exists(file, ec) && !std::filesystem::exists(bak, ec))
        std::filesystem::copy_file(file, bak, ec);
}

} // namespace

bool UniqueTracker::SaveHistory(const std::filesystem::path& file) {
    BackUpV1(file, m_historyFileV1);
    std::string text = std::string(kHistoryHeader) + "\n";
    for (const MapRun& run : m_history) {
        text += std::string("M\t") + std::to_string(run.endUnix) + '\t' + std::to_string(run.startUnix) + '\t' +
                Clean(run.areaId) + '\t' + std::to_string(run.areaLevel) + '\t' + SecondsText(run.seconds) + '\n';
        for (const Drop& d : run.drops) text += DropLine(d);
        text += ModLines(run.mods);
    }
    return WriteFileAtomic(file, text);
}

bool UniqueTracker::LoadHistory(const std::filesystem::path& file) {
    std::vector<std::string> lines;
    std::string header;
    if (!ReadLines(file, lines, &header)) return false;
    m_historyFileV1 = IsV1Header(header);
    std::vector<MapRun> history;
    bool inRun = false;   // the last M line was valid: its D / X lines follow
    for (const std::string& line : lines) {
        const std::vector<std::string> p = SplitTabs(line);
        if (p[0] == "M") {
            inRun = false;
            MapRun run;
            if (p.size() == 6) {   // M endUnix startUnix areaId level seconds
                if (!ParseNum(p[1], run.endUnix) || !ParseNum(p[2], run.startUnix) || !ParseNum(p[4], run.areaLevel) ||
                    !ParseSeconds(p[5], run.seconds))
                    continue;
                run.areaId = p[3];
            } else if (p.size() == 5) {   // v1: M endUnix areaId level seconds
                if (!ParseNum(p[1], run.endUnix) || !ParseNum(p[3], run.areaLevel) || !ParseSeconds(p[4], run.seconds))
                    continue;
                run.areaId = p[2];
                run.startUnix = run.endUnix - static_cast<int64_t>(run.seconds);
            } else {
                continue;
            }
            run.isMap = true;
            history.push_back(std::move(run));
            inRun = true;
        } else if (p[0] == "D" && inRun) {
            Drop d;
            if (ParseDrop(p, d)) history.back().drops.push_back(std::move(d));
        } else if (p[0] == "X" && inRun) {
            MapMod m;
            if (ParseMod(p, m)) {
                history.back().mods.push_back(std::move(m));
                history.back().modsRead = true;
            }
        }
    }
    if (history.size() > kMaxHistory)
        history.erase(history.begin(), history.begin() + static_cast<std::ptrdiff_t>(history.size() - kMaxHistory));
    m_history = std::move(history);
    return true;
}

bool UniqueTracker::SaveCurrent(const std::filesystem::path& file) {
    BackUpV1(file, m_currentFileV1);
    std::string text = std::string(kCurrentHeader) + "\n";
    if (m_hasRun) {
        text += std::string("R\t") + Clean(m_cur.areaHash) + '\t' + Clean(m_cur.areaId) + '\t' +
                std::to_string(m_cur.areaLevel) + '\t' + (m_cur.isMap ? "1" : "0") + '\t' + SecondsText(m_cur.seconds) +
                '\t' + std::to_string(m_cur.endUnix) + '\t' + std::to_string(m_cur.startUnix) + '\t' +
                (m_cur.modsRead ? "1" : "0") + '\n';
        for (const Drop& d : m_cur.drops) text += DropLine(d);
        text += ModLines(m_cur.mods);
        for (const auto& [key, s] : m_seen)
            text += "I\t" + Clean(key) + '\t' + std::to_string(s.drop) + '\t' + Clean(s.path) + '\t' + std::to_string(s.stack) +
                    '\t' + (s.hasPos ? "1" : "0") + '\t' + std::to_string(s.x) + '\t' + std::to_string(s.y) + '\t' + (Taken(s) ? "1" : "0") + '\n';
    }
    return WriteFileAtomic(file, text);
}

bool UniqueTracker::LoadCurrent(const std::filesystem::path& file) {
    std::vector<std::string> lines;
    std::string header;
    if (!ReadLines(file, lines, &header)) return false;
    m_currentFileV1 = IsV1Header(header);
    MapRun run;
    bool haveRun = false;
    SeenMap seen;
    for (const std::string& line : lines) {
        const std::vector<std::string> p = SplitTabs(line);
        if (p[0] == "R") {
            // v2: R hash areaId level isMap seconds endUnix startUnix modsRead; v1: the first 7
            if (haveRun || (p.size() != 9 && p.size() != 7)) continue;
            if (p[1].empty() || !ParseNum(p[3], run.areaLevel) || (p[4] != "0" && p[4] != "1") ||
                !ParseSeconds(p[5], run.seconds) || !ParseNum(p[6], run.endUnix))
                continue;
            if (p.size() == 9) {
                if (!ParseNum(p[7], run.startUnix) || (p[8] != "0" && p[8] != "1")) continue;
                run.modsRead = p[8] == "1";
            } else {
                run.startUnix = run.endUnix - static_cast<int64_t>(run.seconds);
            }
            run.areaHash = p[1];
            run.areaId = p[2];
            run.isMap = p[4] == "1";
            haveRun = true;
        } else if (!haveRun) {
            continue;
        } else if (p[0] == "D") {
            Drop d;
            if (ParseDrop(p, d)) run.drops.push_back(std::move(d));
        } else if (p[0] == "X") {
            MapMod m;
            if (ParseMod(p, m)) run.mods.push_back(std::move(m));
        } else if (p[0] == "I" && p.size() == 9 && !p[1].empty()) {
            Seen s;
            if (!ParseNum(p[2], s.drop) || !ParseNum(p[4], s.stack) || !ParseNum(p[6], s.x) || !ParseNum(p[7], s.y)) continue;
            s.path = p[3];
            s.hasPos = p[5] == "1";
            s.taken = p[8] == "1";
            seen[p[1]] = s;
        } else if (p[0] == "K" && p.size() == 3 && !p[1].empty()) {
            Seen s;
            if (ParseNum(p[2], s.drop)) seen[p[1]] = s;
        }
    }
    if (!haveRun) return true;   // a file without a run: nothing to restore
    if (!run.mods.empty()) run.modsRead = true;
    const int drops = static_cast<int>(run.drops.size());
    for (auto& kv : seen)   // visit 0: an earlier one than any of this session
        if (kv.second.drop < -1 || kv.second.drop >= drops) kv.second.drop = -1;
    m_cur = std::move(run);
    m_seen = std::move(seen);
    m_held.clear();
    m_newDrops.clear();
    m_hasRun = true;
    m_inRun = false;      // suspended until the next area tells where we are
    m_areaHash.clear();   // so the next in-game frame enters its area
    ResetContinuity();
    return true;
}

} // namespace UniqueCounter
