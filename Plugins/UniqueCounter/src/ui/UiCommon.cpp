// UiCommon.cpp - formatting and colours shared by the views (Ui.h).
#include "Ui.h"
#include "../../../../POEFixer/imgui/IconsFontAwesome6.h"

#include "../../../../POEFixer/plugin_sdk/PluginUi.h"

#include <algorithm>
#include <cmath>
#include <ctime>

namespace UcUi {

using UcText::Num;

std::string FormatValue(double chaos, const View& v) {
    const int mode = v.settings ? v.settings->valueMode : UC::kValueAuto;
    const UC::ShownValue s = UC::ShowValue(chaos > 0.0 ? chaos : 0.0, mode, v.rates);
    const std::string amount = s.amount >= 10.0 ? Num("%.0f", s.amount) : Num("%.1f", s.amount);
    if (s.unit == UC::kUnitDivine) return I18n::TrF("value_div", { { "value", amount } });
    return I18n::TrF("value_ex", { { "value", amount } });
}

std::string FormatValueUnit(double chaos, int unit, const View& v) {
    const double per = unit == UC::kUnitDivine ? v.rates.divineInChaos : v.rates.exaltedInChaos;
    const double amount = (chaos > 0.0 ? chaos : 0.0) / per;
    const std::string text = amount >= 10.0 ? Num("%.0f", amount) : Num("%.1f", amount);
    if (unit == UC::kUnitDivine) return I18n::TrF("value_div", { { "value", text } });
    return I18n::TrF("value_ex", { { "value", text } });
}

int UnitFor(double chaos, const View& v) {
    const int mode = v.settings ? v.settings->valueMode : UC::kValueAuto;
    return UC::ShowValue(chaos > 0.0 ? chaos : 0.0, mode, v.rates).unit;
}

std::string IconNameFor(const View& v, const std::string& stackableName) {
    const std::string want = UC::LowerAscii(UC::Trim(stackableName));
    if (want.empty()) return std::string();
    for (const UC::KnownItem& k : UC::kKnownCurrency)
        if (UC::LowerAscii(k.name) == want) return k.name;
    for (const char* name : UC::kRarest)
        if (UC::LowerAscii(name) == want) return name;
    if (v.resolver)
        for (const auto& kv : v.resolver->Paths())
            if (kv.second.fromHost && UC::LowerAscii(kv.second.english) == want) return kv.second.english;
    return std::string();
}

std::string IconName(const View& v, const UC::Drop& d) {
    if (d.IsUnique()) return d.name;   // the host's English identity, or "" when it had none
    return IconNameFor(v, d.name);
}

std::string FormatDuration(double seconds) {
    const long long s = (std::max)(0LL, static_cast<long long>(std::llround(seconds)));
    const long long h = s / 3600, m = (s % 3600) / 60, sec = s % 60;
    if (h > 0) return Num("%lld:%02lld:%02lld", h, m, sec);
    return Num("%lld:%02lld", m, sec);
}

std::string FormatHours(double hours) {
    const long long minutes = (std::max)(0LL, static_cast<long long>(std::llround(hours * 60.0)));
    return Num("%lld:%02lld", minutes / 60, minutes % 60);
}

std::string FormatDate(int64_t unix) {
    if (unix <= 0) return "-";
    const std::time_t t = static_cast<std::time_t>(unix);
    std::tm tm{};
    if (localtime_s(&tm, &t) != 0) return "-";
    return Num("%02d.%02d %02d:%02d", tm.tm_mday, tm.tm_mon + 1, tm.tm_hour, tm.tm_min);
}

int64_t TodayStart(int64_t now) {
    const std::time_t t = static_cast<std::time_t>(now);
    std::tm tm{};
    if (localtime_s(&tm, &t) != 0) return now - now % 86400;
    tm.tm_hour = 0;
    tm.tm_min = 0;
    tm.tm_sec = 0;
    tm.tm_isdst = -1;
    return static_cast<int64_t>(std::mktime(&tm));
}

std::string AreaName(const std::string& areaId) {
    if (const ZoneCatalog::Entry* e = ZoneCatalog::Lookup(areaId))
        if (e->name && e->name[0]) return e->name;
    return areaId;
}

std::string DropName(const UC::Drop& d) {
    if (!d.name.empty()) return d.name;
    if (!d.shown.empty()) return d.shown;
    if (!d.base.empty()) return d.base;
    return I18n::Tr("unknown_item");
}

ImVec4 UniqueColor() { return ImVec4(0.90f, 0.53f, 0.22f, 1.0f); }   // the game's unique item colour

ImVec4 CurrencyColor() {   // the game's currency item colour, darker on a light theme
    return LightTheme() ? ImVec4(0.45f, 0.38f, 0.22f, 1.0f) : ImVec4(0.80f, 0.74f, 0.58f, 1.0f);
}

ImVec4 TierColor(int tier) {
    static const ImVec4 kDark[UC::kTierCount] = {
        ImVec4(1.00f, 0.35f, 0.35f, 1.0f),   // T1
        ImVec4(1.00f, 0.60f, 0.20f, 1.0f),   // T2
        ImVec4(1.00f, 0.88f, 0.45f, 1.0f),   // T3
        ImVec4(0.78f, 0.78f, 0.78f, 1.0f),   // T4
        ImVec4(0.55f, 0.55f, 0.55f, 1.0f),   // no price
    };
    static const ImVec4 kLight[UC::kTierCount] = {
        ImVec4(0.76f, 0.16f, 0.16f, 1.0f),
        ImVec4(0.80f, 0.40f, 0.05f, 1.0f),
        ImVec4(0.60f, 0.48f, 0.00f, 1.0f),
        ImVec4(0.35f, 0.35f, 0.35f, 1.0f),
        ImVec4(0.55f, 0.55f, 0.55f, 1.0f),
    };
    const int t = std::clamp(tier, 0, UC::kTierCount - 1);
    return LightTheme() ? kLight[t] : kDark[t];
}

ImVec4 DropColor(const UC::Drop& d, const View& v) {
    if (!d.IsUnique()) return CurrencyColor();
    const UC::TierThresholds& th = v.settings ? v.settings->thresholds : UC::kDefaultThresholds;
    return TierColor(UC::TierOf(d.unitChaos, th, v.rates));
}

void ResetAllButton(const View& v, Actions& actions) {
    const UC::UniqueTracker& t = *v.tracker;
    const bool nothing = t.History().empty() && (!t.HasRun() || (t.Current().drops.empty() && t.Current().seconds < 1.0));
    const std::string label = std::string(ICON_FA_TRASH_CAN "  ") + I18n::Tr("reset_all") + "###resetAll";
    PluginUi::AlignRight(PluginUi::ButtonWidth(label.c_str()));
    ImGui::BeginDisabled(nothing);
    if (PluginUi::SubtleButton(label.c_str())) ImGui::OpenPopup("##confirmResetAll");
    ImGui::EndDisabled();
    PluginUi::Tip(I18n::Tr("reset_all_tip"));
    const std::string text = I18n::TrF("reset_all_confirm", { { "count", Num("%d", static_cast<int>(t.History().size())) } });
    if (PluginUi::ConfirmPopup("##confirmResetAll", text.c_str(), I18n::Tr("reset_all_yes"))) actions.resetAll = true;
}

bool LightTheme() {
    const ImVec4 bg = ImGui::GetStyle().Colors[ImGuiCol_WindowBg];
    return 0.2126f * bg.x + 0.7152f * bg.y + 0.0722f * bg.z > 0.5f;
}

} // namespace UcUi
