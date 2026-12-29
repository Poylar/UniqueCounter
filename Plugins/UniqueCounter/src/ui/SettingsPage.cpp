// SettingsPage.cpp - the "Settings" tab of the plugin page (Ui.h): PluginUi.h cards, one
// measured label column per block, a tip per control, and the Diagnostics block.
#include "Ui.h"

#include "../../../../POEFixer/imgui/IconsFontAwesome6.h"
#include "../../../../POEFixer/plugin_sdk/PluginUi.h"

#include <algorithm>
#include <cfloat>

namespace UcUi {

using UcText::Num;
using UcText::Show;

namespace {

constexpr const char* kThresholdKeys[3] = {
    I18n::Key("settings_tier1_from"), I18n::Key("settings_tier2_from"), I18n::Key("settings_tier3_from") };
constexpr const char* kThresholdIds[3] = { "##tier1", "##tier2", "##tier3" };
constexpr const char* kThresholdUnitIds[3] = { "##tier1Unit", "##tier2Unit", "##tier3Unit" };
constexpr const char* kValueModeKeys[3] = {
    I18n::Key("value_mode_auto"), I18n::Key("value_mode_ex"), I18n::Key("value_mode_div") };
constexpr const char* kNotifyTierKeys[4] = {
    I18n::Key("notify_tier_all"), I18n::Key("notify_tier_3"), I18n::Key("notify_tier_2"), I18n::Key("notify_tier_1") };

constexpr const char* kCornerKeys[kCornerCount] = {
    I18n::Key("corner_top_left"), I18n::Key("corner_top_right"), I18n::Key("corner_bottom_left"),
    I18n::Key("corner_bottom_right") };

// Place, opacity and size of the HUD window.
void WindowCard(View& v, Actions& a) {
    using namespace PluginUi;
    Settings& s = *v.settings;
    BeginCard("##ucWindow");
    Heading(ICON_FA_WINDOW_MAXIMIZE, I18n::Tr("settings_window"));
    a.settingsChanged |= Check(I18n::Tr("settings_show_window"), "showWindow", &s.showWindow, I18n::Tr("settings_show_window_tip"));
    if (!v.hostCompatible) {
        ImGui::SameLine();
        StatusPill(I18n::Tr("settings_host_too_old"), ImGui::ColorConvertFloat4ToU32(Colors().Error));
        Tip(I18n::Tr("settings_host_tip"));
    }
    const char* cornerLabel = I18n::Tr("settings_corner");
    const char* xLabel = I18n::Tr("settings_offset_x");
    const char* yLabel = I18n::Tr("settings_offset_y");
    const char* opacityLabel = I18n::Tr("settings_window_opacity");
    const char* scaleLabel = I18n::Tr("settings_hud_scale");
    const char* hotkeyLabel = I18n::Tr("settings_toggle_hotkey");
    const LabelColumn col({ cornerLabel, xLabel, yLabel, opacityLabel, scaleLabel, hotkeyLabel });
    const PluginSDK::ScreenSize screen = v.ctx ? v.ctx->Game.GetScreenSize() : PluginSDK::ScreenSize{};
    const int maxX = screen.Width >= 320.0f ? static_cast<int>(screen.Width) : 3840;
    const int maxY = screen.Height >= 240.0f ? static_cast<int>(screen.Height) : 2160;

    ImGui::BeginDisabled(!s.showWindow);
    col.Row(cornerLabel);
    const char* corners[kCornerCount] = { I18n::Tr(kCornerKeys[0]), I18n::Tr(kCornerKeys[1]), I18n::Tr(kCornerKeys[2]),
                                          I18n::Tr(kCornerKeys[3]) };
    a.settingsChanged |= Combo("##corner", s.corner, corners, kCornerCount);
    Tip(I18n::Tr("settings_corner_tip"));
    a.settingsChanged |= SliderIntRow(col, xLabel, "##offsetX", &s.offsetX, 0, maxX, "%d", I18n::Tr("settings_offset_tip"));
    a.settingsChanged |= SliderIntRow(col, yLabel, "##offsetY", &s.offsetY, 0, maxY, "%d", I18n::Tr("settings_offset_tip"));
    int alpha = static_cast<int>(s.windowAlpha * 100.0f + 0.5f);
    if (SliderIntRow(col, opacityLabel, "##opacity", &alpha, 0, 100, "%d%%", I18n::Tr("settings_window_opacity_tip"))) {
        s.windowAlpha = static_cast<float>(alpha) / 100.0f;
        a.settingsChanged = true;
    }
    int scale = static_cast<int>(s.hudScale * 100.0f + 0.5f);
    if (SliderIntRow(col, scaleLabel, "##hudScale", &scale, 70, 180, "%d%%", I18n::Tr("settings_hud_scale_tip"))) {
        s.hudScale = static_cast<float>(scale) / 100.0f;
        a.settingsChanged = true;
    }
    ImGui::EndDisabled();
    col.RowNoWidth(hotkeyLabel);
    a.settingsChanged |= HotkeyCapture("##toggleKey", &s.toggleKey, I18n::Tr("settings_toggle_hotkey_tip"));
    a.settingsChanged |= Check(I18n::Tr("settings_hide_on_hover"), "hideOnHover", &s.hideOnHover, I18n::Tr("settings_hide_on_hover_tip"));
    a.settingsChanged |= Check(I18n::Tr("settings_locked"), "locked", &s.locked, I18n::Tr("settings_locked_tip"));
    Hint(I18n::Tr("settings_move_hint"));
    const std::string resetLabel = std::string(ICON_FA_ROTATE_LEFT "  ") + I18n::Tr("settings_reset_place") + "###resetPlace";
    AlignRight(ButtonWidth(resetLabel.c_str()));
    if (SubtleButton(resetLabel.c_str())) {
        s.corner = kTopLeft;
        s.offsetX = kDefaultOffsetX;
        s.offsetY = kDefaultOffsetY;
        a.settingsChanged = true;
    }
    EndCard();
}

// What the HUD shows.
void ContentCard(View& v, Actions& a) {
    using namespace PluginUi;
    Settings& s = *v.settings;
    BeginCard("##ucContent");
    Heading(ICON_FA_LIST, I18n::Tr("settings_content"));
    const char* rowsLabel = I18n::Tr("settings_hud_rows");
    const char* unitLabel = I18n::Tr("settings_value_unit");
    const LabelColumn col({ rowsLabel, unitLabel });
    a.settingsChanged |= SliderIntRow(col, rowsLabel, "##hudRows", &s.hudRows, 0, 30, "%d", I18n::Tr("settings_hud_rows_tip"));
    col.Row(unitLabel);
    const char* modes[3] = { I18n::Tr(kValueModeKeys[0]), I18n::Tr(kValueModeKeys[1]), I18n::Tr(kValueModeKeys[2]) };
    a.settingsChanged |= Combo("##valueMode", s.valueMode, modes, 3);
    Tip(I18n::Tr("settings_value_unit_tip"));
    a.settingsChanged |= Check(I18n::Tr("settings_hud_per_hour"), "hudPerHour", &s.hudPerHour);
    a.settingsChanged |= Check(I18n::Tr("settings_hud_today"), "hudToday", &s.hudToday, I18n::Tr("settings_hud_today_tip"));
    a.settingsChanged |= Check(I18n::Tr("settings_hud_reset"), "hudReset", &s.hudReset, I18n::Tr("settings_hud_reset_tip"));
    a.settingsChanged |= Check(I18n::Tr("settings_show_icons"), "showIcons", &s.showIcons, I18n::Tr("settings_show_icons_tip"));
    EndCard();
}

// A list's table: name | shown | sound | heard, removed.
bool ListTable(View& v, Actions& a, std::vector<UC::Listed>& list, const char* id, const char* hint, bool uniques) {
    using namespace PluginUi;
    bool changed = false;
    if (list.empty()) return false;
    size_t gone = list.size();
    const float em = ImGui::GetFontSize();
    if (!ImGui::BeginTable(id, 4, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoSavedSettings)) return false;
    ImGui::TableSetupColumn(I18n::TrId("settings_list_name"), ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn(I18n::TrId("settings_list_show"));
    ImGui::TableSetupColumn(I18n::TrId("settings_list_sound"), ImGuiTableColumnFlags_WidthFixed, em * 8.5f);
    ImGui::TableSetupColumn("##buttons");
    ImGui::TableHeadersRow();
    for (size_t i = 0; i < list.size(); ++i) {
        UC::Listed& l = list[i];
        ImGui::PushID(static_cast<int>(i));
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        const float icon = ImGui::GetFrameHeight();
        if (Icon(v, uniques ? UC::Trim(l.name) : IconNameFor(v, l.name), icon)) ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (InputString("##name", I18n::Tr(hint), l.name)) {
            // A copied name may bring a typographic apostrophe.
            for (size_t at; (at = l.name.find("\xE2\x80\x99")) != std::string::npos;) l.name.replace(at, 3, "'");
            for (char& c : l.name) if (c == '\r' || c == '\n') c = ' ';
            changed = true;
        }
        ImGui::TableNextColumn();
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (std::max)(0.0f, (ImGui::GetContentRegionAvail().x - icon) * 0.5f));
        changed |= ImGui::Checkbox("##show", &l.show);
        Tip(I18n::Tr("settings_list_show_tip"));
        ImGui::TableNextColumn();
        ImGui::SetNextItemWidth(-FLT_MIN);
        const bool missing = !l.sound.empty() && v.sounds &&
                             std::find(v.sounds->begin(), v.sounds->end(), l.sound) == v.sounds->end();
        if (missing) ImGui::PushStyleColor(ImGuiCol_Text, Colors().Warning);
        const bool open = ImGui::BeginCombo("##sound", l.sound.empty() ? I18n::Tr("settings_sound_none") : l.sound.c_str());
        if (missing) ImGui::PopStyleColor();
        if (open) {
            if (ImGui::Selectable(I18n::TrId("settings_sound_none"), l.sound.empty())) {
                l.sound.clear();
                changed = true;
            }
            if (v.sounds)
                for (const std::string& file : *v.sounds)
                    if (ImGui::Selectable(file.c_str(), file == l.sound)) {
                        l.sound = file;
                        a.playSound = file;   // heard at once
                        changed = true;
                    }
            ImGui::EndCombo();
        }
        Tip(missing ? I18n::Tr("settings_sound_missing") : I18n::Tr("settings_sound_tip"));
        ImGui::TableNextColumn();
        ImGui::BeginDisabled(l.sound.empty());
        if (SubtleButton(ICON_FA_PLAY)) a.playSound = l.sound;
        ImGui::EndDisabled();
        Tip(I18n::Tr("settings_sound_play_tip"));
        ImGui::SameLine();
        if (SubtleButton(ICON_FA_XMARK)) gone = i;
        Tip(I18n::Tr("settings_tracked_remove_tip"));
        ImGui::PopID();
    }
    ImGui::EndTable();
    if (gone < list.size()) {
        list.erase(list.begin() + static_cast<std::ptrdiff_t>(gone));
        changed = true;
    }
    return changed;
}

void TrackedCard(View& v, Actions& a) {
    using namespace PluginUi;
    Settings& s = *v.settings;
    BeginCard("##ucTracked");
    Heading(ICON_FA_COINS, I18n::Tr("settings_tracked"), I18n::Tr("settings_tracked_help"));
    a.settingsChanged |= Check(I18n::Tr("settings_ignore_own"), "ignoreOwn", &s.ignoreOwnDrops, I18n::Tr("settings_ignore_own_tip"));
    if (ListTable(v, a, s.tracked, "##tracked", I18n::Key("settings_tracked_hint"), false)) a.settingsChanged = a.trackedChanged = true;
    if (s.tracked.empty()) ImGui::TextDisabled("%s", I18n::Tr("settings_tracked_empty"));
    const std::string addLabel = std::string(ICON_FA_PLUS "  ") + I18n::Tr("settings_tracked_add") + "###trackedAdd";
    if (SubtleButton(addLabel.c_str())) {
        s.tracked.emplace_back();
        a.settingsChanged = a.trackedChanged = true;
    }
    Tip(I18n::Tr("settings_tracked_add_tip"));
    const std::string resetLabel = std::string(ICON_FA_ROTATE_LEFT "  ") + I18n::Tr("settings_tracked_reset") + "###trackedReset";
    ImGui::SameLine();
    AlignRight(ButtonWidth(resetLabel.c_str()));
    if (SubtleButton(resetLabel.c_str())) {
        s.tracked = UC::DefaultTracked();
        a.settingsChanged = a.trackedChanged = true;
    }
    Tip(I18n::Tr("settings_tracked_reset_tip"));
    Hint(I18n::Tr("settings_tracked_note"));
    EndCard();
}

// The uniques the player waits for.
void WantedCard(View& v, Actions& a) {
    using namespace PluginUi;
    Settings& s = *v.settings;
    BeginCard("##ucWanted");
    Heading(ICON_FA_GEM, I18n::Tr("settings_wanted"), I18n::Tr("settings_wanted_help"));
    a.settingsChanged |= ListTable(v, a, s.uniques, "##wanted", I18n::Key("settings_wanted_hint"), true);
    const std::string addLabel = std::string(ICON_FA_PLUS "  ") + I18n::Tr("settings_tracked_add") + "###wantedAdd";
    if (SubtleButton(addLabel.c_str())) {
        s.uniques.push_back({ "", true, UC::kDefaultSound });
        a.settingsChanged = true;
    }
    Tip(I18n::Tr("settings_wanted_add_tip"));
    Hint(I18n::Tr("settings_wanted_note"));
    EndCard();
}

void SoundCard(View& v, Actions& a) {
    using namespace PluginUi;
    Settings& s = *v.settings;
    BeginCard("##ucSound");
    Heading(ICON_FA_VOLUME_HIGH, I18n::Tr("settings_sounds"));
    const char* volumeLabel = I18n::Tr("settings_sound_volume");
    const LabelColumn col({ volumeLabel });
    a.settingsChanged |= SliderIntRow(col, volumeLabel, "##volume", &s.soundVolume, 0, 100, "%d%%", I18n::Tr("settings_sound_volume_tip"));
    Hint(I18n::Tr("settings_sounds_hint"));
    if (v.diag && !v.diag->soundError.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, Colors().Error);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(I18n::TrF("settings_sound_failed", { { "error", v.diag->soundError } }).c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
    }
    const std::string openLabel = std::string(ICON_FA_FOLDER_OPEN "  ") + I18n::Tr("settings_sounds_open") + "###openSounds";
    AlignRight(ButtonWidth(openLabel.c_str()));
    if (SubtleButton(openLabel.c_str())) a.openSounds = true;
    EndCard();
}

void TiersCard(View& v, Actions& a) {
    using namespace PluginUi;
    Settings& s = *v.settings;
    BeginCard("##ucTiers");
    Heading(ICON_FA_RANKING_STAR, I18n::Tr("settings_tiers"), I18n::Tr("settings_tiers_help"));
    {
        const LabelColumn col({ I18n::Tr(kThresholdKeys[0]), I18n::Tr(kThresholdKeys[1]), I18n::Tr(kThresholdKeys[2]) });
        const char* units[2] = { I18n::Tr("unit_ex"), I18n::Tr("unit_div") };
        const ImGuiStyle& style = ImGui::GetStyle();
        const float unitWidth = (std::max)(ButtonWidth(units[0]), ButtonWidth(units[1])) + ImGui::GetFrameHeight() +
                                style.ItemInnerSpacing.x;
        for (int i = 0; i < 3; ++i) {
            ImGui::PushStyleColor(ImGuiCol_Text, TierColor(i));
            col.RowNoWidth(I18n::Tr(kThresholdKeys[i]));
            ImGui::PopStyleColor();
            ImGui::SetNextItemWidth((std::max)(ImGui::GetFontSize() * 6.0f,
                                               ImGui::GetContentRegionAvail().x - unitWidth - style.ItemSpacing.x));
            a.settingsChanged |= ImGui::SliderFloat(kThresholdIds[i], &s.thresholds[i].value, 0.1f, 1000.0f, "%.1f",
                                                    ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
            Tip(I18n::Tr("settings_tier_tip"));
            ImGui::SameLine();
            ImGui::SetNextItemWidth(unitWidth);
            a.settingsChanged |= Combo(kThresholdUnitIds[i], s.thresholds[i].unit, units, 2);
        }
    }
    Hint(I18n::Tr("settings_tiers_hint"));
    if (v.ctx && v.ctx->Prices.GetStatus().loaded)
        Hint(I18n::TrF("settings_rate", { { "divine", Num("%.0f", v.rates.divineInChaos / v.rates.exaltedInChaos) } }).c_str());
    const std::string resetLabel = std::string(ICON_FA_ROTATE_LEFT "  ") + I18n::Tr("settings_tiers_reset") + "###resetTiers";
    AlignRight(ButtonWidth(resetLabel.c_str()));
    if (SubtleButton(resetLabel.c_str())) {
        s.thresholds = UC::kDefaultThresholds;
        a.settingsChanged = true;
    }
    Tip(I18n::Tr("settings_tiers_reset_tip"));
    EndCard();
}

void NotifyCard(View& v, Actions& a) {
    using namespace PluginUi;
    Settings& s = *v.settings;
    BeginCard("##ucNotify");
    Heading(ICON_FA_BELL, I18n::Tr("settings_notify"));
    a.settingsChanged |= Check(I18n::Tr("settings_notify_enable"), "notify", &s.notify, I18n::Tr("settings_notify_enable_tip"));
    const char* tierLabel = I18n::Tr("settings_notify_min_tier");
    const char* durationLabel = I18n::Tr("settings_notify_duration");
    const char* positionLabel = I18n::Tr("settings_notify_position");
    const LabelColumn col({ tierLabel, durationLabel, positionLabel });
    ImGui::BeginDisabled(!s.notify);
    col.Row(tierLabel);
    const char* tiers[4] = { I18n::Tr(kNotifyTierKeys[0]), I18n::Tr(kNotifyTierKeys[1]), I18n::Tr(kNotifyTierKeys[2]),
                             I18n::Tr(kNotifyTierKeys[3]) };
    a.settingsChanged |= Combo("##notifyTier", s.notifyMinTier, tiers, 4);
    Tip(I18n::Tr("settings_notify_min_tier_tip"));
    ImGui::EndDisabled();
    a.settingsChanged |= SliderFloatRow(col, durationLabel, "##notifyDuration", &s.notifySeconds, 3.0f, 20.0f, "%.0f",
                                        I18n::Tr("settings_notify_duration_tip"));
    a.settingsChanged |= SliderIntRow(col, positionLabel, "##notifyPosition", &s.notifyPercent, 2, 80, "%d",
                                      I18n::Tr("settings_notify_position_tip"));
    const std::string testLabel = std::string(ICON_FA_PLAY "  ") + I18n::Tr("settings_notify_test") + "###testNotify";
    AlignRight(ButtonWidth(testLabel.c_str()));
    if (SubtleButton(testLabel.c_str())) a.testToast = true;
    Tip(I18n::Tr("settings_notify_test_tip"));
    EndCard();
}

void DataCard(View& v, Actions& a) {
    using namespace PluginUi;
    BeginCard("##ucData");
    Heading(ICON_FA_DATABASE, I18n::Tr("settings_data"));
    Hint(I18n::Tr("settings_data_hint"));
    a.settingsChanged |= Check(I18n::Tr("settings_write_log"), "writeLog", &v.settings->writeLog, I18n::Tr("settings_write_log_tip"));
    ResetAllButton(v, a);
    EndCard();
}

void Diagnostics(View& v) {
    const Diag* d = v.diag;
    if (!d) return;
    const UC::ScanStats& st = d->stats;
    Show(I18n::TrF("diag_items", { { "count", Num("%d", st.items) } }));
    Show(I18n::TrF("diag_resolved", { { "count", Num("%d", st.resolved) } }));
    Show(I18n::TrF("diag_pending", { { "count", Num("%d", st.pending) } }));
    Show(I18n::TrF("diag_found", { { "uniques", Num("%d", st.uniques) }, { "stackables", Num("%d", st.stackables) },
                                   { "waiting", Num("%d", static_cast<int>(v.tracker->HeldCount())) } }));
    Show(I18n::TrF("diag_positions", { { "grid", Num("%d", d->posGrid) }, { "world", Num("%d", d->posWorld) },
                                       { "render", Num("%d", d->posRender) }, { "none", Num("%d", d->posNone) } }));
    Show(I18n::TrF("diag_seen", { { "count", Num("%d", static_cast<int>(v.tracker->SeenCount())) } }));
    Show(I18n::TrF("diag_scan", { { "ms", Num("%.2f", d->scanMs) }, { "worst", Num("%.1f", d->worstScanMs) },
                                  { "every", Num("%.0f", d->scanEvery * 1000.0) } }));
    Show(I18n::TrF("diag_lost", { { "count", Num("%d", v.resolver->LostUnread()) } }));
    Show(I18n::TrF("diag_backpack", { { "count", d->backpackItems >= 0 ? Num("%d", d->backpackItems) : std::string("-") } }));
    Show(I18n::TrF("diag_saved", { { "date", FormatDate(d->savedAt) } }));
    ImGui::TextDisabled("%s", d->configDir.c_str());
    if (!d->saveError.empty())
        ImGui::TextColored(PluginUi::Colors().Error, "%s", I18n::TrF("diag_save_error", { { "file", d->saveError } }).c_str());
    ImGui::TextUnformatted(v.tracker->InRun() ? I18n::Tr("diag_counting") : I18n::Tr("diag_not_counting"));
    ImGui::TextWrapped("%s", v.ctx->Prices.CanLookupByItem() ? I18n::Tr("diag_by_item_yes") : I18n::Tr("diag_by_item_no"));
    const PluginSDK::PriceStatus prices = v.ctx->Prices.GetStatus();
    if (prices.loaded) Show(I18n::TrF("diag_prices_loaded", { { "count", Num("%d", prices.totalItems) } }));
    else ImGui::TextColored(PluginUi::Colors().Warning, "%s", I18n::Tr("diag_prices_loading"));
    if (d->unreadable) {
        ImGui::PushStyleColor(ImGuiCol_Text, PluginUi::Colors().Error);
        PluginUi::Hint(I18n::Tr("diag_unreadable"));
        ImGui::PopStyleColor();
    }

    // The counter's last decisions (also in config/events.log).
    ImGui::Spacing();
    if (PluginUi::Disclosure(I18n::Tr("diag_events"), "diagEvents")) {
        if (d->events.empty()) ImGui::TextDisabled("%s", I18n::Tr("diag_none"));
        for (auto it = d->events.rbegin(); it != d->events.rend(); ++it) ImGui::TextUnformatted(it->c_str());
    }

    // What lies in view, as resolved (tracked or not).
    ImGui::Spacing();
    ImGui::TextDisabled("%s", I18n::Tr("diag_in_view"));
    if (d->inView.empty()) {
        ImGui::TextDisabled("%s", I18n::Tr("diag_none"));
    } else if (ImGui::BeginTable("##diagView", 4, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg |
                                                      ImGuiTableFlags_BordersInnerV)) {
        ImGui::TableSetupColumn(I18n::TrId("col_item"));
        ImGui::TableSetupColumn(I18n::TrId("col_base"));
        ImGui::TableSetupColumn(I18n::TrId("col_units"));
        ImGui::TableSetupColumn(I18n::TrId("col_price"));
        ImGui::TableHeadersRow();
        int shown = 0;
        for (const UC::GroundFind& f : d->inView) {
            if (++shown > 14) break;
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            const std::string& name = !f.english.empty() ? f.english : f.uniqueName;
            const ImVec4 color = f.kind == UC::kKindUnique ? UniqueColor() : CurrencyColor();
            if (!f.identityDone) ImGui::TextDisabled("%s", name.empty() ? I18n::Tr("diag_identity_pending") : name.c_str());
            else if (name.empty()) ImGui::TextDisabled("%s", I18n::Tr("unknown_item"));
            else ImGui::TextColored(color, "%s", UcText::Shorten(name, 30).c_str());
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s\n%s", f.path.c_str(),
                                  f.hasPos ? Num("%d, %d", f.cellX, f.cellY).c_str() : I18n::Tr("diag_no_position"));
            ImGui::TableSetColumnIndex(1);
            ImGui::TextDisabled("%s", UcText::Shorten(f.baseName, 24).c_str());
            ImGui::TableSetColumnIndex(2);
            ImGui::Text("%d", f.stack);
            ImGui::TableSetColumnIndex(3);
            if (f.unitChaos > 0.0) ImGui::TextUnformatted(FormatValue(f.unitChaos * f.stack, v).c_str());
            else ImGui::TextDisabled("%s", I18n::Tr("price_none"));
        }
        ImGui::EndTable();
    }

    // The stackable paths the host named, and where it disagrees with the seed table.
    ImGui::Spacing();
    PluginUi::Hint(I18n::Tr("diag_paths"));
    int shownPaths = 0;
    for (const auto& [path, p] : v.resolver->Paths()) {
        if (!p.fromHost && p.seed.empty()) continue;
        if (++shownPaths > 16) break;
        const bool mismatch = p.fromHost && !p.seed.empty() && p.seed != p.english;
        const std::string line = path.substr(path.rfind('/') == std::string::npos ? 0 : path.rfind('/') + 1) + " = " +
                                 (p.english.empty() ? std::string("?") : p.english);
        if (mismatch) ImGui::TextColored(PluginUi::Colors().Warning, "%s", line.c_str());
        else if (p.fromHost) ImGui::TextUnformatted(line.c_str());
        else ImGui::TextDisabled("%s", line.c_str());
        if (mismatch && ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", I18n::TrF("diag_seed_mismatch", { { "seed", p.seed } }).c_str());
    }

    // The current area's modifiers as the game lists them.
    ImGui::Spacing();
    ImGui::TextDisabled("%s", I18n::Tr("diag_mods"));
    if (d->liveMods.empty()) ImGui::TextDisabled("%s", I18n::Tr("diag_none"));
    for (const UC::MapMod& m : d->liveMods) {
        ImGui::TextUnformatted(m.text.c_str());
        ImGui::SameLine();
        ImGui::TextDisabled("%s = %d", m.statId.empty() ? "?" : m.statId.c_str(), m.value);
    }
    ImGui::Spacing();
    PluginUi::Hint(I18n::Tr("diag_hint"));
}

} // namespace

void DrawSettingsPage(View& v, Actions& actions) {
    // At the top, in reach whatever the size of the menu.
    const std::string openLabel = std::string(ICON_FA_FOLDER_OPEN "  ") + I18n::Tr("settings_open_data") + "###openData";
    PluginUi::AlignRight(PluginUi::ButtonWidth(openLabel.c_str()));
    if (PluginUi::SubtleButton(openLabel.c_str())) actions.openData = true;
    PluginUi::Tip(I18n::Tr("settings_open_data_tip"));
    WindowCard(v, actions);
    ImGui::Spacing();
    ContentCard(v, actions);
    ImGui::Spacing();
    WantedCard(v, actions);
    ImGui::Spacing();
    TrackedCard(v, actions);
    ImGui::Spacing();
    SoundCard(v, actions);
    ImGui::Spacing();
    TiersCard(v, actions);
    ImGui::Spacing();
    NotifyCard(v, actions);
    ImGui::Spacing();
    DataCard(v, actions);
    ImGui::Spacing();
    if (PluginUi::BeginDiagnostics(I18n::Tr("diag_tip"))) {
        Diagnostics(v);
        PluginUi::EndDiagnostics();
    }
}

} // namespace UcUi
