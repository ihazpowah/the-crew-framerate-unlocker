#pragma once

// CClusterRendererBatchBuildJob (runtime/BatchBuild.h): the entry sort port against the VC11 CRT
// with the game's own comparator code, the detour's filter and matching-code installation.
namespace BatchBuildTests
{
using namespace IntegratedController;
namespace BB = IntegratedController::BatchBuild;

struct Rng
{
    uint64_t state;
    uint32_t Next()
    {
        state ^= state << 13;
        state ^= state >> 7;
        state ^= state << 17;
        return uint32_t(state >> 16);
    }
};

static int __cdecl OtherCompare(const void* a, const void* b)
{
    const uint32_t x = *static_cast<const uint32_t*>(a), y = *static_cast<const uint32_t*>(b);
    return x < y ? -1 : x > y;
}

static std::vector<BB::SortEntry> MakeEntries(size_t count, Rng& rng, uint32_t passes, uint32_t indices, bool tiedGroups,
                                              bool tiedDistances)
{
    static const uint32_t groups[] = {0, 1, 2, 0x7fffffff, 0x80000000, 0x80000001, 0xffffffff, 0x12345678};
    static const float distances[] = {0.0f, -0.0f, 1.5f, 1.5f, -2.0f, NAN, INFINITY, 1e-30f};
    std::vector<BB::SortEntry> entries(count);
    for (size_t i = 0; i < count; ++i)
    {
        BB::SortEntry& e = entries[i];
        e.key = (rng.Next() & 0xffffe000u) | (rng.Next() % passes) | ((rng.Next() % indices) << 4);
        e.group = tiedGroups ? groups[rng.Next() % 8] : rng.Next() * 2654435761u;
        if (tiedDistances) e.distance = distances[rng.Next() % 8];
        else
        {
            const uint32_t bits = rng.Next();
            memcpy(&e.distance, &bits, 4);
        }
        e.extra = uint32_t(i); // ties stay visible in the permutation
    }
    return entries;
}

static void CheckSort()
{
    auto* page = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    assert(page);
    memcpy(page, BB::PassComparatorCode, sizeof(BB::PassComparatorCode));
    memcpy(page + 0x80, BB::DistanceComparatorCode, sizeof(BB::DistanceComparatorCode));
    DWORD old = 0;
    assert(VirtualProtect(page, 0x1000, PAGE_EXECUTE_READ, &old));
    assert(FlushInstructionCache(GetCurrentProcess(), page, 0x1000));
    const auto pass = reinterpret_cast<BB::CrtCompare>(page);
    const auto distance = reinterpret_cast<BB::CrtCompare>(page + 0x80);

    // The inlined comparators return what the game's code returns, value for value.
    Rng rng{12345};
    for (int round = 0; round < 4; ++round)
    {
        const auto entries = MakeEntries(4000, rng, round & 1 ? 16 : 2, round & 2 ? 512 : 2, round < 2, round != 1);
        for (size_t i = 0; i + 1 < entries.size(); ++i)
            for (size_t j : {i, i + 1, (i * 7919) % entries.size()})
            {
                assert(BB::ComparePass(entries[i], entries[j]) == pass(&entries[i], &entries[j]));
                assert(BB::CompareDistance(entries[i], entries[j]) == distance(&entries[i], &entries[j]));
            }
    }

    // The port permutes exactly as the VC11 CRT does with the game's comparators, ties included.
    // The group order is a wrapping difference, not a transitive order, so exactness rests on
    // running the same algorithm, not on the result being sorted.
    HMODULE crt = LoadLibraryW(L"MSVCR110.dll");
    const auto crtSort = crt ? reinterpret_cast<BB::QsortFunction>(GetProcAddress(crt, "qsort")) : nullptr;
    const size_t sizes[] = {0, 1, 2, 3, 4, 5, 7, 8, 9, 10, 11, 15, 16, 17, 31, 32, 33, 63, 100, 255, 256, 257, 511, 1000, 4096};
    size_t compared = 0;
    for (size_t size : sizes)
        for (int config = 0; config < 16; ++config)
        {
            auto input = MakeEntries(size, rng, config & 1 ? 16 : 2, config & 2 ? 512 : 3, (config & 4) != 0, (config & 8) != 0);
            // Presorted and reversed inputs (by a transitive key), and one where every entry ties.
            const auto order = [](const BB::SortEntry& e) { return std::make_tuple(e.key & 0xf, e.group, e.key & 0x1ff0); };
            if (config == 13) std::sort(input.begin(), input.end(), [&](auto& x, auto& y) { return order(x) < order(y); });
            if (config == 14) std::sort(input.begin(), input.end(), [&](auto& x, auto& y) { return order(y) < order(x); });
            if (config == 15) for (auto& e : input) { e.key = 3; e.group = 9; e.distance = 1; }
            for (bool byDistance : {false, true})
            {
                auto port = input;
                if (byDistance) BB::Sort<BB::CompareDistance>(port.data(), port.size());
                else BB::Sort<BB::ComparePass>(port.data(), port.size());
                if (!crtSort) continue;
                auto reference = input;
                crtSort(reference.data(), reference.size(), sizeof(BB::SortEntry), byDistance ? distance : pass);
                assert(!memcmp(port.data(), reference.data(), port.size() * sizeof(BB::SortEntry)));
                ++compared;
            }
        }
    if (!crtSort) puts("NOTE: MSVCR110.dll is not installed; only the sort comparators were checked against the game's code");

    // The detour sorts only the two comparators' 16-byte entries inline.
    static int forwarded = 0;
    struct Forward
    {
        static void __cdecl Sort(void*, size_t, size_t, BB::CrtCompare) { ++forwarded; }
    };
    BB::passComparator = uintptr_t(pass);
    BB::distanceComparator = uintptr_t(distance);
    BB::qsortOriginal = &Forward::Sort;
    auto input = MakeEntries(300, rng, 4, 8, true, true);
    for (bool byDistance : {false, true})
    {
        auto port = input, detoured = input;
        if (byDistance) BB::Sort<BB::CompareDistance>(port.data(), port.size());
        else BB::Sort<BB::ComparePass>(port.data(), port.size());
        BB::QsortDetour(detoured.data(), detoured.size(), sizeof(BB::SortEntry), byDistance ? distance : pass);
        assert(!memcmp(port.data(), detoured.data(), port.size() * sizeof(BB::SortEntry)) && forwarded == 0);
    }
    BB::QsortDetour(input.data(), input.size(), sizeof(BB::SortEntry), &OtherCompare);
    BB::QsortDetour(input.data(), input.size() * 2, sizeof(BB::SortEntry) / 2, pass);
    BB::QsortDetour(nullptr, 0, sizeof(BB::SortEntry), pass);
    assert(forwarded == 3);
    BB::qsortOriginal = nullptr;
    BB::passComparator = BB::distanceComparator = 0;
    VirtualFree(page, 0, MEM_RELEASE);
    if (crt) FreeLibrary(crt);
    assert(!crtSort || compared == sizeof(sizes) / sizeof(sizes[0]) * 16 * 2);
}

// Installation into a reserved stand-in image through the plugin's own Install: only matching
// comparator code installs, and then the CRT export sorts the game's entries inline.
static void CheckInstallation()
{
    HMODULE crt = LoadLibraryW(L"MSVCR110.dll");
    void* target = crt ? reinterpret_cast<void*>(GetProcAddress(crt, "qsort")) : nullptr;
    if (!target)
    {
        if (crt) FreeLibrary(crt);
        return;
    }
    const auto savedBase = g_gameModuleBase;
    const bool alternate = GameBuild::alternate.load();
    assert(GameBuild::Select(0x535a000, 0x58bef6d2));
    const auto initialized = MH_Initialize();
    assert(initialized == MH_OK || initialized == MH_ERROR_ALREADY_INITIALIZED);
    auto* image = static_cast<uint8_t*>(VirtualAlloc(nullptr, GameBuild::ImageSize(), MEM_RESERVE, PAGE_NOACCESS));
    assert(image);
    g_gameModuleBase = uintptr_t(image);
    uint8_t* page = image + (BB::PassComparatorRva & ~uintptr_t(4095));
    assert((BB::DistanceComparatorRva & ~uintptr_t(4095)) == (BB::PassComparatorRva & ~uintptr_t(4095)));
    assert(VirtualAlloc(page, 4096, MEM_COMMIT, PAGE_READWRITE));
    memcpy(image + BB::PassComparatorRva, BB::PassComparatorCode, sizeof(BB::PassComparatorCode));
    memcpy(image + BB::DistanceComparatorRva, BB::DistanceComparatorCode, sizeof(BB::DistanceComparatorCode));
    DWORD old = 0;
    assert(VirtualProtect(page, 4096, PAGE_EXECUTE_READ, &old));
    const auto flip = [&](uintptr_t rva)
    {
        DWORD previous = 0;
        assert(VirtualProtect(image + rva, 1, PAGE_EXECUTE_READWRITE, &previous));
        image[rva] ^= 0x80;
        assert(VirtualProtect(image + rva, 1, previous, &previous));
    };
    const uint64_t sortBit = uint64_t(1) << CpuAb::BatchSortBit;
    BB::installed = 0;
    for (uintptr_t rva : {BB::PassComparatorRva, BB::PassComparatorRva + 0x44, BB::DistanceComparatorRva + 0x20})
    {
        flip(rva);
        BB::Install();
        flip(rva);
        assert(!(BB::installed & sortBit) && !BB::qsortOriginal);
    }
    BB::Install();
    assert((BB::installed & sortBit) && BB::qsortOriginal);
    // Through the hooked CRT export: the game's comparators sort inline, others reach the CRT.
    Rng rng{99};
    const auto sort = reinterpret_cast<BB::QsortFunction>(target);
    for (uintptr_t rva : {BB::PassComparatorRva, BB::DistanceComparatorRva})
    {
        auto input = MakeEntries(700, rng, 3, 5, true, true);
        auto port = input, hooked = input;
        if (rva == BB::PassComparatorRva) BB::Sort<BB::ComparePass>(port.data(), port.size());
        else BB::Sort<BB::CompareDistance>(port.data(), port.size());
        sort(hooked.data(), hooked.size(), sizeof(BB::SortEntry), reinterpret_cast<BB::CrtCompare>(image + rva));
        assert(!memcmp(port.data(), hooked.data(), port.size() * sizeof(BB::SortEntry)));
    }
    std::vector<uint32_t> values(500);
    for (uint32_t& value : values) value = rng.Next();
    sort(values.data(), values.size(), sizeof(uint32_t), &OtherCompare);
    assert(std::is_sorted(values.begin(), values.end()));
    assert(MH_DisableHook(target) == MH_OK && MH_RemoveHook(target) == MH_OK);
    BB::qsortOriginal = nullptr;
    BB::passComparator = BB::distanceComparator = 0;
    BB::installed = 0;
    VirtualFree(image, 0, MEM_RELEASE);
    g_gameModuleBase = savedBase;
    GameBuild::Select(alternate ? 0x5252000 : 0x535a000, alternate ? 0x58bf0020 : 0x58bef6d2);
    if (initialized == MH_OK) assert(MH_Uninitialize() == MH_OK);
    FreeLibrary(crt);
}

static void Check()
{
#ifdef THECREW_CPU_AB
    // A release default: a test build without a control file sorts inline too.
    assert((CpuAb::ReleaseBits >> CpuAb::BatchSortBit) & 1);
    assert(CpuAb::Enabled(CpuAb::BatchSortBit));
#endif
    CheckSort();
    CheckInstallation();
    puts("PASS: batch build entry sort identical to the VC11 CRT with the game's comparators (ties, wrapping groups, "
         "NaN distances), comparator-filtered detour and matching-code installation");
}
}
