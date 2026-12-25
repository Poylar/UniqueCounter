// Plugins/UniqueCounter/src/Text.h
// Text helpers, taken from ExamplePlugin's examples/Text.h (POEFixer/ExamplePlugin@f7c4e21).
//
//   * Every text a user reads is a key of lang/en.json (lang/ru.json next to the DLL):
//         ImGui::TextUnformatted(I18n::Tr("stats_no_maps"));               // a text
//         if (ImGui::Button(I18n::TrId("window_reset"))) ...                  // "<text>###<key>"
//         Show(I18n::TrF("stack_count", { { "count", Num("%d", n) } }));      // "x{count}"
//   * A text is never a printf format: Num formats numbers here, in code, into named TrF
//     arguments (exactly the text's {placeholders}).
//   * Nothing translated is kept in a static: a static table holds keys, written with I18n::Key.
//   * After editing lang/en.json run node tools/gen_lang.js Plugins/UniqueCounter
//     (it writes src/lang_en.generated.h, included once by UniqueCounter.cpp).
#pragma once
#include "../../../POEFixer/plugin_sdk/PluginSDK.h"
#include "../../../POEFixer/imgui/imgui.h"

#include <sal.h>

#include <cstdarg>
#include <cstdio>
#include <string>

namespace UcText {

// printf for a TrF argument: Num("%.1f", seconds). The format is code, never a translation.
inline std::string Num(_In_z_ _Printf_format_string_ const char* format, ...) {
    char buf[128];
    va_list args;
    va_start(args, format);
    std::vsnprintf(buf, sizeof(buf), format, args);
    va_end(args);
    return buf;
}

// At most `maxChars` characters of the UTF-8 `text` (counted in characters, never bytes).
inline std::string Shorten(const std::string& text, size_t maxChars) {
    const auto starts = [](char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; };
    size_t count = 0;
    for (char c : text) count += starts(c) ? 1 : 0;
    if (count <= maxChars) return text;
    const size_t keep = maxChars > 3 ? maxChars - 3 : 0;
    size_t chars = 0;
    for (size_t i = 0; i < text.size(); ++i) {
        if (!starts(text[i])) continue;
        if (chars == keep) return text.substr(0, i) + "...";
        ++chars;
    }
    return text;
}

// One line of a text TrF built (TextUnformatted: a translation is no format).
inline void Show(const std::string& text) { ImGui::TextUnformatted(text.c_str()); }

} // namespace UcText
