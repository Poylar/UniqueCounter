// tests/UniqueCounterTests.cpp - self-test of UniqueCounter's logic (no game, no SDK):
// src/ItemResolver.h, src/UniqueTracker, src/Tiers.h, src/Stats.h, src/Currency.h.
//
//   (vcvars64) cl /nologo /std:c++20 /EHsc /W4 /permissive- /utf-8 /I Plugins\UniqueCounter\src
//              tests\UniqueCounterTests.cpp Plugins\UniqueCounter\src\UniqueTracker.cpp /Fe:UniqueCounterTests.exe
//   UniqueCounterTests.exe   -> exit code 0 when every check passes
#include "Currency.h"
#include "ItemResolver.h"
#include "Stats.h"
#include "Tiers.h"
#include "UniqueTracker.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

using namespace UniqueCounter;

static int g_failed = 0;
static int g_checks = 0;

#define CHECK(cond)                                                                   \
    do {                                                                              \
        ++g_checks;                                                                   \
        if (!(cond)) {                                                                \
            ++g_failed;                                                               \
            std::printf("  FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond);           \
        }                                                                             \
    } while (0)

#define CHECK_EQ(a, b)                                                                \
    do {                                                                              \
        ++g_checks;                                                                   \
        const auto va_ = (a);                                                         \
        const auto vb_ = (b);                                                         \
        if (!(va_ == vb_)) {                                                          \
            ++g_failed;                                                               \
            std::printf("  FAILED %s:%d: %s == %s (%lld vs %lld)\n", __FILE__, __LINE__, \
                        #a, #b, (long long)va_, (long long)vb_);                      \
        }                                                                             \
    } while (0)

#define CHECK_NEAR(a, b)                                                              \
    do {                                                                              \
        ++g_checks;                                                                   \
        const double va_ = (a);                                                       \
        const double vb_ = (b);                                                       \
        if (!(std::fabs(va_ - vb_) < 1e-6)) {                                         \
            ++g_failed;                                                               \
            std::printf("  FAILED %s:%d: %s ~ %s (%f vs %f)\n", __FILE__, __LINE__,   \
                        #a, #b, va_, vb_);                                            \
        }                                                                             \
    } while (0)

static const char* const kRing = "Metadata/Items/Rings/Ring1";
static const char* const kDivinePath = "Metadata/Items/Currency/CurrencyModValues";
static const char* const kChaosPath = "Metadata/Items/Currency/CurrencyRerollRare";
static const char* const kTransmutePath = "Metadata/Items/Currency/CurrencyUpgradeToMagic";

static std::string ReadFile(const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

static void WriteFile(const std::filesystem::path& p, const std::string& text) {
    std::error_code ec;
    std::filesystem::create_directories(p.parent_path(), ec);
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out << text;
}

// =============================================================================================
// ItemResolver
// =============================================================================================

// A fake ground: what a read of each item gives now, and how often it was read.
struct FakeGround {
    std::unordered_map<uint32_t, ItemRead> reads;
    std::unordered_map<uint32_t, IdentityRead> identities;
    std::unordered_map<uint32_t, int> readCount, identityCount;
    ItemResolver resolver;
    std::vector<GroundFind> finds;
    uint64_t area = 1;
    uint64_t revision = 1;

    void Scan(const std::vector<GroundItem>& items, double now) {
        resolver.Update(
            area, revision, items, now,
            [&](const GroundItem& g) {
                ++readCount[g.id];
                return reads[g.id];
            },
            [&](const GroundItem& g, const GroundFind&) {
                ++identityCount[g.id];
                return identities[g.id];
            },
            finds);
    }
    const GroundFind* Find(uint32_t id) const {
        for (const GroundFind& f : finds)
            if (f.id == id) return &f;
        return nullptr;
    }
};

static GroundItem G(uint32_t id, float distSq = 1.0f, uintptr_t address = 0, float x = 10.0f, float y = 20.0f,
                    bool hasPos = true) {
    GroundItem g;
    g.id = id;
    g.address = address ? address : 0x1000 + id;
    g.hasPos = hasPos;
    g.posX = x;
    g.posY = y;
    g.distSq = distSq;
    return g;
}

static GroundItem NoPos(uint32_t id, float distSq = 1.0f) { return G(id, distSq, 0, 0.0f, 0.0f, false); }

static ItemRead Rarity(int rarity, const char* path = kRing) {
    ItemRead r;
    r.outcome = ItemRead::kRarity;
    r.rarity = rarity;
    r.path = path;
    if (rarity == kRarityUnique) r.baseName = "Ring";
    return r;
}

static ItemRead NoMods(const char* path = "", int stack = 1) {
    ItemRead r;
    r.outcome = ItemRead::kNoMods;
    r.path = path;
    r.baseName = "Thing";
    r.stack = stack;
    return r;
}

static IdentityRead Identity(const char* english, double chaos, bool priceLater = false) {
    IdentityRead r;
    r.done = true;
    r.english = english;
    r.chaos = chaos;
    r.priceLater = priceLater;
    return r;
}

static void TestResolverRetryDelay() {
    CHECK_NEAR(ItemResolver::RetryDelay(1), 0.0);
    CHECK_NEAR(ItemResolver::RetryDelay(2), 0.05);
    CHECK_NEAR(ItemResolver::RetryDelay(3), 0.1);
    CHECK_NEAR(ItemResolver::RetryDelay(6), 0.8);
    CHECK_NEAR(ItemResolver::RetryDelay(7), 1.0);
    CHECK_NEAR(ItemResolver::RetryDelay(30), 1.0);
}

static void TestResolverPendingNeverSettles() {
    FakeGround w;   // item 1: unreadable (no entry: kUnreadable)
    w.Scan({ G(1) }, 0.0);
    CHECK_EQ(w.readCount[1], 1);
    CHECK_EQ(w.resolver.Stats().pending, 1);
    w.Scan({ G(1) }, 0.1);   // the next scan reads again
    CHECK_EQ(w.readCount[1], 2);
    w.Scan({ G(1) }, 0.13);   // then a 50 ms pause (due at 0.15)
    CHECK_EQ(w.readCount[1], 2);
    w.Scan({ G(1) }, 0.3);
    CHECK_EQ(w.readCount[1], 3);
    double t = 0.3;
    for (int i = 0; i < 100; ++i) w.Scan({ G(1) }, t += 0.5);
    CHECK_EQ(w.resolver.Stats().pending, 1);
    CHECK_EQ(w.resolver.Stats().resolved, 0);
    CHECK(w.finds.empty());
    // Once readable as a unique it is one, with its identity asked in the same scan.
    w.reads[1] = Rarity(kRarityUnique);
    w.identities[1] = Identity("Andvarius", 12.0);
    w.Scan({ G(1) }, t += 2.0);
    CHECK_EQ(w.finds.size(), 1u);
    CHECK_EQ(w.resolver.Stats().uniques, 1);
    CHECK_EQ(w.identityCount[1], 1);
    if (!w.finds.empty()) {
        const GroundFind& f = w.finds[0];
        CHECK_EQ(f.kind, static_cast<int>(kKindUnique));
        CHECK(f.english == "Andvarius");
        CHECK_NEAR(f.unitChaos, 12.0);
        CHECK(f.identityDone);
        CHECK(f.path == kRing);
        CHECK(f.hasPos);
        CHECK_EQ(f.cellX, 10);
        CHECK_EQ(f.cellY, 20);
        CHECK_EQ(f.stack, 1);
    }
    const int reads = w.readCount[1];
    w.Scan({ G(1) }, t += 2.0);
    CHECK_EQ(w.readCount[1], reads);
    CHECK_EQ(w.identityCount[1], 1);
}

static void TestResolverNoModsAndRarity() {
    FakeGround w;
    w.reads[2] = NoMods();     // no path yet: not readable, never settled
    w.reads[3] = Rarity(2);    // a rare: settled at once
    w.Scan({ G(2), G(3) }, 0.0);
    CHECK_EQ(w.resolver.Stats().pending, 1);
    CHECK_EQ(w.resolver.Stats().resolved, 1);
    double t = 0.0;
    for (int i = 0; i < 30; ++i) w.Scan({ G(2), G(3) }, t += 0.5);
    CHECK_EQ(w.resolver.Stats().pending, 1);
    CHECK_EQ(w.readCount[3], 1);
    CHECK(w.finds.empty());
    // A path that arrives later: it settles then.
    w.reads[2] = NoMods(kTransmutePath);
    w.Scan({ G(2), G(3) }, t += 2.0);
    CHECK_EQ(w.resolver.Stats().pending, 0);
    CHECK_EQ(w.resolver.Stats().stackables, 1);

    // A stack that does not read is not taken as 1 at once: a few reads first.
    FakeGround st;
    ItemRead noStack = NoMods(kChaosPath, 1);
    noStack.stackKnown = false;
    st.reads[6] = noStack;
    st.Scan({ G(6) }, 0.0);
    CHECK_EQ(st.resolver.Stats().pending, 1);
    ItemRead three = NoMods(kChaosPath, 3);
    st.reads[6] = three;
    st.Scan({ G(6) }, 0.1);   // the stack reads now
    CHECK_EQ(st.resolver.Stats().pending, 0);
    if (const GroundFind* f = st.Find(6)) CHECK_EQ(f->stack, 3);
    FakeGround never;
    never.reads[6] = noStack;
    double tn = 0.0;
    for (int i = 0; i < ItemResolver::kStackTries + 1; ++i) never.Scan({ G(6) }, tn += 2.0);
    CHECK_EQ(never.resolver.Stats().pending, 0);   // taken as 1 in the end
    if (const GroundFind* f = never.Find(6)) CHECK_EQ(f->stack, 1);

    // No Mods with a path (a rune): a stackable once confirmed.
    FakeGround r;
    r.reads[4] = NoMods("Metadata/Items/SoulCores/Rune1", 2);
    r.identities[4] = Identity("Desert Rune", 1.5);
    r.Scan({ G(4) }, 0.0);
    CHECK(r.finds.empty());
    r.Scan({ G(4) }, 0.3);
    CHECK_EQ(r.finds.size(), 1u);
    if (!r.finds.empty()) {
        CHECK_EQ(r.finds[0].kind, static_cast<int>(kKindStackable));
        CHECK(r.finds[0].english == "Desert Rune");
        CHECK_EQ(r.finds[0].stack, 2);
    }

    // An unreadable read never settles an item that later reads as unique.
    FakeGround u;
    u.reads[5] = NoMods(kRing);
    u.Scan({ G(5) }, 0.0);
    u.reads[5] = Rarity(kRarityUnique);
    u.Scan({ G(5) }, 0.3);
    CHECK_EQ(u.finds.size(), 1u);
    if (!u.finds.empty()) CHECK_EQ(u.finds[0].kind, static_cast<int>(kKindUnique));
}

static void TestResolverCurrency() {
    FakeGround w;
    // A currency path is a stackable at once, also with a Mods component.
    ItemRead withMods = Rarity(0, kDivinePath);
    withMods.stack = 1;
    w.reads[1] = withMods;
    ItemRead divine2 = NoMods(kDivinePath, 3);
    w.reads[2] = divine2;
    w.Scan({ G(1, 1.0f), G(2, 2.0f, 0, 11.0f, 20.0f) }, 0.0);   // not answered yet (done = false)
    CHECK_EQ(w.finds.size(), 2u);
    CHECK_EQ(w.resolver.Stats().stackables, 2);
    if (w.finds.size() == 2) {
        CHECK(w.finds[0].english == "Divine Orb");   // the seed names it before the host
        CHECK(!w.finds[0].identityDone);
        CHECK(!w.finds[0].nameFromHost);
        CHECK_EQ(w.finds[1].stack, 3);
    }
    CHECK_EQ(w.identityCount[1] + w.identityCount[2], 1);   // one request for the path
    w.identities[1] = Identity("Divine Orb", 200.0);
    w.identities[2] = Identity("Divine Orb", 200.0);
    const uint64_t answersBefore = w.resolver.PathAnswers();
    w.Scan({ G(1, 1.0f), G(2, 2.0f, 0, 11.0f, 20.0f) }, 0.1);
    CHECK_EQ(w.identityCount[1] + w.identityCount[2], 2);
    CHECK_EQ(w.resolver.PathAnswers(), answersBefore + 1);
    for (const GroundFind& f : w.finds) {
        CHECK(f.identityDone);
        CHECK(f.nameFromHost);
        CHECK_NEAR(f.unitChaos, 200.0);
    }
    w.Scan({ G(1, 1.0f), G(2, 2.0f, 0, 11.0f, 20.0f) }, 5.0);
    CHECK_EQ(w.identityCount[1] + w.identityCount[2], 2);   // answered: no more requests
    // A third Divine Orb gets its name and price from the path at once.
    w.reads[3] = NoMods(kDivinePath);
    w.Scan({ G(1), G(2, 2.0f, 0, 11.0f, 20.0f), G(3, 3.0f, 0, 12.0f, 20.0f) }, 5.1);
    CHECK_EQ(w.identityCount[3], 0);
    if (const GroundFind* f = w.Find(3)) {
        CHECK(f->identityDone);
        CHECK_NEAR(f->unitChaos, 200.0);
    } else {
        CHECK(false);
    }
    // A new price revision asks the path again.
    w.revision = 2;
    w.identities[1] = Identity("Divine Orb", 210.0);
    w.Scan({ G(1), G(2, 2.0f, 0, 11.0f, 20.0f), G(3, 3.0f, 0, 12.0f, 20.0f) }, 5.2);
    CHECK_EQ(w.identityCount[1] + w.identityCount[2] + w.identityCount[3], 3);
    if (const GroundFind* f = w.Find(3)) CHECK_NEAR(f->unitChaos, 210.0);

    // An unknown currency path: no name until the host answers.
    FakeGround u;
    u.reads[7] = NoMods(kTransmutePath);
    u.Scan({ G(7) }, 0.0);
    if (const GroundFind* f = u.Find(7)) CHECK(f->english.empty());
    u.identities[7] = Identity("Orb of Transmutation", 0.1);
    u.Scan({ G(7) }, 0.1);
    if (const GroundFind* f = u.Find(7)) CHECK(f->english == "Orb of Transmutation");
    const auto it = u.resolver.Paths().find(kTransmutePath);
    CHECK(it != u.resolver.Paths().end() && it->second.fromHost);

    // The host's name wins over the seed.
    FakeGround h;
    h.reads[8] = NoMods(kChaosPath);
    h.identities[8] = Identity("Chaos Orb (host)", 1.0);
    h.Scan({ G(8) }, 0.0);
    if (const GroundFind* f = h.Find(8)) CHECK(f->english == "Chaos Orb (host)");
    const auto c = h.resolver.Paths().find(kChaosPath);
    CHECK(c != h.resolver.Paths().end() && c->second.seed == "Chaos Orb" && c->second.fromHost);

    // A name from an earlier session shows at once; the host is still asked for the price.
    FakeGround k;
    k.resolver.SetKnownName(kTransmutePath, "Orb of Transmutation");
    k.reads[9] = NoMods(kTransmutePath);
    k.Scan({ G(9) }, 0.0);
    if (const GroundFind* f = k.Find(9)) {
        CHECK(f->english == "Orb of Transmutation");
        CHECK(!f->identityDone);
    }
    CHECK_EQ(k.identityCount[9], 1);
}

static void TestResolverReportsAtOnce() {
    // With or without a position, a find is reported by the scan that reads it.
    FakeGround w;
    w.reads[1] = Rarity(kRarityUnique);
    w.reads[2] = NoMods(kDivinePath);
    w.Scan({ NoPos(1), NoPos(2) }, 0.0);
    CHECK_EQ(w.finds.size(), 2u);
    CHECK_EQ(w.resolver.Stats().noPos, 2);
    if (const GroundFind* f = w.Find(1)) {
        CHECK(!f->hasPos);
        CHECK(f->dist < 0.0f);
        CHECK_NEAR(f->ageSec, 0.0);
    }
    w.Scan({ G(1, 25.0f, 0, 33.0f, 44.0f), NoPos(2) }, 0.5);
    if (const GroundFind* f = w.Find(1)) {
        CHECK(f->hasPos);
        CHECK_EQ(f->cellX, 33);
        CHECK_NEAR(f->dist, 5.0);
        CHECK_NEAR(f->ageSec, 0.5);
        CHECK_EQ(f->address, static_cast<uintptr_t>(0x1001));
    }
    // Gone: not reported again; an item gone before it could be read is counted as lost.
    w.Scan({ NoPos(3) }, 0.6);
    CHECK(w.finds.empty());
    CHECK_EQ(w.resolver.LostUnread(), 0);
    w.Scan({}, 0.7);
    CHECK_EQ(w.resolver.LostUnread(), 1);
}

static void TestResolverAddressAndArea() {
    FakeGround w;
    w.reads[7] = Rarity(1);
    w.Scan({ G(7, 1.0f, 0xA000) }, 0.0);
    CHECK_EQ(w.resolver.Stats().resolved, 1);
    w.reads[7] = Rarity(kRarityUnique);
    w.Scan({ G(7, 1.0f, 0xB000) }, 0.1);   // another entity under this id: read again
    CHECK_EQ(w.readCount[7], 2);
    CHECK_EQ(w.finds.size(), 1u);
    w.area = 2;                            // a new area forgets everything
    w.Scan({ G(7, 1.0f, 0xB000) }, 0.2);
    CHECK_EQ(w.readCount[7], 3);
    w.Scan({ G(7, 1.0f, 0xB000), G(8) }, 0.3);
    CHECK_EQ(w.resolver.CacheSize(), 2u);
    w.Scan({ G(8) }, 0.4);
    CHECK_EQ(w.resolver.CacheSize(), 1u);
}

static void TestResolverBudgets() {
    FakeGround w;
    std::vector<GroundItem> items;
    for (uint32_t i = 1; i <= 300; ++i) items.push_back(G(i, static_cast<float>(301 - i)));   // item 300 nearest
    w.Scan(items, 0.0);
    CHECK_EQ(w.resolver.Stats().reads, ItemResolver::kReadsPerScan);
    CHECK_EQ(w.readCount[300], 1);
    CHECK_EQ(w.readCount[1], 0);
    w.Scan(items, 0.1);   // the rest a scan later
    CHECK_EQ(w.readCount[1], 1);
    FakeGround u;
    std::vector<GroundItem> uniques;
    for (uint32_t i = 1; i <= 20; ++i) {
        u.reads[i] = Rarity(kRarityUnique);
        u.identities[i] = Identity("X", 1.0);
        uniques.push_back(G(i, static_cast<float>(i), 0, static_cast<float>(i), 5.0f));
    }
    u.Scan(uniques, 0.0);
    CHECK_EQ(u.resolver.Stats().identityReads, ItemResolver::kIdentityPerScan);
    CHECK_EQ(u.finds.size(), 20u);
    u.Scan(uniques, 0.1);
    u.Scan(uniques, 0.2);
    int done = 0;
    for (const GroundFind& f : u.finds) done += f.identityDone ? 1 : 0;
    CHECK_EQ(done, 20);
}

static void TestResolverIdentityRetries() {
    FakeGround w;
    w.reads[1] = Rarity(kRarityUnique);
    w.reads[2] = Rarity(kRarityUnique);
    w.Scan({ G(1), G(2, 1.0f, 0, 11.0f, 20.0f) }, 0.0);
    CHECK_EQ(w.finds.size(), 2u);
    w.Scan({ G(1), G(2, 1.0f, 0, 11.0f, 20.0f) }, 0.1);
    w.identities[1] = Identity("Headhunter", 900.0);
    double t = 0.1;
    for (int i = 0; i < 40; ++i) w.Scan({ G(1), G(2, 1.0f, 0, 11.0f, 20.0f) }, t += 1.1);
    CHECK_EQ(w.identityCount[1], 3);
    CHECK_EQ(w.identityCount[2], ItemResolver::kIdentityMaxTries);
    for (const GroundFind& f : w.finds) {
        CHECK(f.identityDone);
        if (f.id == 1) {
            CHECK(f.english == "Headhunter");
            CHECK(!f.priceLater);
        } else {
            CHECK(f.english.empty());
            CHECK(f.priceLater);
        }
    }
    FakeGround v;
    v.reads[3] = Rarity(kRarityUnique);
    v.identities[3] = Identity("Andvarius", 0.0, true);
    v.Scan({ G(3) }, 0.0);
    if (!v.finds.empty()) CHECK(v.finds[0].priceLater);
}

// =============================================================================================
// UniqueTracker
// =============================================================================================

// A small driver: one in-game area at a time, a scan every 0.1 s.
struct Sim {
    UniqueTracker t;
    uint64_t counter = 1;
    std::string hash = "h-map1";
    std::string name = "MapAcademy";
    bool town = false, hideout = false;
    double now = 100.0;
    int64_t unix = 1700000000;

    Sim() { Settle(); }

    FrameObs Make(std::vector<GroundFind> finds) const {
        FrameObs f;
        f.inGame = true;
        f.isTown = town;
        f.isHideout = hideout;
        f.areaChangeCounter = counter;
        f.areaHash = hash;
        f.areaName = name;
        f.areaLevel = 79;
        f.nowSec = now;
        f.unixNow = unix;
        f.finds = std::move(finds);
        return f;
    }
    void Frame(std::vector<GroundFind> finds = {}, double dt = 0.1) {
        now += dt;
        unix += 1;
        t.OnFrame(Make(std::move(finds)));
    }
    void Settle() {
        for (int i = 0; i < UniqueTracker::kSettleFrames; ++i) Frame();
    }
    void Stay(double seconds, const std::vector<GroundFind>& finds = {}) {
        for (double s = 0.0; s < seconds; s += 0.5) Frame(finds, 0.5);
    }
    void Go(const char* areaName, const char* areaHash, bool isTown = false, bool isHideout = false) {
        ++counter;
        name = areaName;
        hash = areaHash;
        town = isTown;
        hideout = isHideout;
        Settle();
    }
    size_t Drops() const { return t.Current().drops.size(); }
};

static GroundFind U(uint32_t id, int cx = 10, int cy = 20, const char* english = "", double chaos = 0.0,
                    const char* path = kRing) {
    GroundFind u;
    u.id = id;
    u.kind = kKindUnique;
    u.hasPos = true;
    u.cellX = cx;
    u.cellY = cy;
    u.path = path;
    u.baseName = "Ring";
    u.english = english;
    u.unitChaos = chaos;
    u.identityDone = english[0] != 0;
    return u;
}

static GroundFind C(uint32_t id, int cx, int cy, const char* english, int stack, double chaos, const char* path) {
    GroundFind u;
    u.id = id;
    u.kind = kKindStackable;
    u.hasPos = true;
    u.cellX = cx;
    u.cellY = cy;
    u.path = path;
    u.baseName = english;
    u.english = english;
    u.stack = stack;
    u.unitChaos = chaos;
    u.identityDone = chaos > 0.0;
    return u;
}

static GroundFind WithoutPos(GroundFind u) {
    u.hasPos = false;
    u.cellX = 0;
    u.cellY = 0;
    return u;
}

static void TestFirstSightingCounts() {
    Sim s;
    CHECK(s.t.InRun());
    s.Frame({ U(1) });
    CHECK_EQ(s.Drops(), 1u);
    s.Frame({ U(1) });
    s.Frame({});
    s.Frame({ U(1) });
    CHECK_EQ(s.Drops(), 1u);
    s.Frame({ U(1), U(2, 11, 20) });
    CHECK_EQ(s.Drops(), 2u);
    const std::vector<uint64_t> fresh = s.t.TakeNewDrops();
    CHECK_EQ(fresh.size(), 2u);
    CHECK(s.t.TakeNewDrops().empty());
    if (fresh.size() == 2) {
        const Drop* d = s.t.FindDrop(fresh[1]);
        CHECK(d != nullptr);
        if (d) CHECK(d->areaId == "MapAcademy");
    }
    CHECK(s.t.FindDrop(0) == nullptr);
    CHECK_EQ(s.t.Current().startUnix, 1700000003LL);
}

static void TestUniquesAndCurrency() {
    Sim s;
    s.Frame({ U(1, 10, 20, "Headhunter", 900.0), C(2, 12, 20, "Chaos Orb", 3, 2.0, kChaosPath),
              C(3, 13, 20, "Divine Orb", 1, 200.0, kDivinePath) });
    const MapRun& run = s.t.Current();
    CHECK_EQ(run.drops.size(), 3u);
    CHECK_EQ(run.Uniques(), 1);
    CHECK_EQ(run.Count("Chaos Orb"), 3);
    CHECK_EQ(run.Count("chaos orb"), 3);
    CHECK_EQ(run.Count("Divine Orb"), 1);
    CHECK_EQ(run.Count("Exalted Orb"), 0);
    CHECK_NEAR(run.Value(), 900.0 + 6.0 + 200.0);
    CHECK_NEAR(run.UniqueValue(), 900.0);
    // A later sighting with a bigger stack keeps the bigger one.
    s.Frame({ C(2, 12, 20, "Chaos Orb", 4, 2.0, kChaosPath) });
    CHECK_EQ(s.t.Current().Count("Chaos Orb"), 4);
    // Stackable seeded name replaced by the host's once its identity is read.
    GroundFind seeded = C(5, 30, 30, "Divine Orb", 1, 0.0, kDivinePath);
    s.Frame({ seeded });
    GroundFind host = seeded;
    host.english = "Divine Orb (host)";
    host.identityDone = true;
    host.unitChaos = 190.0;
    s.Frame({ host });
    if (s.Drops() == 4) {
        CHECK(s.t.Current().drops[3].name == "Divine Orb (host)");
        CHECK_NEAR(s.t.Current().drops[3].unitChaos, 190.0);
    }
}

static GroundFind Div(uint32_t id, int cx, int cy, int stack = 1) {
    return C(id, cx, cy, "Divine Orb", stack, 200.0, kDivinePath);
}
static int Divines(const Sim& s) { return s.t.Current().Count("Divine Orb"); }

// The bug of 1.1: a second item in a cell the first one lay in (or flew through) was taken for
// the first one again.
static void TestPileSizes() {
    // The resolver: a pile's size that arrives late or grows; a part taken off changes nothing.
    FakeGround w;
    w.reads[6] = NoMods(kChaosPath, 1);
    w.Scan({ G(6) }, 0.0);
    CHECK_EQ(w.finds.size(), 1u);
    CHECK_EQ(w.finds[0].stack, 1);
    CHECK_EQ(w.readCount[6], 1);
    w.reads[6] = NoMods(kChaosPath, 2);
    w.Scan({ G(6) }, 0.1);   // not due yet
    CHECK_EQ(w.readCount[6], 1);
    w.Scan({ G(6) }, 0.3);
    CHECK_EQ(w.finds[0].stack, 2);
    w.reads[6] = NoMods(kChaosPath, 1);
    w.Scan({ G(6) }, 0.6);
    CHECK_EQ(w.finds[0].stack, 2);
    const int reads = w.readCount[6];
    for (int i = 0; i < 20; ++i) w.Scan({ G(6) }, 10.0 + 0.1 * i);   // an old pile: rarely
    CHECK(w.readCount[6] - reads <= 2);
    // The tracker: the same drop, more units, once.
    Sim s;
    s.Frame({ Div(1, 50, 50) });
    s.t.TakeEvents();
    s.Frame({ Div(1, 50, 50, 2) });
    s.Frame({ Div(1, 50, 50, 2) });
    CHECK_EQ(Divines(s), 2);
    const std::vector<TrackEvent> e = s.t.TakeEvents();
    CHECK_EQ(e.size(), 1u);
    if (!e.empty()) CHECK_EQ(static_cast<int>(e[0].kind), static_cast<int>(TrackEvent::kStackGrew));
}

static void TestItemsDroppedTogether() {
    Sim a;
    a.Frame({ Div(1, 50, 50), Div(2, 50, 50) });   // one monster, one cell, one scan
    CHECK_EQ(Divines(a), 2);
    Sim b;
    b.Frame({ Div(1, 50, 50) });
    b.Frame({ Div(1, 52, 51) });
    b.Frame({ Div(1, 55, 52), Div(2, 52, 51) });   // through the first one's flight path
    CHECK_EQ(Divines(b), 2);
    Sim c;
    std::vector<GroundFind> pile;
    for (uint32_t i = 1; i <= 5; ++i) pile.push_back(Div(i, 7, 7));
    c.Frame(pile);
    c.Frame(pile);
    CHECK_EQ(Divines(c), 5);
    Sim d;   // positions unknown at first, the same one for a moment, then apart
    d.Frame({ WithoutPos(Div(1, 0, 0)), WithoutPos(Div(2, 0, 0)) });
    CHECK_EQ(Divines(d), 2);
    d.Frame({ Div(1, 9, 9), Div(2, 9, 9) });
    d.Frame({ Div(1, 9, 9), Div(2, 11, 9) });
    CHECK_EQ(Divines(d), 2);
    // Picked up, and another one drops in the same cell later in the visit.
    d.Frame({});
    d.Frame({ Div(3, 9, 9) });
    CHECK_EQ(Divines(d), 3);
}

static void TestReentry() {
    // The ids stay: nothing is counted twice, wherever the items lie.
    Sim same;
    same.Frame({ Div(1, 50, 50), Div(2, 50, 50) });
    same.Go("HideoutFelled", "h-ho", false, true);
    same.Go("MapAcademy", "h-map1");
    same.Frame({ Div(1, 50, 50), Div(2, 50, 50) });
    CHECK_EQ(Divines(same), 2);
    CHECK_EQ(same.t.SeenCount(), 2u);

    // The ids changed: two old items answer for two new ids, a third one is a new drop.
    Sim s;
    s.Frame({ Div(1, 50, 50), Div(2, 50, 50) });
    s.Go("HideoutFelled", "h-ho", false, true);
    s.Go("MapAcademy", "h-map1");
    s.Frame({ Div(101, 50, 50), Div(102, 51, 50) });   // one cell of rounding
    CHECK_EQ(Divines(s), 2);
    s.Frame({ Div(101, 50, 50), Div(102, 51, 50), Div(103, 50, 50) });
    CHECK_EQ(Divines(s), 3);
    // Another stack or another place is another item.
    s.Go("HideoutFelled", "h-ho", false, true);
    s.Go("MapAcademy", "h-map1");
    s.Frame({ Div(201, 50, 50, 2) });
    CHECK_EQ(Divines(s), 5);
    s.Frame({ Div(202, 90, 90) });
    CHECK_EQ(Divines(s), 6);

    // The last place counts, not where the item was first seen.
    Sim m;
    m.Frame({ Div(1, 10, 10) });
    m.Frame({ Div(1, 14, 10) });
    m.Go("HideoutFelled", "h-ho", false, true);
    m.Go("MapAcademy", "h-map1");
    m.Frame({ Div(9, 14, 10) });
    CHECK_EQ(Divines(m), 1);
    m.Frame({ Div(9, 14, 10), Div(10, 10, 10) });
    CHECK_EQ(Divines(m), 2);
}

static void TestReentryWithoutPosition() {
    // After a re-entry a find without a position waits while it may be an earlier item.
    Sim s;
    s.Frame({ Div(1, 40, 50) });
    s.Go("HideoutFelled", "h-ho", false, true);
    s.Go("MapAcademy", "h-map1");
    s.Frame({ WithoutPos(Div(201, 0, 0)) });
    CHECK_EQ(s.t.HeldCount(), 1u);
    s.Frame({ Div(201, 40, 50) });
    CHECK_EQ(Divines(s), 1);
    CHECK_EQ(s.t.HeldCount(), 0u);
    // No earlier item is left: counted at once.
    s.Frame({ Div(201, 40, 50), WithoutPos(Div(202, 0, 0)) });
    CHECK_EQ(Divines(s), 2);
    // Its position shows it is another item.
    Sim o;
    o.Frame({ Div(1, 40, 50) });
    o.Go("HideoutFelled", "h-ho", false, true);
    o.Go("MapAcademy", "h-map1");
    o.Frame({ WithoutPos(Div(201, 0, 0)) });
    o.Frame({ Div(201, 90, 90) });
    CHECK_EQ(Divines(o), 2);
    // No position ever, or gone while waiting: the earlier item.
    Sim n;
    n.Frame({ Div(1, 40, 50), Div(2, 60, 50) });
    n.Go("HideoutFelled", "h-ho", false, true);
    n.Go("MapAcademy", "h-map1");
    for (int i = 0; i < 25; ++i) n.Frame({ WithoutPos(Div(201, 0, 0)) });
    CHECK_EQ(Divines(n), 2);
    n.Frame({ WithoutPos(Div(202, 0, 0)) });
    n.Frame({});
    CHECK_EQ(Divines(n), 2);
    n.Frame({ WithoutPos(Div(203, 0, 0)) });
    CHECK_EQ(Divines(n), 3);
}

// An item picked up before the area was left answers for no new id: the next one is a drop.
static void TestPickedUpItemsStayPickedUp() {
    const auto dist = [](GroundFind f, float d) {
        f.dist = d;
        return f;
    };
    const auto away = [](Sim& s) {
        s.Go("HideoutFelled", "h-ho", false, true);
        s.Go("MapAcademy", "h-map1");
    };
    Sim a;   // the new one never shows a position
    a.Frame({ dist(Div(1, 40, 50), 5.0f) });
    a.Stay(2.0);
    away(a);
    a.Frame({ WithoutPos(Div(201, 0, 0)) });
    a.Frame({});
    CHECK_EQ(Divines(a), 2);
    Sim b;   // the old one never had a position
    b.Frame({ WithoutPos(Div(1, 0, 0)) });
    b.Stay(2.0);
    away(b);
    b.Frame({ Div(201, 90, 90) });
    CHECK_EQ(Divines(b), 2);
    Sim c;   // the same cell again
    c.Frame({ dist(Div(1, 40, 50), 5.0f) });
    c.Stay(2.0);
    away(c);
    c.Frame({ Div(201, 40, 50) });
    CHECK_EQ(Divines(c), 2);
    Sim d;   // left lying far away, out of the list: still the same item
    d.Frame({ dist(Div(1, 40, 50), 120.0f) });
    d.Stay(2.0);
    away(d);
    d.Frame({ Div(201, 40, 50) });
    CHECK_EQ(Divines(d), 1);
    Sim e;   // the list emptied just before the area changed: nothing was picked up
    e.Frame({ dist(Div(1, 40, 50), 5.0f) });
    e.Frame({});
    e.Frame({});
    away(e);
    e.Frame({ Div(201, 40, 50) });
    CHECK_EQ(Divines(e), 1);
}

static void TestLeftoversAndReusedIds() {
    const auto at = [](GroundFind f, uintptr_t address) {
        f.address = address;
        return f;
    };
    // The map's items still in the list for some scans under the sub-zone's hash.
    Sim s;
    const GroundFind old = at(Div(1, 50, 50), 0xA0);
    s.Frame({ old });
    ++s.counter;
    s.name = "Abyss_Depths1";
    s.hash = "h-abyss";
    s.Frame({});   // missing from the first scan, back in the next ones
    for (int i = 0; i < 30; ++i) s.Frame({ old });
    CHECK_EQ(Divines(s), 1);
    s.Frame({ old, at(Div(2, 8, 8), 0xB0) });
    CHECK_EQ(Divines(s), 2);
    s.Frame({ at(Div(2, 8, 8), 0xB0) });
    s.Frame({ at(Div(1, 9, 9), 0xC0) });   // the sub-zone's own item 1
    CHECK_EQ(Divines(s), 3);
    // Another item under a known id is a new one.
    Sim r;
    r.Frame({ Div(1, 50, 50) });
    r.Frame({ C(1, 50, 50, "Chaos Orb", 1, 1.0, kChaosPath) });
    CHECK_EQ(r.Drops(), 2u);
}

static double g_clock = 0.0;
static void TestReadBudget() {
    FakeGround w;
    std::vector<GroundItem> pile;
    for (uint32_t i = 1; i <= 400; ++i) pile.push_back(G(i, static_cast<float>(i)));
    w.Scan(pile, 0.0);
    CHECK_EQ(w.resolver.Stats().reads, ItemResolver::kReadsPerScan);
    FakeGround slow;   // a clock that says every look took a millisecond
    slow.resolver.SetReadBudget([] { return g_clock += 0.001; }, 0.002);
    slow.Scan(pile, 0.0);
    CHECK(slow.resolver.Stats().reads >= ItemResolver::kReadsAtLeast);
    CHECK(slow.resolver.Stats().reads < 24);
}

static void TestOwnDrops() {
    const auto near = [](GroundFind f, float dist = 5.0f) {
        f.dist = dist;
        return f;
    };
    const std::string div = kDivinePath;
    // Off unless asked for: everything on the ground counts.
    Sim def;
    def.t.NoteBackpack({ { div, 5 } }, def.now);
    def.t.NoteBackpack({ { div, 4 } }, def.now);
    def.Frame({ near(Div(1, 10, 10)) });
    CHECK_EQ(Divines(def), 1);
    // Out of the backpack, then on the ground: not a drop. Picked up and dropped again: neither.
    Sim s;
    s.t.SetIgnoreOwnDrops(true);
    s.t.NoteBackpack({ { div, 5 } }, s.now);
    s.Frame();
    s.t.NoteBackpack({ { div, 4 } }, s.now);
    s.Frame({ near(Div(1, 10, 10)) });
    CHECK_EQ(Divines(s), 0);
    CHECK(s.t.TakeNewDrops().empty());
    s.Frame({ near(Div(1, 10, 10)), near(Div(2, 12, 10)) });   // a real one beside it
    CHECK_EQ(Divines(s), 1);
    // The ground shows it before the backpack was read again: taken back.
    s.Frame({ near(Div(1, 10, 10)), near(Div(2, 12, 10)), near(Div(3, 14, 10)) });
    CHECK_EQ(Divines(s), 2);
    s.t.NoteBackpack({ { div, 3 } }, s.now);
    CHECK_EQ(Divines(s), 1);
    s.Frame({ near(Div(2, 12, 10)), near(Div(3, 14, 10)) });
    CHECK_EQ(Divines(s), 1);
    // Put back into the backpack, dropped far away, too long ago, or another stack: a real drop.
    Sim r;
    r.t.SetIgnoreOwnDrops(true);
    r.t.NoteBackpack({ { div, 5 } }, r.now);
    r.t.NoteBackpack({ { div, 4 } }, r.now);
    r.t.NoteBackpack({ { div, 5 } }, r.now);
    r.Frame({ near(Div(1, 10, 10)) });
    CHECK_EQ(Divines(r), 1);
    r.now += 10.0;
    r.t.NoteBackpack({ { div, 4 } }, r.now);
    r.Frame({ near(Div(2, 99, 10), 80.0f) });
    CHECK_EQ(Divines(r), 2);
    r.Frame({ near(Div(3, 20, 10, 2)) });
    CHECK_EQ(Divines(r), 4);
    r.now += 7.0;
    r.Frame({ near(Div(4, 30, 10)) });
    CHECK_EQ(Divines(r), 5);
    // What went into the stash is no drop on the map.
    Sim h;
    h.t.SetIgnoreOwnDrops(true);
    h.t.NoteBackpack({ { div, 5 } }, h.now);
    h.Go("HideoutFelled", "h-ho", false, true);
    h.t.NoteBackpack({ { div, 0 } }, h.now);
    h.Go("MapAcademy", "h-map1");
    h.t.NoteBackpack({ { div, 0 } }, h.now);
    h.Frame({ near(Div(1, 10, 10)) });
    CHECK_EQ(Divines(h), 1);
}

static void TestEvents() {
    Sim s;
    s.t.TakeEvents();
    GroundFind d = Div(1, 5, 6);
    d.ageSec = 0.25;
    s.Frame({ d });
    s.Frame({ d });
    const std::vector<TrackEvent> e = s.t.TakeEvents();
    CHECK_EQ(e.size(), 1u);
    if (!e.empty()) {
        CHECK_EQ(static_cast<int>(e[0].kind), static_cast<int>(TrackEvent::kCounted));
        CHECK(e[0].name == "Divine Orb");
        CHECK_EQ(e[0].x, 5);
        CHECK_NEAR(e[0].ageSec, 0.25);
        CHECK(std::string(EventName(e[0].kind)) == "counted");
    }
    CHECK(s.t.TakeEvents().empty());
}

static void TestContinuityNeverForgets() {
    Sim s;
    s.Frame({ U(1) });
    s.t.ResetContinuity();
    s.Frame({ U(1) });
    s.Frame({ U(1) }, 30.0);
    FrameObs escape = s.Make({ U(1) });
    escape.inGame = false;
    s.t.OnFrame(escape);
    s.Frame({ U(1) });
    FrameObs noHash = s.Make({ U(1) });
    noHash.areaHash.clear();
    s.t.OnFrame(noHash);
    s.Frame({ U(1) });
    ++s.counter;
    s.Settle();
    s.Frame({ U(1) });
    CHECK_EQ(s.Drops(), 1u);
    CHECK(s.t.InRun());
}

static void TestHideoutRoundTrip() {
    Sim s;
    s.Frame({ U(1) });
    s.Go("HideoutFelled", "h-ho", false, true);
    CHECK(!s.t.InRun());
    s.Frame({ U(9, 1, 1) });
    CHECK_EQ(s.Drops(), 1u);
    s.Go("MapAcademy", "h-map1");
    s.Frame({ U(1) });
    CHECK_EQ(s.Drops(), 1u);
    s.Frame({ U(1), U(3, 30, 30) });
    CHECK_EQ(s.Drops(), 2u);
    s.Go("G1_town", "h-town", true);
    s.Frame({ U(4, 5, 5) });
    s.Go("GuildHideout__", "h-guild", false, true);
    s.Frame({ U(5, 6, 6) });
    s.Go("MapAcademy", "h-map1");
    CHECK_EQ(s.Drops(), 2u);
}

static void TestSubzoneIdsAreTheirOwn() {
    Sim s;
    s.Frame({ U(1) });
    s.Go("Abyss_Depths1", "h-abyss");
    CHECK(s.t.InRun());
    s.Frame({ U(1) });
    CHECK_EQ(s.Drops(), 2u);
    if (s.Drops() == 2) CHECK(s.t.Current().drops[1].areaId == "Abyss_Depths1");
    s.Go("MapAcademy", "h-map1");
    s.Frame({ U(1) });
    CHECK_EQ(s.Drops(), 2u);
}

static void TestMapMods() {
    Sim s;
    const std::vector<MapMod> mods = {
        { "map_item_drop_rarity_+%", 50, "50% increased Rarity of Items found in this Area" },
        { "map_item_drop_rarity_+%_final_from_map", 20, "20% more Rarity" },
        { "map_pack_size_+%", 25, "25% increased Pack size" },
        { "map_monsters_damage_+%", 30, "Monsters deal 30% more Damage" },
    };
    CHECK(!s.t.SetMapMods("h-other", mods));   // another area's hash
    CHECK(!s.t.SetMapMods("h-map1", {}));      // nothing read yet
    CHECK(s.t.SetMapMods("h-map1", mods));
    CHECK(!s.t.SetMapMods("h-map1", { { "map_pack_size_+%", 99, "x" } }));   // kept once read
    CHECK_EQ(s.t.Current().RarityPct(), 70);
    CHECK_EQ(s.t.Current().PackPct(), 25);
    s.Go("Abyss_Depths1", "h-abyss");
    CHECK(!s.t.SetMapMods("h-abyss", { { "map_item_drop_rarity_+%", 1, "x" } }));   // a sub-zone
    CHECK_EQ(s.t.Current().RarityPct(), 70);
    MapRun none;
    CHECK_EQ(none.RarityPct(), -1);
    none.mods = { { "", 50, "50% increased Rarity of Items found in this Area" } };   // no stat ids
    CHECK_EQ(none.RarityPct(), -1);
    none.mods.push_back({ "map_monsters_damage_+%", 1, "x" });
    CHECK_EQ(none.RarityPct(), 0);
}

static void TestHistoryGate() {
    Sim s;
    s.Stay(40.0);
    s.Go("MapBluff", "h-map2");
    CHECK_EQ(s.t.History().size(), 1u);
    if (!s.t.History().empty()) {
        CHECK(s.t.History()[0].drops.empty());
        CHECK(s.t.History()[0].seconds >= 39.0);
    }
    s.Stay(5.0);
    s.Go("MapCrypt", "h-map3");
    CHECK_EQ(s.t.History().size(), 1u);
    s.Frame({ C(1, 3, 3, "Chaos Orb", 1, 1.0, kChaosPath) });   // a short map with a drop: a result
    s.Go("MapDecay", "h-map4");
    CHECK_EQ(s.t.History().size(), 2u);
    s.Go("G1_1", "h-camp");
    CHECK(!s.t.Current().isMap);
    s.Frame({ U(1) });
    s.Stay(40.0);
    s.Go("MapBluff", "h-map5");
    CHECK_EQ(s.t.History().size(), 2u);
}

static void TestTimeCounts() {
    Sim s;
    for (int i = 0; i < 100; ++i) s.Frame({}, 0.1);
    CHECK(std::fabs(s.t.Current().seconds - 10.0) < 0.05);
    s.Frame({}, 10.0);
    CHECK(std::fabs(s.t.Current().seconds - 10.0) < 0.05);
    s.Go("HideoutFelled", "h-ho", false, true);
    for (int i = 0; i < 50; ++i) s.Frame({}, 0.1);
    CHECK(std::fabs(s.t.Current().seconds - 10.0) < 0.05);
}

static void TestPricesAndReset() {
    Sim s;
    s.Frame({ U(1) });   // no name, no price yet
    CHECK_EQ(s.t.Current().drops[0].priceState, static_cast<int>(kPricePending));
    s.t.ConsumeCurrentChanged();
    s.Frame({ U(1, 10, 20, "Headhunter", 900.0) });
    CHECK(s.t.ConsumeCurrentChanged());
    CHECK(s.t.Current().drops[0].name == "Headhunter");
    CHECK_NEAR(s.t.Current().drops[0].unitChaos, 900.0);
    s.Frame({ U(1, 10, 20, "Other", 5.0) });   // a unique's known name and price stay
    CHECK(s.t.Current().drops[0].name == "Headhunter");
    CHECK(!s.t.ConsumeCurrentChanged());

    // Reprice: only drops read before the price list loaded, once; the lookup sees the drop
    // (its kind decides the price category guard in the plugin).
    GroundFind later = U(2, 1, 1, "Andvarius", 0.0);
    later.priceLater = true;
    const GroundFind settled = U(6, 4, 4, "Mjolner", 0.0);
    GroundFind chaosLater = C(7, 5, 5, "Perfect Chaos Orb", 2, 0.0, "Metadata/Items/Currency/CurrencyRerollRare3");
    chaosLater.identityDone = true;
    chaosLater.priceLater = true;
    s.Frame({ later, settled, U(3, 2, 2), chaosLater });
    s.Stay(40.0);
    s.Go("MapBluff", "h-map2");
    // A stackable whose path the host has not priced yet keeps waiting (nullopt).
    int waits = 0;
    const auto notYet = [&](const Drop& d) -> std::optional<double> {
        if (!d.IsUnique()) {
            ++waits;
            return std::nullopt;
        }
        return std::nullopt;
    };
    CHECK(!s.t.RepricePending(notYet));
    CHECK_EQ(waits, 1);
    int lookups = 0, stackableLookups = 0;
    const auto lookup = [&](const Drop& d) -> std::optional<double> {
        ++lookups;
        if (!d.IsUnique()) {
            ++stackableLookups;
            return d.name == "Perfect Chaos Orb" ? 30.0 : 0.0;
        }
        return d.PriceName() == "Andvarius" ? 15.0 : 0.0;
    };
    CHECK(s.t.RepricePending(lookup));
    CHECK_EQ(lookups, 2);
    CHECK_EQ(stackableLookups, 1);
    if (!s.t.History().empty() && s.t.History().back().drops.size() == 5) {
        const std::vector<Drop>& d = s.t.History().back().drops;
        CHECK_NEAR(d[1].unitChaos, 15.0);
        CHECK_NEAR(d[2].unitChaos, 0.0);   // Mjolner: read, unpriced
        CHECK_NEAR(d[4].Value(), 60.0);    // 2 x 30
        CHECK_EQ(d[3].priceState, static_cast<int>(kPricePending));
    } else {
        CHECK(false);
    }
    CHECK(!s.t.RepricePending(lookup));
    CHECK_EQ(lookups, 2);

    // Reset: the drops go, the items on the ground stay counted-as-seen.
    s.Frame({ U(4, 1, 1, "Andvarius", 15.0) });
    const std::vector<uint64_t> fresh = s.t.TakeNewDrops();
    CHECK_EQ(fresh.size(), 1u);
    s.t.ResetCurrent();
    CHECK_EQ(s.Drops(), 0u);
    if (!fresh.empty()) CHECK(s.t.FindDrop(fresh[0]) == nullptr);
    s.Frame({ U(4, 1, 1, "Andvarius", 15.0) });
    CHECK_EQ(s.Drops(), 0u);
    s.Frame({ U(5, 3, 3) });
    CHECK_EQ(s.Drops(), 1u);
}

static void TestResetEverything() {
    Sim s;
    s.Frame({ Div(1, 5, 5) });
    s.Go("MapBluff", "h-map2");
    s.Frame({ Div(2, 9, 9), Div(3, 9, 9) });
    CHECK_EQ(s.t.History().size(), 1u);
    s.t.ClearHistory();
    s.t.ResetCurrent();
    CHECK(s.t.History().empty());
    s.Frame({ Div(2, 9, 9), Div(3, 9, 9) });   // still lying there: not counted again
    CHECK_EQ(Divines(s), 0);
    s.Frame({ Div(4, 9, 9) });
    CHECK_EQ(Divines(s), 1);
    s.t.ResetCurrent();
    s.Go("MapCrypt", "h-map3");   // the emptied map leaves no row behind
    CHECK(s.t.History().empty());
}

static void TestSaveThrottle() {
    SaveThrottle t;
    CHECK(!t.Due(0.0, false));   // nothing to write
    t.Mark();
    CHECK(t.Due(0.0, false));
    t.Mark();
    CHECK(!t.Due(1.0, false));   // too soon
    CHECK(!t.Due(1.9, false));
    CHECK(t.Due(2.1, false));
    t.Mark();
    CHECK(t.Due(2.2, true));     // forced: at once
    CHECK(!t.Due(10.0, true));   // not dirty
}

static void TestHistoryCap() {
    Sim s;
    for (int i = 0; i < 510; ++i) {
        s.Frame({ U(1) });
        const std::string hash = "h-cap" + std::to_string(i);
        s.Go(i % 2 ? "MapBluff" : "MapCrypt", hash.c_str());
    }
    CHECK_EQ(s.t.History().size(), UniqueTracker::kMaxHistory);
}

static void TestSaveLoadV2() {
    std::error_code ec;
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "UniqueCounterTestsV2";
    std::filesystem::remove_all(dir, ec);
    const std::filesystem::path historyFile = dir / "history.txt";
    const std::filesystem::path currentFile = dir / "current.txt";

    Sim s;
    GroundFind withTab = U(1, 10, 20, "Name\tWith Tab", 2.5);
    withTab.baseName = "\xD0\x9A\xD0\xBE\xD0\xBB\xD1\x8C\xD1\x86\xD0\xBE";   // UTF-8 "Кольцо"
    withTab.uniqueName = "\xD0\x98\xD0\xBC\xD1\x8F";
    s.Frame({ withTab, C(2, 11, 20, "Chaos Orb", 5, 1.5, kChaosPath) });
    s.t.SetMapMods("h-map1", { { "map_item_drop_rarity_+%", 40, "40% increased Rarity" }, { "", 3, "a line" } });
    s.Stay(40.0);
    s.Go("MapBluff", "h-map2");
    s.Frame({ U(1, 10, 20, "Headhunter", 900.0), U(2, 11, 20) });
    s.t.SetMapMods("h-map2", { { "map_pack_size_+%", 15, "15% increased Pack size" } });
    s.Stay(12.0);
    s.Frame({ U(1, 10, 20, "Headhunter", 900.0), U(2, 11, 20) });   // still lying there
    CHECK(s.t.SaveHistory(historyFile));
    CHECK(s.t.SaveCurrent(currentFile));
    CHECK(ReadFile(historyFile).rfind("# UniqueCounter history v2", 0) == 0);

    UniqueTracker r;
    CHECK(r.LoadHistory(historyFile));
    CHECK(r.LoadCurrent(currentFile));
    CHECK_EQ(r.History().size(), 1u);
    if (r.History().size() == 1 && r.History()[0].drops.size() == 2) {
        const MapRun& h = r.History()[0];
        CHECK(h.areaId == "MapAcademy");
        CHECK_EQ(h.startUnix, s.t.History()[0].startUnix);
        CHECK(h.drops[0].name == "Name With Tab");
        CHECK(h.drops[0].base == withTab.baseName);
        CHECK(h.drops[0].shown == withTab.uniqueName);
        CHECK(h.drops[0].IsUnique());
        CHECK(!h.drops[1].IsUnique());
        CHECK_EQ(h.drops[1].stack, 5);
        CHECK_NEAR(h.drops[1].Value(), 7.5);
        CHECK_EQ(h.mods.size(), 2u);
        CHECK_EQ(h.RarityPct(), 40);
        CHECK(h.modsRead);
    } else {
        CHECK(false);
    }
    CHECK(r.HasRun());
    CHECK(!r.InRun());
    CHECK_EQ(r.Current().drops.size(), 2u);
    CHECK_EQ(r.Current().PackPct(), 15);
    CHECK(r.Current().modsRead);
    CHECK_EQ(r.SeenCount(), 2u);
    // Back in the same instance: the restored items are not counted again, and its mods stay.
    {
        Sim back;
        back.t = r;
        back.hash = "h-map2";
        back.name = "MapBluff";
        ++back.counter;
        back.Settle();
        CHECK(back.t.InRun());
        back.Frame({ U(1, 10, 20), U(77, 11, 20) });   // one id kept, one changed
        CHECK_EQ(back.Drops(), 2u);
        back.Frame({ U(1, 10, 20), U(77, 11, 20), U(78, 11, 20) });
        CHECK_EQ(back.Drops(), 3u);
        CHECK(!back.t.SetMapMods("h-map2", { { "map_pack_size_+%", 99, "x" } }));
    }
    // What was picked up before the save is known as such after it: a new id there is a drop.
    {
        s.Stay(2.0);
        CHECK(s.t.SaveCurrent(currentFile));
        Sim back;
        CHECK(back.t.LoadCurrent(currentFile));
        back.hash = "h-map2";
        back.name = "MapBluff";
        ++back.counter;
        back.Settle();
        back.Frame({ U(77, 11, 20) });
        CHECK_EQ(back.Drops(), 3u);
    }
    UniqueTracker empty;
    CHECK(empty.SaveCurrent(currentFile));
    UniqueTracker t3;
    CHECK(t3.LoadCurrent(currentFile));
    CHECK(!t3.HasRun());
    UniqueTracker t4;
    CHECK(!t4.LoadHistory(dir / "missing.txt"));
    std::filesystem::remove_all(dir, ec);
}

static void TestMigrationV1() {
    std::error_code ec;
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "UniqueCounterTestsV1";
    std::filesystem::remove_all(dir, ec);
    const std::filesystem::path historyFile = dir / "history.txt";
    const std::filesystem::path currentFile = dir / "current.txt";
    // The user's real current.txt of UniqueCounter 1.0, and a v1 history.
    const std::string currentV1 =
        "# UniqueCounter current v1\n"
        "R\t80FCD534\tMapVaalCity\t80\t1\t1292\t1797979096\n"
        "D\t1797977906\tMapVaalCity\tSurge of the Tide\tSurge of the Tide\tLumbering Talisman\t"
        "Metadata/Items/Weapons/TwoHandWeapons/Talismans/Talisman10\t0.06816300004720688\t0\n"
        "K\t80FCD534#3223\t0\n"
        "S\t80FCD534|Metadata/Items/Weapons/TwoHandWeapons/Talismans/Talisman10|0,0\t0\n";
    const std::string historyV1 =
        "# UniqueCounter history v1\n"
        "M\t1797970000\tMapBluff\t79\t600\n"
        "D\t1797969500\tMapBluff\tHeadhunter\t\tHeavy Belt\tMetadata/Items/Belts/Belt2\t900\t0\n"
        "M\t1797975000\tMapCrypt\t80\t300\n";
    WriteFile(currentFile, currentV1);
    WriteFile(historyFile, historyV1);

    UniqueTracker t;
    CHECK(t.LoadCurrent(currentFile));
    CHECK(t.LoadHistory(historyFile));
    CHECK(t.HasRun());
    CHECK(t.Current().areaId == "MapVaalCity");
    CHECK_EQ(t.Current().areaLevel, 80);
    CHECK_EQ(t.Current().startUnix, 1797979096LL - 1292);
    CHECK_EQ(t.Current().drops.size(), 1u);
    if (t.Current().drops.size() == 1) {
        const Drop& d = t.Current().drops[0];
        CHECK(d.IsUnique());
        CHECK(d.name == "Surge of the Tide");
        CHECK_EQ(d.stack, 1);
        CHECK_NEAR(d.unitChaos, 0.06816300004720688);
    }
    CHECK_EQ(t.SeenCount(), 1u);
    CHECK_EQ(t.History().size(), 2u);
    if (t.History().size() == 2) {
        CHECK_EQ(t.History()[0].startUnix, 1797970000LL - 600);
        CHECK_EQ(t.History()[0].Uniques(), 1);
        CHECK_NEAR(t.History()[0].Value(), 900.0);
        CHECK(t.History()[1].drops.empty());
        CHECK_EQ(t.History()[0].RarityPct(), -1);
    }
    // The 1.0 signature at 0,0 is dropped: a new item of that base elsewhere on the map counts.
    {
        Sim back;
        back.t = t;
        back.hash = "80FCD534";
        back.name = "MapVaalCity";
        ++back.counter;
        back.Settle();
        back.Frame({ U(3223, 0, 0) });   // the restored item (its key)
        CHECK_EQ(back.Drops(), 1u);
        GroundFind other = U(4000, 0, 0, "", 0.0, "Metadata/Items/Weapons/TwoHandWeapons/Talismans/Talisman10");
        other.hasPos = false;
        back.Frame({ other });
        CHECK_EQ(back.Drops(), 2u);
    }
    // The first v2 writes keep the v1 files as .bak (once).
    CHECK(t.SaveCurrent(currentFile));
    CHECK(t.SaveHistory(historyFile));
    std::filesystem::path currentBak = currentFile, historyBak = historyFile;
    currentBak += ".bak";
    historyBak += ".bak";
    CHECK(ReadFile(currentBak) == currentV1);
    CHECK(ReadFile(historyBak) == historyV1);
    CHECK(ReadFile(currentFile).rfind("# UniqueCounter current v3", 0) == 0);
    CHECK(t.SaveHistory(historyFile));
    CHECK(ReadFile(historyBak) == historyV1);   // never overwritten
    UniqueTracker again;
    CHECK(again.LoadHistory(historyFile));
    CHECK_EQ(again.History().size(), 2u);
    CHECK(again.LoadCurrent(currentFile));
    CHECK_EQ(again.Current().drops.size(), 1u);
    std::filesystem::remove_all(dir, ec);
}

// =============================================================================================
// Currency / Tiers / Stats
// =============================================================================================

static void TestCurrencyList() {
    CHECK(IsCurrencyPath(kDivinePath));
    CHECK(!IsCurrencyPath(kRing));
    CHECK(std::string(SeedName(kDivinePath)) == "Divine Orb");
    CHECK(std::string(SeedName("Metadata/Items/Currency/CurrencyAddSkillGemSocket5")) == "Perfect Jeweller's Orb");
    CHECK(std::string(SeedName(kRing)).empty());
    const std::vector<Listed> d = DefaultTracked();
    CHECK_EQ(d.size(), 7u);
    TrackedSet set;
    set.Assign(d);
    CHECK(set.Contains("divine orb"));
    CHECK(set.Contains("  Chaos Orb "));
    CHECK(!set.Contains("Exalted Orb"));
    CHECK(!set.Contains(""));
    set.Assign({ { " " }, { "Mirror of Kalandra" } });
    CHECK_EQ(set.Size(), 1u);

    // Tracking a stackable: the host's name decides once it named the path; before that the
    // seed, an earlier session's name or the base type.
    TrackedSet def;
    def.Assign(DefaultTracked());
    CHECK(IsTrackedStackable(def, "Divine Orb", false, kDivinePath, "Divine Orb"));
    CHECK(IsTrackedStackable(def, "", false, kDivinePath, ""));          // by the seed
    CHECK(IsTrackedStackable(def, "", false, kTransmutePath, "Chaos Orb"));   // by the base type
    CHECK(!IsTrackedStackable(def, "Orb of Transmutation", false, kTransmutePath, "Orb of Transmutation"));
    CHECK(IsTrackedStackable(def, "Divine Orb", true, kDivinePath, "x"));
    // A wrong seed path: the host names it something else, and that decides.
    CHECK(!IsTrackedStackable(def, "Orb of Alchemy", true, kDivinePath, "Divine Orb"));

    // The lists: a line each with its own notification and sound.
    const std::vector<Listed> list = { { "Chaos Orb", false, "" }, { " hinekora's LOCK ", true, "my.mp3" } };
    CHECK(FindListed(list, { "", "Hinekora's Lock" }) == &list[1]);
    CHECK(FindListed(list, { "chaos orb" }) == &list[0]);
    CHECK(FindListed(list, { "Perfect Chaos Orb", "" }) == nullptr);
    CHECK(FindListed({ { "" } }, { "" }) == nullptr);
    {   // a line with the base type, as a player typed it (2026-12-30)
        const std::vector<Listed> u = { { "The Wanderer Leather Vest" }, { "Andvarius Gold Ring" }, { "Headhunter,\xC2\xA0Heavy Belt" }, { "" }, { "Headhunter" } };
        CHECK(FindListedUnique(u, { "Andvarius", "" }) == &u[1]);
        CHECK(FindListedUnique(u, { "", "The Wanderer" }) == &u[0]);
        CHECK(FindListedUnique(u, { "Headhunter" }) == &u[4]);   // the exact line first
        CHECK(FindListedUnique({ u[2] }, { "Headhunter" }) != nullptr);
        CHECK(FindListedUnique(u, { "Head" }) == nullptr);
        CHECK(FindListedUnique(u, { "Gold Ring" }) == nullptr);
        CHECK(FindListedUnique(u, { "", "" }) == nullptr);
    }
    const auto read = [](const std::string& text) {
        ListsReader r;
        for (size_t at = 0; at < text.size();) {
            const size_t end = text.find('\n', at), eq = text.find('=', at);
            r.Line(text.substr(at, eq - at), text.substr(eq + 1, end - eq - 1));
            at = end + 1;
        }
        return r.Take();
    };
    const Lists back = read(ListsText({ list, { { "Headhunter", true, "a=b.wav" }, { "", false, "" } } }));
    CHECK_EQ(back.tracked.size(), 2u);
    CHECK(!back.tracked[0].show && back.tracked[0].sound.empty());
    CHECK(back.tracked[1].show && back.tracked[1].sound == "my.mp3");
    CHECK_EQ(back.uniques.size(), 2u);
    CHECK(back.uniques[0].name == "Headhunter" && back.uniques[0].sound == "a=b.wav" && !back.uniques[1].show);
    // 1.3.0's file: its one switch goes to every line, the rarest currency comes once, with a sound.
    const Lists old = read("NotifyStackables=0\nTrackedSaved=1\nTrack=Divine Orb\nTrack=mirror of kalandra\n");
    CHECK_EQ(old.tracked.size(), 3u);
    CHECK(old.tracked[0].name == "Hinekora's Lock" && old.tracked[0].show && old.tracked[0].sound == kDefaultSound);
    CHECK(old.tracked[1].name == "Divine Orb" && !old.tracked[1].show && old.tracked[1].sound.empty());
    CHECK(old.tracked[2].sound == kDefaultSound);
    CHECK_EQ(read(ListsText({ old.tracked, {} })).tracked.size(), 3u);
    CHECK_EQ(read("TrackedSaved=1\n").tracked.size(), 0u);   // an emptied list stays empty
    CHECK_EQ(read("TrackedSaved=2\nItemShow=0\n").tracked.size(), 0u);
    CHECK_EQ(read("").tracked.size(), 7u);
}

static void TestTiers() {
    const Rates rates = MakeRates(2.0, 200.0);
    const TierThresholds& t = kDefaultThresholds;
    CHECK_EQ(TierOf(250.0, t, rates), static_cast<int>(kTier1));
    CHECK_EQ(TierOf(199.0, t, rates), static_cast<int>(kTier2));
    CHECK_EQ(TierOf(39.9, t, rates), static_cast<int>(kTier3));
    CHECK_EQ(TierOf(3.0, t, rates), static_cast<int>(kTier4));
    CHECK_EQ(TierOf(0.0, t, rates), static_cast<int>(kTierUnpriced));
    CHECK_EQ(TierOf(NAN, t, rates), static_cast<int>(kTierUnpriced));
    const Rates none = MakeRates(0.0, -5.0);
    CHECK_NEAR(none.exaltedInChaos, 1.0);
    ShownValue v = ShowValue(300.0, kValueAuto, rates);
    CHECK_EQ(v.unit, static_cast<int>(kUnitDivine));
    CHECK_NEAR(v.amount, 1.5);
    v = ShowValue(100.0, kValueAuto, rates);
    CHECK_NEAR(v.amount, 50.0);
    CHECK(TierPasses(kTierUnpriced, 0));
    CHECK(!TierPasses(kTier4, 1));
    CHECK(TierPasses(kTier3, 1));
    CHECK(!TierPasses(kTier2, 3));
    CHECK(TierPasses(kTier1, 3));
}

static Drop UniqueDrop(double chaos) {
    Drop d;
    d.kind = kKindUnique;
    d.unitChaos = chaos;
    return d;
}

static Drop StackDrop(const char* name, int stack, double unit) {
    Drop d;
    d.kind = kKindStackable;
    d.name = name;
    d.stack = stack;
    d.unitChaos = unit;
    return d;
}

static MapRun Run(const char* area, int64_t end, double seconds, std::vector<Drop> drops, int rarity = -1, int level = 80) {
    MapRun run;
    run.areaId = area;
    run.isMap = true;
    run.seconds = seconds;
    run.endUnix = end;
    run.startUnix = end - static_cast<int64_t>(seconds);
    run.areaLevel = level;
    run.drops = std::move(drops);
    if (rarity >= 0) run.mods = { { "map_item_drop_rarity_+%", rarity, "r" } };
    return run;
}

static void TestStats() {
    const Rates rates = MakeRates(2.0, 200.0);
    const int64_t now = 2000000000;
    const std::vector<MapRun> history = {
        Run("MapA", now - 40 * 86400, 600.0, { UniqueDrop(250.0) }),                             // 40 days ago
        Run("MapA", now - 3 * 86400, 600.0, { UniqueDrop(10.0), StackDrop("Divine Orb", 1, 200.0) }, 50),
        Run("MapB", now - 3600, 1200.0, { UniqueDrop(0.0), StackDrop("Chaos Orb", 4, 2.0), StackDrop("Divine Orb", 2, 200.0) }, 100, 81),
    };
    CHECK_EQ(PeriodSince(kPeriodAll, now, now - 100), 0LL);
    CHECK_EQ(PeriodSince(kPeriodToday, now, now - 100), now - 100);
    CHECK_EQ(PeriodSince(kPeriodWeek, now, 0), now - 7 * 86400);
    CHECK_EQ(InPeriod(history, 0).size(), 3u);
    CHECK_EQ(InPeriod(history, PeriodSince(kPeriodWeek, now, 0)).size(), 2u);
    CHECK_EQ(InPeriod(history, now - 1800).size(), 0u);

    const std::vector<const MapRun*> all = InPeriod(history, 0);
    const Summary s = Summarize(all, kDefaultThresholds, rates);
    CHECK_EQ(s.maps, 3);
    CHECK_EQ(s.uniques, 3);
    CHECK_NEAR(s.hours, 2400.0 / 3600.0);
    CHECK_NEAR(s.uniqueValue, 260.0);
    CHECK_NEAR(s.value, 260.0 + 200.0 + 8.0 + 400.0);
    CHECK_EQ(s.tiers[kTier1], 1);
    CHECK_EQ(s.tiers[kTier3], 1);
    CHECK_EQ(s.tiers[kTierUnpriced], 1);
    CHECK_NEAR(s.tierValues[kTier1], 250.0);
    CHECK_NEAR(s.tierValues[kTier3], 10.0);
    CHECK_EQ(s.uniqueItems.size(), 3u);   // one name in three tiers: a row each, best first
    if (s.uniqueItems.size() == 3) {
        CHECK_EQ(s.uniqueItems[0].tier, static_cast<int>(kTier1));
        CHECK_EQ(s.uniqueItems[0].count, 1);
        CHECK_EQ(s.uniqueItems[2].tier, static_cast<int>(kTierUnpriced));
    }
    CHECK_EQ(s.stackables.size(), 2u);
    if (s.stackables.size() == 2) {
        CHECK(s.stackables[0].name == "Divine Orb");   // most valuable first
        CHECK_EQ(s.stackables[0].count, 3);
        CHECK_NEAR(s.stackables[0].value, 600.0);
        CHECK_EQ(s.stackables[1].count, 4);
    }
    CHECK_NEAR(s.PerMap(s.uniques), 1.0);
    CHECK_NEAR(s.PerHour(s.uniques), 3.0 / (2400.0 / 3600.0));
    Summary empty;
    CHECK_NEAR(empty.PerMap(5), 0.0);
    CHECK_NEAR(empty.PerHour(5), 0.0);

    std::vector<AreaRow> rows = ByArea(all);
    CHECK_EQ(rows.size(), 2u);
    if (rows.size() == 2) {
        CHECK(rows[0].areaId == "MapA");
        CHECK_EQ(rows[0].maps, 2);
        CHECK_NEAR(rows[0].AvgSeconds(), 600.0);
        CHECK_NEAR(rows[0].UniquesPerMap(), 1.0);
        CHECK_NEAR(rows[0].ValuePerMap(), (250.0 + 210.0) / 2.0);
        CHECK_NEAR(rows[0].AvgRarity(), 50.0);   // one of the two maps has its rarity
        CHECK_NEAR(rows[1].AvgRarity(), 100.0);
    }
    SortAreas(rows, AreaKey::Value, false);
    if (rows.size() == 2) CHECK(rows[0].areaId == "MapB");
    SortAreas(rows, AreaKey::Map, true);
    if (rows.size() == 2) CHECK(rows[0].areaId == "MapA");

    std::vector<const MapRun*> sorted = all;
    SortRuns(sorted, RunKey::Value, false);
    CHECK(sorted[0] == &history[2]);
    SortRuns(sorted, RunKey::Date, true);
    CHECK(sorted[0] == &history[0]);
    SortRuns(sorted, RunKey::Divines, false);
    CHECK(sorted[0] == &history[2]);
    SortRuns(sorted, RunKey::Rarity, false);
    CHECK(sorted[0] == &history[2]);
    SortRuns(sorted, RunKey::Level, false);
    CHECK(sorted[0] == &history[2]);
    SortRuns(sorted, RunKey::Map, true);
    CHECK(sorted[0]->areaId == "MapA" && sorted[2]->areaId == "MapB");
    CHECK(sorted[0] == &history[1]);   // a tie keeps the newest first

    const std::vector<ChartPoint> chart = ChartSeries(all, 2);
    CHECK_EQ(chart.size(), 2u);
    if (chart.size() == 2) {
        CHECK(chart[0].run == &history[1]);
        CHECK_NEAR(chart[1].value, history[2].Value());
        CHECK_EQ(chart[1].uniques, 1);
    }
    CHECK_EQ(ChartSeries(all, 60).size(), 3u);
}

int main() {
    TestResolverRetryDelay();
    TestResolverPendingNeverSettles();
    TestResolverNoModsAndRarity();
    TestResolverCurrency();
    TestResolverReportsAtOnce();
    TestResolverAddressAndArea();
    TestResolverBudgets();
    TestResolverIdentityRetries();
    TestFirstSightingCounts();
    TestUniquesAndCurrency();
    TestItemsDroppedTogether();
    TestReentry();
    TestReentryWithoutPosition();
    TestPileSizes();
    TestPickedUpItemsStayPickedUp();
    TestLeftoversAndReusedIds();
    TestReadBudget();
    TestOwnDrops();
    TestEvents();
    TestContinuityNeverForgets();
    TestHideoutRoundTrip();
    TestSubzoneIdsAreTheirOwn();
    TestMapMods();
    TestHistoryGate();
    TestTimeCounts();
    TestPricesAndReset();
    TestResetEverything();
    TestSaveThrottle();
    TestHistoryCap();
    TestSaveLoadV2();
    TestMigrationV1();
    TestCurrencyList();
    TestTiers();
    TestStats();
    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed == 0 ? 0 : 1;
}
