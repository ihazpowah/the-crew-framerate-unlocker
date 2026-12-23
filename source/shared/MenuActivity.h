#pragma once

// Whether a menu, a pause or the world map may be showing, published by the framerate
// plugin's UI task gate (TaskGate.h) for the menu hooks of independent plugins. The block is a
// process-local named mapping, like NativeHookChain's state; whichever plugin attaches first
// creates it zeroed. Times are GetTickCount64 milliseconds, zero for never.
//
// Readers treat a missing block, a publisher that has not decided recently (not loaded, gate
// not installed or switched off, every frame running on its interval at a low frame rate) and
// any activity within the hold as open, so without a working publisher they behave as before.
namespace MenuActivity
{
struct State
{
    std::atomic<uint64_t> decided; // last frame the gate read the UI state
    std::atomic<uint64_t> active;  // last such frame that found a menu, a pause or the map
};
static_assert(std::atomic<uint64_t>::is_always_lock_free);
constexpr uint64_t kStaleMs = 250, kHoldMs = 2000;
static State* state = nullptr;

// Called once from a plugin's installation, before its hooks are enabled.
static void Attach()
{
    if (state) return;
    wchar_t name[96];
    swprintf_s(name, L"Local\\TheCrewFramerateUnlocker.MenuActivity.v1.%lu", GetCurrentProcessId());
    HANDLE mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(State), name);
    if (!mapping) return;
    // The mapping stays open for the life of the process, as the hook chain's does.
    state = static_cast<State*>(MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(State)));
    if (!state) CloseHandle(mapping);
}

// Publisher: one call per frame the gate read the UI state.
static void Publish(uint64_t now, bool active)
{
    if (!state) return;
    state->decided.store(now, std::memory_order_relaxed);
    if (active) state->active.store(now, std::memory_order_relaxed);
}

// Reader. Compared by addition, so a store made after the reader took its time is still recent.
static bool MayBeOpen(uint64_t now)
{
    if (!state) return true;
    const uint64_t decided = state->decided.load(std::memory_order_relaxed);
    if (!decided || decided + kStaleMs < now) return true;
    return state->active.load(std::memory_order_relaxed) + kHoldMs >= now;
}
}
