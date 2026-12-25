// IconCache.cpp - see IconCache.h.
#include "IconCache.h"

#include <Windows.h>
#include <d3d11.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

#pragma warning(push, 0)
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_SIMD
#define STBI_NO_STDIO
#include "../../../../POEFixer/imgui/stb_image.h"
#pragma warning(pop)

namespace UcUi {

namespace {

double NowSec() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::wstring Widen(const std::string& utf8) {
    if (utf8.empty()) return std::wstring();
    const int n = ::MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (n <= 0) return std::wstring();
    std::wstring w(static_cast<size_t>(n), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), w.data(), n);
    return w;
}

// The host's currency icons: <the host's folder>/resources/currency/poe2.
std::filesystem::path CurrencyIconDir() {
    wchar_t exe[MAX_PATH] = {};
    if (!::GetModuleFileNameW(nullptr, exe, MAX_PATH)) return {};
    return std::filesystem::path(exe).parent_path() / L"resources" / L"currency" / L"poe2";
}

ImTextureID LoadPng(ID3D11Device* device, const std::filesystem::path& file) {
    if (!device || file.empty()) return 0;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(file, ec)) return 0;
    std::ifstream in(file, std::ios::binary);
    if (!in.is_open()) return 0;
    std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (bytes.empty() || bytes.size() > 8u * 1024u * 1024u) return 0;
    int w = 0, h = 0;
    unsigned char* data = stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &w, &h, nullptr, 4);
    if (!data) return 0;
    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = static_cast<UINT>(w);
    desc.Height = static_cast<UINT>(h);
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA init = {};
    init.pSysMem = data;
    init.SysMemPitch = static_cast<UINT>(w * 4);
    ID3D11Texture2D* tex = nullptr;
    HRESULT hr = device->CreateTexture2D(&desc, &init, &tex);
    stbi_image_free(data);
    if (FAILED(hr) || !tex) return 0;
    D3D11_SHADER_RESOURCE_VIEW_DESC sd = {};
    sd.Format = desc.Format;
    sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    sd.Texture2D.MipLevels = 1;
    ID3D11ShaderResourceView* srv = nullptr;
    hr = device->CreateShaderResourceView(tex, &sd, &srv);
    tex->Release();
    if (FAILED(hr) || !srv) return 0;
    return static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(srv));
}

} // namespace

void IconCache::Release() {
    for (auto& kv : m_items)
        if (kv.second.tex) reinterpret_cast<ID3D11ShaderResourceView*>(static_cast<uintptr_t>(kv.second.tex))->Release();
    m_items.clear();
}

ImTextureID IconCache::Get(const std::string& name) {
    if (!m_device || name.empty()) return 0;
    Entry& e = m_items[UC::LowerAscii(name)];
    if (e.tex) return e.tex;
    const double now = NowSec();
    if (now < e.retryAt || m_loadsLeft <= 0) return 0;
    --m_loadsLeft;
    e.tex = Load(name);
    if (!e.tex) e.retryAt = now + kRetrySec;
    return e.tex;
}

ImTextureID IconCache::Load(const std::string& name) {
    ID3D11Device* device = static_cast<ID3D11Device*>(m_device);
    if (m_ctx) {
        const PluginSDK::PriceResult p = m_ctx->Prices.LookupPrice(name);
        if (!p.iconPath.empty())
            if (ImTextureID t = LoadPng(device, std::filesystem::path(Widen(p.iconPath)))) return t;
    }
    const std::filesystem::path dir = CurrencyIconDir();
    if (dir.empty()) return 0;
    return LoadPng(device, dir / (Widen(name) + L".png"));
}

// ---- The views' icon calls (Ui.h) --------------------------------------------------------

namespace {
ImTextureID IconFor(const View& v, const std::string& name) {
    if (!v.icons || !v.settings || !v.settings->showIcons || name.empty()) return 0;
    return v.icons->Get(name);
}
} // namespace

bool Icon(const View& v, const std::string& name, float size) {
    const ImTextureID t = IconFor(v, name);
    if (!t) return false;
    ImGui::Image(ImTextureRef(t), ImVec2(size, size));
    return true;
}

bool IconAt(const View& v, ImDrawList* dl, const std::string& name, const ImVec2& pos, float size, float alpha) {
    const ImTextureID t = IconFor(v, name);
    if (!t || !dl) return false;
    const int a = static_cast<int>(alpha * 255.0f);
    dl->AddImage(ImTextureRef(t), pos, ImVec2(pos.x + size, pos.y + size), ImVec2(0, 0), ImVec2(1, 1),
                 IM_COL32(255, 255, 255, a < 0 ? 0 : (a > 255 ? 255 : a)));
    return true;
}

float IconSpace(const View& v, const std::string& name, float size) {
    return IconFor(v, name) ? size * 1.3f : 0.0f;
}

} // namespace UcUi
