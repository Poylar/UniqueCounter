// tests/drop_host/drop_host.cpp - Drop Counter against a scripted game: no POE2Fixer, no game. Items
// fall, and events.log has to tell that the listed ones were found and their sound was played.
//   drop_host.exe <work dir>
#include "../../Plugins/UniqueCounter/UniqueCounter.cpp"

#include <cstdio>
#include <sstream>
#include <thread>

struct Item { std::string english, base; std::wstring path; int rarity; float chaos; uint32_t id; bool there = false; };
static std::vector<std::unique_ptr<Item>> g_items;
static size_t Copy(const std::string& s, char* buf, size_t n) { if (buf && n) { const size_t k = (std::min)(s.size(), n - 1); memcpy(buf, s.data(), k); buf[k] = 0; } return s.size() + 1; }
static const Item* Of(uintptr_t a) { return reinterpret_cast<const Item*>(a); }
static int g_bad = 0;
static void Check(bool ok, const std::string& what) { std::printf("%s %s\n", ok ? "ok    " : "FAILED", what.c_str()); g_bad += !ok; }

int main(int, char** argv) {
    const auto dir = std::filesystem::absolute(argv[1]) / "Plugins" / "UniqueCounter";
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir / "config" / "sounds", ec);
    { std::ofstream o(dir / "config" / "sounds" / "bad.mp3"); o << "no music"; }
    { std::ofstream o(dir / "config" / "settings.txt"); o << "SoundVolume=5\nNotify=0\nNotifyMinTier=3\nTrackedSaved=2\nTrack=Hinekora's Lock\nItemShow=1\nItemSound=chime.wav\nTrack=Chaos Orb\nItemShow=0\nItemSound=\nTrack=Kalandra's Touch\nItemShow=1\nItemSound=bell.wav\nUnique= andvarius \nItemShow=1\nItemSound=chime.wav\nUnique=Headhunter Heavy Belt\nItemShow=1\nItemSound=bad.mp3\n"; }
    const auto add = [](const char* e, const char* b, const wchar_t* p, int r, float c) { g_items.push_back(std::make_unique<Item>(Item{ e, b, p, r, c, 100u + static_cast<uint32_t>(g_items.size()) })); };
    add("Andvarius", "Gold Ring", L"Metadata/Items/Rings/FourRing1", 3, 34.0f);
    add("Chaos Orb", "Chaos Orb", L"Metadata/Items/Currency/CurrencyRerollRare", 0, 1.0f);
    add("Hinekora's Lock", "Hinekora's Lock", L"Metadata/Items/Currency/SomeLock", 0, 90000.0f);
    add("Headhunter", "Heavy Belt", L"Metadata/Items/Belts/FourBelt1", 3, 9000.0f);
    add("Kalandra's Touch", "Ring", L"Metadata/Items/Rings/FourRing2", 3, 0.0f);
    add("Surge of the Tide", "Lumbering Talisman", L"Metadata/Items/T", 3, 0.1f);

    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(1600.0f, 900.0f);
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    io.Fonts->AddFontDefault();
    HostAbi h{};
    h.version = PLUGIN_SDK_VERSION;
    h.size_bytes = sizeof(HostAbi);
    h.imgui_context = ImGui::GetCurrentContext();
    h.log.log = [](const char*, const char*) {};
    h.overlay.set_wants_overlay_input = [](void*, int32_t) {};
    h.game.is_menu_visible = [] { return 0; };
    h.game.get_snapshot = [](SnapshotAbi* o) {
        *o = SnapshotAbi{};
        o->game_state = PSDK_GAME_STATE_IN_GAME;
        o->is_attached = 1;
        o->area_change_counter = 3;
        o->world_to_grid_convertor = 10.87f;
        o->area_name_addr = reinterpret_cast<uintptr_t>("MapVaalCity");
        o->area_hash_addr = reinterpret_cast<uintptr_t>("A1B2");
    };
    h.memory.read_string = [](uintptr_t a, char* b, size_t n) { return Copy(reinterpret_cast<const char*>(a), b, n); };
    h.memory.read_wstring = [](uintptr_t a, wchar_t* b, size_t n) { const std::wstring s = reinterpret_cast<const wchar_t*>(a); if (b && n) { const size_t k = (std::min)(s.size(), n - 1); memcpy(b, s.data(), k * 2); b[k] = 0; } return s.size() + 1; };
    static const auto fill = [](const Item* i, EntityInfoAbi* e, ComponentAddressesAbi* c) {
        *e = EntityInfoAbi{}; *c = ComponentAddressesAbi{};
        e->id = i->id; e->address = reinterpret_cast<uintptr_t>(i); e->entity_type = PSDK_ENTITY_TYPE_ITEM; e->is_valid = 1;
        e->grid_x = static_cast<float>(i->id); e->grid_y = 50.0f; e->path_addr = reinterpret_cast<uintptr_t>(i->path.c_str());
        if (i->rarity == 3) c->mods = e->address;
    };
    h.entities.enumerate = [](PsdkEntityVisitorFn cb, void* ud) { for (auto& i : g_items) if (i->there) { EntityInfoAbi e; ComponentAddressesAbi c; fill(i.get(), &e, &c); if (!cb(&e, &c, ud)) return; } };
    h.get_world_item_inner = [](uintptr_t a, EntityInfoAbi* e, ComponentAddressesAbi* c) -> int32_t { fill(Of(a), e, c); return 1; };
    h.components.read_mods = [](uintptr_t a, ModsAbi* m) -> int32_t { *m = ModsAbi{}; m->valid = 1; m->is_identified = 1; m->rarity = Of(a)->rarity; return 1; };
    h.inventory.read_item_base_type_name = [](uintptr_t a, char* b, size_t n) { return Copy(Of(a)->base, b, n); };
    h.inventory.read_item_unique_name = [](uintptr_t, char* b, size_t n) { return Copy("", b, n); };
    h.prices.get_rates = [](float* d, float* e) { *d = 200.0f; *e = 2.0f; };
    h.prices.get_status = [](PriceStatusAbi* s) { *s = PriceStatusAbi{}; s->loaded = 1; };
    h.lookup_price_by_item = [](uintptr_t a, PriceResultAbi* o, char* name, int32_t n) -> int32_t { Copy(Of(a)->english, name, static_cast<size_t>(n)); if (o) { *o = PriceResultAbi{}; o->found = Of(a)->chaos > 0.0f; o->chaos = Of(a)->chaos; } return Of(a)->chaos > 0.0f; };

    PluginSDK::Plugin* p = CreatePlugin();
    const std::u8string d8 = dir.u8string();
    PluginSDK_AttachHost(p, &h, reinterpret_cast<const char*>(d8.c_str()));
    p->OnEnable(true);
    const auto run = [&](double seconds) {
        for (const double end = SteadySeconds() + seconds; SteadySeconds() < end;) {
            io.DeltaTime = 0.02f;
            ImGui::NewFrame();
            p->DrawUI();
            ImGui::Begin("page"); p->DrawSettings(); ImGui::End();
            ImGui::Render();
            for (ImTextureData* t : ImGui::GetPlatformIO().Textures) { if (t->Status == ImTextureStatus_WantCreate) t->SetTexID(static_cast<ImTextureID>(1000 + t->UniqueID)); t->SetStatus(ImTextureStatus_OK); }
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    };
    run(0.5);
    for (auto& i : g_items) { i->there = true; run(i->english == "Kalandra's Touch" || i->english == "Headhunter" ? 3.6 : 1.5); }
    p->OnDisable();
    std::ifstream in(dir / "config" / "events.log");
    std::stringstream all;
    all << in.rdbuf();
    const std::string log = all.str();
    const auto count = [&](const std::string& what) { int n = 0; for (size_t at = 0; (at = log.find(what, at)) != std::string::npos; ++at) ++n; return n; };
    const auto line = [&](const char* tag, const std::string& rest) { return count(UcText::Num("%-32s", tag) + rest); };
    Check(line("counted", "") == 6, "six drops counted");
    Check(line("on the list", " andvarius   sound chime.wav") == 1, "a unique of the list, typed carelessly, with all notifications off");
    Check(line("on the list", "Chaos Orb  not shown  no sound") == 1, "a currency that is only counted");
    Check(line("on the list", "Hinekora's Lock  sound chime.wav") == 1, "Hinekora's Lock");
    Check(line("on the list", "Kalandra's Touch  sound bell.wav") == 1, "a unique in the currency's list, without a price");
    Check(line("on the list", "") == 5, "nothing else is on a list");
    Check(line("sound played", "chime.wav") == 2 && line("sound played", "bell.wav") == 1, "their sounds were played");
    Check(line("another sound played", "bad.mp3") == 1, "a broken mp3: the standard sound, and the reason");
    Check(count("sound FAILED") == 0, "no sound failed");
    if (g_bad) std::printf("%s", log.c_str());
    DestroyPlugin(p);
    std::printf("%d failed\n", g_bad);
    return g_bad;
}
