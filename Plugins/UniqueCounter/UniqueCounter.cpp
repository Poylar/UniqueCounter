// ============================================================================
// Drop Counter (id UniqueCounter) - the uniques and the high-tier currency that drop on each
// map (POE2Fixer Plugin SDK v6)
// ============================================================================
// Built from ExamplePlugin (POEFixer/ExamplePlugin@f7c4e21) and PowerCounter: the same
// lifecycle, settings layout (PluginUi.h) and texts (PluginI18n.h). The HUD follows FarmCounter's
// overlay.
//
// What counts: every unique item, and every stackable item on the tracked list (Divine, Chaos,
// Perfect Chaos / Exalted / Jeweller's Orbs by default), that lies on the ground of a map, from
// the moment it is first seen - whatever the loot filter shows (a hidden label hides no entity),
// picked up or not. Only what the game client already holds is read; nothing is asked of a game
// server. The ground scan is NinjaPricer's: item entities of the snapshot, their inner item
// (Entities.GetWorldItemInner), its path, Mods (rarity), stack and names. The English name and
// the price come from the POE2Fixer price service (Prices.*): the host loads the price list
// itself, the plugin sends no request.
//
// Logic without the SDK lives in src/ (ItemResolver, UniqueTracker, Tiers, Stats, Currency) and
// is covered by tests/UniqueCounterTests.cpp; the views live in src/ui/. The scan runs in DrawUI
// ten times a second, also while the HUD is hidden: WantsOverlay() is always true. The
// statistics are on the plugin's page in the POE2Fixer menu (DrawSettings), as FarmCounter's.
//
// PLUGIN_EXPORTS (project preprocessor definitions) makes PluginSDK.h emit the exports.
// ============================================================================

#include "../../POEFixer/plugin_sdk/PluginSDK.h"
#include "src/lang_en.generated.h"   // the embedded English: once per DLL, after PluginSDK.h
#include "../../POEFixer/imgui/imgui.h"
#include "../../POEFixer/imgui/IconsFontAwesome6.h"
#include "../../POEFixer/plugin_sdk/PluginUi.h"

#include "src/Currency.h"
#include "src/ItemResolver.h"
#include "src/Sound.h"
#include "src/Text.h"
#include "src/Tiers.h"
#include "src/UniqueTracker.h"
#include "src/ui/IconCache.h"
#include "src/ui/Ui.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <system_error>
#include <unordered_map>
#include <vector>

#include <shellapi.h>
#pragma comment(lib, "shell32.lib")

namespace I18n = PluginSDK::I18n;
namespace UC = UniqueCounter;

namespace {

// Ground scans (and the tracker) run at 10 Hz; scans that are slow on this machine come rarer,
// to stay below a tenth of the time.
constexpr double kScanEverySec = 0.1;
constexpr double kScanSlowestSec = 0.3;
constexpr double kScanLoad = 0.1;
constexpr double kReadSecPerScan = 0.002;      // item reads stop for a scan after this long
constexpr double kBackpackEverySec = 1.0;      // the backpack is read (the player's own drops)
constexpr int kBackpackId = 1;                 // the main inventory (FarmCounter's LootScanner)
constexpr uintmax_t kLogMaxBytes = 512 * 1024; // events.log is then kept as events.old.log
constexpr size_t kEventsShown = 40;
constexpr double kPeriodicSaveSec = 30.0;      // the current map's time is written at least this often
constexpr double kToastWaitSec = 1.5;          // a new drop waits this long for its name / price
constexpr double kNameWaitSec = 30.0;          // a unique without a name yet may still be one of the list
constexpr double kSoundsEverySec = 2.0;        // the sounds folder is listed this often on the page
constexpr double kUnreadableWarnSec = 5.0;     // items on the ground, none readable: warn
constexpr double kModsEverySec = 2.0;          // the area's modifiers are read this often
constexpr double kPathsSaveSec = 10.0;         // the learned path names are written at most this often
constexpr int kRenderReadsPerScan = 64;        // position reads from the Render component a scan

std::string FloatText(float v) {
    char buf[32];
    const auto res = std::to_chars(buf, buf + sizeof(buf), v);
    return std::string(buf, res.ptr);
}

bool ParseFloat(const std::string& s, float& out) {
    float v = 0.0f;
    const auto res = std::from_chars(s.data(), s.data() + s.size(), v);
    if (res.ec != std::errc() || !std::isfinite(v)) return false;
    out = v;
    return true;
}

bool ParseInt(const std::string& s, int& out) {
    int v = 0;
    const auto res = std::from_chars(s.data(), s.data() + s.size(), v);
    if (res.ec != std::errc()) return false;
    out = v;
    return true;
}

double SteadySeconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

int64_t UnixNow() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

// A metadata path is ASCII: anything else becomes '?'.
std::string Narrow(const std::wstring& w) {
    std::string out;
    out.reserve(w.size());
    for (wchar_t c : w) out.push_back(c > 0 && c < 128 ? static_cast<char>(c) : '?');
    return out;
}

// Host price categories that hold unique items only (FarmCounter's PriceProvider): a price found
// by a name is kept only from these, never another item's.
bool IsUniqueCategory(const std::string& category) {
    static const char* const kUnique[] = { "accessory", "armour", "flask", "jewel", "map", "weapon", "sanctum" };
    const std::string c = UC::LowerAscii(category);
    for (const char* u : kUnique)
        if (c == u) return true;
    return false;
}

// ---- The game reads (render thread, inside DrawUI) -----------------------------------------

// One read of an item on the ground: unreadable / no Mods (or currency) / its rarity, with its
// path and stack, and the names of what may be tracked.
UC::ItemRead ReadGroundItem(const PluginSDK::Context* c, const UC::GroundItem& g) {
    UC::ItemRead r;
    const std::optional<PluginSDK::Entity> inner = c->Entities.GetWorldItemInner(g.address);
    if (!inner || inner->Address == 0) return r;   // not readable yet
    r.path = Narrow(inner->Path);   // empty: not readable yet (ItemResolver)
    if (inner->Components.HasStack()) {
        const int n = c->Components.GetStackCount(inner->Components.Stack);
        if (n > 1 && n <= 5000) r.stack = n;
        else if (n != 1) r.stackKnown = false;   // the Stack component did not read (or read rubbish)
    } else if (UC::IsCurrencyPath(r.path)) {
        r.stackKnown = false;   // not there yet: as NinjaPricer, looked for again
    }
    // Currency is known by its path alone, whatever its Mods component reads.
    if (UC::IsCurrencyPath(r.path) || !inner->Components.HasMods()) {
        r.outcome = UC::ItemRead::kNoMods;
        r.baseName = c->Inventory.ReadItemBaseTypeName(g.address);
        return r;
    }
    const PluginSDK::Mods mods = c->Components.ReadMods(inner->Components.Mods);
    if (!mods.Valid) return r;
    r.outcome = UC::ItemRead::kRarity;
    r.rarity = mods.Rarity;
    if (mods.Rarity == UC::kRarityUnique) {
        // Both resolve a WorldItem container themselves (ExamplePlugin's ComponentReader).
        r.baseName = c->Inventory.ReadItemBaseTypeName(g.address);
        r.uniqueName = c->Inventory.ReadItemUniqueName(g.address);
    }
    return r;
}

// An item's identity: by the item itself on a host that can (its English name, unidentified
// uniques by their art, and the price per unit); else the name the game shows, priced by that
// name (a unique; a stackable's price needs the by-item answer).
UC::IdentityRead ReadIdentity(const PluginSDK::Context* c, const UC::GroundItem& g, const UC::GroundFind& f) {
    UC::IdentityRead r;
    // Without the price list "no price" is no answer yet: the drop is priced later.
    r.priceLater = !c->Prices.GetStatus().loaded;
    if (c->Prices.CanLookupByItem()) {
        std::string english;
        const PluginSDK::PriceResult p = c->Prices.LookupPriceByItem(g.address, &english);
        if (english.empty()) return r;   // the item data is still arriving: asked again later
        r.done = true;
        r.english = english;
        r.chaos = p.found ? p.chaos : 0.0;
        return r;
    }
    r.done = true;
    if (f.kind == UC::kKindUnique && !f.uniqueName.empty()) {
        const PluginSDK::PriceResult p = c->Prices.LookupPrice(f.uniqueName);
        if (p.found && IsUniqueCategory(p.category)) r.chaos = p.chaos;
    }
    return r;
}

} // namespace

class UniqueCounterPlugin : public PluginSDK::Plugin {
public:
    const char* GetName() const override { return "Drop Counter"; }

    // Always: DrawUI must run every in-game frame for the scan (FarmCounter does the same).
    bool WantsOverlay() const override { return true; }

    void OnEnable(bool /*isGameAttached*/) override {
        LoadSettings();
        ApplyTracked();
        m_sounds.SetFolder(ConfigFile("sounds"));
        m_tracker.SetIgnoreOwnDrops(m_settings.ignoreOwnDrops);
        m_resolver.SetReadBudget(&SteadySeconds, kReadSecPerScan);
        BindImGui();
        // A re-enable by the host's watchdog may skip OnDisable: release before taking the device.
        m_icons.Release();
        m_icons.SetContext(ctx());
        m_icons.SetDevice(ctx()->D3DDevice);
        // The host re-enables the same instance: load the files once, keep the live state after.
        if (!m_stateLoaded) {
            m_tracker.LoadHistory(ConfigFile("history.txt"));
            m_tracker.LoadCurrent(ConfigFile("current.txt"));
            LoadPaths();
            m_stateLoaded = true;
        }
        m_tracker.ResetContinuity();
        m_resolver.Clear();   // entity addresses read before a disable are not to be trusted
        m_lastScan = -1.0;
        m_diag.configDir = Utf8(ConfigFile("").parent_path());
        ctx()->Log.Info((std::string("UniqueCounter ") + PluginSDK_GetInfo()->version + " enabled, saves to " +
                         m_diag.configDir).c_str());
        LogLine(std::string("---- ") + PluginSDK_GetInfo()->version + " enabled ----");
    }

    void OnDisable() override {
        m_tracker.ResetContinuity();
        m_toasts.clear();
        m_sounds.Stop();
        SaveState();
        SavePaths();
        FlushLog();
        m_icons.Release();
        ctx()->Log.Info("UniqueCounter disabled");
    }

    void SaveSettings() override {
        WriteSettings();
        SaveState();
    }

    void DrawUI() override {
        BindImGui();   // the in-game overlay's context
        m_icons.BeginFrame();
        HandleHotkey();
        Track();       // on its own clock, also while the HUD is hidden
        UcUi::View v = MakeView();
        UcUi::DrawToasts(m_toasts, v, SteadySeconds());
        if (!m_settings.showWindow) return;
        // Moved by the mouse while the POE2Fixer menu is open (or its page was just drawn).
        const bool menu = ctx()->Game.IsMenuVisible() || SteadySeconds() - m_pageDrawnAt < 0.25;
        UcUi::Actions actions;
        UcUi::DrawHudWindow(v, menu, m_hud, actions);
        Apply(actions);
    }

    // The plugin page: Statistics | Settings.
    void DrawSettings() override {
        BindImGui();   // the menu's context
        m_pageDrawnAt = SteadySeconds();
        m_icons.BeginFrame();
        if (m_pageDrawnAt - m_soundsListedAt > kSoundsEverySec) {
            m_soundsListedAt = m_pageDrawnAt;
            m_soundFiles = m_sounds.List();
        }
        NoteEvents();   // also out of the game: what became of a sound tried here
        UcUi::View v = MakeView();
        v.sounds = &m_soundFiles;
        UcUi::Actions actions;
        if (ImGui::BeginTabBar("##ucPage")) {
            if (ImGui::BeginTabItem(I18n::TrId("page_statistics"))) {
                m_statsPage.Draw(v, actions);
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem(I18n::TrId("page_settings"))) {
                UcUi::DrawSettingsPage(v, actions);
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
        Apply(actions);
    }

private:
    // Bind this DLL's ImGui to the host's context at every entry point that draws.
    void BindImGui() const {
        if (ctx()->ImGuiContext)
            ImGui::SetCurrentContext(static_cast<ImGuiContext*>(ctx()->ImGuiContext));
    }

    UcUi::View MakeView() {
        // The rates live: the menu page may be drawn before any in-game frame scanned.
        const PluginSDK::PriceRates rates = ctx()->Prices.GetRates();
        m_rates = UC::MakeRates(rates.exaltedInChaos, rates.divineInChaos);
        UcUi::View v;
        v.ctx = ctx();
        v.tracker = &m_tracker;
        v.resolver = &m_resolver;
        v.settings = &m_settings;
        v.rates = m_rates;
        v.diag = &m_diag;
        v.icons = &m_icons;
        v.hostCompatible = HostCompatible();
        v.attached = m_attached;
        return v;
    }

    void Apply(const UcUi::Actions& a) {
        if (a.trackedChanged) ApplyTracked();
        if (a.settingsChanged) {
            m_tracker.SetIgnoreOwnDrops(m_settings.ignoreOwnDrops);
            WriteSettings();
        }
        if (a.resetAll) ResetAll();
        if (a.resetCurrent) {
            m_tracker.ResetCurrent();
            m_toasts.clear();
        }
        if (a.testToast) PushTestToast();
        if (!a.playSound.empty()) m_sounds.Play(a.playSound, m_settings.soundVolume);
        if (a.openData) ::ShellExecuteW(nullptr, L"open", ConfigFile("").parent_path().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        if (a.openSounds) ::ShellExecuteW(nullptr, L"open", m_sounds.Folder().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        if (a.resetCurrent) Persist(SteadySeconds(), true);
    }

    // Every map and the current one's finds and time. The files are copied aside first, so a
    // reset by mistake can be undone by hand; without the copy nothing is deleted.
    void ResetAll() {
        m_currentSaves.Mark();
        Persist(SteadySeconds(), true);
        if (!m_tracker.History().empty() || !m_tracker.Current().drops.empty()) {
            for (const char* name : { "history", "current" }) {
                const auto from = ConfigFile((std::string(name) + ".txt").c_str());
                const std::string copy = std::string(name) + ".before_reset.txt";
                std::error_code ec;
                if (from.empty() || !std::filesystem::exists(from, ec)) continue;
                std::filesystem::copy_file(from, ConfigFile(copy.c_str()), std::filesystem::copy_options::overwrite_existing, ec);
                Saved(!ec, copy.c_str());
                if (ec) return;
            }
        }
        m_tracker.ClearHistory();
        m_tracker.ResetCurrent();
        m_toasts.clear();
        m_hud.todayAt = 0;   // today's sums at once
        LogLine("all statistics reset");
        Persist(SteadySeconds(), true);
    }

    void ApplyTracked() { m_trackedSet.Assign(m_settings.tracked); }

    void HandleHotkey() {
        if (m_settings.toggleKey == 0 || PluginUi::IsCapturingHotkey()) return;
        const bool down = (::GetAsyncKeyState(m_settings.toggleKey) & 0x8000) != 0;
        if (down && !m_toggleKeyDown) {
            m_settings.showWindow = !m_settings.showWindow;
            WriteSettings();
        }
        m_toggleKeyDown = down;
    }

    // ---- Scan and count ---------------------------------------------------------

    void Track() {
        if (!HostCompatible()) return;
        const double now = SteadySeconds();
        if (m_lastScan >= 0.0 && now - m_lastScan < m_scanEvery) return;
        m_lastScan = now;

        const PluginSDK::PriceRates rates = ctx()->Prices.GetRates();
        m_rates = UC::MakeRates(rates.exaltedInChaos, rates.divineInChaos);

        // Only the item entities are materialized (the snapshot filters the rest before reading
        // their strings); the area and player fields come with it.
        const PluginSDK::Snapshot snap = ctx()->Game.GetSnapshot(PluginSDK::EntityType::Item);
        m_attached = snap.IsAttached;

        UC::FrameObs f;
        f.inGame = snap.IsAttached && snap.State == PluginSDK::GameState::InGame;
        f.isTown = snap.IsTown;
        f.isHideout = snap.IsHideout;
        f.areaChangeCounter = snap.AreaChangeCounter;
        f.areaHash = snap.CurrentAreaHash;
        f.areaName = snap.CurrentAreaName;
        f.areaLevel = snap.CurrentAreaLevel;
        f.nowSec = now;
        f.unixNow = UnixNow();
        if (f.inGame) {
            ScanGround(snap, now, m_finds);   // also in town / hideout: the diagnostics
            m_diag.inView = m_finds;
            for (const UC::GroundFind& g : m_finds)
                if (IsTracked(g)) f.finds.push_back(g);
        } else {
            m_diag.inView.clear();
        }
        ReadBackpack(snap, now);
        m_tracker.OnFrame(f);
        ReadMapMods(snap, now);
        NoteEvents();
        const double took = SteadySeconds() - now;
        m_scanCost += (took - m_scanCost) * 0.1;   // a running mean
        m_scanEvery = std::clamp(m_scanCost / kScanLoad, kScanEverySec, kScanSlowestSec);
        m_diag.scanMs = took * 1000.0;
        m_diag.worstScanMs = (std::max)(m_diag.worstScanMs, m_diag.scanMs);
        m_diag.scanEvery = m_scanEvery;

        for (uint64_t serial : m_tracker.TakeNewDrops()) {
            const UC::Drop* d = m_tracker.FindDrop(serial);
            if (!d || (d->IsUnique() && !m_settings.notify && m_settings.uniques.empty() && m_settings.tracked.empty())) continue;
            UcUi::Toast t;
            t.serial = serial;
            t.seenAt = now;
            m_toasts.push_back(t);
        }
        UpdateToasts(now);
        RepriceIfNeeded();
        Persist(now, false);
        if (now - m_lastPathsSave >= kPathsSaveSec) {
            m_lastPathsSave = now;
            SavePathsIfChanged();
        }
    }

    bool IsTracked(const UC::GroundFind& g) const {
        if (g.kind == UC::kKindUnique) return true;
        return UC::IsTrackedStackable(m_trackedSet, g.english, g.nameFromHost, g.path, g.baseName);
    }

    void ScanGround(const PluginSDK::Snapshot& snap, double now, std::vector<UC::GroundFind>& finds) {
        m_items.clear();
        m_diag.posGrid = m_diag.posWorld = m_diag.posRender = m_diag.posNone = 0;
        const float conv = snap.WorldToGridConvertor;
        const float px = snap.Player.GridPositionX, py = snap.Player.GridPositionY;
        int renderReads = 0;
        for (const PluginSDK::Entity& e : snap.Entities) {
            // IsValid as PickMyLoot: an entity out of range may linger with a stale address. A
            // label the loot filter hides does not make an item invalid (PickMyLoot sees those).
            if (!e.IsValid || e.EntityType != PluginSDK::EntityType::Item || e.Address == 0) continue;
            if (e.EntitySubtype == PluginSDK::EntitySubtype::InventoryItem) continue;
            UC::GroundItem g;
            g.id = e.Id;
            g.address = e.Address;
            // The position: grid cells; else the world position over the world-to-grid ratio;
            // else the Render component's (an item seen before its position was published).
            if (e.GridPositionX != 0.0f || e.GridPositionY != 0.0f) {
                g.hasPos = true;
                g.posX = e.GridPositionX;
                g.posY = e.GridPositionY;
                ++m_diag.posGrid;
            } else if ((e.WorldX != 0.0f || e.WorldY != 0.0f) && conv > 0.0f) {
                g.hasPos = true;
                g.posX = e.WorldX / conv;
                g.posY = e.WorldY / conv;
                ++m_diag.posWorld;
            } else if (e.Components.HasRender() && conv > 0.0f && renderReads < kRenderReadsPerScan) {
                ++renderReads;
                const PluginSDK::Render r = ctx()->Components.ReadRender(e.Components.Render);
                if (r.Valid && (r.WorldX != 0.0f || r.WorldY != 0.0f)) {
                    g.hasPos = true;
                    g.posX = r.WorldX / conv;
                    g.posY = r.WorldY / conv;
                    ++m_diag.posRender;
                } else {
                    ++m_diag.posNone;
                }
            } else {
                ++m_diag.posNone;
            }
            if (g.hasPos) {
                const float dx = g.posX - px, dy = g.posY - py;
                g.distSq = dx * dx + dy * dy;
            } else {
                g.distSq = 1e12f;   // read after the items whose place is known
            }
            m_items.push_back(g);
        }
        const PluginSDK::Context* c = ctx();
        m_resolver.Update(
            snap.AreaChangeCounter, c->Prices.GetRevision(), m_items, now,
            [c](const UC::GroundItem& g) { return ReadGroundItem(c, g); },
            [c](const UC::GroundItem& g, const UC::GroundFind& gf) { return ReadIdentity(c, g, gf); }, finds);

        // Items on the ground and not one of them readable for a while: the host cannot read them.
        const UC::ScanStats& st = m_resolver.Stats();
        m_diag.stats = st;
        if (st.items > 0 && st.resolved == 0) {
            if (m_unreadableSince < 0.0) m_unreadableSince = now;
        } else {
            m_unreadableSince = -1.0;
        }
        m_diag.unreadable = m_unreadableSince >= 0.0 && now - m_unreadableSince >= kUnreadableWarnSec;
    }

    // The backpack's units per item path, for the player's own drops (UniqueTracker). A request,
    // then its result a moment later (FarmCounter's LootScanner): the same published scan is
    // never read twice.
    void ReadBackpack(const PluginSDK::Snapshot& snap, double now) {
        if (!m_settings.ignoreOwnDrops || !snap.IsAttached || snap.State != PluginSDK::GameState::InGame) return;
        if (!m_backpackAsked) {
            if (now - m_lastBackpack < kBackpackEverySec) return;
            ctx()->Inventory.Scan(kBackpackId);
            m_lastBackpack = now;
            m_backpackAsked = true;
            return;
        }
        if (now - m_lastBackpack < 0.05) return;
        const PluginSDK::InventorySnapshot bag = ctx()->Inventory.ReadSnapshot(kBackpackId);
        if (!bag.Supported) {
            m_backpackAsked = false;
            return;
        }
        if (!bag.Ready || bag.ScanStamp == m_backpackStamp || bag.AreaChangeCounter != snap.AreaChangeCounter) {
            if (now - m_lastBackpack > 2.0 * kBackpackEverySec) m_backpackAsked = false;   // ask again
            return;
        }
        m_backpackAsked = false;
        m_backpackStamp = bag.ScanStamp;
        std::unordered_map<std::string, int> units;
        for (const PluginSDK::InventoryItem& item : bag.Value.Items)
            if (!item.Path.empty()) units[item.Path] += (std::max)(1, item.StackCount);
        m_diag.backpackItems = static_cast<int>(bag.Value.Items.size());
        m_tracker.NoteBackpack(units, now);
    }

    // ---- The event log -------------------------------------------------------------

    // What the tracker decided, with the time from the first sighting: config/events.log and the
    // diagnostics. A wrong count can be followed from there.
    void NoteEvents() {
        for (const UC::SoundReport& r : m_sounds.TakeReports()) {
            LogLine(UcText::Num("%-32s", !r.played ? "sound FAILED" : r.error.empty() ? "sound played" : "another sound played") + r.file +
                    (r.error.empty() ? "" : "  " + r.error));
            m_diag.soundError = r.error.empty() ? std::string() : r.file + ": " + r.error;
        }
        for (const UC::TrackEvent& e : m_tracker.TakeEvents()) {
            std::string line = UcText::Num("%-32s", UC::EventName(e.kind)) + e.name;
            if (e.stack > 1) line += UcText::Num(" x%d", e.stack);
            if (e.id != 0) line += UcText::Num("  id %u", e.id);
            if (e.hasPos) line += UcText::Num("  at %d,%d", e.x, e.y);
            if (e.id != 0) line += UcText::Num("  after %.2f s", e.ageSec);
            LogLine(line);
        }
        if (const int lost = m_resolver.LostUnread(); lost > m_lostLogged) {
            LogLine(UcText::Num("%-32s", "gone before it could be read") + UcText::Num("%d item(s)", lost - m_lostLogged));
            m_lostLogged = lost;
        }
        FlushLog();
    }

    void LogLine(const std::string& text) {
        const std::time_t t = std::time(nullptr);
        std::tm tm{};
        localtime_s(&tm, &t);
        const std::string clock = UcText::Num("%02d:%02d:%02d ", tm.tm_hour, tm.tm_min, tm.tm_sec);
        m_diag.events.push_back(clock + text);
        if (m_diag.events.size() > kEventsShown) m_diag.events.erase(m_diag.events.begin());
        if (m_settings.writeLog)
            m_logLines += UcText::Num("%04d-%02d-%02d ", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday) + clock + text + "\n";
    }

    // One write per scan at most, and none while nothing happens.
    void FlushLog() {
        if (m_logLines.empty()) return;
        const std::string lines = std::move(m_logLines);
        m_logLines.clear();
        const auto file = ConfigFile("events.log");
        if (file.empty()) return;
        std::error_code ec;
        std::filesystem::create_directories(file.parent_path(), ec);
        const uintmax_t size = std::filesystem::file_size(file, ec);
        if (!ec && size > kLogMaxBytes) std::filesystem::rename(file, ConfigFile("events.old.log"), ec);
        std::ofstream out(file, std::ios::binary | std::ios::app);
        out << lines;
    }

    static std::string Utf8(const std::filesystem::path& p) {
        const std::u8string s = p.u8string();
        return std::string(reinterpret_cast<const char*>(s.data()), s.size());
    }

    // The outcome of a write: a failure is logged once and shown, never swallowed.
    void Saved(bool ok, const char* name) {
        if (ok) {
            m_diag.savedAt = UnixNow();
            if (m_diag.saveError == name) m_diag.saveError.clear();
            return;
        }
        if (m_diag.saveError == name) return;
        m_diag.saveError = name;
        ctx()->Log.Info((std::string("UniqueCounter: cannot write ") + name + " in " + m_diag.configDir).c_str());
    }

    static bool SameMods(const std::vector<UC::MapMod>& a, const std::vector<UC::MapMod>& b) {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i)
            if (a[i].statId != b[i].statId || a[i].value != b[i].value || a[i].text != b[i].text) return false;
        return true;
    }

    // The area's modifiers: shown in the diagnostics, kept with the map once two reads
    // kModsEverySec apart agree in its own area (a list still filling in is never kept).
    void ReadMapMods(const PluginSDK::Snapshot& snap, double now) {
        if (now - m_lastModsRead < kModsEverySec) return;
        m_lastModsRead = now;
        if (!snap.IsAttached || snap.State != PluginSDK::GameState::InGame) return;
        m_diag.liveMods.clear();
        for (const auto& m : ctx()->Game.GetAreaMods()) m_diag.liveMods.push_back({ m.statId, m.value, m.text });
        const bool wanted = m_tracker.InRun() && !m_tracker.Current().modsRead &&
                            snap.CurrentAreaHash == m_tracker.Current().areaHash;
        if (wanted && !m_diag.liveMods.empty() && m_pendingModsHash == snap.CurrentAreaHash &&
            SameMods(m_pendingMods, m_diag.liveMods))
            m_tracker.SetMapMods(snap.CurrentAreaHash, m_diag.liveMods);
        m_pendingMods = m_diag.liveMods;
        m_pendingModsHash = snap.CurrentAreaHash;
    }

    // A later price for the drops that wait for one: a unique by its name once the price list is
    // there (unique categories only); a stackable by its path's by-item answer only (a name
    // lookup could match another currency - "Perfect Chaos Orb" as "Chaos Orb").
    void RepriceIfNeeded() {
        const uint64_t revision = ctx()->Prices.GetRevision();
        const bool loaded = ctx()->Prices.GetStatus().loaded;
        const uint64_t answers = m_resolver.PathAnswers();
        if (revision == m_priceRevision && loaded == m_pricesLoaded && answers == m_pathAnswers) return;
        m_priceRevision = revision;
        m_pricesLoaded = loaded;
        m_pathAnswers = answers;
        if (!loaded) return;
        m_priceByName.clear();
        m_tracker.RepricePending([this](const UC::Drop& d) -> std::optional<double> {
            if (!d.IsUnique()) {
                const auto& paths = m_resolver.Paths();
                const auto it = paths.find(d.path);
                if (it == paths.end() || !it->second.answered || !it->second.fromHost) return std::nullopt;
                if (it->second.priceLater) return std::nullopt;
                return it->second.unitChaos;
            }
            const std::string& name = d.PriceName();
            if (name.empty()) return 0.0;   // nothing to look it up by: no price
            if (const auto it = m_priceByName.find(name); it != m_priceByName.end()) return it->second;
            const PluginSDK::PriceResult p = ctx()->Prices.LookupPrice(name);
            const double chaos = (p.found && IsUniqueCategory(p.category)) ? static_cast<double>(p.chaos) : 0.0;
            m_priceByName.emplace(name, chaos);
            return chaos;
        });
    }

    // ---- Notifications ----------------------------------------------------------

    // The line of a list the drop is on: what to do about it.
    const UC::Listed* ListedOf(const UC::Drop& d) const {
        if (d.IsUnique()) {   // also when it was typed into the currency's list
            const UC::Listed* l = UC::FindListedUnique(m_settings.uniques, { d.name, d.shown });
            return l ? l : UC::FindListedUnique(m_settings.tracked, { d.name, d.shown });
        }
        return UC::FindListed(m_settings.tracked, { d.name, UC::SeedName(d.path), d.base });
    }
    // Its sound, once a drop, as soon as its name is known.
    const UC::Listed* Sound(UcUi::Toast& t, const UC::Drop& d) {
        const UC::Listed* l = ListedOf(d);
        if (l && !t.sounded) {
            t.sounded = true;
            LogLine(UcText::Num("%-32s", "on the list") + l->name + (l->show ? "" : "  not shown") +
                    (l->sound.empty() ? "  no sound" : "  sound " + l->sound) +
                    (l->sound.empty() || m_settings.soundVolume > 0 ? "" : "  volume 0"));
            m_sounds.Play(l->sound, m_settings.soundVolume);
        }
        return l;
    }

    void UpdateToasts(double now) {
        const UcUi::View v = MakeView();
        for (auto it = m_toasts.begin(); it != m_toasts.end();) {
            UcUi::Toast& t = *it;
            if (t.shownAt >= 0.0) {
                const UC::Drop* shown = m_tracker.FindDrop(t.serial);
                if (shown && t.serial != 0 && !t.sounded && Sound(t, *shown)) t.name = UcUi::DropName(*shown);   // named only now
                if (shown && shown->stack > t.stack) {   // the pile grew: shown anew with its size
                    t.stack = shown->stack;
                    t.price = shown->Value() > 0.0 ? UcUi::FormatValue(shown->Value(), v) : std::string();
                    t.shownAt = now;
                }
                if (now - t.shownAt > m_settings.notifySeconds) it = m_toasts.erase(it);
                else ++it;
                continue;
            }
            const UC::Drop* d = m_tracker.FindDrop(t.serial);
            if (!d) {   // reset away, or a new run
                it = m_toasts.erase(it);
                continue;
            }
            const bool known = (!d->name.empty() && (d->unitChaos > 0.0 || d->priceState != UC::kPricePending)) ||
                               now - t.seenAt >= kToastWaitSec;
            if (!known) {
                ++it;
                continue;
            }
            const UC::Listed* listed = Sound(t, *d);
            const int tier = d->IsUnique() ? UC::TierOf(d->unitChaos, m_settings.thresholds, m_rates) : UC::kTierUnpriced;
            const bool show = listed ? listed->show
                                     : d->IsUnique() && m_settings.notify && UC::TierPasses(tier, m_settings.notifyMinTier);
            if (!show) {
                const bool wait = d->IsUnique() && d->PriceName().empty() && !m_settings.uniques.empty() &&
                                  now - t.seenAt < kNameWaitSec;
                if (wait) ++it;
                else it = m_toasts.erase(it);
                continue;
            }
            t.shownAt = now;
            t.kind = d->kind;
            t.tier = tier;
            t.name = UcUi::DropName(*d);
            t.iconName = UcUi::IconName(v, *d);
            t.base = d->base;
            t.stack = d->stack;
            t.price = d->Value() > 0.0 ? UcUi::FormatValue(d->Value(), v) : std::string();
            ++it;
        }
        while (m_toasts.size() > 32) m_toasts.erase(m_toasts.begin());
    }

    void PushTestToast() {
        UcUi::Toast t;
        t.shownAt = SteadySeconds();
        t.kind = UC::kKindUnique;
        t.tier = UC::kTier1;
        t.name = I18n::Tr("toast_test_name");
        t.base = I18n::Tr("toast_test_base");
        t.iconName = "Divine Orb";
        t.price = UcUi::FormatValue(m_rates.divineInChaos * 2.0, MakeView());
        m_toasts.push_back(t);
    }

    // ---- Files ------------------------------------------------------------------

    std::filesystem::path ConfigFile(const char* name) const {
        const std::filesystem::path dir = DirectoryPath();
        if (dir.empty()) return {};
        return dir / "config" / name;
    }

    // The history at once; the current map at most every 2 s (a currency pile adds drops several
    // times a second), at once when the map was suspended or ended, and every 30 s for its time.
    void Persist(double now, bool force) {
        if (m_tracker.ConsumeHistoryChanged()) {
            force = true;
            const auto file = ConfigFile("history.txt");
            Saved(!file.empty() && m_tracker.SaveHistory(file), "history.txt");
        }
        if (m_tracker.ConsumeCurrentChanged()) m_currentSaves.Mark();
        const bool inRun = m_tracker.InRun();
        if (inRun != m_wasInRun) {
            m_wasInRun = inRun;
            force = true;
            m_currentSaves.Mark();
        }
        if (inRun && now - m_lastPeriodicSave >= kPeriodicSaveSec) {
            m_lastPeriodicSave = now;
            m_currentSaves.Mark();
        }
        if (m_currentSaves.Due(now, force)) {
            const auto file = ConfigFile("current.txt");
            Saved(!file.empty() && m_tracker.SaveCurrent(file), "current.txt");
        }
    }

    // History and the current (possibly suspended) map.
    void SaveState() {
        if (!m_stateLoaded) return;   // never overwrite the files with an empty state
        m_tracker.ConsumeHistoryChanged();
        m_tracker.ConsumeCurrentChanged();
        m_currentSaves.dirty = false;
        const auto history = ConfigFile("history.txt");
        const auto current = ConfigFile("current.txt");
        Saved(!history.empty() && m_tracker.SaveHistory(history), "history.txt");
        Saved(!current.empty() && m_tracker.SaveCurrent(current), "current.txt");
    }

    // The stackable paths the host named (config/currency_paths.txt: "path<TAB>name" lines).
    void LoadPaths() {
        const auto file = ConfigFile("currency_paths.txt");
        if (file.empty()) return;
        std::ifstream in(file, std::ios::binary);
        if (!in.is_open()) return;
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty() || line[0] == '#') continue;
            const size_t tab = line.find('\t');
            if (tab == std::string::npos) continue;
            m_resolver.SetKnownName(line.substr(0, tab), line.substr(tab + 1));
        }
    }

    size_t HostNamedPaths() const {
        size_t n = 0;
        for (const auto& kv : m_resolver.Paths()) n += kv.second.fromHost ? 1 : 0;
        return n;
    }

    void SavePathsIfChanged() {
        const size_t named = HostNamedPaths();
        if (named == m_savedPaths) return;
        SavePaths();
    }

    void SavePaths() {
        const auto file = ConfigFile("currency_paths.txt");
        if (file.empty() || !m_stateLoaded) return;
        std::string text = "# UniqueCounter currency paths v1 (path, the host's English name)\n";
        size_t named = 0;
        for (const auto& [path, p] : m_resolver.Paths()) {
            if (!p.fromHost || p.english.empty()) continue;
            text += path + '\t' + p.english + '\n';
            ++named;
        }
        std::error_code ec;
        std::filesystem::create_directories(file.parent_path(), ec);
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) return;
        out << text;
        m_savedPaths = named;
    }

    void WriteSettings() {
        const auto file = ConfigFile("settings.txt");
        if (file.empty()) return;
        std::error_code ec;
        std::filesystem::create_directories(file.parent_path(), ec);
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) return;
        const UcUi::Settings& s = m_settings;
        out << "ShowWindow=" << (s.showWindow ? 1 : 0) << "\n";
        out << "WindowAlpha=" << FloatText(s.windowAlpha) << "\n";
        out << "ToggleKey=" << s.toggleKey << "\n";
        out << "Corner=" << s.corner << "\n";
        out << "OffsetX=" << s.offsetX << "\n";
        out << "OffsetY=" << s.offsetY << "\n";
        out << "Locked=" << (s.locked ? 1 : 0) << "\n";
        out << "HudScale=" << FloatText(s.hudScale) << "\n";
        out << "HideOnHover=" << (s.hideOnHover ? 1 : 0) << "\n";
        out << "HudRows=" << s.hudRows << "\n";
        out << "HudPerHour=" << (s.hudPerHour ? 1 : 0) << "\n";
        out << "HudToday=" << (s.hudToday ? 1 : 0) << "\n";
        out << "IgnoreOwnDrops=" << (s.ignoreOwnDrops ? 1 : 0) << "\n";
        out << "WriteLog=" << (s.writeLog ? 1 : 0) << "\n";
        out << "ShowIcons=" << (s.showIcons ? 1 : 0) << "\n";
        out << "ValueMode=" << s.valueMode << "\n";
        for (int i = 0; i < 3; ++i) {
            out << "Tier" << (i + 1) << "Value=" << FloatText(s.thresholds[i].value) << "\n";
            out << "Tier" << (i + 1) << "Unit=" << s.thresholds[i].unit << "\n";
        }
        out << "Notify=" << (s.notify ? 1 : 0) << "\n";
        out << "NotifyMinTier=" << s.notifyMinTier << "\n";
        out << "SoundVolume=" << s.soundVolume << "\n";
        out << "HudReset=" << (s.hudReset ? 1 : 0) << "\n";
        out << "NotifySeconds=" << FloatText(s.notifySeconds) << "\n";
        out << "NotifyPosition=" << s.notifyPercent << "\n";
        out << "StatsPeriod=" << s.statsPeriod << "\n";
        out << UC::ListsText({ s.tracked, s.uniques });
    }

    void LoadSettings() {
        const auto file = ConfigFile("settings.txt");
        if (file.empty()) return;
        std::ifstream in(file, std::ios::binary);
        if (!in.is_open()) return;
        UcUi::Settings& s = m_settings;
        UC::ListsReader lists;
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const size_t eq = line.find('=');
            if (eq == std::string::npos) continue;
            const std::string key = line.substr(0, eq);
            const std::string val = line.substr(eq + 1);
            int i = 0;
            float f = 0.0f;
            if (lists.Line(key, val)) continue;
            if (key == "ShowWindow") s.showWindow = (val == "1");
            else if (key == "ShowIcons") s.showIcons = (val == "1");
            else if (key == "Notify") s.notify = (val == "1");
            else if (key == "HudReset") s.hudReset = (val == "1");
            else if (key == "SoundVolume" && ParseInt(val, i)) s.soundVolume = std::clamp(i, 0, 100);
            else if (key == "Locked") s.locked = (val == "1");
            else if (key == "HideOnHover") s.hideOnHover = (val == "1");
            else if (key == "HudPerHour") s.hudPerHour = (val == "1");
            else if (key == "HudToday") s.hudToday = (val == "1");
            else if (key == "IgnoreOwnDrops") s.ignoreOwnDrops = (val == "1");
            else if (key == "WriteLog") s.writeLog = (val == "1");
            else if (key == "Corner" && ParseInt(val, i)) s.corner = std::clamp(i, 0, UcUi::kCornerCount - 1);
            else if (key == "OffsetX" && ParseInt(val, i)) s.offsetX = std::clamp(i, 0, 16384);
            else if (key == "OffsetY" && ParseInt(val, i)) s.offsetY = std::clamp(i, 0, 16384);
            else if (key == "HudScale" && ParseFloat(val, f)) s.hudScale = std::clamp(f, 0.7f, 1.8f);
            else if (key == "HudRows" && ParseInt(val, i)) s.hudRows = std::clamp(i, 0, 30);
            else if (key == "WindowAlpha" && ParseFloat(val, f)) s.windowAlpha = std::clamp(f, 0.0f, 1.0f);
            else if (key == "ToggleKey" && ParseInt(val, i)) s.toggleKey = std::clamp(i, 0, 0xFE);
            else if (key == "ValueMode" && ParseInt(val, i)) s.valueMode = std::clamp(i, 0, 2);
            else if (key == "NotifyMinTier" && ParseInt(val, i)) s.notifyMinTier = std::clamp(i, 0, 3);
            else if (key == "NotifySeconds" && ParseFloat(val, f)) s.notifySeconds = std::clamp(f, 3.0f, 20.0f);
            else if (key == "NotifyPosition" && ParseInt(val, i)) s.notifyPercent = std::clamp(i, 2, 80);
            else if (key == "StatsPeriod" && ParseInt(val, i)) s.statsPeriod = std::clamp(i, 0, UC::kPeriodCount - 1);
            else {
                for (int t = 0; t < 3; ++t) {
                    const std::string prefix = "Tier" + std::to_string(t + 1);
                    if (key == prefix + "Value" && ParseFloat(val, f)) s.thresholds[t].value = std::clamp(f, 0.1f, 1000.0f);
                    else if (key == prefix + "Unit" && ParseInt(val, i)) s.thresholds[t].unit = std::clamp(i, 0, 1);
                }
            }
        }
        UC::Lists read = lists.Take();
        s.tracked = std::move(read.tracked);
        s.uniques = std::move(read.uniques);
    }

    // ---- State ------------------------------------------------------------------

    UC::UniqueTracker m_tracker;
    UC::ItemResolver m_resolver;
    UC::TrackedSet m_trackedSet;
    UcUi::Settings m_settings;
    UcUi::Diag m_diag;
    UcUi::IconCache m_icons;
    UcUi::StatsPage m_statsPage;
    UcUi::HudState m_hud;
    UC::SoundPlayer m_sounds;
    std::vector<std::string> m_soundFiles;
    double m_soundsListedAt = -1e9;
    double m_pageDrawnAt = -1e9;
    double m_scanEvery = kScanEverySec;
    double m_scanCost = 0.0;
    int m_lostLogged = 0;
    double m_lastBackpack = -1e9;
    bool m_backpackAsked = false;
    uint64_t m_backpackStamp = 0;
    std::vector<UcUi::Toast> m_toasts;
    std::vector<UC::GroundItem> m_items;
    std::vector<UC::GroundFind> m_finds;
    std::vector<UC::MapMod> m_pendingMods;   // the last read of the area's modifiers
    std::string m_pendingModsHash;
    std::string m_logLines;                  // events.log, not written yet
    UC::Rates m_rates;
    UC::SaveThrottle m_currentSaves;
    bool m_stateLoaded = false;
    bool m_attached = false;
    bool m_wasInRun = false;
    bool m_toggleKeyDown = false;
    double m_lastScan = -1.0;
    double m_lastPeriodicSave = 0.0;
    double m_lastModsRead = -1e9;
    double m_lastPathsSave = 0.0;
    double m_unreadableSince = -1.0;
    size_t m_savedPaths = 0;
    uint64_t m_priceRevision = ~0ull;
    bool m_pricesLoaded = false;
    uint64_t m_pathAnswers = ~0ull;
    std::unordered_map<std::string, double> m_priceByName;
};

// ============================================================================
// v6 factory exports
// ============================================================================

extern "C" PLUGIN_API PluginSDK::Plugin* CreatePlugin() {
    return new UniqueCounterPlugin();
}

extern "C" PLUGIN_API void DestroyPlugin(PluginSDK::Plugin* plugin) {
    delete plugin;
}

// Plugin info: the host checks it before CreatePlugin.
POEFIXER_PLUGIN_INFO(
    "UniqueCounter",
    "Drop Counter",
    "1.4.2",
    "Alex D.",
    "Counts the uniques and high-tier currency that drop on each map, even ones your loot filter hides, with prices, map history, statistics and charts.")
