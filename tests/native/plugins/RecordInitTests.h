#pragma once

// RecordInit: the cluster consume's render records without the allocator's dead initialisation.
// The game's own allocator (0x165A5B0, copied from the Ubisoft build, its refill and memset calls
// pointed at stand-ins) runs against AllocateRecord on random allocator states: both must hand out
// the same record and leave the same cursor, the game's initialisation must stay inside the record,
// and after the caller's 0xB8-byte template copy both arenas must be identical.
namespace RecordInitTests
{
using namespace IntegratedController;
using namespace IntegratedController::CpuAb;
namespace RI = IntegratedController::RecordInit;

// 0x165A5B0, 0xB5 bytes: bump, refill call at +0x36, header writes, memset call at +0x9D, return.
static const uint8_t AllocatorCode[] = {
    0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x8b,0x71,0x08,0x48,0x8b,0x59,0x20,0x48,0x8b,
    0xf9,0x48,0xff,0xcb,0x48,0x8d,0x46,0xff,0x48,0xf7,0xd0,0x48,0x03,0xde,0x48,0x23,0xd8,0x48,0x8d,0x83,0xb8,0x00,0x00,0x00,
    0x48,0x3b,0x41,0x28,0x76,0x20,0xe8,0x15,0x00,0x3b,0x00,0x48,0x8b,0x5f,0x20,0x48,0x8d,0x46,0xff,0x48,0xff,0xcb,0x48,0xf7,
    0xd0,0x48,0x03,0xde,0x48,0x23,0xd8,0x48,0x8d,0x83,0xb8,0x00,0x00,0x00,0x48,0x89,0x47,0x20,0x33,0xc0,0x48,0x85,0xdb,0x74,
    0x44,0x48,0x89,0x03,0x89,0x43,0x08,0x48,0xc7,0x43,0x0c,0xff,0xff,0xff,0xff,0xc7,0x43,0x14,0xff,0x00,0xff,0x00,0x83,0xa3,
    0xb4,0x00,0x00,0x00,0xfe,0x48,0x8d,0x4b,0x18,0x33,0xd2,0x41,0xb8,0x88,0x00,0x00,0x00,0x48,0x89,0x83,0xa0,0x00,0x00,0x00,
    0x48,0x89,0x83,0xa8,0x00,0x00,0x00,0x89,0x83,0xb0,0x00,0x00,0x00,0xe8,0x36,0xba,0x93,0xff,0x48,0x8b,0xc3,0x48,0x8b,0x5c,
    0x24,0x30,0x48,0x8b,0x74,0x24,0x38,0x48,0x83,0xc4,0x20,0x5f,0xc3};
static_assert(sizeof(AllocatorCode) == RI::AllocatorSize, "allocator size");
static constexpr size_t RefillCall = 0x36, MemsetCall = 0x9d;

// The allocator object as the code reads it (+8 alignment, +0x20 cursor, +0x28 end); +0x30 is this
// test's own: the arena, so the refill stand-in knows where to continue.
struct Allocator
{
    uint8_t head[8];
    uint32_t alignment;
    uint8_t pad[0x14];
    uintptr_t cursor, end;
    uint8_t* arena;
};
static_assert(offsetof(Allocator, alignment) == 8 && offsetof(Allocator, cursor) == 0x20 && offsetof(Allocator, end) == 0x28, "layout");
static constexpr size_t ArenaSize = 0x20000, RefillOffset = 0x10000, RefillSize = 0x1000;
static int g_refills = 0;
static void __fastcall FakeRefill(Allocator* allocator)
{
    ++g_refills;
    allocator->cursor = uintptr_t(allocator->arena) + RefillOffset + 0x20;
    allocator->end = allocator->cursor + RefillSize;
}

static uint64_t g_seed = 0x9e3779b97f4a7c15ull;
static uint32_t Next()
{
    g_seed ^= g_seed << 13;
    g_seed ^= g_seed >> 7;
    g_seed ^= g_seed << 17;
    return uint32_t(g_seed >> 20);
}

static void CheckStub()
{
    const uintptr_t stub = 0x140001000, helper = 0x7ff612345678, resume = 0x1416eae76;
    const auto bytes = RI::BuildStub(stub, helper, resume);
    uint64_t encoded = 0;
    int32_t displacement = 0;
    memcpy(&encoded, bytes.data() + 2, 8);
    memcpy(&displacement, bytes.data() + 13, 4);
    assert(bytes.size() == 17 && bytes[0] == 0x48 && bytes[1] == 0xb8 && encoded == helper && bytes[10] == 0xff && bytes[11] == 0xd0 &&
           bytes[12] == 0xe9 && stub + 17 + displacement == resume);
    assert(RI::Fnv1a(AllocatorCode, sizeof(AllocatorCode)) == RI::AllocatorHash);
}

static void CheckAgainstGame()
{
    auto* code = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    assert(code);
    memcpy(code, AllocatorCode, sizeof(AllocatorCode));
    const auto jumpTo = [&](size_t at, const void* target)
    {
        std::vector<uint8_t> bytes;
        Add(bytes, 0x48, 0xb8);
        AddInt64(bytes, reinterpret_cast<uintptr_t>(target));
        Add(bytes, 0xff, 0xe0); // jmp rax
        memcpy(code + at, bytes.data(), bytes.size());
    };
    jumpTo(0x100, reinterpret_cast<const void*>(&FakeRefill));
    jumpTo(0x120, reinterpret_cast<const void*>(&memset));
    const auto retarget = [&](size_t call, size_t target)
    {
        const int32_t displacement = int32_t(int64_t(target) - int64_t(call + 5));
        memcpy(code + call + 1, &displacement, 4);
    };
    retarget(RefillCall, 0x100);
    retarget(MemsetCall, 0x120);
    DWORD old = 0;
    assert(VirtualProtect(code, 0x1000, PAGE_EXECUTE_READ, &old) && FlushInstructionCache(GetCurrentProcess(), code, 0x1000));
    const auto game = reinterpret_cast<RI::AllocateFunction>(code);
    const auto savedNative = RI::allocateNative;
    RI::allocateNative = game;
#ifdef THECREW_CPU_AB
    // Released: on without a control file. The switch is read every 64 calls, so 64 calls apply a change.
    assert((ReleaseBits >> RecordInitBit) & 1);
    const uint64_t savedAlways = abAlways.load();
    const auto setSwitch = [&](bool on)
    {
        abAlways.store(on ? savedAlways | (uint64_t(1) << RecordInitBit) : savedAlways & ~(uint64_t(1) << RecordInitBit));
        for (int i = 0; i < 64; ++i)
        {
            Allocator a{};
            uint8_t arena[0x400];
            a.alignment = 16;
            a.arena = arena;
            a.cursor = uintptr_t(arena);
            a.end = a.cursor + sizeof(arena);
            RI::AllocateRecord(uintptr_t(&a), 0);
        }
    };
    setSwitch(true);
#endif
    // Page-aligned arenas: the allocator aligns absolute addresses, so both must start alike.
    struct Arena
    {
        uint8_t* bytes = static_cast<uint8_t*>(VirtualAlloc(nullptr, ArenaSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        ~Arena() { VirtualFree(bytes, 0, MEM_RELEASE); }
        uint8_t& operator[](size_t i) { return bytes[i]; }
        uint8_t* data() { return bytes; }
    } gameArena, oursArena;
    assert(gameArena.data() && oursArena.data());
    uint8_t templ[RI::RecordSize];
    int skipped = 0, refilled = 0;
    for (int round = 0; round < 5000; ++round)
    {
        for (auto& byte : templ) byte = uint8_t(Next());
        for (size_t i = 0; i < ArenaSize; ++i) gameArena[i] = oursArena[i] = uint8_t(0xa5 ^ i);
        static const uint32_t alignments[] = {1, 2, 4, 8, 16, 32, 64};
        const uint32_t alignment = alignments[Next() % std::size(alignments)];
        const size_t start = 0x100 + Next() % 0x2000;
        // Room for the record, exactly enough, one byte short, or none.
        const uintptr_t aligned = (start - 1 + alignment) & ~uintptr_t(alignment - 1);
        size_t room = Next() % 0x300;
        const uint32_t edge = Next() % 4;
        if (edge == 0) room = aligned - start + RI::RecordSize;
        if (edge == 1) room = aligned - start + RI::RecordSize - 1;
        Allocator g{}, o{};
        g.alignment = o.alignment = alignment;
        g.arena = gameArena.data();
        o.arena = oursArena.data();
        g.cursor = uintptr_t(gameArena.data()) + start;
        o.cursor = uintptr_t(oursArena.data()) + start;
        g.end = g.cursor + room;
        o.end = o.cursor + room;
        const int refillsBefore = g_refills;
        auto* gr = static_cast<uint8_t*>(game(uintptr_t(&g), 0));
        const int gameRefills = g_refills - refillsBefore;
        auto* orr = static_cast<uint8_t*>(RI::AllocateRecord(uintptr_t(&o), 0));
        const int ourRefills = g_refills - refillsBefore - gameRefills;
        assert(gameRefills == ourRefills);
        assert(gr - gameArena.data() == orr - oursArena.data());
        assert(g.cursor - uintptr_t(gameArena.data()) == o.cursor - uintptr_t(oursArena.data()));
        assert(g.end - uintptr_t(gameArena.data()) == o.end - uintptr_t(oursArena.data()));
        const size_t at = size_t(gr - gameArena.data());
        // The game's initialisation stays inside the record; ours touches nothing.
        for (size_t i = 0; i < ArenaSize; ++i)
            if (i < at || i >= at + RI::RecordSize) assert(gameArena[i] == oursArena[i]);
        if (!gameRefills)
            for (size_t i = 0; i < RI::RecordSize; ++i) assert(oursArena[at + i] == uint8_t(0xa5 ^ (at + i)));
        // The consume's copy then makes both the same.
        memcpy(gr, templ, sizeof(templ));
        memcpy(orr, templ, sizeof(templ));
        assert(!memcmp(gameArena.data(), oursArena.data(), ArenaSize));
        (gameRefills ? refilled : skipped)++;
    }
    assert(skipped > 1000 && refilled > 500);
#ifdef THECREW_CPU_AB
    // With the switch off every record comes from the game's allocator, initialised.
    setSwitch(false);
    {
        Allocator a{};
        alignas(16) uint8_t arena[0x400];
        memset(arena, 0xcd, sizeof(arena));
        a.alignment = 16;
        a.arena = arena;
        a.cursor = uintptr_t(arena);
        a.end = a.cursor + sizeof(arena);
        auto* record = static_cast<uint8_t*>(RI::AllocateRecord(uintptr_t(&a), 0));
        assert(record == arena && record[0x18] == 0 && record[0x9f] == 0);
    }
    setSwitch(true);
#endif
    RI::allocateNative = savedNative;
    assert(VirtualFree(code, 0, MEM_RELEASE));
}

static void Check()
{
    CheckStub();
    CheckAgainstGame();
    puts("PASS: record-init skip (game allocator vs AllocateRecord: same record and cursor, identical memory after the copy)");
}
}
