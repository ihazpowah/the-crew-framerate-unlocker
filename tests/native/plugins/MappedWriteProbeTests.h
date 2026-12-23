#pragma once

namespace MappedWriteProbeTests
{
using namespace IntegratedController::MappedWriteProbe;

static volatile ProbeFunction g_call = nullptr;
static void* g_capturedReturn = nullptr;

static BOOL WINAPI CaptureReturn(LPVOID, UINT_PTR)
{
    g_capturedReturn = _ReturnAddress();
    return FALSE;
}

// The tracked test call site: every probe through it shares one return address.
// The volatile stores prevent tail calls and identical-function folding.
static volatile BOOL g_siteResult = FALSE, g_otherResult = FALSE;
static __declspec(noinline) BOOL SiteCall(void* pointer, UINT_PTR size)
{
    const BOOL result = g_call(pointer, size);
    g_siteResult = result;
    return result;
}
static __declspec(noinline) BOOL OtherCall(void* pointer, UINT_PTR size)
{
    const BOOL result = g_call(pointer, size);
    g_otherResult = result;
    return result;
}

static void CheckDecision()
{
    const auto site = reinterpret_cast<const void*>(uintptr_t(0x1000));
    assert(ShouldSkip(site, 0x1000));
    assert(!ShouldSkip(site, 0x1004));
    assert(!ShouldSkip(site, 0));
}

static void CheckLiveHook()
{
    const auto oldBase = g_gameModuleBase;
    const auto initialized = MH_Initialize();
    assert(initialized == MH_OK || initialized == MH_ERROR_ALREADY_INITIALIZED);
    g_gameModuleBase = 0;
    assert(!Install());   // No game image: the guard cannot validate.
    g_gameModuleBase = oldBase;

    g_call = CaptureReturn;
    SiteCall(nullptr, 0);
    g_call = reinterpret_cast<ProbeFunction>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "IsBadWritePtr"));
    assert(g_capturedReturn && g_call);

    // A committed read-only page is genuinely not writable.
    auto* page = static_cast<char*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READONLY));
    assert(page);
    assert(SiteCall(page, 4096) && OtherCall(page, 4096));

    assert(InstallAt(reinterpret_cast<uintptr_t>(g_capturedReturn)));
    assert(!SiteCall(page, 4096));                      // Tracked site is short-circuited.
    assert(OtherCall(page, 4096));                      // Every other caller keeps native results.
    char writable[64];
    assert(!OtherCall(writable, sizeof(writable)));

    assert(InstallAt(reinterpret_cast<uintptr_t>(g_capturedReturn))); // Idempotent.
    assert(Uninstall());
    assert(SiteCall(page, 4096));                       // Native behaviour after retirement.
    VirtualFree(page, 0, MEM_RELEASE);
    if (initialized == MH_OK) assert(MH_Uninitialize() == MH_OK);
}

static void Check()
{
    CheckDecision();
    CheckLiveHook();
    puts("PASS: mapped-write probe skips only its tracked call site and retires cleanly");
}
}
