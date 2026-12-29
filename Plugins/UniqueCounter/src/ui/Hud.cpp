// Hud.cpp - the in-game window of the current map and the drop notifications (Ui.h).
//
// The window follows FarmCounter's compact layout (src/ui/Overlay.cpp): no title bar, an accent
// header with the map, its time and value, one line of figures with | between them, then a two
// column list with the prices on the right. Clicks go through it to the game; it can be moved
// while the POE2Fixer menu is open.
//
// It is the plugin's own window, not the host's informational one (PluginInfoWindow.h): the
// host alone places those, and this one has its corner and offsets in the settings. Pinned to a
// corner, it grows away from it as the list gets longer.
#include "Ui.h"

#include "../../../../POEFixer/imgui/IconsFontAwesome6.h"
#include "../../../../POEFixer/plugin_sdk/PluginUi.h"

#include <array>
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <ctime>
#include <unordered_map>

namespace UcUi {

using UcText::Num;

namespace {

// FarmCounter's palette (Theme.h).
const ImVec4 kGain(0.40f, 1.00f, 0.40f, 1.0f);
const ImVec4 kAccent(1.00f, 0.85f, 0.30f, 1.0f);
const ImVec4 kDim(0.70f, 0.70f, 0.70f, 1.0f);
const ImVec4 kFaint(0.50f, 0.50f, 0.50f, 1.0f);
const ImVec4 kText(1.0f, 1.0f, 1.0f, 1.0f);
const ImVec4 kBad(1.00f, 0.40f, 0.40f, 1.0f);

ImU32 U32(ImVec4 c, float alpha = 1.0f) {
    c.w *= alpha;
    return ImGui::ColorConvertFloat4ToU32(c);
}

void Separate() {
    ImGui::SameLine(0.0f, 8.0f);
    ImGui::TextColored(kFaint, "|");
    ImGui::SameLine(0.0f, 8.0f);
}

const char* UnitName(int unit) { return unit == UC::kUnitDivine ? "Divine Orb" : "Exalted Orb"; }

std::string Amount(double chaos, int unit, const View& v) {
    const double a = (std::max)(0.0, chaos) / (unit == UC::kUnitDivine ? v.rates.divineInChaos : v.rates.exaltedInChaos);
    return a >= 99.95 ? Num("%.0f", a) : a >= 9.995 ? Num("%.1f", a) : Num("%.2f", a);
}

// A value: the amount and its currency's icon ("div" / "ex" without one).
float ValueWidth(double chaos, const View& v) {
    const int unit = UnitFor(chaos, v);
    const float line = ImGui::GetTextLineHeight();
    const float unitW = IconSpace(v, UnitName(unit), line) > 0.0f
                            ? line + 3.0f
                            : ImGui::CalcTextSize(I18n::Tr(unit == UC::kUnitDivine ? "unit_div" : "unit_ex")).x + 4.0f;
    return ImGui::CalcTextSize(Amount(chaos, unit, v).c_str()).x + unitW;
}
void Value(double chaos, const ImVec4& color, const View& v) {
    const int unit = UnitFor(chaos, v);
    const float line = ImGui::GetTextLineHeight();
    ImGui::TextColored(color, "%s", Amount(chaos, unit, v).c_str());
    if (IconSpace(v, UnitName(unit), line) > 0.0f) {
        ImGui::SameLine(0.0f, 3.0f);
        Icon(v, UnitName(unit), line);
    } else {
        ImGui::SameLine(0.0f, 4.0f);
        ImGui::TextColored(color, "%s", unit == UC::kUnitDivine ? I18n::Tr("unit_div") : I18n::Tr("unit_ex"));
    }
}

// "Perfect Jeweller's Orb" -> "P. Jeweller's", where an item has no icon to stand for it.
std::string ShortName(std::string name) {
    if (name.rfind("Perfect ", 0) == 0) name = "P. " + name.substr(8);
    if (name.size() > 4 && name.compare(name.size() - 4, 4, " Orb") == 0) name.resize(name.size() - 4);
    return UcText::Shorten(name, 16);
}

// One line of the list: every drop of one name.
struct Row {
    std::string name, icon;
    ImVec4 color;
    int count = 0;
    double value = 0.0;
    bool unique = false;
    size_t last = 0;   // its newest drop
};

std::vector<Row> Rows(const UC::MapRun& run, const View& v) {
    std::vector<Row> rows;
    std::unordered_map<std::string, size_t> at;
    for (size_t i = 0; i < run.drops.size(); ++i) {
        const UC::Drop& d = run.drops[i];
        const std::string name = DropName(d);
        const auto [it, added] = at.try_emplace((d.IsUnique() ? "u" : "s") + UC::LowerAscii(name), rows.size());
        if (added) {
            rows.emplace_back();
            rows.back().name = name;
            rows.back().unique = d.IsUnique();
        }
        Row& r = rows[it->second];
        r.color = DropColor(d, v);
        if (r.icon.empty()) r.icon = IconName(v, d);
        r.count += d.stack;
        r.value += d.Value();
        r.last = i;
    }
    std::stable_sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) {
        if (a.value != b.value) return a.value > b.value;
        return a.last > b.last;
    });
    return rows;
}

void Header(const View& v, const UC::MapRun* run, bool paused) {
    const float line = ImGui::GetTextLineHeight();
    const ImVec2 win = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
    const float padY = 3.0f, height = line + padY * 2.0f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(win, ImVec2(win.x + size.x, win.y + size.y), false);
    dl->AddRectFilled(win, ImVec2(win.x + size.x, win.y + height), U32(kAccent, 0.18f), ImGui::GetStyle().WindowRounding,
                      ImDrawFlags_RoundCornersTop);
    dl->PopClipRect();
    ImGui::SetCursorScreenPos(ImVec2(win.x + ImGui::GetStyle().WindowPadding.x, win.y + padY));
    ImGui::TextColored(paused ? kDim : kAccent, "%s", paused ? ICON_FA_PAUSE : ICON_FA_MAP);
    ImGui::SameLine(0.0f, 5.0f);
    if (!run) {
        ImGui::TextColored(kDim, "%s", v.attached ? I18n::Tr("window_no_run") : I18n::Tr("window_not_attached"));
    } else {
        ImGui::TextColored(paused ? kDim : kText, "%s", AreaName(run->areaId).c_str());
        ImGui::SameLine(0.0f, 6.0f);
        ImGui::TextColored(kDim, "(%s)", FormatDuration(run->seconds).c_str());
        ImGui::SameLine(0.0f, 10.0f);
        Value(run->Value(), run->Value() > 0.0 ? kGain : kDim, v);
    }
    if (v.settings->hudReset) {   // room for the reset button
        ImGui::SameLine(0.0f, 8.0f);
        ImGui::Dummy(ImVec2(line, line));
    }
    ImGui::SetCursorScreenPos(ImVec2(win.x + ImGui::GetStyle().WindowPadding.x, win.y + height + 5.0f));
}

// uniques | each tracked currency that dropped | value per hour
void MapLine(const View& v, const UC::MapRun& run) {
    const Settings& s = *v.settings;
    const float line = ImGui::GetTextLineHeight();
    const int uniques = run.Uniques();
    ImGui::TextColored(uniques > 0 ? UniqueColor() : kFaint, "%s", ICON_FA_GEM);
    ImGui::SameLine(0.0f, 4.0f);
    ImGui::TextColored(uniques > 0 ? kText : kDim, "%d", uniques);
    // The ones worth something, by tier: "T1 1  T3 2".
    std::array<int, UC::kTierCount> tiers{};
    for (const UC::Drop& d : run.drops)
        if (d.IsUnique()) ++tiers[static_cast<size_t>(UC::TierOf(d.unitChaos, s.thresholds, v.rates))];
    const char* names[3] = { I18n::Tr("tier_1"), I18n::Tr("tier_2"), I18n::Tr("tier_3") };
    for (int i = 0; i < 3; ++i) {
        if (tiers[static_cast<size_t>(i)] == 0) continue;
        ImGui::SameLine(0.0f, 7.0f);
        ImGui::TextColored(TierColor(i), "%s", (std::string(names[i]) + Num(":%d", tiers[static_cast<size_t>(i)])).c_str());
    }
    for (const UC::Listed& l : s.tracked) {
        const std::string name = UC::Trim(l.name);
        const int units = name.empty() ? 0 : run.Count(name);
        if (units == 0) continue;
        Separate();
        if (!Icon(v, IconNameFor(v, name), line)) ImGui::TextColored(CurrencyColor(), "%s", ShortName(name).c_str());
        ImGui::SameLine(0.0f, 4.0f);
        ImGui::TextColored(kText, "%d", units);
    }
    if (s.hudPerHour && run.seconds >= 60.0 && run.Value() > 0.0) {
        Separate();
        ImGui::TextColored(kGain, "%s", ICON_FA_ARROW_TREND_UP);
        ImGui::SameLine(0.0f, 4.0f);
        Value(run.Value() * 3600.0 / run.seconds, kGain, v);
        ImGui::SameLine(0.0f, 2.0f);
        ImGui::TextColored(kGain, "%s", I18n::Tr("hud_per_hour"));
    }
}

// Today's finished maps and this one: time | maps | uniques | value.
void TodayLine(const View& v, HudState& state, const UC::MapRun* run) {
    const int64_t now = static_cast<int64_t>(std::time(nullptr));
    if (now != state.todayAt) {   // once a second
        state.todayAt = now;
        state.todayMaps = state.todayUniques = 0;
        state.todaySeconds = state.todayValue = 0.0;
        for (const UC::MapRun* r : UC::InPeriod(v.tracker->History(), TodayStart(now))) {
            ++state.todayMaps;
            state.todayUniques += r->Uniques();
            state.todaySeconds += r->seconds;
            state.todayValue += r->Value();
        }
    }
    const bool add = run && run->isMap;
    ImGui::TextColored(kDim, "%s", I18n::Tr("hud_today"));
    ImGui::SameLine(0.0f, 6.0f);
    ImGui::TextColored(kText, "%s", FormatHours((state.todaySeconds + (add ? run->seconds : 0.0)) / 3600.0).c_str());
    Separate();
    ImGui::TextColored(kDim, "%s", ICON_FA_MAP);
    ImGui::SameLine(0.0f, 4.0f);
    ImGui::TextColored(kText, "%d", state.todayMaps + (add ? 1 : 0));
    Separate();
    ImGui::TextColored(kDim, "%s", ICON_FA_GEM);
    ImGui::SameLine(0.0f, 4.0f);
    ImGui::TextColored(kText, "%d", state.todayUniques + (add ? run->Uniques() : 0));
    Separate();
    Value(state.todayValue + (add ? run->Value() : 0.0), kGain, v);
}

void List(const View& v, const UC::MapRun& run) {
    const int limit = v.settings->hudRows;
    if (limit <= 0) return;
    ImGui::Separator();
    if (run.drops.empty()) {
        ImGui::TextColored(kFaint, "%s", I18n::Tr("hud_empty"));
        return;
    }
    const std::vector<Row> rows = Rows(run, v);
    const float line = ImGui::GetTextLineHeight();
    float priceW = 0.0f;
    const size_t shown = (std::min)(rows.size(), static_cast<size_t>(limit));
    for (size_t i = 0; i < shown; ++i)
        if (rows[i].value > 0.0) priceW = (std::max)(priceW, ValueWidth(rows[i].value, v));
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(4.0f, 1.0f));
    if (ImGui::BeginTable("##hudList", 2, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoBordersInBody |
                                              ImGuiTableFlags_NoPadOuterX)) {
        ImGui::TableSetupColumn("##name", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("##price", ImGuiTableColumnFlags_WidthFixed, (std::max)(priceW, line * 3.0f));
        for (size_t i = 0; i < shown; ++i) {
            const Row& r = rows[i];
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            if (Icon(v, r.icon, line)) {
                ImGui::SameLine(0.0f, 4.0f);
            } else {
                ImGui::TextColored(r.color, "%s", r.unique ? ICON_FA_GEM : ICON_FA_COINS);
                ImGui::SameLine(0.0f, 4.0f);
            }
            const std::string name = UcText::Shorten(r.name, 30);
            if (r.count > 1) ImGui::TextColored(r.color, "%s  %s", name.c_str(), Num("x%d", r.count).c_str());
            else ImGui::TextColored(r.color, "%s", name.c_str());
            ImGui::TableNextColumn();
            if (r.value <= 0.0) {
                const char* none = "-";
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(none).x);
                ImGui::TextColored(kFaint, "%s", none);
                continue;
            }
            const float w = ValueWidth(r.value, v), avail = ImGui::GetContentRegionAvail().x;
            if (avail > w) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + avail - w);
            Value(r.value, r.color, v);
        }
        ImGui::EndTable();
    }
    ImGui::PopStyleVar();
    if (rows.size() > shown)
        ImGui::TextColored(kFaint, "%s",
                           I18n::TrF("hud_more", { { "count", Num("%d", static_cast<int>(rows.size() - shown)) } }).c_str());
}

// The reset button in the window's top right corner. The window lets clicks through to the game,
// so the button is a small window of its own; its question offers this map or everything.
ImVec2 ResetPlace(const HudState& state) {
    const float side = ImGui::GetTextLineHeight() + 6.0f;
    return ImVec2(state.pos.x + state.size.x - side, state.pos.y);
}
bool OverReset(const HudState& state, const ImVec2& mouse) {
    const float side = ImGui::GetTextLineHeight() + 6.0f;
    const ImVec2 p = ResetPlace(state);
    return mouse.x >= p.x && mouse.x < p.x + side && mouse.y >= p.y && mouse.y < p.y + side;
}
void ResetButton(const View& v, HudState& state, Actions& actions) {
    const float side = ImGui::GetTextLineHeight() + 6.0f;
    ImGui::SetNextWindowPos(ResetPlace(state), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(side, side), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1.0f, 1.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    const bool begun = ImGui::Begin("##UniqueCounter.reset", nullptr,
                                    ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove |
                                        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::PopStyleVar(3);
    if (begun) {
        if (ImGui::InvisibleButton("##reset", ImVec2(side, side))) {
            state.askingAll = false;
            ImGui::OpenPopup("##ask");
        }
        const bool over = ImGui::IsItemHovered();
        const ImVec2 at = ImGui::GetWindowPos(), icon = ImGui::CalcTextSize(ICON_FA_ROTATE_LEFT);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        if (over) dl->AddRectFilled(at, ImVec2(at.x + side, at.y + side), U32(kAccent, 0.35f), 4.0f);
        dl->AddText(ImVec2(at.x + (side - icon.x) * 0.5f, at.y + (side - icon.y) * 0.5f), U32(over ? kText : kDim), ICON_FA_ROTATE_LEFT);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 8.0f));
        if (over && !state.asking) ImGui::SetTooltip("%s", I18n::Tr("hud_reset_tip"));
        state.asking = ImGui::BeginPopup("##ask");
        if (state.asking) {
            const UC::UniqueTracker& t = *v.tracker;
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 22.0f);
            if (state.askingAll)
                ImGui::TextUnformatted(I18n::TrF("reset_all_confirm", { { "count", Num("%d", static_cast<int>(t.History().size())) } }).c_str());
            else
                ImGui::TextUnformatted(I18n::Tr("hud_reset_ask"));
            ImGui::PopTextWrapPos();
            if (state.askingAll) {
                if (ImGui::Button(I18n::TrId("reset_all_yes"))) {
                    actions.resetAll = true;
                    ImGui::CloseCurrentPopup();
                }
            } else {
                ImGui::BeginDisabled(!t.HasRun());
                if (ImGui::Button(I18n::TrId("hud_reset_map"))) {
                    actions.resetCurrent = true;
                    ImGui::CloseCurrentPopup();
                }
                ImGui::EndDisabled();
                ImGui::SameLine();
                if (ImGui::Button(I18n::TrId("hud_reset_all"))) state.askingAll = true;
            }
            ImGui::SameLine();
            if (ImGui::Button(I18n::TrId("hud_reset_no"))) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        ImGui::PopStyleVar();
        if (!state.asking) ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());   // never under the HUD
    }
    ImGui::End();
}

} // namespace

void DrawHudWindow(const View& v, bool movable, HudState& state, Actions& actions) {
    Settings& s = *v.settings;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGuiIO& io = ImGui::GetIO();
    movable = movable && !s.locked;
    if (!movable && state.dragging) {   // the menu closed under the mouse: the place still counts
        state.dragging = false;
        actions.settingsChanged = true;
    }

    // FarmCounter's hover-through: the window gives way while the cursor is over its place.
    // The reset button stays, so that it can be found and pressed.
    if (s.hideOnHover && !movable && !state.asking && state.size.x > 0.0f && io.MousePos.x >= state.pos.x &&
        io.MousePos.x < state.pos.x + state.size.x && io.MousePos.y >= state.pos.y &&
        io.MousePos.y < state.pos.y + state.size.y) {
        if (!s.hudReset) return;
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * s.hudScale);
        const bool over = OverReset(state, io.MousePos);
        if (!over) ResetButton(v, state, actions);
        ImGui::PopFont();
        if (!over) return;   // over the button the window is there again
    }

    // The offsets are the distance of the window's corner from the same corner of the game.
    const bool right = s.corner == kTopRight || s.corner == kBottomRight;
    const bool bottom = s.corner == kBottomLeft || s.corner == kBottomRight;
    const float maxX = (std::max)(0.0f, vp->Size.x - state.size.x), maxY = (std::max)(0.0f, vp->Size.y - state.size.y);
    if (state.dragging) {
        if (!io.MouseDown[0]) {
            state.dragging = false;
            actions.settingsChanged = true;   // written once, where it was dropped
        } else {
            state.dragX += right ? -io.MouseDelta.x : io.MouseDelta.x;
            state.dragY += bottom ? -io.MouseDelta.y : io.MouseDelta.y;
            s.offsetX = static_cast<int>(std::lround(std::clamp(state.dragX, 0.0f, maxX)));
            s.offsetY = static_cast<int>(std::lround(std::clamp(state.dragY, 0.0f, maxY)));
        }
    }
    // A smaller game window never loses it: shown at the edge, the settings stay.
    const float ox = (std::min)(static_cast<float>(s.offsetX), maxX), oy = (std::min)(static_cast<float>(s.offsetY), maxY);
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + (right ? vp->Size.x - ox : ox), vp->Pos.y + (bottom ? vp->Size.y - oy : oy)),
                            ImGuiCond_Always, ImVec2(right ? 1.0f : 0.0f, bottom ? 1.0f : 0.0f));
    ImGui::SetNextWindowBgAlpha(s.windowAlpha);
    const float font = ImGui::GetStyle().FontSizeBase * s.hudScale;
    ImGui::PushFont(nullptr, font);
    const float em = ImGui::GetFontSize();
    ImGui::SetNextWindowSizeConstraints(ImVec2(em * 15.0f, em), ImVec2(em * 48.0f, FLT_MAX));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 6.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 3.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, movable ? 1.0f : 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1.0f, 1.0f));
    if (movable) ImGui::PushStyleColor(ImGuiCol_Border, kAccent);
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoScrollbar |
                             ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_AlwaysAutoResize |
                             ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoNav |
                             ImGuiWindowFlags_NoFocusOnAppearing;
    if (!movable) flags |= ImGuiWindowFlags_NoInputs;
    if (ImGui::Begin("##UniqueCounter.hud", nullptr, flags)) {
        const UC::UniqueTracker& t = *v.tracker;
        const UC::MapRun* run = v.attached && t.HasRun() ? &t.Current() : nullptr;
        const bool paused = run && !t.InRun();
        Header(v, run, paused);
        if (!v.hostCompatible) ImGui::TextColored(kBad, "%s", I18n::Tr("settings_host_too_old"));
        if (v.diag && v.diag->unreadable) ImGui::TextColored(kBad, "%s", I18n::Tr("window_unreadable"));
        if (v.diag && !v.diag->saveError.empty()) ImGui::TextColored(kBad, "%s", I18n::Tr("window_not_saved"));
        if (run) MapLine(v, *run);
        if (s.hudToday && v.attached) TodayLine(v, state, run);
        if (run && !paused) List(v, *run);   // in town and hideout only the figures stay

        if (movable) {
            if (ImGui::IsWindowHovered() || state.dragging) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
            if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                state.dragging = true;
                state.dragX = ox;
                state.dragY = oy;
            }
        }
    }
    state.pos = ImGui::GetWindowPos();
    state.size = ImGui::GetWindowSize();
    ImGui::End();
    if (movable) ImGui::PopStyleColor();
    ImGui::PopStyleVar(4);
    if (s.hudReset) ResetButton(v, state, actions);
    else state.asking = false;
    ImGui::PopFont();
}

void DrawToasts(const std::vector<Toast>& toasts, const View& v, double nowSec) {
    if (toasts.empty()) return;
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    if (!dl || !vp) return;
    const Settings& s = *v.settings;
    ImFont* font = ImGui::GetFont();
    const float size = ImGui::GetFontSize() * 1.2f;
    const ImVec2 pad = PluginUi::PanelPadding();
    const float gap = size * 0.8f;
    float y = vp->Pos.y + vp->Size.y * static_cast<float>(s.notifyPercent) / 100.0f;
    int shown = 0;
    for (auto it = toasts.rbegin(); it != toasts.rend() && shown < 4; ++it) {
        const Toast& t = *it;
        if (t.shownAt < 0.0) continue;
        const double left = s.notifySeconds - (nowSec - t.shownAt);
        if (left <= 0.0) continue;
        const float alpha = static_cast<float>(std::clamp(left / 0.5, 0.0, 1.0));
        const float iconW = IconSpace(v, t.iconName, size);
        const std::string head = iconW > 0.0f ? t.name : std::string(ICON_FA_GEM "  ") + t.name;
        const std::string tail = t.kind == UC::kKindUnique
                                     ? t.base
                                     : I18n::TrF("stack_count", { { "count", Num("%d", t.stack) } });
        const ImVec2 headSize = font->CalcTextSizeA(size, FLT_MAX, 0.0f, head.c_str());
        const ImVec2 tailSize = tail.empty() ? ImVec2(0, 0) : font->CalcTextSizeA(size, FLT_MAX, 0.0f, tail.c_str());
        const ImVec2 priceSize = t.price.empty() ? ImVec2(0, 0) : font->CalcTextSizeA(size, FLT_MAX, 0.0f, t.price.c_str());
        const float width = iconW + headSize.x + (tail.empty() ? 0.0f : gap + tailSize.x) +
                            (t.price.empty() ? 0.0f : gap + priceSize.x);
        const float x0 = vp->Pos.x + (vp->Size.x - width) * 0.5f - pad.x;
        const ImVec2 panelMin(x0, y), panelMax(x0 + width + pad.x * 2.0f, y + headSize.y + pad.y * 2.0f);
        PluginUi::Panel(dl, panelMin, panelMax, 0.82f * alpha);
        float x = x0 + pad.x;
        const float ty = y + pad.y;
        if (iconW > 0.0f) {
            IconAt(v, dl, t.iconName, ImVec2(x, ty), size, alpha);
            x += iconW;
        }
        const ImVec4 nameColor = t.kind == UC::kKindUnique ? TierColor(t.tier) : CurrencyColor();
        PluginUi::TextOutlined(dl, font, size, ImVec2(x, ty), U32(nameColor, alpha), head.c_str());
        x += headSize.x;
        if (!tail.empty()) {
            x += gap;
            PluginUi::TextOutlined(dl, font, size, ImVec2(x, ty), U32(ImVec4(0.75f, 0.75f, 0.75f, 1.0f), alpha), tail.c_str());
            x += tailSize.x;
        }
        if (!t.price.empty()) {
            x += gap;
            PluginUi::TextOutlined(dl, font, size, ImVec2(x, ty), U32(ImVec4(1.0f, 1.0f, 1.0f, 1.0f), alpha), t.price.c_str());
        }
        y = panelMax.y + pad.y;
        ++shown;
    }
}

} // namespace UcUi
