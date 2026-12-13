// DAOCustomization (Character Customization Anywhere): cambiar la cabeza del héroe desde el inventario con el editor de cabezas
// que el propio juego usa en la creación de personaje (GUI::GUIPaperdoll, el mismo objeto que dibuja el
// muñeco del inventario). Solo para uso personal.
//
// Teclas, con el inventario abierto y el héroe a la vista:
//   Ctrl+B          entra en el modo espejo (el muñeco toma la primera cara predefinida de su raza)
//                   o sale de él sin aplicar nada
//   Izq. / Der.     peinado anterior / siguiente
//   Arriba / Abajo  color de pelo
//   RePág / AvPág   cara predefinida (trae su propio peinado y colores)
//   Intro           aplica la cabeza al héroe y la deja guardada en la partida (al salvar)
//   Retroceso       descarta los cambios
//
// Direcciones del ejecutable GOG 1.05.13263.0, leídas en dev/CHARGEN.md de DAOLib y comprobadas
// desensamblando: se verifican los primeros bytes de cada función antes de usarlas.
#include "dao/ClientExoApp.h"
#include "dao/Frame.h"
#include "dao/Gui.h"
#include "dao/Input.h"
#include "dao/Log.h"
#include "dao/Module.h"
#include "dao/Party.h"
#include "dao/Plugin.h"
#include "dao/core/Relocate.h"
#include "dao/generated/ScriptApi.h"
#include "dao/Tlk.h"
#include "dao/core/GfxMovie.h"
#include "EspejoUi.h"

#include <spdlog/spdlog.h>
#include <windows.h>
#include <shlobj.h>
#pragma comment(lib, "shell32.lib")

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <array>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <cwctype>
#include <string>

namespace
{

// --- direcciones (VA preferidas del exe GOG) -------------------------------------------------------
constexpr std::uintptr_t kGuiSystem_Scene = 0x00523FD0;      // void* __thiscall(GUISystem*, int id)
constexpr std::uintptr_t kPaperdoll_Refresh = 0x007B8470;    // void __thiscall(pd, creature, loadMorph, noSync)
constexpr std::uintptr_t kPaperdoll_SetPreset = 0x0080AD80;  // void __thiscall(pd, float) slider 40
constexpr std::uintptr_t kPaperdoll_SetHair = 0x008052C0;    // void __thiscall(pd, float) slider 41
constexpr std::uintptr_t kPaperdoll_SetHairCol = 0x008056A0; // void __thiscall(pd, float) slider 43
constexpr std::uintptr_t kPaperdoll_Commit = 0x00803000;     // void __thiscall(pd): CommitHeadMorph
constexpr std::uintptr_t kMorphConfig = 0x008042D0;          // CharGenMorphConfig* __cdecl()
constexpr std::uintptr_t kPaperdoll_RaceGender = 0x007FDCF0; // int __thiscall(pd): 0..5
constexpr std::uintptr_t kPaperdoll_ShowHeadGear = 0x007B2D80; // void __thiscall(pd, bool): partes 3 y 4 (casco)
constexpr std::uintptr_t kPaperdoll_CameraPreset = 0x007B38A0; // void __thiscall(pd, int): 0 cuerpo, 1 cabeza
constexpr std::uintptr_t kObject_SceneNode = 0x006958D0;     // void* __thiscall(obj): nodo del modelo (+8)
constexpr std::uintptr_t kResourceHandle_Assign = 0x004F4710; // ResourceHandle::operator=(const ResourceHandle*)

// Cada función con su ID de la biblioteca de direcciones de DAOLib (extern/DAOAddressLibrary,
// data/addresses.csv), el mismo en GOG, Steam y EA: en la tienda que esté corriendo se busca su dirección.
struct Expected
{
    std::uintptr_t va;                  // en el exe de GOG (como la leí en Ghidra)
    std::array<std::uint8_t, 8> bytes;  // sus primeros bytes en GOG
    std::uint32_t id;                   // su ID en la biblioteca
};
constexpr std::array<Expected, 14> kExpected = {{
    {0x0080ADA0, {0x6A, 0xFF, 0x68, 0xBC, 0xEA, 0xAB, 0x00, 0x64}, 21778},
    {0x00A5CB20, {0x8B, 0x49, 0x18, 0x32, 0xC0, 0x85, 0xC9, 0x74}, 33440},
    {kObject_SceneNode, {0x8B, 0x41, 0x70, 0x8B, 0x50, 0x60, 0x83, 0xC1}, 14098},
    {kResourceHandle_Assign, {0x56, 0x8B, 0xF1, 0x8B, 0x06, 0x57, 0x8B, 0x7C}, 5817},
    {kPaperdoll_ShowHeadGear, {0x57, 0x83, 0xC1, 0x5C, 0xE8, 0xE7, 0x0E, 0xC5}, 20078},
    {kPaperdoll_CameraPreset, {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x6A, 0xFF}, 20096},
    {kPaperdoll_Refresh, {0x6A, 0xFF, 0x68, 0xEB, 0x85, 0xAB, 0x00, 0x64}, 20210},
    {kPaperdoll_SetPreset, {0xD9, 0x44, 0x24, 0x04, 0x6A, 0x01, 0x6A, 0x01}, 21777},
    {kPaperdoll_SetHair, {0x6A, 0xFF, 0x68, 0x30, 0xDE, 0xAB, 0x00, 0x64}, 21755},
    {kPaperdoll_SetHairCol, {0x83, 0xEC, 0x08, 0xD9, 0x44, 0x24, 0x0C, 0x53}, 21757},
    {kPaperdoll_Commit, {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x6A, 0xFF}, 21710},
    {kGuiSystem_Scene, {0x8D, 0x44, 0x24, 0x04, 0x50, 0x83, 0xC1, 0x58}, 6962},
    {kMorphConfig, {0x6A, 0xFF, 0x68, 0xA6, 0xDC, 0xAB, 0x00, 0x64}, 21749},
    {kPaperdoll_RaceGender, {0x8B, 0x41, 0x58, 0x50, 0xE8, 0xA7, 0xFF, 0xFF}, 21605},
}};

// campos de GUIPaperdoll
constexpr std::size_t kPd_Hero = 0x58;
constexpr std::size_t kPd_PaperCreature = 0x68; // el atributo de +0x5C guarda el puntero en su +0xC
constexpr std::size_t kPd_Preset = 0x298; // floats de los deslizadores: +0x1F8 + 4 * id
constexpr std::size_t kPd_Hair = 0x29C;
constexpr std::size_t kPd_HairCol = 0x2A4;
// CharGenMorphConfig: listas de 16 bytes (begin en +4, end en +8), entradas de 0x1C bytes
constexpr std::size_t kEntry = 0x1C;
constexpr std::size_t kCfg_HairColours = 0x190;

bool g_ok = false;
bool g_editing = false;
int g_preset = 0, g_hair = 0, g_col = 0;
void *g_viewed = nullptr;
bool g_pendingIdle = false; // el héroe reconstruido espera su animación de reposo // muñeco al que ya se le quitó el casco y se acercó la cámara

template <class T> T At(const void *p, std::size_t off)
{
    T v;
    std::memcpy(&v, static_cast<const std::byte *>(p) + off, sizeof(T));
    return v;
}

// Dirección real de cada función en la tienda que corre, rellenada por CheckAddresses
std::array<std::pair<std::uintptr_t, std::uintptr_t>, 14> g_resolved{};

std::uintptr_t Va(std::uintptr_t preferred)
{
    for (const auto &[gog, real] : g_resolved)
        if (gog == preferred && real != 0)
            return real;
    return dao::core::Relocate(preferred, dao::Module::Base());
}

bool CheckAddresses()
{
    std::size_t i = 0;
    for (const auto &e : kExpected)
    {
        const auto id = static_cast<dao::AddressId>(e.id);
        const std::uintptr_t real = dao::Module::Address(id);
        const auto entry = dao::Module::Find(id);
        if (real == 0 || !entry || dao::Module::Preferred(id) != e.va)
        {
            spdlog::error("[Customization] la función {:#x} (ID {}) no está en la biblioteca para esta versión "
                          "del juego. El plugin queda desactivado.", e.va, e.id);
            return false;
        }
        if (entry->changed)
        {
            spdlog::error("[Customization] la función {:#x} (ID {}) tiene otro código en esta versión del juego. "
                          "El plugin queda desactivado.", e.va, e.id);
            return false;
        }
        // Donde la función está en el mismo sitio que en GOG (GOG y Steam), se comparan también sus bytes.
        // El plugin no engancha ninguna de estas funciones, solo las llama: si otro mod las ha enganchado,
        // la llamada pasa por su gancho y sigue funcionando. Así que distintos solo es un aviso en el log,
        // con lo encontrado (un E9 al principio es el salto de un gancho), no un motivo para desactivarse.
        // (1.0.0 se desactivaba: un usuario de Steam lo vio en 0x80ada0, 2026-12-13.)
        // En EA la función está en otro sitio y sus bytes llevan otras direcciones: no se comparan.
        if (real == dao::core::Relocate(e.va, dao::Module::Base()) &&
            std::memcmp(reinterpret_cast<const void *>(real), e.bytes.data(), e.bytes.size()) != 0)
        {
            const auto *found = reinterpret_cast<const std::uint8_t *>(real);
            spdlog::warn("[Customization] the bytes at {:#x} (ID {}) differ from the unmodified game: "
                         "{:02x} {:02x} {:02x} {:02x} {:02x} {:02x} {:02x} {:02x}. Another mod may have hooked it; "
                         "the plugin only calls it, so it carries on.",
                         e.va, e.id, found[0], found[1], found[2], found[3], found[4], found[5], found[6], found[7]);
        }
        g_resolved[i++] = {e.va, real};
    }
    if (const auto build = dao::Module::Build())
        spdlog::info("[Customization] {} funciones localizadas en esta versión del juego", i);
    return true;
}

void *InventoryPaperdoll()
{
    auto *app = dao::CClientExoApp::Get();
    if (app == nullptr)
        return nullptr;
    auto *guiSystem = At<void *>(app, 0x158);
    if (guiSystem == nullptr)
        return nullptr;
    using SceneFn = void *(__thiscall *)(void *, int);
    void *inv = reinterpret_cast<SceneFn>(Va(kGuiSystem_Scene))(guiSystem, 8); // GUIInventory
    return inv ? At<void *>(inv, 0xC0) : nullptr;
}

dao::ObjectId HeroId()
{
    return dao::script::api::GetHero();
}

void *HeroPtr()
{
    auto *app = dao::CClientExoApp::Get();
    return app ? static_cast<void *>(app->GetCreatureById(HeroId())) : nullptr;
}

bool InventoryShowsHero()
{
    const auto screen = dao::gui::CurrentFullScreen();
    if (!screen || screen->name != L"Inventory")
        return false;
    auto shown = dao::party::ScreenCharacter();
    if (shown == dao::kInvalidObject)
        shown = dao::party::Controlled();
    return shown == HeroId();
}

int ListCount(std::size_t listOffset)
{
    using CfgFn = std::byte *(__cdecl *)();
    std::byte *cfg = reinterpret_cast<CfgFn>(Va(kMorphConfig))();
    if (cfg == nullptr)
        return 0;
    const auto begin = At<std::uintptr_t>(cfg + listOffset, 4);
    const auto end = At<std::uintptr_t>(cfg + listOffset, 8);
    return begin ? static_cast<int>((end - begin) / kEntry) : 0;
}

int RaceGender(void *pd)
{
    using Fn = int(__thiscall *)(void *);
    return reinterpret_cast<Fn>(Va(kPaperdoll_RaceGender))(pd);
}

int Presets(void *pd)
{
    return ListCount(static_cast<std::size_t>(RaceGender(pd) + 1) * 16);
}
int Hairs(void *pd)
{
    return ListCount(static_cast<std::size_t>(RaceGender(pd) + 7) * 16);
}
int HairColours()
{
    return ListCount(kCfg_HairColours);
}

void CallSlider(void *pd, std::uintptr_t setter, int value)
{
    using Fn = void(__thiscall *)(void *, float);
    reinterpret_cast<Fn>(Va(setter))(pd, static_cast<float>(value));
}

// Como la página de apariencia del creador: sin casco y con la cámara en la cabeza (o al revés).
void HeadView(void *pd, bool on)
{
    if (At<void *>(pd, kPd_PaperCreature) == nullptr)
        return;
    using CamFn = void(__thiscall *)(void *, int);
    using GearFn = void(__thiscall *)(void *, bool);
    reinterpret_cast<CamFn>(Va(kPaperdoll_CameraPreset))(pd, on ? 1 : 0);
    reinterpret_cast<GearFn>(Va(kPaperdoll_ShowHeadGear))(pd, !on);
}

void ReadBack(void *pd)
{
    g_preset = static_cast<int>(std::lround(At<float>(pd, kPd_Preset)));
    g_hair = static_cast<int>(std::lround(At<float>(pd, kPd_Hair)));
    g_col = static_cast<int>(std::lround(At<float>(pd, kPd_HairCol)));
}

void Status(const char *what)
{
    if (void *pd = InventoryPaperdoll())
        spdlog::info("[Customization] {}: cara {}/{}, peinado {}/{}, color {}/{}", what, g_preset + 1, Presets(pd),
                     g_hair + 1, Hairs(pd), g_col + 1, HairColours());
}

// Por si las posiciones leídas no fueran las de esta versión: no leer memoria que no existe.
bool Readable(const void *p, std::size_t n)
{
    MEMORY_BASIC_INFORMATION mbi{};
    if (p == nullptr || VirtualQuery(p, &mbi, sizeof mbi) == 0 || mbi.State != MEM_COMMIT)
        return false;
    if ((mbi.Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE)) == 0)
        return false;
    return static_cast<const std::byte *>(p) + n <=
           static_cast<const std::byte *>(mbi.BaseAddress) + mbi.RegionSize;
}

// std::wstring de MSVC 2005 (0x1C bytes): +4 el texto (dentro si la capacidad +0x18 es < 8), +0x14 la longitud
std::wstring WStr(const void *s)
{
    const auto size = At<std::uint32_t>(s, 0x14);
    const auto cap = At<std::uint32_t>(s, 0x18);
    if (size > 260 || cap < size)
        return {};
    const wchar_t *text = cap < 8 ? reinterpret_cast<const wchar_t *>(static_cast<const std::byte *>(s) + 4)
                                  : At<const wchar_t *>(s, 4);
    if (text == nullptr || !Readable(text, size * sizeof(wchar_t)))
        return {};
    return std::wstring(text, size);
}

// La entrada i de un vector de wstrings (begin en +4, end en +8 del vector)
std::wstring VecStr(const void *vec, std::size_t i)
{
    const auto begin = At<std::uintptr_t>(vec, 4);
    const auto end = At<std::uintptr_t>(vec, 8);
    if (begin == 0 || begin + (i + 1) * kEntry > end || end - begin > 0x10000 ||
        !Readable(reinterpret_cast<const void *>(begin + i * kEntry), kEntry))
        return {};
    return WStr(reinterpret_cast<const void *>(begin + i * kEntry));
}

bool SameName(std::wstring a, std::wstring b)
{
    auto norm = [](std::wstring &s) {
        for (auto &c : s)
            c = static_cast<wchar_t>(towlower(c));
        if (const auto dot = s.rfind(L'.'); dot != std::wstring::npos)
            s.resize(dot);
    };
    norm(a);
    norm(b);
    return !a.empty() && a == b;
}

// La cabeza actual del héroe es un GraphicsStructures::Morph (el recurso del handle CAppearance +0x1E4): sus
// piezas en +0x90 (cara, ojos, pelo, barba...) y sus tintes en +0xA0 (3 = pelo), como los lee Morph::Write.
struct CurrentHead
{
    std::wstring hair, hairTint;
};

CurrentHead HeroHead(void *hero)
{
    CurrentHead h;
    void *app = At<void *>(hero, 0x7B0);
    void *morph = app ? At<void *>(app, 0x1E4) : nullptr;
    if (morph == nullptr || !Readable(morph, 0xB0))
        return h;
    h.hair = VecStr(static_cast<std::byte *>(morph) + 0x90, 2);
    h.hairTint = VecStr(static_cast<std::byte *>(morph) + 0xA0, 3);
    return h;
}

int FindInList(std::size_t listOffset, const std::wstring &name)
{
    using CfgFn = std::byte *(__cdecl *)();
    std::byte *cfg = reinterpret_cast<CfgFn>(Va(kMorphConfig))();
    if (cfg == nullptr || name.empty())
        return -1;
    const int n = ListCount(listOffset);
    for (int i = 0; i < n; ++i)
        if (SameName(VecStr(cfg + listOffset, static_cast<std::size_t>(i)), name))
            return i;
    return -1;
}

std::string Narrow(const std::wstring &w)
{
    std::string s;
    for (wchar_t c : w)
        s += c < 128 ? static_cast<char>(c) : '?';
    return s;
}

void Begin()
{
    void *pd = InventoryPaperdoll();
    void *hero = HeroPtr();
    if (pd == nullptr || hero == nullptr)
        return;
    const CurrentHead current = HeroHead(hero); // antes de nada: el peinado y el color que lleva ahora
    using RefreshFn = void(__thiscall *)(void *, void *, int, int);
    // Sin casco: Refresh copia en el acto el CAppearance del héroe en la orden que construye el muñeco
    // (CommandCreateCreature), así que se vacía su ranura de casco (5) solo durante la llamada y se restaura.
    // El héroe no se reconstruye, así que en el mundo no cambia nada. Campos como los usa DAOTransmog.
    auto *app = static_cast<std::uint8_t *>(At<void *>(hero, 0x7B0));
    std::uint16_t item = 0;
    std::uint8_t variation = 0, heraldry = 0;
    std::uint32_t material = 0, tint = 0;
    constexpr int kHelmet = 5;
    if (app != nullptr)
    {
        std::memcpy(&item, app + 0x12A + 2 * kHelmet, 2);
        variation = app[0x138 + kHelmet];
        heraldry = app[0x13F + kHelmet];
        std::memcpy(&material, app + 0x148 + 4 * kHelmet, 4);
        std::memcpy(&tint, app + 0x164 + 4 * kHelmet, 4);
        const std::uint16_t noItem = 0xFFFF;
        const std::uint32_t none = 0xFFFFFFFF;
        std::memcpy(app + 0x12A + 2 * kHelmet, &noItem, 2);
        app[0x138 + kHelmet] = 0xFF;
        app[0x13F + kHelmet] = 0;
        std::memcpy(app + 0x148 + 4 * kHelmet, &none, 4);
        std::memcpy(app + 0x164 + 4 * kHelmet, &none, 4);
    }
    // como al empezar la creación: carga en el editor la primera cara de la raza y el sexo
    reinterpret_cast<RefreshFn>(Va(kPaperdoll_Refresh))(pd, hero, 1, 1);
    if (app != nullptr)
    {
        std::memcpy(app + 0x12A + 2 * kHelmet, &item, 2);
        app[0x138 + kHelmet] = variation;
        app[0x13F + kHelmet] = heraldry;
        std::memcpy(app + 0x148 + 4 * kHelmet, &material, 4);
        std::memcpy(app + 0x164 + 4 * kHelmet, &tint, 4);
    }
    g_editing = true;
    ReadBack(pd);
    // se conservan el peinado y el color actuales (la cara no se puede: el juego no guarda cómo se hizo)
    const int hair = FindInList(static_cast<std::size_t>(RaceGender(pd) + 7) * 16, current.hair);
    const int col = FindInList(kCfg_HairColours, current.hairTint);
    spdlog::info("[Customization] cabeza actual: pelo '{}' (lista {}), tinte '{}' (lista {})", Narrow(current.hair), hair,
                 Narrow(current.hairTint), col);
    if (hair >= 0)
        CallSlider(pd, kPaperdoll_SetHair, g_hair = hair);
    if (col >= 0)
        CallSlider(pd, kPaperdoll_SetHairCol, g_col = col);
    if (hair < 0 || col < 0)
    {
        using CfgFn = std::byte *(__cdecl *)();
        std::byte *cfg = reinterpret_cast<CfgFn>(Va(kMorphConfig))();
        spdlog::info("[Customization] ejemplo de la lista de peinados: '{}', de colores: '{}'",
                     Narrow(VecStr(cfg + static_cast<std::size_t>(RaceGender(pd) + 7) * 16, 0)),
                     Narrow(VecStr(cfg + kCfg_HairColours, 0)));
    }
    Status("modo espejo");
}

void Discard()
{
    g_editing = false;
    void *pd = InventoryPaperdoll();
    void *hero = HeroPtr();
    if (pd != nullptr && hero != nullptr)
    {
        using RefreshFn = void(__thiscall *)(void *, void *, int, int);
        reinterpret_cast<RefreshFn>(Va(kPaperdoll_Refresh))(pd, hero, 0, 0); // el muñeco vuelve a ser el héroe
        HeadView(pd, false);
    }
    g_viewed = nullptr;
    spdlog::info("[Customization] cambios descartados");
}

void Step(std::uintptr_t setter, int &index, int count, int delta, const char *what)
{
    void *pd = InventoryPaperdoll();
    if (pd == nullptr || count <= 0)
        return;
    index = ((index + delta) % count + count) % count;
    CallSlider(pd, setter, index);
    if (setter == kPaperdoll_SetPreset)
    {
        // la cara trae su propio peinado y color: se vuelven a poner los elegidos
        CallSlider(pd, kPaperdoll_SetHair, g_hair);
        CallSlider(pd, kPaperdoll_SetHairCol, g_col);
    }
    Status(what);
}

void Apply()
{
    void *pd = InventoryPaperdoll();
    void *hero = HeroPtr();
    if (pd == nullptr || hero == nullptr || At<void *>(pd, kPd_Hero) != hero)
        return;
    // el modelo del héroe se reconstruye: se conservan su posición y orientación (como hace DAOTransmog)
    alignas(16) std::array<float, 4> pos{}, rot{};
    std::memcpy(pos.data(), static_cast<std::byte *>(hero) + 0x120, 16);
    std::memcpy(rot.data(), static_cast<std::byte *>(hero) + 0x130, 16);
    // La cabeza nueva vive en el modelo del muñeco (slot +0xE4 del modelo, como la lee CommitHeadMorph). La
    // reconstrucción del héroe copia su propio CAppearance (+0x7B0), así que primero se le pone ahí la cabeza
    // (+0x1E4, el mismo campo que CommandApplyMorph rellena en el muñeco).
    void *paper = At<void *>(pd, kPd_PaperCreature);
    void *heroApp = At<void *>(hero, 0x7B0);
    if (paper == nullptr || heroApp == nullptr)
        return;
    using NodeFn = void *(__thiscall *)(void *);
    void *node = reinterpret_cast<NodeFn>(Va(kObject_SceneNode))(paper);
    if (node == nullptr)
        return;
    void *model = static_cast<std::byte *>(node) - 8;
    using HandleFn = void *(__thiscall *)(void *);
    void *handle = reinterpret_cast<HandleFn>((*static_cast<void ***>(model))[0xE4 / 4])(model);
    if (handle == nullptr || At<void *>(handle, 0) == nullptr)
    {
        spdlog::warn("[Customization] el muñeco aún no tiene cabeza compuesta; no se aplica");
        return;
    }
    spdlog::info("[Customization] cabeza del héroe antes {:#x}, nueva {:#x}",
                 At<std::uintptr_t>(heroApp, 0x1E4), At<std::uintptr_t>(handle, 0));
    using AssignFn = void(__thiscall *)(void *, const void *);
    reinterpret_cast<AssignFn>(Va(kResourceHandle_Assign))(static_cast<std::byte *>(heroApp) + 0x1E4, handle);
    using Fn = void(__thiscall *)(void *);
    reinterpret_cast<Fn>(Va(kPaperdoll_Commit))(pd); // escribe la cabeza en PlayerChar (16950) y reconstruye
    // tras la reconstrucción el modelo queda sin animación (postura en T) hasta moverse: en cuanto el modelo
    // termine de cargar y se cierre el inventario se le pone la animación de reposo (ver PendingIdle)
    g_pendingIdle = true;
    std::memcpy(static_cast<std::byte *>(hero) + 0x120, pos.data(), 16);
    std::memcpy(static_cast<std::byte *>(hero) + 0x130, rot.data(), 16);
    g_editing = false;
    using RefreshFn = void(__thiscall *)(void *, void *, int, int);
    reinterpret_cast<RefreshFn>(Va(kPaperdoll_Refresh))(pd, hero, 0, 0); // muñeco = héroe otra vez, con casco
    HeadView(pd, false);
    g_viewed = nullptr;
    Status("aplicado al héroe");
}

constexpr std::uintptr_t kAnimObject_IsLoading = 0x00A5CB20; // bool __thiscall(obj)

// La animación de reposo (fila 1, "pause"), como la pone el muñeco al crearse, cuando el modelo del héroe ya
// está cargado y el juego ha vuelto a correr (inventario cerrado).
void PendingIdle()
{
    if (!g_pendingIdle || dao::gui::CurrentFullScreen())
        return;
    void *hero = HeroPtr();
    if (hero == nullptr)
    {
        g_pendingIdle = false;
        return;
    }
    void *holder = static_cast<std::byte *>(hero) + 0x70;
    using ObjFn = void *(__thiscall *)(void *);
    void *anim = reinterpret_cast<ObjFn>((*static_cast<void ***>(holder))[0x60 / 4])(holder);
    using LoadingFn = bool(__thiscall *)(void *);
    if (anim == nullptr || reinterpret_cast<LoadingFn>(Va(kAnimObject_IsLoading))(anim))
        return;
    using PlayFn = void(__thiscall *)(void *, int, float, float, int);
    reinterpret_cast<PlayFn>((*static_cast<void ***>(hero))[0xB0 / 4])(hero, 1, 1.0f, -1.0f, 1);
    g_pendingIdle = false;
    spdlog::info("[Customization] animación de reposo puesta al héroe");
}

bool GameFocused()
{
    HWND fg = GetForegroundWindow();
    DWORD pid = 0;
    if (fg != nullptr)
        GetWindowThreadProcessId(fg, &pid);
    return pid == GetCurrentProcessId();
}

bool KeyDown(int vk)
{
    return (GetAsyncKeyState(vk) & 0x8000) != 0;
}

// ===================================================================================== panel del inventario

constexpr std::uintptr_t kPaperdoll_BuildSliders = 0x0080ADA0; // void __thiscall(pd, vector<SliderEntry>*)
constexpr std::size_t kSliderEntry = 0x50; // id, etiqueta (strref en +0xC), setter +0x30, getter +0x38,
                                           // entero +0x40, mínimo +0x44, máximo +0x48

struct Slider
{
    int id = -1;
    std::wstring label;
    std::uintptr_t setter = 0, getter = 0; // direcciones reales (ya reubicadas)
    bool integral = false;
    float min = 0, max = 1;
};

std::vector<Slider> g_sliders;       // los del héroe, en el orden del creador
bool g_panelOpen = false;
int g_tab = 0;
std::vector<int> g_rows;              // índices de g_sliders en las filas visibles
bool g_zoom = true;

// pestañas: qué ajustes van en cada una (por id del creador; los que no existen para el héroe no salen)
const std::vector<std::vector<int>> kTabs = {
    {40, 41, 43, 42, 38, 37, 39, 44, 45},         // Head: cara, pelo, color, barba, barba de días, cejas, piel
    {10, 4, 5, 6, 7, 8, 9, 46, 47},               // Eyes (y maquillaje)
    {30, 22, 23, 24, 25, 26, 27, 28, 29},         // Nose
    {0, 1, 2, 3, 48, 49},                         // Mouth
    {11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21}, // Jaw / cheeks / brow / chin
    {31, 32, 33, 34, 35, 36},                     // Other: orejas, cuello, tatuaje
};
const wchar_t *kTabNames[] = {L"Head", L"Eyes", L"Nose", L"Mouth", L"Jaw / Cheeks", L"Other"};

std::optional<dao::gui::Movie> InvMovie()
{
    return dao::gui::ScreenMovie(L"Inventory");
}

void SetText(dao::gui::Movie &m, const std::string &clip, const std::wstring &text)
{
    m.SetVariable((clip + ".TextField.text").c_str(), dao::gui::Value::WString(text.c_str()));
}

void SetVisible(dao::gui::Movie &m, const std::string &clip, bool on)
{
    m.SetVariable((clip + "._visible").c_str(), dao::gui::Value::Bool(on));
}

// Los nombres del creador (CHARGEN.md, "The full slider table"); la etiqueta de la entrada no es texto plano.
std::wstring SliderName(int id)
{
    static const wchar_t *const kNames[50] = {
        L"Mouth Height", L"Lip Size", L"Mouth Width", L"Overbite / Underbite",   // 0-3
        L"Eye Spacing", L"Eye Height", L"Eye Size", L"Eye Color",               // 4-7
        L"Eye Shadow Color", L"Eye Shadow Intensity", L"Eye Shape",             // 8-10
        L"Cheekbone Depth", L"Cheekbone Width", L"Cheek Shallow / Full",        // 11-13
        L"Cheekbone Height", L"Cheek Width", L"Brow Depth", L"Brow Height",     // 14-17
        L"Chin Height", L"Chin Depth", L"Chin Width", L"Jaw Width",             // 18-21
        L"Bridge Depth", L"Bridge Width", L"Nose Height", L"Nose Depth",        // 22-25
        L"Tip Width", L"Nose Size", L"Tip Depth", L"Nostril Width",             // 26-29
        L"Nose Shape", L"Ear Height", L"Ear Size", L"Neck Thickness",           // 30-33
        L"Tattoo", L"Tattoo Color", L"Tattoo Intensity", L"Eyebrows",           // 34-37
        L"Stubble", L"Eyebrow Color", L"Face Preset", L"Hair", L"Beard",        // 38-42
        L"Hair Color", L"Skin Complexion", L"Skin Tone",                        // 43-45
        L"Blush Color", L"Blush Intensity", L"Lip Color", L"Lip Intensity",     // 46-49
    };
    return id >= 0 && id < 50 ? kNames[id] : L"#" + std::to_wstring(id);
}

bool BuildSliders(void *pd)
{
    if (!g_sliders.empty())
        return true;
    if (At<void *>(pd, kPd_PaperCreature) == nullptr)
        return false;
    // un std::vector de MSVC 2005 vacío: la función lo llena con new del propio juego (no se libera: es poco)
    alignas(16) static std::array<std::uintptr_t, 4> vec{};
    vec = {};
    using BuildFn = void(__thiscall *)(void *, void *);
    reinterpret_cast<BuildFn>(Va(kPaperdoll_BuildSliders))(pd, vec.data());
    const auto begin = vec[1], end = vec[2];
    if (begin == 0 || end <= begin || (end - begin) % kSliderEntry != 0 || (end - begin) / kSliderEntry > 80)
    {
        spdlog::error("[Customization] la lista de ajustes del creador no tiene la forma esperada");
        return false;
    }
    const std::size_t n = (end - begin) / kSliderEntry;
    // el id está en +0 o en +4: el que dé valores pequeños y distintos
    auto ids_at = [&](std::size_t off) {
        std::vector<int> ids;
        for (std::size_t i = 0; i < n; ++i)
            ids.push_back(At<int>(reinterpret_cast<void *>(begin + i * kSliderEntry), off));
        std::vector<int> s = ids;
        std::sort(s.begin(), s.end());
        const bool ok = std::all_of(ids.begin(), ids.end(), [](int v) { return v >= 0 && v < 64; }) &&
                        std::adjacent_find(s.begin(), s.end()) == s.end();
        return std::pair{ok, ids};
    };
    auto [ok0, ids0] = ids_at(0);
    auto [ok4, ids4] = ids_at(4);
    if (!ok0 && !ok4)
    {
        spdlog::error("[Customization] no encuentro los números de los ajustes");
        return false;
    }
    const auto &ids = ok0 ? ids0 : ids4;
    for (std::size_t i = 0; i < n; ++i)
    {
        const auto *e = reinterpret_cast<const std::byte *>(begin + i * kSliderEntry);
        Slider s;
        s.id = ids[i];
        if (s.id >= 50) // los de la cámara del retrato no son de la cabeza
            continue;
        s.label = SliderName(s.id);
        s.setter = At<std::uintptr_t>(e, 0x30);
        s.getter = At<std::uintptr_t>(e, 0x38);
        s.integral = At<std::uint8_t>(e, 0x40) != 0;
        s.min = At<float>(e, 0x44);
        s.max = At<float>(e, 0x48);
        if (s.setter == 0 || s.getter == 0 || !(s.max > s.min))
            continue;
        spdlog::info("[Customization] ajuste {:2}: '{}' {}..{}{}", s.id, Narrow(s.label), s.min, s.max,
                     s.integral ? " (lista)" : "");
        g_sliders.push_back(std::move(s));
    }
    return !g_sliders.empty();
}

Slider *FindSlider(int id)
{
    for (auto &s : g_sliders)
        if (s.id == id)
            return &s;
    return nullptr;
}

float GetValue(void *pd, const Slider &s)
{
    using GetFn = float(__thiscall *)(void *);
    return reinterpret_cast<GetFn>(s.getter)(pd);
}

void SetValue(void *pd, const Slider &s, float v)
{
    v = std::clamp(v, s.min, s.max);
    if (s.integral)
        v = std::round(v);
    // la cara predefinida trae su propio peinado y color: se vuelven a poner los elegidos
    const Slider *hair = FindSlider(41), *col = FindSlider(43);
    const float keepHair = hair ? GetValue(pd, *hair) : 0, keepCol = col ? GetValue(pd, *col) : 0;
    using SetFn = void(__thiscall *)(void *, float);
    reinterpret_cast<SetFn>(s.setter)(pd, v);
    if (s.id == 40)
    {
        if (hair)
            reinterpret_cast<SetFn>(hair->setter)(pd, keepHair);
        if (col)
            reinterpret_cast<SetFn>(col->setter)(pd, keepCol);
    }
}

// ----------------------------------------------------------------------------- caras memorizadas
// El juego guarda solo la cabeza compuesta (.mor), no los valores de los ajustes. Al aplicar, el plugin los
// anota junto a una huella de esa cabeza; al reabrir el menú, si la cabeza del héroe tiene la misma huella,
// se vuelven a poner. Huella: los nombres de piezas y tintes (+0x90, +0xA0) y el bloque de datos que
// Morph::Write guarda como campo 0x59DA (vector en +0x28: begin +0x2C, end +0x30).

std::vector<std::pair<int, float>> g_restore; // valores a poner en cuanto el muñeco esté listo

std::uint64_t Fnv(std::uint64_t h, const void *data, std::size_t n)
{
    const auto *b = static_cast<const std::uint8_t *>(data);
    for (std::size_t i = 0; i < n; ++i)
        h = (h ^ b[i]) * 1099511628211ull;
    return h;
}

std::uint64_t HeadFingerprint(void *hero)
{
    void *app = hero ? At<void *>(hero, 0x7B0) : nullptr;
    void *morph = app ? At<void *>(app, 0x1E4) : nullptr;
    if (morph == nullptr || !Readable(morph, 0xB0))
        return 0;
    std::uint64_t h = 1469598103934665603ull;
    for (std::size_t vec : {std::size_t{0x90}, std::size_t{0xA0}})
        for (std::size_t i = 0; i < 16; ++i)
        {
            std::wstring w = VecStr(static_cast<std::byte *>(morph) + vec, i);
            for (auto &c : w)
                c = static_cast<wchar_t>(towlower(c));
            if (const auto dot = w.rfind(L'.'); dot != std::wstring::npos)
                w.resize(dot);
            h = Fnv(h, w.data(), w.size() * sizeof(wchar_t));
            h = Fnv(h, "|", 1);
        }
    const auto begin = At<std::uintptr_t>(morph, 0x2C), end = At<std::uintptr_t>(morph, 0x30);
    std::size_t data = 0;
    if (begin != 0 && end > begin && end - begin < (16u << 20) &&
        Readable(reinterpret_cast<const void *>(begin), end - begin))
    {
        data = end - begin;
        h = Fnv(h, reinterpret_cast<const void *>(begin), data);
    }
    spdlog::info("[Customization] huella de la cabeza {:016x} ({} bytes de datos)", h, data);
    return h;
}

std::filesystem::path FacesFile()
{
    wchar_t docs[MAX_PATH]{};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, 0, docs)))
        return {};
    const auto dir = std::filesystem::path(docs) / L"BioWare" / L"Dragon Age" / L"daolib";
    const auto file = dir / L"DAOCustomization_faces.txt";
    std::error_code ec; // las caras memorizadas con el nombre anterior del plugin se conservan
    if (!std::filesystem::exists(file, ec) && std::filesystem::exists(dir / L"DAOEspejo_caras.txt", ec))
        std::filesystem::copy_file(dir / L"DAOEspejo_caras.txt", file, ec);
    return file;
}

// Cada línea: huella en hexadecimal y luego "id=valor" separados por espacios.
std::vector<std::pair<int, float>> LoadFace(std::uint64_t fp)
{
    std::vector<std::pair<int, float>> out;
    std::ifstream in(FacesFile());
    std::string line;
    char key[17];
    std::snprintf(key, sizeof key, "%016llx", static_cast<unsigned long long>(fp));
    while (std::getline(in, line))
    {
        std::istringstream ls(line);
        std::string hash, item;
        if (!(ls >> hash) || hash != key)
            continue;
        out.clear();
        while (ls >> item)
            if (const auto eq = item.find('='); eq != std::string::npos)
                try
                {
                    out.emplace_back(std::stoi(item.substr(0, eq)), std::stof(item.substr(eq + 1)));
                }
                catch (...)
                {
                }
    }
    return out;
}

void SaveFace(std::uint64_t fp, const std::vector<std::pair<int, float>> &values)
{
    const auto file = FacesFile();
    if (file.empty() || fp == 0 || values.empty())
        return;
    char key[17];
    std::snprintf(key, sizeof key, "%016llx", static_cast<unsigned long long>(fp));
    std::vector<std::string> lines;
    {
        std::ifstream in(file);
        std::string line;
        while (std::getline(in, line))
            if (!line.empty() && line.rfind(key, 0) != 0)
                lines.push_back(line);
    }
    std::ostringstream os;
    os << key;
    for (const auto &[id, v] : values)
    {
        char buf[32];
        std::snprintf(buf, sizeof buf, " %d=%.6g", id, static_cast<double>(v));
        os << buf;
    }
    lines.push_back(os.str());
    std::ofstream out(file, std::ios::trunc);
    for (const auto &l : lines)
        out << l << '\n';
    spdlog::info("[Customization] cara memorizada ({} ajustes)", values.size());
}

std::vector<std::pair<int, float>> CurrentValues(void *pd)
{
    std::vector<std::pair<int, float>> v;
    for (const auto &s : g_sliders)
        v.emplace_back(s.id, GetValue(pd, s));
    return v;
}

// La cara predefinida primero (cambia los demás), luego el resto en el orden del creador.
void RestoreValues(void *pd)
{
    if (g_restore.empty())
        return;
    using SetFn = void(__thiscall *)(void *, float);
    auto set = [&](const Slider &s, float v) {
        v = std::clamp(v, s.min, s.max);
        reinterpret_cast<SetFn>(s.setter)(pd, s.integral ? std::round(v) : v);
    };
    for (const auto &[id, v] : g_restore)
        if (const Slider *s = FindSlider(id); s && id == 40)
            set(*s, v);
    for (const auto &[id, v] : g_restore)
        if (const Slider *s = FindSlider(id); s && id != 40)
            set(*s, v);
    spdlog::info("[Customization] cara memorizada restaurada ({} ajustes)", g_restore.size());
    g_restore.clear();
}

std::wstring ValueText(const Slider &s, float v)
{
    wchar_t buf[32];
    if (s.integral)
        swprintf(buf, 32, L"%d / %d", static_cast<int>(std::lround(v - s.min)) + 1,
                 static_cast<int>(std::lround(s.max - s.min)) + 1);
    else
        swprintf(buf, 32, L"%+.2f", v);
    return buf;
}

void RefreshPanel()
{
    auto movie = InvMovie();
    void *pd = InventoryPaperdoll();
    if (!movie || pd == nullptr)
        return;
    auto &m = *movie;
    SetText(m, "_root.Espejo_panel.hdr", std::wstring(L"Customize  -  ") + kTabNames[g_tab]);
    for (int t = 0; t < 6; ++t)
        m.SetVariable(("_root.Espejo_panel.tab" + std::to_string(t) + ".lbl.TextField.textColor").c_str(),
                      dao::gui::Value::Number(t == g_tab ? 0xFFD27A : 0xC8B89A));
    g_rows.clear();
    for (int id : kTabs[static_cast<std::size_t>(g_tab)])
        for (std::size_t i = 0; i < g_sliders.size(); ++i)
            if (g_sliders[i].id == id)
                g_rows.push_back(static_cast<int>(i));
    for (int r = 0; r < espejo::ui::kRows; ++r)
    {
        const std::string row = "_root.Espejo_panel.row" + std::to_string(r);
        const bool used = r < static_cast<int>(g_rows.size());
        SetVisible(m, row, used);
        if (!used)
            continue;
        const Slider &s = g_sliders[static_cast<std::size_t>(g_rows[static_cast<std::size_t>(r)])];
        const float v = GetValue(pd, s);
        SetText(m, row + ".lbl", s.label);
        SetText(m, row + ".val", ValueText(s, v));
        const double frac = std::clamp((v - s.min) / (s.max - s.min), 0.0f, 1.0f);
        m.SetVariable((row + ".bar.fill._xscale").c_str(), dao::gui::Value::Number(frac * 100.0));
    }
}

void ShowInventoryList(dao::gui::Movie &m, bool on)
{
    SetVisible(m, "_root.InventoryContents_mc", on);
    SetVisible(m, "_root.ItemCategories_mc", on);
    SetVisible(m, "_root.ItemSortPicker_mc", on);
    if (!on && m.IsAvailable("_root.DAOTransmog_Browser"))
        SetVisible(m, "_root.DAOTransmog_Browser", false); // por si el armario del Transmog estaba abierto
}

void ClosePanel(bool apply)
{
    if (!g_panelOpen)
        return;
    g_panelOpen = false;
    g_restore.clear();
    if (g_editing && apply)
    {
        void *pd = InventoryPaperdoll();
        const auto values = pd ? CurrentValues(pd) : std::vector<std::pair<int, float>>{};
        Apply();
        if (!g_editing) // aplicado: la cabeza nueva ya es la del héroe
            SaveFace(HeadFingerprint(HeroPtr()), values);
    }
    else if (g_editing)
        Discard();
    if (auto movie = InvMovie())
    {
        SetVisible(*movie, "_root.Espejo_panel", false);
        ShowInventoryList(*movie, true);
        SetText(*movie, "_root.Espejo_btn.lbl", L"Customize [Z]");
    }
}

void OpenPanel()
{
    if (g_panelOpen || !InventoryShowsHero())
        return;
    auto movie = InvMovie();
    if (!movie)
        return;
    if (!movie->IsAvailable("_root.Espejo_panel"))
        movie->Invoke("_root.Espejo_InitUI");
    const std::uint64_t fp = HeadFingerprint(HeroPtr()); // antes de Begin: la cabeza que lleva ahora
    Begin();
    if (!g_editing)
        return;
    g_restore = LoadFace(fp);
    spdlog::info("[Customization] {}", g_restore.empty() ? "sin cara memorizada para esta cabeza"
                                                   : "hay cara memorizada para esta cabeza");
    g_panelOpen = true;
    g_zoom = true;
    ShowInventoryList(*movie, false);
    SetVisible(*movie, "_root.Espejo_panel", true);
    SetText(*movie, "_root.Espejo_btn.lbl", L"Close [Z]");
    for (int r = 0; r < espejo::ui::kRows; ++r)
        SetVisible(*movie, "_root.Espejo_panel.row" + std::to_string(r), false);
    SetText(*movie, "_root.Espejo_panel.hdr", L"Customize  -  loading...");
}

void TogglePanel()
{
    g_panelOpen ? ClosePanel(false) : OpenPanel();
}

std::pair<int, double> ParseRowArg(std::string_view args)
{
    const auto colon = args.find(':');
    if (colon == std::string_view::npos)
        return {-1, 0};
    try
    {
        return {std::stoi(std::string(args.substr(0, colon))), std::stod(std::string(args.substr(colon + 1)))};
    }
    catch (...)
    {
        return {-1, 0};
    }
}

const Slider *RowSlider(int row)
{
    if (row < 0 || row >= static_cast<int>(g_rows.size()))
        return nullptr;
    return &g_sliders[static_cast<std::size_t>(g_rows[static_cast<std::size_t>(row)])];
}

void RegisterUi()
{
    dao::gui::OnMovieLoad(L"inventory", [](std::span<const std::byte> movie) {
        auto patched = dao::core::gfx::AppendDoAction(movie, espejo::ui::kActions);
        spdlog::info("[Customization] inventory.gfx {}", patched ? "ampliado con el panel" : "NO se pudo ampliar");
        return patched;
    });
    dao::gui::OnFullScreen([](std::wstring_view name, bool shown) {
        if (name != L"Inventory")
            return;
        g_panelOpen = false;
        if (auto movie = InvMovie(); movie && shown)
        {
            if (!movie->IsAvailable("_root.Espejo_panel"))
                movie->Invoke("_root.Espejo_InitUI");
            SetVisible(*movie, "_root.Espejo_panel", false);
            SetText(*movie, "_root.Espejo_btn.lbl", L"Customize [Z]");
        }
    });
    dao::gui::OnFSCommand("Espejo_Toggle", [](void *, std::string_view) { TogglePanel(); });
    dao::gui::OnFSCommand("Espejo_Apply", [](void *, std::string_view) { ClosePanel(true); });
    dao::gui::OnFSCommand("Espejo_Discard", [](void *, std::string_view) { ClosePanel(false); });
    dao::gui::OnFSCommand("Espejo_Zoom", [](void *, std::string_view) {
        if (void *pd = InventoryPaperdoll(); pd && g_panelOpen)
        {
            g_zoom = !g_zoom;
            HeadView(pd, g_zoom);
        }
    });
    dao::gui::OnFSCommand("Espejo_Tab", [](void *, std::string_view args) {
        try
        {
            g_tab = std::clamp(std::stoi(std::string(args)), 0, 5);
        }
        catch (...)
        {
        }
        RefreshPanel();
    });
    dao::gui::OnFSCommand("Espejo_Bar", [](void *, std::string_view args) {
        const auto [row, x] = ParseRowArg(args);
        const Slider *s = RowSlider(row);
        void *pd = InventoryPaperdoll();
        if (s == nullptr || pd == nullptr || !g_editing)
            return;
        const double frac = std::clamp(x / espejo::ui::kBarWidth, 0.0, 1.0);
        SetValue(pd, *s, static_cast<float>(s->min + frac * (s->max - s->min)));
        RefreshPanel();
    });
    dao::gui::OnFSCommand("Espejo_Step", [](void *, std::string_view args) {
        const auto [row, dir] = ParseRowArg(args);
        const Slider *s = RowSlider(row);
        void *pd = InventoryPaperdoll();
        if (s == nullptr || pd == nullptr || !g_editing)
            return;
        float v = GetValue(pd, *s);
        if (s->integral)
        {
            const int count = static_cast<int>(std::lround(s->max - s->min)) + 1;
            int i = static_cast<int>(std::lround(v - s->min)) + (dir > 0 ? 1 : -1);
            i = ((i % count) + count) % count; // las listas dan la vuelta
            v = s->min + static_cast<float>(i);
        }
        else
            v += (dir > 0 ? 1.0f : -1.0f) * (s->max - s->min) / 20.0f;
        SetValue(pd, *s, v);
        RefreshPanel();
    });
}

void OnFrame()
{
    if (!g_ok)
        return;
    PendingIdle();
    static bool zWas = false;
    const bool zDown = GameFocused() && KeyDown('Z');
    const bool z = zDown && !zWas;
    zWas = zDown;

    const bool heroShown = InventoryShowsHero();
    static bool btnShown = false;
    if (auto movie = InvMovie(); movie && heroShown != btnShown && movie->IsAvailable("_root.Espejo_btn"))
    {
        SetVisible(*movie, "_root.Espejo_btn", heroShown); // el espejo solo cambia al héroe
        btnShown = heroShown;
    }
    if (!heroShown)
    {
        if (g_editing || g_panelOpen)
        {
            g_editing = false; // inventario cerrado u otro personaje: no se aplicó nada al héroe
            g_panelOpen = false;
            g_viewed = nullptr;
            if (auto movie = InvMovie())
            {
                SetVisible(*movie, "_root.Espejo_panel", false);
                ShowInventoryList(*movie, true);
                SetText(*movie, "_root.Espejo_btn.lbl", L"Customize [Z]");
            }
            spdlog::info("[Customization] espejo cerrado sin aplicar");
        }
        return;
    }
    if (z)
    {
        TogglePanel();
        return;
    }
    if (!g_editing)
        return;
    void *pd = InventoryPaperdoll();
    if (pd == nullptr)
        return;
    // el muñeco se reconstruye unos fotogramas después de entrar: entonces se acerca la cámara y se llenan
    // las filas (la lista de ajustes del creador necesita al muñeco)
    if (void *paper = At<void *>(pd, kPd_PaperCreature); paper != nullptr && paper != g_viewed)
    {
        HeadView(pd, g_zoom);
        g_viewed = paper;
        if (g_panelOpen && BuildSliders(pd))
        {
            RestoreValues(pd);
            RefreshPanel();
        }
    }
}

} // namespace

extern "C" __declspec(dllexport) bool __cdecl DAOLib_Load(const dao::LoaderInfo *info)
{
    dao::OpenLog("DAOCustomization");
    if (info == nullptr || info->apiVersion != dao::kPluginApiVersion || !info->knownExecutable)
    {
        spdlog::error("[Customization] API del cargador distinta o ejecutable desconocido: no se carga");
        return false;
    }
    g_ok = CheckAddresses();
    spdlog::info("[Customization] cargado; direcciones {}", g_ok ? "correctas" : "NO coinciden (desactivado)");
    if (g_ok)
        RegisterUi();
    dao::OnFrame(OnFrame);
    return true;
}
