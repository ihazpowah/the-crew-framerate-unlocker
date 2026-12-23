#pragma once

// CClusterRendererBatchBuildJob: the render workers' entry sort, run inline.
//
// The job (0x171B520) runs on the four busy-pool workers and takes clusters, groups of static
// instanced meshes, one at a time from an atomic counter. For each, 0x171B710 decodes every
// instance, builds 16-byte draw entries, culls them per view, sorts them and emits batches. The
// render thread then waits for the job (inside 0x16EAC90) for 0.49-0.62 ms per frame in cities and
// while driving (measured, sampled, 2026-11-11 analysis of existing captures).
//
// The job sorts its entries with the CRT qsort and one of two comparators (0x171D8A0, or
// 0x171D8F0 for the distance order), an indirect call per comparison, about 1,000 small sorts per
// frame in a city: 8-17% of the job. The game reaches MSVCR110!qsort through the protector's
// import thunk at 0x171D4B4. The hook on that export handles only the two comparators' 16-byte
// entries, with a port of the VC11 CRT algorithm and the comparator inlined, so every comparison
// and swap is the same and so is the order, ties included. Every other qsort call goes to the CRT.
// In-game A/B, city driving (2026-11-11, measured): mean frame 3.055 to 2.983 ms (-0.073 ms, on
// better in 13 of 15 pairs), p99 -0.086 ms and p99.9 -0.198 ms paired (14 of 15), 327 to 335 FPS.
//
// It installs only when both comparators match the Ubisoft build byte for byte. A test build
// can switch it with A/B bit 19 (on by default). A decode cache for the job's first loop was
// tried and removed: 99.99% hits, but average frames 0.071 ms slower (benchmarks/game-cpu-profile
// FINDINGS.md).
namespace IntegratedController::BatchBuild
{
using namespace CpuAb;

static std::atomic<uint64_t> installed{0};

// Counters for the A/B status report: one cache line per thread, summed by the reporter.
enum Counter { SortInline, SortForwarded, CounterCount };
struct alignas(64) CounterBlock
{
    std::atomic<uint64_t> values[CounterCount]{};
};
static constexpr size_t CounterBlocks = 64;
static CounterBlock counterBlocks[CounterBlocks];
static std::atomic<uint32_t> counterBlocksUsed{0};

#ifdef THECREW_CPU_AB
static CounterBlock* ThreadCounters()
{
    static thread_local CounterBlock* block = nullptr;
    if (!block)
    {
        const uint32_t index = counterBlocksUsed.fetch_add(1, std::memory_order_relaxed);
        block = &counterBlocks[index < CounterBlocks ? index : CounterBlocks - 1];
    }
    return block;
}
static void Count(Counter counter, uint64_t amount = 1)
{
    std::atomic<uint64_t>& value = ThreadCounters()->values[counter];
    value.store(value.load(std::memory_order_relaxed) + amount, std::memory_order_relaxed);
}
// The switch is read every 64 calls, so the A/B clock read costs nothing per call.
template <int Bit>
static bool Active()
{
    static thread_local uint32_t calls = 0;
    static thread_local bool active = false;
    if ((calls++ & 63) == 0) active = Enabled(Bit);
    return active;
}
#else
static void Count(Counter, uint64_t = 1) {}
template <int Bit>
static constexpr bool Active() { return true; }
#endif

// ---------------------------------------------------------------------------------------------
// Entry sort
// ---------------------------------------------------------------------------------------------

// A draw entry as the comparators read it: pass in bits 0-3 and the instance index in bits 4-12 of
// `key`, the mesh and material group in `group`, the camera distance in `distance`.
struct SortEntry
{
    uint32_t key;
    uint32_t group;
    float distance;
    uint32_t extra;
};
static_assert(sizeof(SortEntry) == 16, "the game sorts 16-byte entries");

// 0x171D8A0: pass, then group as a wrapping 32-bit difference, then instance index.
static inline int ComparePass(const SortEntry& a, const SortEntry& b)
{
    const uint32_t passA = a.key & 0xf, passB = b.key & 0xf;
    if (passA != passB) return int(passA - passB);
    if (a.group != b.group) return int(a.group - b.group);
    return int(((a.key >> 4) & 0x1ff) - ((b.key >> 4) & 0x1ff));
}

// 0x171D8F0: pass, then group, then distance ascending; comiss/seta, so a NaN compares equal.
static inline int CompareDistance(const SortEntry& a, const SortEntry& b)
{
    const uint32_t passA = a.key & 0xf, passB = b.key & 0xf;
    if (passA != passB) return int(passA - passB);
    if (a.group != b.group) return int(a.group - b.group);
    return int(a.distance > b.distance) - int(b.distance > a.distance);
}

static inline void Swap(SortEntry* a, SortEntry* b)
{
    if (a == b) return;
    const SortEntry t = *a;
    *a = *b;
    *b = t;
}

using CompareFunction = int (*)(const SortEntry&, const SortEntry&);

// The VC11 CRT shortsort: repeatedly moves the largest element of [lo, hi] to hi.
template <CompareFunction Compare>
static void ShortSort(SortEntry* lo, SortEntry* hi)
{
    while (hi > lo)
    {
        SortEntry* max = lo;
        for (SortEntry* p = lo + 1; p <= hi; ++p)
            if (Compare(*p, *max) > 0) max = p;
        Swap(max, hi);
        --hi;
    }
}

// The VC11 CRT qsort (qsort.c), element for element: median of three, the two-phase partition
// around a moving middle, then the smaller part pushed and the larger one continued.
template <CompareFunction Compare>
static void Sort(SortEntry* base, size_t num)
{
    if (num < 2) return;
    constexpr int StackSize = 8 * sizeof(void*) - 2;
    SortEntry* lostk[StackSize];
    SortEntry* histk[StackSize];
    int stkptr = 0;
    SortEntry* lo = base;
    SortEntry* hi = base + (num - 1);
recurse:
    {
        const size_t size = size_t(hi - lo) + 1;
        if (size <= 8)
        {
            ShortSort<Compare>(lo, hi);
        }
        else
        {
            SortEntry* mid = lo + size / 2;
            if (Compare(*lo, *mid) > 0) Swap(lo, mid);
            if (Compare(*lo, *hi) > 0) Swap(lo, hi);
            if (Compare(*mid, *hi) > 0) Swap(mid, hi);
            SortEntry* loguy = lo;
            SortEntry* higuy = hi;
            for (;;)
            {
                if (mid > loguy)
                {
                    do ++loguy;
                    while (loguy < mid && Compare(*loguy, *mid) <= 0);
                }
                if (mid <= loguy)
                {
                    do ++loguy;
                    while (loguy <= hi && Compare(*loguy, *mid) <= 0);
                }
                do --higuy;
                while (higuy > mid && Compare(*higuy, *mid) > 0);
                if (higuy < loguy) break;
                Swap(loguy, higuy);
                if (mid == higuy) mid = loguy;
            }
            ++higuy;
            if (mid < higuy)
            {
                do --higuy;
                while (higuy > mid && Compare(*higuy, *mid) == 0);
            }
            if (mid >= higuy)
            {
                do --higuy;
                while (higuy > lo && Compare(*higuy, *mid) == 0);
            }
            if (higuy - lo >= hi - loguy)
            {
                if (lo < higuy)
                {
                    lostk[stkptr] = lo;
                    histk[stkptr] = higuy;
                    ++stkptr;
                }
                if (loguy < hi)
                {
                    lo = loguy;
                    goto recurse;
                }
            }
            else
            {
                if (loguy < hi)
                {
                    lostk[stkptr] = loguy;
                    histk[stkptr] = hi;
                    ++stkptr;
                }
                if (lo < higuy)
                {
                    hi = higuy;
                    goto recurse;
                }
            }
        }
    }
    --stkptr;
    if (stkptr >= 0)
    {
        lo = lostk[stkptr];
        hi = histk[stkptr];
        goto recurse;
    }
}

using CrtCompare = int(__cdecl*)(const void*, const void*);
using QsortFunction = void(__cdecl*)(void*, size_t, size_t, CrtCompare);
static QsortFunction qsortOriginal = nullptr;
static uintptr_t passComparator = 0;
static uintptr_t distanceComparator = 0;

static void __cdecl QsortDetour(void* base, size_t num, size_t width, CrtCompare compare)
{
    const uintptr_t comparator = reinterpret_cast<uintptr_t>(compare);
    if (width == sizeof(SortEntry) && base && comparator &&
        (comparator == passComparator || comparator == distanceComparator) && Active<BatchSortBit>())
    {
        auto* entries = static_cast<SortEntry*>(base);
        if (comparator == passComparator) Sort<ComparePass>(entries, num);
        else Sort<CompareDistance>(entries, num);
        Count(SortInline);
        return;
    }
    Count(SortForwarded);
    qsortOriginal(base, num, width, compare);
}

// The game's comparators, 0x171D8A0 (0x45 bytes) and 0x171D8F0 (0x3E bytes), Ubisoft build.
static constexpr uintptr_t PassComparatorRva = 0x171d8a0;
static constexpr uintptr_t DistanceComparatorRva = 0x171d8f0;
static constexpr uint8_t PassComparatorCode[] = {
    0x44,0x8b,0x0a,0x8b,0x01,0x45,0x8b,0xd1,0x44,0x8b,0xc0,0x41,0x83,0xe2,0x0f,0x41,0x83,0xe0,0x0f,0x45,0x3b,0xc2,0x75,
    0x26,0x8b,0x49,0x04,0x8b,0x52,0x04,0x3b,0xca,0x75,0x17,0xc1,0xe8,0x04,0x41,0xc1,0xe9,0x04,0x25,0xff,0x01,0x00,0x00,
    0x41,0x81,0xe1,0xff,0x01,0x00,0x00,0x41,0x2b,0xc1,0xc3,0x2b,0xca,0x8b,0xc1,0xc3,0x45,0x2b,0xc2,0x41,0x8b,0xc0,0xc3};
static constexpr uint8_t DistanceComparatorCode[] = {
    0x44,0x8b,0x02,0x8b,0x01,0x41,0x83,0xe0,0x0f,0x83,0xe0,0x0f,0x41,0x3b,0xc0,0x75,0x29,0x8b,0x41,0x04,0x44,0x8b,0x42,
    0x04,0x41,0x3b,0xc0,0x75,0x1d,0xf3,0x0f,0x10,0x49,0x08,0xf3,0x0f,0x10,0x42,0x08,0x33,0xc9,0x8b,0xc1,0x0f,0x2f,0xc8,
    0x0f,0x97,0xc0,0x0f,0x2f,0xc1,0x0f,0x97,0xc1,0x2b,0xc1,0xc3,0x41,0x2b,0xc0,0xc3};
static_assert(sizeof(PassComparatorCode) == 0x45 && sizeof(DistanceComparatorCode) == 0x3e, "comparator sizes");

static bool CodeMatches(uintptr_t rva, const uint8_t* expected, size_t size)
{
    uint8_t code[0x80]{};
    const uintptr_t address = GameBuild::At(g_gameModuleBase, rva);
    return address && size <= sizeof(code) && SafeCopyFrom(address, code, size) && !memcmp(code, expected, size);
}

static void InstallSort()
{
    if (!CodeMatches(PassComparatorRva, PassComparatorCode, sizeof(PassComparatorCode)) ||
        !CodeMatches(DistanceComparatorRva, DistanceComparatorCode, sizeof(DistanceComparatorCode))) return;
    const HMODULE crt = GetModuleHandleW(L"MSVCR110.dll");
    void* target = crt ? reinterpret_cast<void*>(GetProcAddress(crt, "qsort")) : nullptr;
    if (!target) return;
    passComparator = GameBuild::At(g_gameModuleBase, PassComparatorRva);
    distanceComparator = GameBuild::At(g_gameModuleBase, DistanceComparatorRva);
    void* trampoline = nullptr;
    if (MH_CreateHook(target, reinterpret_cast<void*>(&QsortDetour), &trampoline) != MH_OK) return;
    qsortOriginal = reinterpret_cast<QsortFunction>(trampoline);
    if (MH_EnableHook(target) != MH_OK)
    {
        MH_RemoveHook(target);
        qsortOriginal = nullptr;
        return;
    }
    installed.fetch_or(uint64_t(1) << BatchSortBit);
}

static void Install()
{
    InstallSort();
}

#ifdef THECREW_CPU_AB
static uint64_t Total(Counter counter)
{
    uint64_t sum = 0;
    const uint32_t used = std::min<uint32_t>(counterBlocksUsed.load(std::memory_order_relaxed), uint32_t(CounterBlocks));
    for (uint32_t i = 0; i < used; ++i) sum += counterBlocks[i].values[counter].load(std::memory_order_relaxed);
    return sum;
}

// One line for the A/B status file: totals since the plugin loaded.
static void Report(FILE* file)
{
    const auto n = [](Counter counter) { return static_cast<unsigned long long>(Total(counter)); };
    fprintf(file, "batch sort inline %llu forwarded %llu\n", n(SortInline), n(SortForwarded));
}
#endif
}
