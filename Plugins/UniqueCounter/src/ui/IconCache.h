// IconCache.h - item icons as D3D11 textures, by the item's English name.
//
// FarmCounter's way (src/IconTextures.cpp): a PNG decoded with stb_image, uploaded with the
// host's D3D11 device (ctx()->D3DDevice) as a shader resource view, which is the ImTextureID
// the host's renderer draws. The PNG is the host's: the icon its price list cached for the item
// (Prices.LookupPrice(name).iconPath), else the host's currency icon
// (<POE2Fixer>/resources/currency/poe2/<name>.png). No icon (yet) is no error: the views draw
// text only, and the item is asked again every kRetrySec.
#pragma once

#include "Ui.h"

#include <string>
#include <unordered_map>

namespace UcUi {

class IconCache {
public:
    static constexpr double kRetrySec = 10.0;
    static constexpr int kLoadsPerFrame = 2;   // new icons a frame: no stall when a list opens

    ~IconCache() { Release(); }

    void SetContext(const PluginSDK::Context* ctx) { m_ctx = ctx; }
    // The host's ID3D11Device* (nullptr: no icons).
    void SetDevice(void* device) { m_device = device; }
    // Releases every texture (disable; also before a re-enable that skipped the disable).
    void Release();
    // Once per drawn frame, before the views.
    void BeginFrame() { m_loadsLeft = kLoadsPerFrame; }

    // The item's texture, 0 while it has none.
    ImTextureID Get(const std::string& name);

private:
    struct Entry {
        ImTextureID tex = 0;
        double retryAt = 0.0;
    };

    ImTextureID Load(const std::string& name);

    const PluginSDK::Context* m_ctx = nullptr;
    void* m_device = nullptr;
    int m_loadsLeft = kLoadsPerFrame;
    std::unordered_map<std::string, Entry> m_items;   // lower-case name -> icon
};

} // namespace UcUi
