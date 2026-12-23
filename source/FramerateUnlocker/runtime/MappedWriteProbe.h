#pragma once

// Skip the game's IsBadWritePtr check of a buffer it has just mapped.
// After a successful dynamic-buffer lock, game 0x16BC75C probes the whole mapped
// range. The driver returns write-combined memory, so reading every page costs
// about 150-180 ns; a live probe measured 7 such calls and 7.37 MiB per frame on
// the Present thread, and every call returned FALSE. An 18-pair in-game A/B
// measured about 0.045 ms per render frame saved. Only that one return address
// is short-circuited; all other callers reach the original. The hook sits in
// kernel32, so no game code changes.
namespace IntegratedController::MappedWriteProbe
{
static constexpr uintptr_t SiteReturnRva = 0x16bc7a5;
static constexpr uintptr_t SiteGuardRva = 0x16bc78e;
// call [rax+0x10] (buffer lock); test al,al; je fail; mov rcx,[rbx+0x10];
// mov edx,edi; push rcx; call <protected IsBadWritePtr thunk>; test eax,eax ...
static constexpr uint8_t SiteGuardCode[] = {
    0xff,0x50,0x10,0x84,0xc0,0x0f,0x84,0x82,0x00,0x00,0x00,0x48,0x8b,0x4b,0x10,0x8b,
    0xd7,0x51,0xe8,0xb5,0x07,0x70,0x02,0x85,0xc0,0x0f,0x94,0xc0,0x84,0xc0,0x74,0x6d};
static_assert(SiteGuardRva + sizeof(SiteGuardCode) > SiteReturnRva);

using ProbeFunction = BOOL(WINAPI*)(LPVOID, UINT_PTR);
static ProbeFunction original = nullptr;
static uintptr_t siteReturn = 0;
static void* target = nullptr;
static bool installed = false;

static bool ShouldSkip(const void* returnAddress, uintptr_t site)
{
    return site && reinterpret_cast<uintptr_t>(returnAddress) == site;
}

static BOOL WINAPI Detour(LPVOID pointer, UINT_PTR size)
{
#ifdef THECREW_CPU_AB
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    if (!TaskGate::AbAllows(TaskGate::ProbeBit, now.QuadPart)) return original(pointer, size);
#endif
    if (ShouldSkip(_ReturnAddress(), siteReturn)) return FALSE;
    return original(pointer, size);
}

// Separated from game validation so regressions can hook a test call site.
static bool InstallAt(uintptr_t site)
{
    if (installed) return true;
    if (!site) return false;
    void* probe = reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "IsBadWritePtr"));
    if (!probe) return false;
    siteReturn = site;
    void* trampoline = nullptr;
    if (MH_CreateHook(probe, reinterpret_cast<void*>(&Detour), &trampoline) != MH_OK) return false;
    original = reinterpret_cast<ProbeFunction>(trampoline);
    if (MH_EnableHook(probe) != MH_OK)
    {
        MH_RemoveHook(probe);
        original = nullptr;
        return false;
    }
    target = probe;
    installed = true;
    return true;
}

static bool Uninstall()
{
    if (!installed) return true;
    if (!MapCursor::RetireHook(target)) return false;
    installed = false;
    target = nullptr;
    original = nullptr;
    siteReturn = 0;
    return true;
}

static bool Install()
{
    if (!g_gameModuleBase) return false;
    const uintptr_t guard = GameBuild::At(g_gameModuleBase, SiteGuardRva);
    const uintptr_t site = GameBuild::At(g_gameModuleBase, SiteReturnRva);
    uint8_t bytes[sizeof(SiteGuardCode)]{};
    if (!guard || !site || !SafeCopyFrom(guard, bytes, sizeof(bytes)) ||
        !GameBuild::Matches(SiteGuardRva, bytes, SiteGuardCode, sizeof(bytes))) return false;
    return InstallAt(site);
}
}
