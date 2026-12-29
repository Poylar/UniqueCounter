// Ui.h - what the plugin's views share: settings, toasts, diagnostics, the view context, the
// actions a view asks of the plugin, formatting and colours.
//
// Views: the HUD window and the drop notifications (Hud.cpp, in-game overlay, DrawUI), and the
// plugin page in the POE2Fixer menu (StatsPage.cpp + SettingsPage.cpp, DrawSettings): the
// statistics live there, as in FarmCounter, because the menu takes the mouse.
#pragma once

#include "../../../../POEFixer/plugin_sdk/PluginSDK.h"
#include "../../../../POEFixer/imgui/imgui.h"

#include "../Currency.h"
#include "../ItemResolver.h"
#include "../Stats.h"
#include "../Text.h"
#include "../Tiers.h"
#include "../UniqueTracker.h"
#include "../ZoneCatalog.h"

#include <cstdint>
#include <string>
#include <vector>

namespace UcUi {

namespace UC = UniqueCounter;
namespace I18n = PluginSDK::I18n;

class IconCache;

enum Corner : int { kTopLeft = 0, kTopRight = 1, kBottomLeft = 2, kBottomRight = 3, kCornerCount = 4 };
inline constexpr int kDefaultOffsetX = 60, kDefaultOffsetY = 200;

struct Settings {
    bool showWindow = true;
    // The HUD's place: the distance of its corner from the same corner of the game window.
    int corner = kTopLeft;
    int offsetX = kDefaultOffsetX, offsetY = kDefaultOffsetY;
    bool locked = false;         // not moved by the mouse
    float windowAlpha = 0.70f;   // its background, 0 = none
    float hudScale = 1.0f;       // its text
    bool hideOnHover = true;     // it gives way while the cursor is over it (FarmCounter)
    int toggleKey = 0;           // Windows virtual-key code, 0 = none
    int hudRows = 8;             // the list's lines (0 = no list)
    bool hudPerHour = true;
    bool hudToday = true;
    bool showIcons = true;
    bool ignoreOwnDrops = false;
    bool writeLog = true;
    int valueMode = UC::kValueAuto;
    UC::TierThresholds thresholds = UC::kDefaultThresholds;
    bool notify = true;          // uniques
    int notifyMinTier = 0;
    float notifySeconds = 8.0f;
    int notifyPercent = 18;      // the notifications' top, in % of the game window height
    std::vector<UC::Listed> tracked = UC::DefaultTracked();
    std::vector<UC::Listed> uniques;   // the player waits for these: always shown, with a sound
    int soundVolume = 70;
    bool hudReset = true;              // the small reset button of the HUD
    int statsPeriod = UC::kPeriodToday;
};

struct Toast {
    uint64_t serial = 0;         // the tracker's drop (0: the test toast)
    double seenAt = 0.0;
    double shownAt = -1.0;       // < 0: waiting for its name / price
    int kind = UC::kKindUnique;
    int tier = UC::kTierUnpriced;
    std::string name, base, price, iconName;
    int stack = 1;
    bool sounded = false;        // its line of a list was looked up
};

// What the diagnostics show, filled by the plugin each scan.
struct Diag {
    UC::ScanStats stats;
    double scanMs = 0.0;
    bool unreadable = false;
    std::vector<UC::GroundFind> inView;   // every unique and stackable in view (tracked or not)
    int posGrid = 0, posWorld = 0, posRender = 0, posNone = 0;
    double scanEvery = 0.0;               // the time between scans now, seconds
    double worstScanMs = 0.0;
    int backpackItems = -1;               // items of the last backpack read, -1 not read
    std::string soundError;               // why the last sound did not play as asked, "" it did
    std::string saveError;                // the file that could not be written, "" none
    int64_t savedAt = 0;
    std::string configDir;
    std::vector<std::string> events;      // the last decisions, newest last
    std::vector<UC::MapMod> liveMods;     // GetAreaMods of the last read
};

struct View {
    const PluginSDK::Context* ctx = nullptr;
    const UC::UniqueTracker* tracker = nullptr;
    const UC::ItemResolver* resolver = nullptr;
    Settings* settings = nullptr;
    UC::Rates rates;
    const Diag* diag = nullptr;
    IconCache* icons = nullptr;   // nullptr or not loaded: text only
    const std::vector<std::string>* sounds = nullptr;   // the files of config/sounds
    bool hostCompatible = true;
    bool attached = false;
};

// What a view asks the plugin to do after drawing.
struct Actions {
    bool settingsChanged = false;
    bool trackedChanged = false;
    bool resetAll = false;       // every map, the current one's finds and time included
    bool resetCurrent = false;
    bool testToast = false;
    std::string playSound;       // to hear it
    bool openData = false;       // the config folder with events.log
    bool openSounds = false;     // the folder in Explorer
};

// ---- Formatting ----------------------------------------------------------------------------

std::string FormatValue(double chaos, const View& v);   // "12 ex", "1.5 div"
// In one unit (UC::kUnitExalted / kUnitDivine), as a chart axis needs; the unit a chart's top
// value takes in the value mode.
std::string FormatValueUnit(double chaos, int unit, const View& v);
int UnitFor(double chaos, const View& v);
std::string FormatDuration(double seconds);             // "12:31", "1:02:03"
std::string FormatHours(double hours);                  // "3:25"
std::string FormatDate(int64_t unix);                   // local "23.12 14:05"
int64_t TodayStart(int64_t now);                        // the local midnight
std::string AreaName(const std::string& areaId);        // the zone catalog's name, else the id
std::string DropName(const UC::Drop& d);                // its name, else the shown name, else the base

// The right-aligned "reset all statistics" button with its confirmation.
void ResetAllButton(const View& v, Actions& actions);

// ---- Colours ----------------------------------------------------------------------------

ImVec4 UniqueColor();
ImVec4 CurrencyColor();
ImVec4 TierColor(int tier);
// A drop's colour: a unique by its tier, a stackable in the currency colour.
ImVec4 DropColor(const UC::Drop& d, const View& v);
bool LightTheme();

// ---- Icons (IconCache.cpp) --------------------------------------------------------------

// The name to ask an icon for, "" for none: only an exact English identity (the host price
// lookup is fuzzy and could give another item's icon for a base type or a typo). A unique by
// its host name; a stackable by a name the host gave a path, or a seed name.
std::string IconName(const View& v, const UC::Drop& d);
std::string IconNameFor(const View& v, const std::string& stackableName);

// Draws the item's icon at the cursor (size x size) and returns true; false and nothing drawn
// when it has none (yet), icons are off, or there is no device.
bool Icon(const View& v, const std::string& name, float size);
// The same into a draw list at `pos` (the notifications), with an alpha.
bool IconAt(const View& v, ImDrawList* dl, const std::string& name, const ImVec2& pos, float size, float alpha);
// The icon's width plus a gap when the item has one, else 0 (to lay out a line first).
float IconSpace(const View& v, const std::string& name, float size);

// ---- Views ------------------------------------------------------------------------------

// What the HUD keeps between frames.
struct HudState {
    ImVec2 pos{ 0.0f, 0.0f }, size{ 0.0f, 0.0f };   // the last drawn place
    bool dragging = false;
    float dragX = 0.0f, dragY = 0.0f;
    int64_t todayAt = 0;                              // today's sums, computed once a second
    int todayMaps = 0, todayUniques = 0;
    double todaySeconds = 0.0, todayValue = 0.0;
    bool asking = false;                              // the reset's question is open
    bool askingAll = false;                           // and asks once more about everything
};
// The HUD window. movable: the menu is open, the mouse drags it (else clicks go through).
void DrawHudWindow(const View& v, bool movable, HudState& state, Actions& actions);
// The drop notifications, at the top of the game, in the foreground draw list.
void DrawToasts(const std::vector<Toast>& toasts, const View& v, double nowSec);

class StatsPage {
public:
    void Draw(const View& v, Actions& actions);

private:
    void DrawSummary(const View& v, const std::vector<const UC::MapRun*>& runs);
    void DrawUniques(const View& v, const std::vector<const UC::MapRun*>& runs);
    void DrawCurrency(const View& v, const std::vector<const UC::MapRun*>& runs);
    void DrawHistory(const View& v, const std::vector<const UC::MapRun*>& runs);
    void DrawByArea(const View& v, const std::vector<const UC::MapRun*>& runs);
    void DrawRunDetails(const View& v, const UC::MapRun& run);
    void DrawCurrent(const View& v, Actions& actions);

    UC::RunKey m_runKey = UC::RunKey::Date;
    bool m_runAscending = false;
    UC::AreaKey m_areaKey = UC::AreaKey::Maps;
    bool m_areaAscending = false;
    int64_t m_selectedStart = 0;   // the selected history row (by start time + map)
    std::string m_selectedArea;
};

// The plugin page's "Settings" tab.
void DrawSettingsPage(View& v, Actions& actions);

} // namespace UcUi
