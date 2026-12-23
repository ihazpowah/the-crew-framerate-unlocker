#pragma once

// Switches for in-game A/B tests of CPU changes. Only a build compiled with
// THECREW_CPU_AB reads them; in a release build every switch is on and costs nothing.
//
// A test build reads TheCrew.CpuAb.txt beside the plugin: <always hex> <toggled hex> <window
// seconds>. Toggled bits are on in odd windows of QPC time, so frame logs need no other signal.
// Without the file, the bits in ReleaseBits are on, which matches a release build.
namespace IntegratedController::CpuAb
{
// Bits 0 and 1 are TaskGate tasks 0 and 1.
static constexpr int SkillZoneBit = 2;
static constexpr int NetworkPlayerBit = 3;
// Bit 4 held the object activation scan (0x44A270) at 15 ms, A/B'd on 2026-11-05 at about 0.02 ms and
// left out (TaskGate.h); leave it unused.
// Reports that the DLC answer cache installed (TaskGate.h). Not a switch: the cache has no A/B
// path. Until 2026-11-11 it switched between always cached and a 500 ms refresh.
static constexpr int AnswerBit = 5;
static constexpr int MergedSpansBit = 6;
static constexpr int SelectedVehicleBit = 7;
// Time-step tasks run at most every 15 ms with the elapsed time: the UI task (bit 8), the
// input task (bit 9) and the countdown (bit 10). Bit 11 reports the clock hook.
static constexpr int HudStepBit = 8;
static constexpr int InputStepBit = 9;
static constexpr int CountdownStepBit = 10;
static constexpr int StepHookBit = 11;
// The render thread's shader permutation lookup answered from a remembered position.
static constexpr int PermutationLookupBit = 12;
// Settled still transforms are no longer touched, so the render thread stops
// re-uploading their unchanged models. Release builds ran it from 7 November while test
// builds left it off; released on 2026-11-20 after a driving A/B (-0.010 ms mean, within
// noise, no visual change), and test builds now match.
static constexpr int SettledTouchBit = 13;
// Gated runs wait for their TickSpread slot after a new physics tick (TaskGate.h).
static constexpr int TickSpreadBit = 14;
// Slot 2, which only the UI task has; off, it takes slot 1 like the other spread tasks.
static constexpr int HudSlotBit = 15;
// Bit 16 switched the map icons' share of the DLC answer until 2026-11-11; leave it unused.
// Reports that the protection pass 0xBC9A0's CALL is skipped (TaskGate.h). Not a switch: the
// skip has no A/B path. It was a once-per-tick cadence switch until 2026-11-11.
static constexpr int ProtectionSkipBit = 17;
// The render workers' batch-build entry sort run inline (BatchBuild.h). Bit 18 held a decode
// cache that was tried and removed; leave it unused.
static constexpr int BatchSortBit = 19;
// The render workers' render-target hazard check answered from a per-worker view-resource cache,
// without reference counts (ViewResource.h).
static constexpr int ViewResourceBit = 20;
// Bit 21 is unused.
// The render thread's cluster consume gets its render records without the allocator's dead
// initialisation (RecordInit.h).
static constexpr int RecordInitBit = 22;
// Bit 23 held the street-light edge job's per-worker hit buffering, built and dropped on
// 2026-11-12 (slower in synthetic timing); leave it unused.
// Bit 24 held the cluster consume's batch-constant hash index, built and dropped on 2026-11-12
// (in-game A/B -0.003 ms: the game's arrays stay short); leave it unused.
// Main-thread load budget (TaskGate.h Budget): a due gated run waits for a lighter frame when the
// time since the render handoff is already long, or ahead of a predicted once-a-second heavy frame.
// Released on 2026-11-13. Bit 26 switched the predicted part apart in the test build that day
// (A/B budget-drive-1 toggled 25 and 26 together); leave it unused.
static constexpr int BudgetBit = 25;
// The store service's protected per-frame update (SvcMarketplace, 0x343670 in list +0x268) as a
// time-step task, native while a menu may be showing (TaskGate.h). Released on 2026-11-14.
static constexpr int MarketplaceStepBit = 27;
// The cluster consume's batch-build job sets pushed to the idle job pool while the render pool is
// busy (JobPools.h). Released on 2026-11-14.
static constexpr int JobPoolBit = 28;
// Bit 29 held the render workers' replay jobs started longest first, built and dropped on
// 2026-11-14 (no reliable gain in game); leave it unused.
// Bit 30 is unused.
// The render thread's constant-buffer field copies as a plain memcpy instead of the protector's stub
// (FieldCopy.h). Released on 2026-11-14.
static constexpr int FieldCopyBit = 31;
// Bit 32 is unused.
// Bit 33 held the render thread taking batch-build clusters too while it waited for them, built and
// dropped on 2026-11-15 (driving A/B: mean -0.032 ms but p99 +0.087 and p99.9 +0.43 ms, the replay's
// main-scene job slower); leave it unused.
// Bits 34 to 39 are unused.
static constexpr int ProbeBit = 63;

#ifdef THECREW_CPU_AB
static constexpr uint64_t ReleaseBits = (uint64_t(1) << ProbeBit) | 3 | (uint64_t(1) << SkillZoneBit) |
    (uint64_t(1) << NetworkPlayerBit) | (uint64_t(1) << MergedSpansBit) |
    (uint64_t(1) << SelectedVehicleBit) | (uint64_t(1) << HudStepBit) | (uint64_t(1) << InputStepBit) |
    (uint64_t(1) << CountdownStepBit) | (uint64_t(1) << PermutationLookupBit) | (uint64_t(1) << SettledTouchBit) |
    (uint64_t(1) << TickSpreadBit) |
    (uint64_t(1) << HudSlotBit) | (uint64_t(1) << BatchSortBit) | (uint64_t(1) << ViewResourceBit) |
    (uint64_t(1) << RecordInitBit) | (uint64_t(1) << BudgetBit) |
    (uint64_t(1) << MarketplaceStepBit) | (uint64_t(1) << JobPoolBit) | (uint64_t(1) << FieldCopyBit);
static std::atomic<uint64_t> abAlways{ReleaseBits};
static std::atomic<uint64_t> abToggled{0};
static std::atomic<int64_t> abCycleTicks{0};

static bool AbAllows(int bit, int64_t now)
{
    if ((abAlways.load(std::memory_order_relaxed) >> bit) & 1) return true;
    if (!((abToggled.load(std::memory_order_relaxed) >> bit) & 1)) return false;
    const int64_t cycle = abCycleTicks.load(std::memory_order_relaxed);
    return cycle && ((now / cycle) & 1);
}

static void PollAbControl()
{
    static ULONGLONG lastPoll = 0;
    const ULONGLONG tick = GetTickCount64();
    if (tick - lastPoll < 250) return;
    lastPoll = tick;
    HMODULE self = nullptr;
    wchar_t path[MAX_PATH * 2]{};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&PollAbControl), &self) ||
        !GetModuleFileNameW(self, path, DWORD(std::size(path)))) return;
    if (wchar_t* slash = wcsrchr(path, L'\\')) wcscpy_s(slash + 1, std::size(path) - size_t(slash + 1 - path), L"TheCrew.CpuAb.txt");
    FILE* file = nullptr;
    if (_wfopen_s(&file, path, L"r") || !file) return;
    unsigned long long always = 0, toggled = 0;
    double seconds = 0;
    const int read = fscanf_s(file, "%llx %llx %lf", &always, &toggled, &seconds);
    fclose(file);
    if (read != 3) return;
    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    abCycleTicks.store(int64_t(seconds * double(frequency.QuadPart)), std::memory_order_relaxed);
    abAlways.store(always, std::memory_order_relaxed);
    abToggled.store(toggled, std::memory_order_relaxed);
}
#endif

static bool Enabled(int bit, int64_t now)
{
#ifdef THECREW_CPU_AB
    return AbAllows(bit, now);
#else
    (void)bit;
    (void)now;
    return true;
#endif
}

static bool Enabled(int bit)
{
#ifdef THECREW_CPU_AB
    // Reads the clock only for a toggled bit, so hot paths pay almost nothing otherwise.
    if ((abAlways.load(std::memory_order_relaxed) >> bit) & 1) return true;
    if (!((abToggled.load(std::memory_order_relaxed) >> bit) & 1)) return false;
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return AbAllows(bit, now.QuadPart);
#else
    (void)bit;
    return true;
#endif
}
}
