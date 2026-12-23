#pragma once

// JobPools: the cluster consume's batch-build job sets on the idle job pool while the render pool is
// busy. The routing rules run on synthetic pool states. Then the game's own batch-build submit site
// (0x16EA8FE-0x16EA93E) and submit (0x1606C40), copied from the Ubisoft build into a stand-in image,
// run through the installed hook with stand-ins only for the item-array growth (0x1606A50) and the
// push (0x1606F90): the set must reach the pool the rules choose, with the item and arguments the game
// writes without the hook. Install must refuse any changed byte in the checked code.
namespace JobPoolsTests
{
using namespace IntegratedController;
namespace JP = IntegratedController::JobPools;

static const uint8_t SiteCode[] = {
    0x80,0xbd,0x98,0x01,0x00,0x00,0x00,0x74,0x09,0x48,0x8b,0x97,0x18,0x01,0x00,0x00,0xeb,0x07,0x48,0x8b,0x97,0x10,0x01,0x00,
    0x00,0x44,0x8b,0x8f,0x04,0x01,0x00,0x00,0x4c,0x8b,0x87,0x08,0x01,0x00,0x00,0x48,0x8b,0x0d,0x2c,0x4b,0xe7,0x01,0xc7,0x44,
    0x24,0x28,0x01,0x00,0x00,0x00,0xc6,0x44,0x24,0x20,0x01,0xe8,0x02,0xc3,0xf1,0xff};
static const uint8_t SubmitCode[] = {
    0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x30,0x8b,0x42,0x68,0x48,0x8b,0xda,0x8b,0x52,0x08,0x48,0x8b,0x7c,0xc1,0x08,
    0x48,0xc1,0xe2,0x04,0x4c,0x89,0x44,0x24,0x28,0x48,0x03,0x13,0x41,0xb8,0x01,0x00,0x00,0x00,0x48,0x8b,0xcb,0xc7,0x44,0x24,
    0x20,0x01,0x00,0x00,0x00,0x44,0x89,0x4c,0x24,0x24,0xe8,0xd1,0xfd,0xff,0xff,0x48,0x85,0xc0,0x74,0x09,0x0f,0x28,0x44,0x24,
    0x20,0x66,0x0f,0x7f,0x00,0x80,0x7c,0x24,0x60,0x00,0x74,0x10,0x44,0x8b,0x44,0x24,0x68,0x48,0x8b,0xd3,0x48,0x8b,0xcf,0xe8,
    0xec,0x02,0x00,0x00,0x48,0x8b,0x5c,0x24,0x40,0x48,0x83,0xc4,0x30,0x5f,0xc3};
static const uint8_t SetCtorCode[] = {
    0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57,0x48,0x83,0xec,0x20,0x33,0xdb,0x83,0x3a,
    0x02,0x48,0x8b,0xf2,0x48,0x8b,0xe9,0x8b,0xfb,0x40,0x0f,0x9e,0xc7,0x33,0xd2,0xb9,0x90,0x00,0x00,0x00,0xe8,0x3f,0xa9,0xa0,
    0xfe,0x48,0x85,0xc0,0x74,0x11,0x4c,0x8d,0x46,0x04,0x8b,0xd7,0x48,0x8b,0xc8,0xe8,0xfc,0xf9,0xff,0xff,0x48,0x8b,0xd8,0x8b,
    0xc7,0x48,0x8b,0x4c,0xc5,0x08,0x8b,0x91,0xd4,0x00,0x00,0x00,0x48,0x8b,0xcb,0xe8,0x04,0x01,0x00,0x00,0x48,0x8b,0x6c,0x24,
    0x38,0x48,0x8b,0x74,0x24,0x40,0x48,0x8b,0xc3,0x48,0x8b,0x5c,0x24,0x30,0x48,0x83,0xc4,0x20,0x5f,0xc3};
static const uint8_t EventsCode[] = {
    0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57,0x48,0x83,0xec,0x20,0x8b,0xf2,0x48,0x8b,0xf9,0xba,0x10,0x00,0x00,
    0x00,0x8d,0x1c,0xf5,0x00,0x00,0x00,0x00,0x8b,0xcb,0xe8,0xe9,0xa7,0xa0,0xfe,0x44,0x8b,0xc3,0x33,0xd2,0x48,0x8b,0xc8,0x48,
    0x89,0x47,0x50,0xe8,0x60,0xfa,0x98,0xff,0x85,0xf6,0x74,0x3e};
static const uint8_t NextSetCode[] = {
    0x40,0x55,0x56,0x41,0x56,0x48,0x83,0xec,0x20,0x33,0xed,0x4c,0x8b,0xf2,0x48,0x8b,0xf1,0x48,0x89,0x2a,0xe8,0x97,0x96,0xb7,
    0xff,0x8b,0xc5,0xf0,0x0f,0xc1,0x86,0x28,0x01,0x00,0x00,0x85,0xc0,0x0f,0x85,0xc8,0x00,0x00,0x00,0x8b,0xc5,0xf0,0x0f,0xc1,
    0x86,0xe8,0x00,0x00,0x00,0x85,0xc0,0x0f,0x85,0xb6,0x00,0x00,0x00,0x48,0x8d,0x4e,0x08};
static const uint8_t PushCode[] = {
    0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57,0x48,0x83,0xec,0x20,0x48,0x8b,0xe9,0x48,
    0x83,0xc1,0x38,0x41,0x8b,0xd8,0x48,0x8b,0xfa,0xe8,0x7a,0x9d,0xb7,0xff,0x48,0x8d,0x4d,0x08,0xe8,0x11,0x9e,0xb7,0xff,0x8b,
    0xd3,0x48,0x8b,0xcf,0xe8,0x37,0xff,0xff,0xff,0x8b,0x85,0xc8,0x00,0x00,0x00,0x48,0x8b,0xcd,0x48,0x89,0x7c,0xc5,0x48,0x8b,
    0x85,0xc8,0x00,0x00,0x00,0xff,0x85,0xd0,0x00,0x00,0x00,0xff,0xc0,0x83,0xe0,0x0f,0x89,0x85,0xc8,0x00,0x00,0x00,0xe8,0x6d,
    0x91,0xb7,0xff,0x48,0x8d,0x4d,0x08,0x48,0x8b,0x5c,0x24,0x30,0x48,0x8b,0x6c,0x24,0x38,0x48,0x8b,0x74,0x24,0x40,0x48,0x83,
    0xc4,0x20,0x5f,0xe9,0xd0,0x9d,0xb7,0xff};
static const uint8_t PushInitCode[] = {
    0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x30,0x8b,0xf2,0x8b,0x51,0x08,0x33,0xc0,0x48,0xc1,
    0xe2,0x04,0x44,0x8d,0x40,0x01,0x48,0x8b,0xf9,0x48,0x03,0x11,0x48,0xc7,0x44,0x24,0x20,0x04,0x00,0x00,0x00,0x48,0x89,0x44,
    0x24,0x28,0xe8,0x19,0xfb,0xff,0xff,0x48,0x85,0xc0,0x74,0x09,0x0f,0x28,0x44,0x24,0x20,0x66,0x0f,0x7f,0x00,0x48,0x8d,0x4f,
    0x18,0xe8,0x82,0x9e,0xb7,0xff,0x48,0x8d,0x4f,0x10,0xe8,0x19,0x92,0xb7,0xff,0x48,0x8b,0x07,0x48,0x8d,0x4f,0x18,0x48,0x89,
    0x47,0x48,0x89,0x77,0x5c,0xc6,0x47,0x6c,0x01,0x48,0x8b,0x5c,0x24,0x40,0x48,0x8b,0x74,0x24,0x48,0x48,0x83,0xc4,0x30,0x5f,
    0xe9,0x63,0x9e,0xb7,0xff};
struct Copied
{
    uintptr_t rva;
    const uint8_t* bytes;
    size_t size;
};
static const Copied CopiedCode[] = {
    {JP::SiteCodeRva, SiteCode, sizeof(SiteCode)}, {0x1606c40, SubmitCode, sizeof(SubmitCode)},
    {0x1606490, SetCtorCode, sizeof(SetCtorCode)}, {0x16065f0, EventsCode, sizeof(EventsCode)},
    {0x1606ad0, NextSetCode, sizeof(NextSetCode)}, {0x1606f90, PushCode, sizeof(PushCode)},
    {0x1606f00, PushInitCode, sizeof(PushInitCode)}};
static constexpr uintptr_t GrowRva = 0x1606a50, PushRva = 0x1606f90;

// The game's objects as the code reads them.
struct alignas(16) Pool
{
    uint8_t bytes[0x130];
    uintptr_t& Current() { return *reinterpret_cast<uintptr_t*>(bytes + JP::PoolCurrent); }
    uintptr_t& Ring(uint32_t i) { return *reinterpret_cast<uintptr_t*>(bytes + JP::PoolRing + (i % JP::RingSize) * 8); }
    uint32_t& Head() { return *reinterpret_cast<uint32_t*>(bytes + JP::PoolHead); }
    uint32_t& Queued() { return *reinterpret_cast<uint32_t*>(bytes + JP::PoolQueued); }
    uint32_t& Workers() { return *reinterpret_cast<uint32_t*>(bytes + JP::PoolWorkers); }
};
struct alignas(16) Set
{
    uint8_t bytes[0x90];
    alignas(16) uint8_t items[16 * 64];
    uintptr_t& Items() { return *reinterpret_cast<uintptr_t*>(bytes); }
    uint32_t& Count() { return *reinterpret_cast<uint32_t*>(bytes + 8); }
    uint32_t& Events() { return *reinterpret_cast<uint32_t*>(bytes + JP::SetEvents); }
    uint32_t& PoolIndex() { return *reinterpret_cast<uint32_t*>(bytes + JP::SetPool); }
    uint8_t& Active() { return bytes[JP::SetActive]; }
};
struct Jobs
{
    uintptr_t vtable;
    Pool* pools[2];
};

static void Prepare(Set& set, uint32_t pool, uint32_t events)
{
    memset(set.bytes, 0, sizeof(set.bytes));
    set.Items() = uintptr_t(set.items);
    set.PoolIndex() = pool;
    set.Events() = events;
}
// An item as the game's submit, barrier and push write them: {type, count, job}.
static void AddItem(Set& set, uint32_t type)
{
    const uint32_t item[4] = {type, 1, 0, 0};
    memcpy(set.items + set.Count() * 16, item, sizeof(item));
    ++set.Count();
}
// The street-light set as 0x171A890 pushes it: grid, vertex, edge and cluster jobs with barriers, end.
static void MakeChain(Set& set)
{
    Prepare(set, 0, 4);
    for (uint32_t type : {1u, 3u, 1u, 3u, 1u, 3u, 1u, 4u}) AddItem(set, type);
}
// A set without barriers, as 0x16E9D90 pushes a batch build: one job, end.
static void MakePlain(Set& set, uint32_t pool)
{
    Prepare(set, pool, 4);
    AddItem(set, 1);
    AddItem(set, 4);
}
// The pool's current set (active until its last item is handed out), first in the ring.
static void Occupy(Pool& pool, Set& set, bool active)
{
    pool.Current() = uintptr_t(&set);
    pool.Ring(pool.Head()) = uintptr_t(&set);
    pool.Queued() = 1;
    set.Active() = uint8_t(active);
}
static void Clear(Pool& pool)
{
    pool.Current() = 0;
    pool.Queued() = 0;
}

// 0x1606A50(set, end, n): room for n items at the end.
static void* __fastcall FakeGrow(Set* set, uintptr_t end, uint64_t n)
{
    assert(n == 1 && end == set->Items() + set->Count() * 16);
    void* item = set->items + set->Count() * 16;
    set->Count() += uint32_t(n);
    return item;
}
static uintptr_t g_pushPool = 0, g_pushSet = 0;
static uint32_t g_pushGrab = 0;
static int g_pushes = 0;
// 0x1606F90(pool, set, grab).
static void __fastcall FakePush(uintptr_t pool, uintptr_t set, uint32_t grab)
{
    g_pushPool = pool;
    g_pushSet = set;
    g_pushGrab = grab;
    ++g_pushes;
}

static void CheckRules()
{
    const uintptr_t set = 0x1000, other = 0x2000;
    JP::PoolState idle, plain, chain;
    plain.busy = true;
    chain.busy = chain.chain = true;
    const JP::PoolState chainIdle[2] = {chain, idle}, plainIdle[2] = {plain, idle}, chainBusy[2] = {chain, plain}, idleIdle[2] = {idle, idle};
    assert(JP::Wanted(chainIdle, true) == 1 && JP::Wanted(chainIdle, false) == 0);
    // A busy pool 0 without a chain keeps the set (the daytime case that cost p99).
    assert(JP::Wanted(plainIdle, true) == 0 && JP::Wanted(chainBusy, true) == 0 && JP::Wanted(idleIdle, true) == 0);
    JP::PoolState pools[2] = {chain, idle};
    pools[0].current = other;
    pools[1].workers = 4;
    JP::SetState state{4, 0, false};
    assert(JP::MoveCheck(state, pools, set, 1) == JP::Moves);
    state.events = 3;
    assert(JP::MoveCheck(state, pools, set, 1) == JP::Unfit);
    state.events = 4;
    state.active = true;
    assert(JP::MoveCheck(state, pools, set, 1) == JP::Held);
    state.active = false;
    pools[0].current = set; // the pool it would leave still holds it
    assert(JP::MoveCheck(state, pools, set, 1) == JP::Held);
    state.pool = 1;
    pools[1].current = set;
    assert(JP::MoveCheck(state, pools, set, 0) == JP::Held);
    pools[1].current = other;
    assert(JP::MoveCheck(state, pools, set, 0) == JP::Moves);
}

// The pool reads over the game's ring: what counts as work and what as a chain.
static void CheckReadPool()
{
    static Pool pool[2];
    static Set chain, plain, own;
    static Jobs jobs;
    memset(pool, 0, sizeof(pool));
    jobs.pools[0] = &pool[0];
    jobs.pools[1] = &pool[1];
    pool[0].Workers() = pool[1].Workers() = 4;
    MakeChain(chain);
    MakePlain(plain, 0);
    MakePlain(own, 0);
    const auto read = [&](bool& busy, bool& isChain)
    {
        JP::PoolState state;
        const bool ok = JP::ReadPool(uintptr_t(&jobs), 0, uintptr_t(&own), state);
        busy = state.busy;
        isChain = state.chain;
        return ok;
    };
    bool busy = true, isChain = true;
    assert(read(busy, isChain) && !busy && !isChain); // nothing pushed
    Occupy(pool[0], plain, false);
    assert(read(busy, isChain) && !busy && !isChain); // current, all handed out
    Occupy(pool[0], plain, true);
    assert(read(busy, isChain) && busy && !isChain); // current plain set running
    Occupy(pool[0], chain, true);
    assert(read(busy, isChain) && busy && isChain); // the street-light chain running
    Occupy(pool[0], own, true);
    assert(read(busy, isChain) && !busy); // the set being pushed is not work
    // A chain queued behind a handed-out current set, across the ring's end.
    pool[0].Head() = JP::RingSize - 1;
    Occupy(pool[0], plain, false);
    pool[0].Ring(pool[0].Head() + 1) = uintptr_t(&chain);
    pool[0].Queued() = 2;
    assert(read(busy, isChain) && busy && isChain);
    // Pushed but not yet current.
    Clear(pool[0]);
    pool[0].Ring(pool[0].Head()) = uintptr_t(&plain);
    pool[0].Queued() = 1;
    assert(read(busy, isChain) && busy && !isChain);
    // Implausible counts read as unreadable.
    pool[0].Queued() = JP::RingSize + 1;
    assert(!read(busy, isChain));
    Clear(pool[0]);
    pool[0].Workers() = 0;
    assert(!read(busy, isChain));
}

static void Protect(uint8_t* address, size_t size, DWORD protection)
{
    DWORD previous = 0;
    assert(VirtualProtect(address, size, protection, &previous));
    assert(FlushInstructionCache(GetCurrentProcess(), address, size));
}

static void JumpTo(uint8_t* at, const void* target)
{
    std::vector<uint8_t> bytes;
    Add(bytes, 0x48, 0xb8);
    AddInt64(bytes, reinterpret_cast<uintptr_t>(target));
    Add(bytes, 0xff, 0xe0); // jmp rax
    Protect(at, bytes.size(), PAGE_EXECUTE_READWRITE);
    memcpy(at, bytes.data(), bytes.size());
    Protect(at, bytes.size(), PAGE_EXECUTE_READ);
}

static void ResetState()
{
    for (auto& slot : JP::knownSets) slot.store(0);
    for (auto& outcome : JP::outcomes) outcome.store(0);
    for (auto& side : JP::pendingSets)
        for (auto& count : side) count.store(0);
}

static void CheckSite()
{
    const auto initialized = MH_Initialize();
    assert(initialized == MH_OK || initialized == MH_ERROR_ALREADY_INITIALIZED);
    const uintptr_t savedBase = g_gameModuleBase;
    const bool alternate = GameBuild::alternate.load();
    GameBuild::Select(0x535a000, 0x58bef6d2);
    auto* image = static_cast<uint8_t*>(VirtualAlloc(nullptr, GameBuild::ImageSize(), MEM_RESERVE, PAGE_NOACCESS));
    assert(image);
    g_gameModuleBase = uintptr_t(image);
    const uintptr_t pages[] = {JP::SiteCodeRva & ~uintptr_t(4095), 0x1606000, 0x1607000, JP::JobSystemRva & ~uintptr_t(4095)};
    for (uintptr_t page : pages) assert(VirtualAlloc(image + page, 4096, MEM_COMMIT, PAGE_READWRITE));
    for (const Copied& code : CopiedCode)
    {
        memcpy(image + code.rva, code.bytes, code.size);
        assert(RecordInit::Fnv1a(code.bytes, code.size) ==
            (code.rva == JP::SiteCodeRva ? JP::SiteCodeHash : std::find_if(std::begin(JP::Checked), std::end(JP::Checked),
                [&](const JP::Code& c) { return c.rva == code.rva; })->hash));
    }
    // After its CALL the site continues at JMP RBX in this image, back into the test's caller.
    image[JP::SiteCodeRva + JP::SiteCodeSize] = 0xff;
    image[JP::SiteCodeRva + JP::SiteCodeSize + 1] = 0xe3;
    for (int i = 0; i < 3; ++i) Protect(image + pages[i], 4096, PAGE_EXECUTE_READ);

    // Any changed byte in the checked code keeps it from installing.
    const auto flip = [&](uintptr_t rva)
    {
        Protect(image + rva, 1, PAGE_EXECUTE_READWRITE);
        image[rva] ^= 0x40;
        Protect(image + rva, 1, PAGE_EXECUTE_READ);
    };
    JP::installed = 0;
    for (const Copied& code : CopiedCode)
        for (size_t at : {size_t(0), code.size / 2, code.size - 1})
        {
            flip(code.rva + at);
            JP::Install();
            flip(code.rva + at);
            assert(!JP::installed && !JP::stub);
        }
    JP::Install();
    const uint64_t bit = uint64_t(1) << CpuAb::JobPoolBit;
    if (!(JP::installed & bit)) fprintf(stderr, "job pools install: %s (MinHook %d)\n", JP::installStep, JP::installError);
    assert((JP::installed & bit) && JP::stub && JP::submitNative == reinterpret_cast<JP::SubmitFunction>(image + 0x1606c40));
    // The submit's growth and push go to stand-ins (the push only after the install checked it).
    JumpTo(image + GrowRva, reinterpret_cast<const void*>(&FakeGrow));
    JumpTo(image + PushRva, reinterpret_cast<const void*>(&FakePush));

    // Objects behind the site: rbp+0x198 picks the set at rdi+0x118 (set) or rdi+0x110 (clear);
    // rdi+0x104 is the job count and rdi+0x108 the job.
    static Pool pools[2];
    static Set sets[3], native;
    static Jobs jobs;
    memset(pools, 0, sizeof(pools));
    jobs.pools[0] = &pools[0];
    jobs.pools[1] = &pools[1];
    *reinterpret_cast<Jobs**>(image + JP::JobSystemRva) = &jobs;
    pools[0].Workers() = pools[1].Workers() = 4;
    static uint8_t frame[0x200], context[0x200];
    Prepare(sets[0], 0, 4);
    Prepare(sets[1], 0, 4);
    Prepare(sets[2], 1, 4); // the game's own pool-1 set
    const uintptr_t job = 0x123456789abcull;
    const uint32_t count = 4;
    *reinterpret_cast<uint32_t*>(context + 0x104) = count;
    *reinterpret_cast<uintptr_t*>(context + 0x108) = job;

    // A caller with a frame like 0x16E9D90's: it jumps into the site with RSP 16-aligned and its own
    // stack (outgoing arguments and home space) above RSP, and the site jumps back through RBX.
    auto* caller = static_cast<uint8_t*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    assert(caller);
    {
        std::vector<uint8_t> bytes;
        Add(bytes, 0x55, 0x57, 0x53, 0x48, 0x83, 0xec, 0x60); // push rbp; push rdi; push rbx; sub rsp, 0x60
        Add(bytes, 0x48, 0xbd);
        AddInt64(bytes, uintptr_t(frame)); // mov rbp, frame
        Add(bytes, 0x48, 0xbf);
        AddInt64(bytes, uintptr_t(context)); // mov rdi, context
        Add(bytes, 0x48, 0xbb);
        const size_t back = bytes.size();
        AddInt64(bytes, 0); // mov rbx, continuation
        Add(bytes, 0x48, 0xb8);
        AddInt64(bytes, uintptr_t(image + JP::SiteCodeRva)); // mov rax, site
        Add(bytes, 0xff, 0xe0); // jmp rax
        const uintptr_t continuation = uintptr_t(caller) + bytes.size();
        memcpy(bytes.data() + back, &continuation, sizeof(continuation));
        Add(bytes, 0x48, 0x83, 0xc4, 0x60, 0x5b, 0x5f, 0x5d, 0xc3); // add rsp, 0x60; pop rbx; pop rdi; pop rbp; ret
        memcpy(caller, bytes.data(), bytes.size());
        Protect(caller, 4096, PAGE_EXECUTE_READ);
    }
    const auto run = reinterpret_cast<void (*)()>(caller);

    ResetState();
#ifdef THECREW_CPU_AB
    // Released: on without a control file.
    assert((CpuAb::ReleaseBits >> CpuAb::JobPoolBit) & 1);
    const uint64_t savedAlways = CpuAb::abAlways.load();
    CpuAb::abAlways.store(savedAlways | bit);
#endif
    // Pool 0's street-light chain and another batch build, and pool 1's visibility set; never pushed here.
    static Set roadLights, otherBuild, visibility;
    MakeChain(roadLights);
    MakePlain(otherBuild, 0);
    MakePlain(visibility, 1);
    // Pushes set `which` through the hooked site and checks the item, the pool and the set's field
    // against the game's submit run without the hook on a copy of the set.
    const auto push = [&](int which, int pool)
    {
        Set& set = sets[which];
        *reinterpret_cast<uint8_t*>(frame + 0x198) = uint8_t(which == 0);
        *reinterpret_cast<uintptr_t*>(context + 0x118) = uintptr_t(&sets[0]);
        *reinterpret_cast<uintptr_t*>(context + 0x110) = uintptr_t(&set);
        const uint32_t before = set.Count();
        g_pushes = 0;
        run();
        assert(g_pushes == 1 && g_pushSet == uintptr_t(&set) && g_pushGrab == 1);
        assert(g_pushPool == uintptr_t(&pools[pool]) && set.PoolIndex() == uint32_t(pool));
        assert(set.Count() == before + 1);
        // The game's submit on a copy with the field as routed: the same item and push.
        native = set;
        native.Count() = before;
        native.Items() = uintptr_t(native.items);
        g_pushes = 0;
        JP::submitNative(uintptr_t(&jobs), uintptr_t(&native), job, count, 1, 1);
        assert(g_pushes == 1 && g_pushPool == uintptr_t(&pools[pool]) && native.Count() == before + 1);
        assert(!memcmp(set.items + before * 16, native.items + before * 16, 16));
        const uint32_t* item = reinterpret_cast<const uint32_t*>(set.items + before * 16);
        assert(item[0] == 1 && item[1] == count && *reinterpret_cast<const uintptr_t*>(item + 2) == job);
    };
    const auto outcome = [](JP::Outcome o) { return JP::outcomes[o].load(); };

    // Pool 0 running the street-light chain, pool 1 idle: the batch build goes to pool 1.
    Occupy(pools[0], roadLights, true);
    push(0, 1);
    assert(outcome(JP::Moves) == 1 && outcome(JP::High) == 1);
    // The chain handed out, but pool 1 still holds the set as its current one: it stays on pool 1.
    Occupy(pools[0], roadLights, false);
    Occupy(pools[1], sets[0], false);
    push(0, 1);
    assert(outcome(JP::Held) == 1 && outcome(JP::High) == 2);
    // Pool 1 has moved on: back to pool 0.
    Clear(pools[1]);
    push(0, 0);
    assert(outcome(JP::Moves) == 2 && outcome(JP::Low) == 1);
    // Both pools busy: pool 0.
    Occupy(pools[0], roadLights, true);
    Occupy(pools[1], visibility, true);
    push(0, 0);
    assert(outcome(JP::LowBusy) == 1);
    // Pool 0 busy with a set without barriers (the daytime case): pool 0.
    Clear(pools[1]);
    Occupy(pools[0], otherBuild, true);
    push(0, 0);
    assert(outcome(JP::Plain) == 1 && outcome(JP::Moves) == 2);
    // The chain queued behind it: pool 1, then back once pool 0 is idle.
    pools[0].Ring(pools[0].Head() + 1) = uintptr_t(&roadLights);
    pools[0].Queued() = 2;
    push(0, 1);
    Clear(pools[0]);
    push(0, 0);
    assert(outcome(JP::Moves) == 4 && outcome(JP::Low) == 2);
    // A set that is still active never moves.
    Occupy(pools[0], roadLights, true);
    sets[0].Active() = 1;
    push(0, 0);
    assert(outcome(JP::Held) == 2);
    sets[0].Active() = 0;
    // Fewer per-worker events than pool 1 has workers: stays.
    pools[1].Workers() = 5;
    push(0, 0);
    assert(outcome(JP::Unfit) == 1);
    pools[1].Workers() = 4;
    // The selection at rbp+0x198 reaches the other set the same way.
    push(1, 1);
    assert(outcome(JP::Moves) == 5);
    // The game's own pool-1 set is left on pool 1, busy pool 1 or not.
    Clear(pools[0]);
    push(2, 1);
    assert(outcome(JP::Foreign) == 1);
    // A set made again by the game at a known address, now for pool 1, is learnt again and left there
    // (it was last pushed to pool 0, and only the game changes the field after a push).
    Prepare(sets[0], 1, 4);
    Occupy(pools[0], roadLights, true);
    push(0, 1);
    Clear(pools[0]);
    push(0, 1);
    assert(outcome(JP::Foreign) == 3 && outcome(JP::Moves) == 5);
#ifdef THECREW_CPU_AB
    // The census saw the 8-item chain and the 2-item plain set on pool 0.
    assert(JP::pendingSets[1][8].load() >= 1 && JP::pendingSets[0][2].load() >= 1);
    // Switch off: a moved set returns to pool 0 even while the chain runs.
    Occupy(pools[0], roadLights, true);
    CpuAb::abAlways.store(savedAlways & ~bit);
    push(1, 0);
    assert(outcome(JP::Off) == 1);
    CpuAb::abAlways.store(savedAlways);
#endif

    void* site = image + JP::CallRva;
    assert(MH_DisableHook(site) == MH_OK && MH_RemoveHook(site) == MH_OK);
    assert(VirtualFree(reinterpret_cast<void*>(JP::stub), 0, MEM_RELEASE));
    JP::stub = 0;
    JP::submitNative = nullptr;
    JP::installed = 0;
    ResetState();
    assert(VirtualFree(caller, 0, MEM_RELEASE));
    assert(VirtualFree(image, 0, MEM_RELEASE));
    g_gameModuleBase = savedBase;
    GameBuild::Select(alternate ? 0x5252000 : 0x535a000, alternate ? 0x58bf0020 : 0x58bef6d2);
    if (initialized == MH_OK) assert(MH_Uninitialize() == MH_OK);
}

static void Check()
{
    CheckRules();
    CheckReadPool();
    CheckSite();
    puts("PASS: job pools (the game's batch-build site and submit route a set to pool 1 only while pool 0 runs or holds a chain, pool 1 is idle and neither pool still holds it; plain busy pools, the game's own and remade pool-1 sets stay)");
}
}
