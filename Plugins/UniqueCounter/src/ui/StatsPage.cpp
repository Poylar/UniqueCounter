// StatsPage.cpp - the "Statistics" tab of the plugin page (Ui.h): the current map, a period and
// its figures on two lines (FarmCounter's overview), then three views of the map history - the
// sortable list with each map's details, the per-map-type table, the currency with the charts.
//
// Charts (the dataviz rules): one measure per chart (no second axis), a single series (no
// legend: the title says what is plotted), columns of at most 24 px with a 2 px gap and a 4 px
// rounded end on a square baseline, hairline gridlines at clean values, a dashed average line
// with its number, and a tooltip per column whose hit target is the whole column slot. The
// "History" tab is the chart's table view.
#include "Ui.h"

#include "../../../../POEFixer/imgui/IconsFontAwesome6.h"
#include "../../../../POEFixer/plugin_sdk/PluginUi.h"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <functional>

namespace UcUi {

using UcText::Num;
using UcText::Show;

namespace {

// A table with its own scrolling keeps the wheel: at its end the page goes on. Before EndTable.
void WheelToPage() {
    const float wheel = ImGui::GetIO().MouseWheel;
    ImGuiWindow* in = ImGui::GetCurrentWindow();
    if (wheel == 0.0f || in->ScrollMax.y <= 0.0f || !ImGui::IsWindowHovered()) return;   // no scrolling: ImGui passes it on
    if (wheel < 0.0f ? in->Scroll.y < in->ScrollMax.y : in->Scroll.y > 0.0f) return;
    for (ImGuiWindow* w = in->ParentWindow; w; w = w->ParentWindow)
        if (w->ScrollMax.y > 0.0f) {
            ImGui::SetScrollY(w, std::clamp(w->Scroll.y - wheel * ImGui::GetFontSize() * 5.0f, 0.0f, w->ScrollMax.y));
            return;
        }
}

constexpr const char* kPeriodKeys[UC::kPeriodCount] = {
    I18n::Key("stats_period_today"), I18n::Key("stats_period_week"), I18n::Key("stats_period_month"),
    I18n::Key("stats_period_all") };
constexpr const char* kTierKeys[UC::kTierCount] = {
    I18n::Key("tier_1"), I18n::Key("tier_2"), I18n::Key("tier_3"), I18n::Key("tier_4"), I18n::Key("tier_unpriced") };
constexpr size_t kChartMaps = 60;

std::string PercentText(int pct) { return pct >= 0 ? Num("%d%%", pct) : std::string("-"); }

// The series colour: blue, its dark-theme step on a dark surface (the dataviz palette).
ImVec4 SeriesColor() {
    return LightTheme() ? ImVec4(0x25 / 255.0f, 0x7d / 255.0f, 0xe0 / 255.0f, 1.0f)
                        : ImVec4(0x33 / 255.0f, 0x8c / 255.0f, 0xed / 255.0f, 1.0f);
}

ImU32 Mix(const ImVec4& a, const ImVec4& b, float t) {
    return ImGui::ColorConvertFloat4ToU32(
        ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, 1.0f));
}

// A clean axis top at or above v: 1, 2, 2.5, 5 x 10^k.
double NiceCeil(double v) {
    if (!(v > 0.0)) return 1.0;
    const double e = std::pow(10.0, std::floor(std::log10(v)));
    const double f = v / e;
    const double n = f <= 1.0 ? 1.0 : f <= 2.0 ? 2.0 : f <= 2.5 ? 2.5 : f <= 5.0 ? 5.0 : 10.0;
    return n * e;
}

// One column chart over the maps of `points` (oldest first).
// scale: the value of one displayed unit, so that the axis is clean in what it shows.
void ColumnChart(const char* id, const char* title, const std::vector<double>& values, double scale, bool integers,
                 const std::function<std::string(double, double)>& format, const std::function<void(size_t)>& tooltip) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(title);
    if (values.empty()) return;
    const float fs = ImGui::GetFontSize();
    const float width = (std::max)(fs * 16.0f, ImGui::GetContentRegionAvail().x);
    const float plotH = fs * 5.5f;
    const ImGuiStyle& style = ImGui::GetStyle();

    double maxV = 0.0, sum = 0.0;
    for (double v : values) {
        maxV = (std::max)(maxV, v);
        sum += v;
    }
    double top = NiceCeil(maxV / scale) * scale;
    if (integers) top = (std::max)(1.0, std::ceil(top));
    const double mean = sum / static_cast<double>(values.size());
    // Every label in one unit, the one the top takes (format(value, top)).
    const std::string topLabel = format(top, top), midLabel = format(top / 2.0, top), zeroLabel = format(0.0, top);
    const float axisW = (std::max)({ ImGui::CalcTextSize(topLabel.c_str()).x, ImGui::CalcTextSize(midLabel.c_str()).x,
                                     ImGui::CalcTextSize(zeroLabel.c_str()).x }) + style.ItemSpacing.x;

    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float padTop = fs * 0.6f;
    ImGui::InvisibleButton(id, ImVec2(width, plotH + padTop + fs * 0.4f));
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    const ImVec4 text = style.Colors[ImGuiCol_Text];
    const ImVec4 disabled = style.Colors[ImGuiCol_TextDisabled];
    const ImVec4 surface = style.Colors[ImGuiCol_WindowBg];
    const ImU32 gridColor = Mix(surface, text, 0.14f);
    const ImU32 axisText = ImGui::ColorConvertFloat4ToU32(disabled);
    const float x0 = origin.x + axisW, x1 = origin.x + width;
    const float yTop = origin.y + padTop, yBase = yTop + plotH;
    const auto yOf = [&](double v) { return yBase - static_cast<float>(v / top) * plotH; };

    // Gridlines (hairline, solid) with clean tick labels.
    const double ticks[3] = { 0.0, top / 2.0, top };
    const std::string* labels[3] = { &zeroLabel, &midLabel, &topLabel };
    for (int i = 0; i < 3; ++i) {
        const float y = std::floor(yOf(ticks[i])) + 0.5f;
        dl->AddLine(ImVec2(x0, y), ImVec2(x1, y), gridColor, 1.0f);
        const ImVec2 ls = ImGui::CalcTextSize(labels[i]->c_str());
        dl->AddText(ImVec2(x0 - style.ItemSpacing.x - ls.x, y - ls.y * 0.5f), axisText, labels[i]->c_str());
    }

    // Columns: at most 24 px, a 2 px gap, 4 px rounded data end, square on the baseline.
    const size_t n = values.size();
    const float slot = (x1 - x0) / static_cast<float>(n);
    const float barW = (std::max)(1.0f, (std::min)(24.0f, slot - 2.0f));
    const ImU32 barColor = ImGui::ColorConvertFloat4ToU32(SeriesColor());
    const ImU32 hoverColor = Mix(surface, text, 0.07f);
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    int hoveredIndex = -1;
    if (hovered && mouse.x >= x0 && mouse.x < x1)
        hoveredIndex = (std::min)(static_cast<int>(n) - 1, static_cast<int>((mouse.x - x0) / slot));
    for (size_t i = 0; i < n; ++i) {
        const float sx = x0 + slot * static_cast<float>(i);
        if (static_cast<int>(i) == hoveredIndex)
            dl->AddRectFilled(ImVec2(sx, yTop), ImVec2(sx + slot, yBase), hoverColor);
        const float h = yBase - yOf(values[i]);
        if (h < 0.5f) continue;
        const float bx = sx + (slot - barW) * 0.5f;
        const float r = (std::min)({ 4.0f, barW * 0.5f, h });
        dl->AddRectFilled(ImVec2(bx, yBase - h), ImVec2(bx + barW, yBase), barColor, r, ImDrawFlags_RoundCornersTop);
    }

    // The average: a dashed reference line in the secondary text colour, with its name and number.
    if (mean > 0.0) {
        const float y = yOf(mean);
        for (float x = x0; x < x1; x += 10.0f)
            dl->AddLine(ImVec2(x, y), ImVec2((std::min)(x + 6.0f, x1), y), axisText, 1.5f);
        // Its name and number stand beside the title: over the columns they would be unreadable.
        const std::string avg = I18n::TrF("chart_average", { { "value", format(mean, top) } });
        const float w = ImGui::CalcTextSize(avg.c_str()).x;
        dl->AddText(ImVec2(x1 - w, origin.y - ImGui::GetTextLineHeightWithSpacing()), axisText, avg.c_str());
    }

    if (hoveredIndex >= 0 && tooltip) {
        ImGui::BeginTooltip();
        tooltip(static_cast<size_t>(hoveredIndex));
        ImGui::EndTooltip();
    }
}

// One figure, FarmCounter's card: the label on the left, the value on the right, one line high.
void Card(const char* id, const char* label, const std::string& value, const ImVec4& color, float width) {
    const float height = ImGui::GetTextLineHeight() + 14.0f;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(9.0f, 7.0f));
    if (ImGui::BeginChild(id, ImVec2(width, height), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar)) {
        ImGui::TextDisabled("%s", label);
        const float w = ImGui::CalcTextSize(value.c_str()).x;
        ImGui::SameLine((std::max)(0.0f, ImGui::GetWindowWidth() - w - 9.0f), 0.0f);
        ImGui::TextColored(color, "%s", value.c_str());
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
}

// A tier's prices, as set: "from 20 ex", "below 2 ex", "no price".
std::string TierRange(int tier, const View& v) {
    if (tier == UC::kTierUnpriced) return I18n::Tr("tier_range_none");
    const UC::Threshold& t = v.settings->thresholds[static_cast<size_t>((std::min)(tier, 2))];
    const std::string price = Num("%g", static_cast<double>(t.value)) + (t.unit == UC::kUnitDivine ? " div" : " ex");
    return tier == UC::kTier4 ? I18n::TrF("tier_range_below", { { "price", price } })
                              : I18n::TrF("tier_range_from", { { "price", price } });
}

void Bar() {
    ImGui::SameLine(0.0f, 7.0f);
    ImGui::TextDisabled("|");
    ImGui::SameLine(0.0f, 7.0f);
}

// The sort spec of a sortable table (the first column it sorts by).
template <class Key>
void ReadSort(Key& key, bool& ascending) {
    ImGuiTableSortSpecs* specs = ImGui::TableGetSortSpecs();
    if (!specs || specs->SpecsCount <= 0) return;
    key = static_cast<Key>(specs->Specs[0].ColumnUserID);
    ascending = specs->Specs[0].SortDirection == ImGuiSortDirection_Ascending;
    specs->SpecsDirty = false;
}

} // namespace

void StatsPage::Draw(const View& v, Actions& actions) {
    Settings& s = *v.settings;
    DrawCurrent(v, actions);

    // The period, for everything below.
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("%s", I18n::Tr("stats_period"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
    const char* periods[UC::kPeriodCount] = { I18n::Tr(kPeriodKeys[0]), I18n::Tr(kPeriodKeys[1]), I18n::Tr(kPeriodKeys[2]),
                                              I18n::Tr(kPeriodKeys[3]) };
    if (PluginUi::Combo("##statsPeriod", s.statsPeriod, periods, UC::kPeriodCount)) actions.settingsChanged = true;
    ImGui::SameLine();
    ResetAllButton(v, actions);
    const int64_t now = static_cast<int64_t>(std::time(nullptr));
    const std::vector<const UC::MapRun*> runs =
        UC::InPeriod(v.tracker->History(), UC::PeriodSince(s.statsPeriod, now, TodayStart(now)));
    if (runs.empty()) {
        ImGui::Spacing();
        ImGui::TextDisabled("%s", I18n::Tr("stats_no_maps"));
        return;
    }
    DrawSummary(v, runs);

    if (!ImGui::BeginTabBar("##statsTabs")) return;
    if (ImGui::BeginTabItem(I18n::TrId("stats_tab_history"))) {
        DrawHistory(v, runs);
        ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem(I18n::TrId("stats_tab_uniques"))) {
        DrawUniques(v, runs);
        ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem(I18n::TrId("stats_tab_areas"))) {
        DrawByArea(v, runs);
        ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem(I18n::TrId("stats_tab_currency"))) {
        DrawCurrency(v, runs);
        ImGui::EndTabItem();
    }
    ImGui::EndTabBar();
}

// The map being played, on one line, with its reset.
void StatsPage::DrawCurrent(const View& v, Actions& actions) {
    const UC::UniqueTracker& t = *v.tracker;
    ImGui::AlignTextToFramePadding();
    if (!t.HasRun()) {
        ImGui::TextDisabled("%s", I18n::Tr("window_no_run"));
        return;
    }
    const UC::MapRun& run = t.Current();
    ImGui::TextColored(t.InRun() ? PluginUi::Colors().Success : PluginUi::Colors().TextDisabled, "%s",
                       t.InRun() ? ICON_FA_PLAY : ICON_FA_PAUSE);
    ImGui::SameLine();
    ImGui::TextUnformatted(AreaName(run.areaId).c_str());
    ImGui::SameLine();
    ImGui::TextDisabled("%s", I18n::TrF("window_level", { { "level", Num("%d", run.areaLevel) } }).c_str());
    Bar();
    ImGui::TextUnformatted(FormatDuration(run.seconds).c_str());
    Bar();
    ImGui::TextColored(UniqueColor(), "%s", ICON_FA_GEM);
    ImGui::SameLine(0.0f, 4.0f);
    ImGui::Text("%d", run.Uniques());
    Bar();
    ImGui::TextUnformatted(FormatValue(run.Value(), v).c_str());
    ImGui::SameLine(0.0f, ImGui::GetFontSize());
    const std::string label = std::string(ICON_FA_ROTATE_LEFT "  ") + I18n::Tr("window_reset") + "###statsReset";
    if (PluginUi::SubtleButton(label.c_str())) ImGui::OpenPopup("##confirmResetStats");
    PluginUi::Tip(I18n::Tr("window_reset_tip"));
    if (PluginUi::ConfirmPopup("##confirmResetStats", I18n::Tr("window_reset_confirm"), I18n::Tr("window_reset")))
        actions.resetCurrent = true;
}

// Uniques: the tiers with their price ranges, then every unique of the period.
void StatsPage::DrawUniques(const View& v, const std::vector<const UC::MapRun*>& runs) {
    const UC::Summary sum = UC::Summarize(runs, v.settings->thresholds, v.rates);
    if (sum.uniques == 0) {
        ImGui::TextDisabled("%s", I18n::Tr("stats_no_uniques"));
        return;
    }
    const ImGuiTableFlags flags = ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV;
    if (ImGui::BeginTable("##tiers", 6, flags)) {
        ImGui::TableSetupColumn(I18n::TrId("col_tier"));
        ImGui::TableSetupColumn(I18n::TrId("col_price_range"), ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn(I18n::TrId("col_units"));
        ImGui::TableSetupColumn(I18n::TrId("col_share"));
        ImGui::TableSetupColumn(I18n::TrId("col_per_map"));
        ImGui::TableSetupColumn(I18n::TrId("col_value"));
        ImGui::TableHeadersRow();
        for (int i = 0; i < UC::kTierCount; ++i) {
            if (i == UC::kTierUnpriced && sum.tiers[i] == 0) continue;
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextColored(TierColor(i), "%s", I18n::Tr(kTierKeys[i]));
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(TierRange(i, v).c_str());
            ImGui::TableNextColumn();
            ImGui::Text("%d", sum.tiers[i]);
            ImGui::TableNextColumn();
            ImGui::Text("%.0f%%", 100.0 * sum.tiers[i] / sum.uniques);
            ImGui::TableNextColumn();
            ImGui::Text("%.2f", sum.PerMap(sum.tiers[i]));
            ImGui::TableNextColumn();
            if (sum.tierValues[i] > 0.0) ImGui::TextUnformatted(FormatValue(sum.tierValues[i], v).c_str());
            else ImGui::TextDisabled("-");
        }
        ImGui::EndTable();
    }
    ImGui::Spacing();
    const float rowH = ImGui::GetTextLineHeightWithSpacing(), icon = ImGui::GetTextLineHeight();
    const float height = rowH * static_cast<float>((std::min)(static_cast<int>(sum.uniqueItems.size()), 16) + 1) + rowH * 0.5f;
    if (!ImGui::BeginTable("##uniques", 4, flags | ImGuiTableFlags_ScrollY, ImVec2(0.0f, height))) return;
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn(I18n::TrId("col_tier"));
    ImGui::TableSetupColumn(I18n::TrId("col_item"), ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn(I18n::TrId("col_units"));
    ImGui::TableSetupColumn(I18n::TrId("col_value"));
    ImGui::TableHeadersRow();
    for (const UC::Summary::Unique& u : sum.uniqueItems) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextColored(TierColor(u.tier), "%s", I18n::Tr(kTierKeys[u.tier]));
        ImGui::TableNextColumn();
        if (Icon(v, IconName(v, *u.sample), icon)) ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
        ImGui::TextColored(TierColor(u.tier), "%s", UcText::Shorten(DropName(*u.sample), 40).c_str());
        ImGui::TableNextColumn();
        ImGui::Text("%d", u.count);
        ImGui::TableNextColumn();
        if (u.value > 0.0) ImGui::TextUnformatted(FormatValue(u.value, v).c_str());
        else ImGui::TextDisabled("%s", I18n::Tr("price_none"));
    }
    WheelToPage();
    ImGui::EndTable();
}

// Four figures, a line with the averages and one with the tiers.
void StatsPage::DrawSummary(const View& v, const std::vector<const UC::MapRun*>& runs) {
    const UC::Summary sum = UC::Summarize(runs, v.settings->thresholds, v.rates);
    const float available = ImGui::GetContentRegionAvail().x, spacing = ImGui::GetStyle().ItemSpacing.x;
    const int columns = available >= ImGui::GetFontSize() * 46.0f ? 4 : 2;
    const float width = (available - static_cast<float>(columns - 1) * spacing) / static_cast<float>(columns);
    const ImVec4 text = PluginUi::Colors().Text, good = PluginUi::Colors().Success;
    Card("##cardMaps", I18n::Tr("stats_card_maps"), Num("%d", sum.maps), text, width);
    ImGui::SameLine();
    Card("##cardUniques", I18n::Tr("stats_card_uniques"), Num("%d", sum.uniques), UniqueColor(), width);
    if (columns == 4) ImGui::SameLine();
    Card("##cardValue", I18n::Tr("stats_card_value"), FormatValue(sum.value, v), good, width);
    ImGui::SameLine();
    Card("##cardRate", I18n::Tr("stats_card_value_hour"), FormatValue(sum.PerHour(sum.value), v), good, width);

    ImGui::TextDisabled("%s", I18n::Tr("stats_card_time"));
    ImGui::SameLine(0.0f, 4.0f);
    ImGui::TextUnformatted(FormatHours(sum.hours).c_str());
    Bar();
    ImGui::TextDisabled("%s", I18n::Tr("stats_card_uniques_map"));
    ImGui::SameLine(0.0f, 4.0f);
    ImGui::TextUnformatted(Num("%.2f", sum.PerMap(sum.uniques)).c_str());
    Bar();
    ImGui::TextDisabled("%s", I18n::Tr("stats_card_value_map"));
    ImGui::SameLine(0.0f, 4.0f);
    ImGui::TextUnformatted(FormatValue(sum.PerMap(sum.value), v).c_str());
    // What each tier means and how many there were; wraps where the page is narrow.
    ImGui::TextDisabled("%s", I18n::Tr("stats_tiers"));
    for (int i = 0; i < UC::kTierCount; ++i) {
        if (i == UC::kTierUnpriced && sum.tiers[i] == 0) continue;
        const std::string range = TierRange(i, v), count = Num("%d", sum.tiers[i]);
        const char* tier = I18n::Tr(kTierKeys[i]);
        const float w = ImGui::CalcTextSize(tier).x + ImGui::CalcTextSize(range.c_str()).x + ImGui::CalcTextSize(count.c_str()).x + 10.0f;
        const float used = ImGui::GetItemRectMax().x - ImGui::GetCursorScreenPos().x;
        if (used + w + 24.0f < available) Bar();
        ImGui::TextColored(TierColor(i), "%s", tier);
        ImGui::SameLine(0.0f, 4.0f);
        ImGui::TextDisabled("%s", range.c_str());
        ImGui::SameLine(0.0f, 6.0f);
        ImGui::TextColored(sum.tiers[i] > 0 ? text : PluginUi::Colors().TextDisabled, "%s", count.c_str());
    }
    ImGui::Spacing();
}

void StatsPage::DrawCurrency(const View& v, const std::vector<const UC::MapRun*>& runs) {
    const UC::Summary sum = UC::Summarize(runs, v.settings->thresholds, v.rates);
    // The stackables.
    if (sum.stackables.empty()) {
        ImGui::TextDisabled("%s", I18n::Tr("stats_currency_empty"));
    } else if (ImGui::BeginTable("##statsCurrency", 5, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg |
                                                         ImGuiTableFlags_BordersInnerV)) {
        ImGui::TableSetupColumn(I18n::TrId("col_item"), ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn(I18n::TrId("col_units"));
        ImGui::TableSetupColumn(I18n::TrId("col_per_map"));
        ImGui::TableSetupColumn(I18n::TrId("col_per_hour"));
        ImGui::TableSetupColumn(I18n::TrId("col_value"));
        ImGui::TableHeadersRow();
        const float icon = ImGui::GetTextLineHeight();
        for (const UC::Summary::Item& item : sum.stackables) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            if (Icon(v, IconNameFor(v, item.name), icon)) ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
            ImGui::TextColored(CurrencyColor(), "%s", item.name.c_str());
            ImGui::TableSetColumnIndex(1);
            ImGui::Text("%d", item.count);
            ImGui::TableSetColumnIndex(2);
            ImGui::TextUnformatted(Num("%.2f", sum.PerMap(item.count)).c_str());
            ImGui::TableSetColumnIndex(3);
            ImGui::TextUnformatted(Num("%.1f", sum.PerHour(item.count)).c_str());
            ImGui::TableSetColumnIndex(4);
            ImGui::TextUnformatted(FormatValue(item.value, v).c_str());
        }
        ImGui::EndTable();
    }

    // The last maps, two charts of one measure each.
    ImGui::Spacing();
    ImGui::SeparatorText(I18n::Tr("stats_charts"));
    const std::vector<UC::ChartPoint> points = UC::ChartSeries(runs, kChartMaps);
    std::vector<double> values, uniques;
    values.reserve(points.size());
    uniques.reserve(points.size());
    for (const UC::ChartPoint& p : points) {
        values.push_back(p.value);
        uniques.push_back(static_cast<double>(p.uniques));
    }
    const auto tooltip = [&](size_t i, bool valueFirst) {
        const UC::ChartPoint& p = points[i];
        const std::string value = "~" + FormatValue(p.value, v);
        const std::string count = I18n::TrF("chart_uniques", { { "count", Num("%d", p.uniques) } });
        ImGui::TextUnformatted(valueFirst ? value.c_str() : count.c_str());
        ImGui::TextDisabled("%s", valueFirst ? count.c_str() : value.c_str());
        ImGui::TextDisabled("%s", I18n::TrF("chart_map", { { "map", AreaName(p.run->areaId) },
                                                           { "date", FormatDate(p.run->startUnix) },
                                                           { "time", FormatDuration(p.run->seconds) } }).c_str());
    };
    const double most = values.empty() ? 0.0 : *std::max_element(values.begin(), values.end());
    const double unit = UnitFor(most, v) == UC::kUnitDivine ? v.rates.divineInChaos : v.rates.exaltedInChaos;
    ColumnChart("##chartValue", I18n::Tr("chart_value_title"), values, unit, false,
                [&](double c, double top) { return FormatValueUnit(c, UnitFor(top, v), v); },
                [&](size_t i) { tooltip(i, true); });
    ImGui::Spacing();
    ColumnChart("##chartUniques", I18n::Tr("chart_uniques_title"), uniques, 1.0, true,
                [](double c, double) { return std::abs(c - std::round(c)) < 0.05 ? Num("%.0f", c) : Num("%.1f", c); },
                [&](size_t i) { tooltip(i, false); });
}

void StatsPage::DrawHistory(const View& v, const std::vector<const UC::MapRun*>& runs) {
    if (runs.empty()) {
        ImGui::TextDisabled("%s", I18n::Tr("stats_no_maps"));
        return;
    }
    std::vector<const UC::MapRun*> rows = runs;
    const ImGuiTableFlags flags = ImGuiTableFlags_Sortable | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV |
                                  ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_Resizable;
    const float rowH = ImGui::GetTextLineHeightWithSpacing();
    const float height = rowH * static_cast<float>((std::min)(static_cast<int>(rows.size()), 14) + 1) + rowH * 0.5f;
    const UC::MapRun* selected = nullptr;
    if (ImGui::BeginTable("##statsHistory", 9, flags, ImVec2(0.0f, height))) {
        using K = UC::RunKey;
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn(I18n::TrId("col_date"),
                                ImGuiTableColumnFlags_DefaultSort | ImGuiTableColumnFlags_PreferSortDescending, 0.0f,
                                static_cast<ImGuiID>(K::Date));
        ImGui::TableSetupColumn(I18n::TrId("col_map"), ImGuiTableColumnFlags_WidthStretch, 0.0f, static_cast<ImGuiID>(K::Map));
        ImGui::TableSetupColumn(I18n::TrId("col_level"), ImGuiTableColumnFlags_PreferSortDescending, 0.0f, static_cast<ImGuiID>(K::Level));
        ImGui::TableSetupColumn(I18n::TrId("col_rarity"), ImGuiTableColumnFlags_PreferSortDescending, 0.0f, static_cast<ImGuiID>(K::Rarity));
        ImGui::TableSetupColumn(I18n::TrId("col_pack"), ImGuiTableColumnFlags_PreferSortDescending, 0.0f, static_cast<ImGuiID>(K::Pack));
        ImGui::TableSetupColumn(I18n::TrId("col_time"), ImGuiTableColumnFlags_PreferSortDescending, 0.0f, static_cast<ImGuiID>(K::Time));
        ImGui::TableSetupColumn(I18n::TrId("col_uniques"), ImGuiTableColumnFlags_PreferSortDescending, 0.0f, static_cast<ImGuiID>(K::Uniques));
        ImGui::TableSetupColumn(I18n::TrId("col_divines"), ImGuiTableColumnFlags_PreferSortDescending, 0.0f, static_cast<ImGuiID>(K::Divines));
        ImGui::TableSetupColumn(I18n::TrId("col_value"), ImGuiTableColumnFlags_PreferSortDescending, 0.0f, static_cast<ImGuiID>(K::Value));
        ImGui::TableHeadersRow();
        ReadSort(m_runKey, m_runAscending);
        UC::SortRuns(rows, m_runKey, m_runAscending);
        for (const UC::MapRun* run : rows)   // the selected map, also when scrolled out of view
            if (run->startUnix == m_selectedStart && run->areaId == m_selectedArea) selected = run;
        // Only the visible rows are drawn (up to 500 maps).
        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(rows.size()));
        while (clipper.Step())
        for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
            const size_t i = static_cast<size_t>(row);
            const UC::MapRun& run = *rows[i];
            const bool isSelected = &run == selected;
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            const std::string label = FormatDate(run.startUnix) + "##run" + std::to_string(i);
            if (ImGui::Selectable(label.c_str(), isSelected, ImGuiSelectableFlags_SpanAllColumns)) {
                m_selectedStart = run.startUnix;
                m_selectedArea = run.areaId;
                selected = &run;
            }
            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted(UcText::Shorten(AreaName(run.areaId), 28).c_str());
            ImGui::TableSetColumnIndex(2);
            ImGui::Text("%d", run.areaLevel);
            ImGui::TableSetColumnIndex(3);
            ImGui::TextUnformatted(PercentText(run.RarityPct()).c_str());
            ImGui::TableSetColumnIndex(4);
            ImGui::TextUnformatted(PercentText(run.PackPct()).c_str());
            ImGui::TableSetColumnIndex(5);
            ImGui::TextUnformatted(FormatDuration(run.seconds).c_str());
            ImGui::TableSetColumnIndex(6);
            const int u = run.Uniques();
            ImGui::TextColored(u > 0 ? UniqueColor() : PluginUi::Colors().TextDisabled, "%d", u);
            ImGui::TableSetColumnIndex(7);
            const int div = run.Count(UC::kDivineName);
            ImGui::TextColored(div > 0 ? CurrencyColor() : PluginUi::Colors().TextDisabled, "%d", div);
            ImGui::TableSetColumnIndex(8);
            ImGui::TextUnformatted(FormatValue(run.Value(), v).c_str());
        }
        WheelToPage();
        ImGui::EndTable();
    }
    if (selected) DrawRunDetails(v, *selected);
    else ImGui::TextDisabled("%s", I18n::Tr("details_pick"));
}

void StatsPage::DrawRunDetails(const View& v, const UC::MapRun& run) {
    ImGui::Spacing();
    ImGui::SeparatorText(I18n::TrF("details_title", { { "map", AreaName(run.areaId) } }).c_str());
    Show(I18n::TrF("details_line", { { "date", FormatDate(run.startUnix) },
                                     { "level", Num("%d", run.areaLevel) },
                                     { "time", FormatDuration(run.seconds) },
                                     { "rarity", PercentText(run.RarityPct()) },
                                     { "pack", PercentText(run.PackPct()) } }));
    if (run.drops.empty()) {
        ImGui::TextDisabled("%s", I18n::Tr("details_no_drops"));
    } else if (ImGui::BeginTable("##details", 5, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg |
                                                    ImGuiTableFlags_BordersInnerV)) {
        ImGui::TableSetupColumn(I18n::TrId("col_tier"));
        ImGui::TableSetupColumn(I18n::TrId("col_item"), ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn(I18n::TrId("col_base"));
        ImGui::TableSetupColumn(I18n::TrId("col_units"));
        ImGui::TableSetupColumn(I18n::TrId("col_value"));
        ImGui::TableHeadersRow();
        const float icon = ImGui::GetTextLineHeight();
        // Uniques first (most valuable first), then the stackables.
        std::vector<const UC::Drop*> drops;
        for (const UC::Drop& d : run.drops) drops.push_back(&d);
        std::stable_sort(drops.begin(), drops.end(), [](const UC::Drop* a, const UC::Drop* b) {
            if (a->IsUnique() != b->IsUnique()) return a->IsUnique();
            return a->Value() > b->Value();
        });
        for (const UC::Drop* d : drops) {
            const std::string name = DropName(*d);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            if (d->IsUnique()) {
                const int tier = UC::TierOf(d->unitChaos, v.settings->thresholds, v.rates);
                ImGui::TextColored(TierColor(tier), "%s", I18n::Tr(kTierKeys[tier]));
            }
            ImGui::TableSetColumnIndex(1);
            if (Icon(v, IconName(v, *d), icon)) ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
            ImGui::TextColored(DropColor(*d, v), "%s", UcText::Shorten(name, 32).c_str());
            ImGui::TableSetColumnIndex(2);
            // A unique's base; for a stackable the sub-zone it dropped in, if not the map itself.
            const std::string second = d->IsUnique() ? d->base : (d->areaId != run.areaId ? AreaName(d->areaId) : std::string());
            ImGui::TextDisabled("%s", UcText::Shorten(second, 24).c_str());
            ImGui::TableSetColumnIndex(3);
            ImGui::Text("%d", d->stack);
            ImGui::TableSetColumnIndex(4);
            if (d->Value() > 0.0) ImGui::TextUnformatted(FormatValue(d->Value(), v).c_str());
            else ImGui::TextDisabled("%s", I18n::Tr("price_none"));
        }
        ImGui::EndTable();
    }
    ImGui::Spacing();
    ImGui::TextDisabled("%s", I18n::Tr("details_mods"));
    if (run.mods.empty()) {
        ImGui::TextDisabled("%s", I18n::Tr("details_no_mods"));
        return;
    }
    ImGui::Indent();
    for (const UC::MapMod& m : run.mods) {
        ImGui::TextUnformatted(m.text.empty() ? m.statId.c_str() : m.text.c_str());
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s = %d", m.statId.empty() ? "?" : m.statId.c_str(), m.value);
    }
    ImGui::Unindent();
}

void StatsPage::DrawByArea(const View& v, const std::vector<const UC::MapRun*>& runs) {
    if (runs.empty()) {
        ImGui::TextDisabled("%s", I18n::Tr("stats_no_maps"));
        return;
    }
    std::vector<UC::AreaRow> rows = UC::ByArea(runs);
    const ImGuiTableFlags flags = ImGuiTableFlags_Sortable | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV |
                                  ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingFixedFit;
    const float rowH = ImGui::GetTextLineHeightWithSpacing();
    const float height = rowH * static_cast<float>((std::min)(static_cast<int>(rows.size()), 16) + 1) + rowH * 0.5f;
    if (!ImGui::BeginTable("##statsAreas", 6, flags, ImVec2(0.0f, height))) return;
    using K = UC::AreaKey;
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn(I18n::TrId("col_map"), ImGuiTableColumnFlags_WidthStretch, 0.0f, static_cast<ImGuiID>(K::Map));
    ImGui::TableSetupColumn(I18n::TrId("col_maps"),
                            ImGuiTableColumnFlags_DefaultSort | ImGuiTableColumnFlags_PreferSortDescending, 0.0f,
                            static_cast<ImGuiID>(K::Maps));
    ImGui::TableSetupColumn(I18n::TrId("col_avg_time"), ImGuiTableColumnFlags_PreferSortDescending, 0.0f, static_cast<ImGuiID>(K::Time));
    ImGui::TableSetupColumn(I18n::TrId("col_uniques_map"), ImGuiTableColumnFlags_PreferSortDescending, 0.0f, static_cast<ImGuiID>(K::Uniques));
    ImGui::TableSetupColumn(I18n::TrId("col_value_map"), ImGuiTableColumnFlags_PreferSortDescending, 0.0f, static_cast<ImGuiID>(K::Value));
    ImGui::TableSetupColumn(I18n::TrId("col_avg_rarity"), ImGuiTableColumnFlags_PreferSortDescending, 0.0f, static_cast<ImGuiID>(K::Rarity));
    ImGui::TableHeadersRow();
    ReadSort(m_areaKey, m_areaAscending);
    UC::SortAreas(rows, m_areaKey, m_areaAscending);
    for (const UC::AreaRow& row : rows) {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::TextUnformatted(UcText::Shorten(AreaName(row.areaId), 28).c_str());
        ImGui::TableSetColumnIndex(1);
        ImGui::Text("%d", row.maps);
        ImGui::TableSetColumnIndex(2);
        ImGui::TextUnformatted(FormatDuration(row.AvgSeconds()).c_str());
        ImGui::TableSetColumnIndex(3);
        ImGui::TextUnformatted(Num("%.2f", row.UniquesPerMap()).c_str());
        ImGui::TableSetColumnIndex(4);
        ImGui::TextUnformatted(FormatValue(row.ValuePerMap(), v).c_str());
        ImGui::TableSetColumnIndex(5);
        const double rarity = row.AvgRarity();
        ImGui::TextUnformatted(rarity >= 0.0 ? Num("%.0f%%", rarity).c_str() : "-");
    }
    WheelToPage();
    ImGui::EndTable();
}

} // namespace UcUi
