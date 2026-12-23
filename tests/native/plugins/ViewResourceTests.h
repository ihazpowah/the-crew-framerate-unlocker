#pragma once

// ViewResource: the render workers' hazard check without reference counts. The game's own block
// (0x1639540-0x1639748, copied from the Ubisoft build) runs here twice per case, as compiled and
// with the six sites patched by the plugin's stubs, on the same fake binding state, views and
// resources; the state must end byte for byte the same and every reference count where it began.
namespace ViewResourceTests
{
using namespace IntegratedController;
using namespace IntegratedController::CpuAb;
namespace VR = IntegratedController::ViewResource;

struct FakeObject
{
    void** vtable;
    int refs;
    FakeObject* resource;
    FakeObject* device;
};
static int g_asked = 0;
static HRESULT STDMETHODCALLTYPE FakeQuery(void*, const GUID&, void** out) { *out = nullptr; return E_NOINTERFACE; }
static ULONG STDMETHODCALLTYPE FakeAddRef(void* self) { return ULONG(++static_cast<FakeObject*>(self)->refs); }
static ULONG STDMETHODCALLTYPE FakeRelease(void* self) { return ULONG(--static_cast<FakeObject*>(self)->refs); }
static void STDMETHODCALLTYPE FakeGetDevice(void* self, void** out)
{
    FakeObject* owner = static_cast<FakeObject*>(self)->device;
    if (owner) ++owner->refs;
    *out = owner;
}
static void STDMETHODCALLTYPE FakeGetResource(void* self, void** out)
{
    ++g_asked;
    FakeObject* resource = static_cast<FakeObject*>(self)->resource;
    if (resource) ++resource->refs;
    *out = resource;
}
static void* g_vtable[8] = {reinterpret_cast<void*>(&FakeQuery), reinterpret_cast<void*>(&FakeAddRef),
                            reinterpret_cast<void*>(&FakeRelease), reinterpret_cast<void*>(&FakeGetDevice), nullptr, nullptr, nullptr,
                            reinterpret_cast<void*>(&FakeGetResource)};

static uint64_t g_seed = 0x2545f4914f6cdd1dull;
static uint32_t Next()
{
    g_seed ^= g_seed << 13;
    g_seed ^= g_seed >> 7;
    g_seed ^= g_seed << 17;
    return uint32_t(g_seed >> 16);
}

// The game's function entry through the block, then its own epilogue in place of the context
// calls that follow (offset 0x208): add rsp,0x78; pop r15; pop rdi; pop rbx; pop rbp; ret.
using BlockFunction = void(__fastcall*)(void* state, void* context);
static uintptr_t CopyBlock(uint8_t* at)
{
    memcpy(at, VR::BlockCode, sizeof(VR::BlockCode));
    const uint8_t epilogue[] = {0x48, 0x83, 0xc4, 0x78, 0x41, 0x5f, 0x5f, 0x5b, 0x5d, 0xc3};
    memcpy(at + sizeof(VR::BlockCode), epilogue, sizeof(epilogue));
    return uintptr_t(at);
}

// Writes the plugin's stubs for a copied block and the five-byte jumps MinHook would write.
static bool PatchBlock(uintptr_t block, uintptr_t stubs)
{
    uintptr_t addresses[std::size(VR::Sites)]{};
    if (!VR::WriteStubs(block, stubs, reinterpret_cast<uintptr_t>(&VR::ResourceOf), addresses)) return false;
    for (size_t i = 0; i < std::size(VR::Sites); ++i)
    {
        const uintptr_t site = block + (VR::Sites[i].rva - VR::BlockRva);
        std::vector<uint8_t> jump;
        AddRelativeBranch(jump, site, addresses[i], 0xe9);
        memcpy(reinterpret_cast<void*>(site), jump.data(), jump.size());
    }
    return true;
}

// The state fields the block reads: flags at +0 and +4 (pixel-view dirty bit 4, range in bits 5-9
// and 10-14), six render-target views at +0x20, the depth view at +0x50, 18 pixel views at +0x228.
struct Pool
{
    FakeObject resources[10]{};
    FakeObject views[24]{};
    FakeObject device{};
};

static void FillState(uint8_t* state, Pool& pool)
{
    memset(state, 0, 0x400);
    const uint32_t flags0 = Next(), flags1 = Next();
    memcpy(state, &flags0, 4);
    memcpy(state + 4, &flags1, 4);
    const auto pick = [&](uint32_t nullOdds) -> FakeObject* { return Next() % nullOdds == 0 ? nullptr : &pool.views[Next() % std::size(pool.views)]; };
    for (int i = 0; i < 6; ++i) { FakeObject* view = pick(2); memcpy(state + 0x20 + i * 8, &view, 8); }
    FakeObject* depth = pick(3);
    memcpy(state + 0x50, &depth, 8);
    for (int i = 0; i < 18; ++i) { FakeObject* view = pick(3); memcpy(state + 0x228 + i * 8, &view, 8); }
}

static void CheckResourceOf()
{
    Pool pool;
    for (auto& resource : pool.resources) resource = {g_vtable, 1, nullptr, nullptr};
    pool.device = {g_vtable, 1, nullptr, nullptr};
    FakeObject view = {g_vtable, 1, &pool.resources[0], &pool.device};
    const bool savedHooked = VR::creationHooked.load();
    void* const savedDevice = VR::device.load();
    VR::creationHooked.store(false);
    VR::device.store(nullptr);
    // Before the creation hooks: asked every time, the device noted, no reference kept.
    void* out = nullptr;
    g_asked = 0;
    VR::ResourceOf(&view, &out);
    assert(out == &pool.resources[0] && g_asked == 1 && pool.resources[0].refs == 1 && pool.device.refs == 1);
    assert(VR::device.load() == &pool.device);
    // With them: asked once, then answered from the cache until a view is created.
    VR::creationHooked.store(true);
#ifdef THECREW_CPU_AB
    const uint64_t savedAlways = abAlways.load();
    abAlways.store(savedAlways | (uint64_t(1) << ViewResourceBit));
    for (int i = 0; i < 64; ++i) VR::ResourceOf(&view, &out); // the switch is read every 64 calls
#endif
    g_asked = 0;
    VR::ResourceOf(&view, &out);
    VR::ResourceOf(&view, &out);
    assert(out == &pool.resources[0] && g_asked <= 1 && pool.resources[0].refs == 1);
    g_asked = 0;
    VR::ResourceOf(&view, &out);
    assert(g_asked == 0);
    VR::epoch.fetch_add(1);
    view.resource = &pool.resources[1]; // a new view at the same address
    VR::ResourceOf(&view, &out);
    assert(out == &pool.resources[1] && g_asked == 1 && pool.resources[1].refs == 1);
#ifdef THECREW_CPU_AB
    // A release default since 2026-11-11; with its switch off every lookup asks.
    assert((ReleaseBits >> ViewResourceBit) & 1);
    abAlways.store(savedAlways & ~(uint64_t(1) << ViewResourceBit));
    for (int i = 0; i < 64; ++i) VR::ResourceOf(&view, &out);
    g_asked = 0;
    VR::ResourceOf(&view, &out);
    VR::ResourceOf(&view, &out);
    assert(g_asked == 2);
    abAlways.store(savedAlways);
#endif
    VR::creationHooked.store(savedHooked);
    VR::device.store(savedDevice);
}

static HRESULT g_createResult = S_OK;
static void* g_created = nullptr;
static HRESULT STDMETHODCALLTYPE FakeCreate(void*, void*, const void*, void** out)
{
    if (out) *out = g_created;
    return g_createResult;
}

// A successful creation ends the epoch; a failed one or a validation-only call does not.
static void CheckCreationEpoch()
{
    const auto saved = VR::originalCreate[0];
    VR::originalCreate[0] = &FakeCreate;
    int dummy = 0;
    void* out = nullptr;
    const uint64_t before = VR::epoch.load();
    g_created = &dummy;
    g_createResult = S_OK;
    assert(SUCCEEDED(VR::CreateViewDetour<0>(nullptr, nullptr, nullptr, &out)) && VR::epoch.load() == before + 1);
    assert(SUCCEEDED(VR::CreateViewDetour<0>(nullptr, nullptr, nullptr, nullptr)) && VR::epoch.load() == before + 1);
    g_createResult = E_INVALIDARG;
    assert(FAILED(VR::CreateViewDetour<0>(nullptr, nullptr, nullptr, &out)) && VR::epoch.load() == before + 1);
    g_createResult = S_OK;
    VR::originalCreate[0] = saved;
}

static void CheckStubs()
{
    uint8_t prefix[] = {0x48, 0x8d, 0x55, 0x28};
    const uintptr_t stub = 0x140001000, helper = 0x7ff612345678, resume = 0x140200007;
    const auto call = VR::BuildCallStub(stub, prefix, sizeof(prefix), helper, resume);
    assert(call.size() == 4 + 10 + 2 + 5 && !memcmp(call.data(), prefix, 4) && call[4] == 0x48 && call[5] == 0xb8);
    uint64_t encoded = 0;
    memcpy(&encoded, call.data() + 6, 8);
    int32_t displacement = 0;
    memcpy(&displacement, call.data() + 17, 4);
    assert(encoded == helper && call[14] == 0xff && call[15] == 0xd0 && call[16] == 0xe9 && stub + 21 + displacement == resume);
    const auto skip = VR::BuildSkipStub(stub, resume);
    memcpy(&displacement, skip.data() + 1, 4);
    assert(skip.size() == 5 && skip[0] == 0xe9 && stub + 5 + displacement == resume);
    // Each site is where the block's bytes say: a displaced lea before a GetResource CALL, or the
    // vtable load before a Release CALL.
    const uint8_t* block = VR::BlockCode;
    const auto at = [&](uintptr_t rva) { return block + (rva - VR::BlockRva); };
    assert(!memcmp(at(0x16395d7), "\x48\x8d\x14\xc2\x41\xff\x50\x38", 8));
    assert(!memcmp(at(0x16395f6), "\x48\x8d\x55\x28\xff\x50\x38", 7) && !memcmp(at(0x1639640), "\x48\x8d\x55\x38\xff\x50\x38", 7));
    assert(!memcmp(at(0x16396e1), "\x48\x8b\x01\xff\x50\x10", 6) && !memcmp(at(0x16396ff), "\x48\x8b\x10\x48\x8b\xc8\xff\x52\x10", 9) &&
           !memcmp(at(0x163972d), "\x48\x8b\x01\xff\x50\x10", 6));
    for (const auto& site : VR::Sites) assert(site.resume - site.rva >= 5);
}

// The game's block, native against patched, on random states (cache cold, then warm, then a new epoch).
static void CheckRealBlock()
{
    auto* memory = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x4000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    assert(memory);
    const uintptr_t native = CopyBlock(memory), patched = CopyBlock(memory + 0x1000);
    assert(PatchBlock(patched, uintptr_t(memory) + 0x2000));
    DWORD old = 0;
    assert(VirtualProtect(memory, 0x4000, PAGE_EXECUTE_READ, &old) && FlushInstructionCache(GetCurrentProcess(), memory, 0x4000));
    const auto runNative = reinterpret_cast<BlockFunction>(native), runPatched = reinterpret_cast<BlockFunction>(patched);

    Pool pool;
    pool.device = {g_vtable, 1, nullptr, nullptr};
    for (auto& resource : pool.resources) resource = {g_vtable, 1, nullptr, nullptr};
    // Views share resources, so pixel views often name a current target's or the depth view's resource.
    for (auto& view : pool.views) view = {g_vtable, 1, &pool.resources[Next() % std::size(pool.resources)], &pool.device};

    const bool savedHooked = VR::creationHooked.load();
    VR::creationHooked.store(true);
#ifdef THECREW_CPU_AB
    const uint64_t savedAlways = abAlways.load();
    abAlways.store(savedAlways | (uint64_t(1) << ViewResourceBit));
#endif
    alignas(16) uint8_t expected[0x400], got[0x400];
    int unbinds = 0, nativeAsked = 0, patchedAsked = 0;
    for (int round = 0; round < 2000; ++round)
    {
        if (round == 1000) VR::epoch.fetch_add(1);
        const uint64_t seed = g_seed;
        FillState(expected, pool);
        g_seed = seed;
        FillState(got, pool);
        int refs[std::size(pool.resources)];
        for (size_t i = 0; i < std::size(pool.resources); ++i) refs[i] = pool.resources[i].refs;
        uint8_t before[18 * 8];
        memcpy(before, expected + 0x228, sizeof(before));
        g_asked = 0;
        runNative(expected, nullptr);
        nativeAsked += g_asked;
        g_asked = 0;
        runPatched(got, nullptr);
        patchedAsked += g_asked;
        assert(!memcmp(expected, got, sizeof(got)));
        for (size_t i = 0; i < std::size(pool.resources); ++i) assert(pool.resources[i].refs == refs[i]);
        for (int i = 0; i < 18; ++i)
        {
            uint64_t was = 0, now = 0;
            memcpy(&was, before + i * 8, 8);
            memcpy(&now, expected + 0x228 + i * 8, 8);
            unbinds += was && !now; // a pixel view the game unbound as a hazard
        }
    }
    assert(unbinds > 0 && nativeAsked > 0 && patchedAsked < nativeAsked / 10);
#ifdef THECREW_CPU_AB
    // With the switch off the patched block asks as often as the game, still without a reference left.
    abAlways.store(savedAlways & ~(uint64_t(1) << ViewResourceBit));
    for (int i = 0; i < 64; ++i)
    {
        void* out = nullptr;
        VR::ResourceOf(&pool.views[0], &out);
    }
    for (int round = 0; round < 200; ++round)
    {
        const uint64_t seed = g_seed;
        FillState(expected, pool);
        g_seed = seed;
        FillState(got, pool);
        int before = g_asked = 0;
        runNative(expected, nullptr);
        before = g_asked;
        g_asked = 0;
        runPatched(got, nullptr);
        assert(!memcmp(expected, got, sizeof(got)) && g_asked == before);
    }
    abAlways.store(savedAlways);
#endif
    VR::creationHooked.store(savedHooked);
    for (const auto& resource : pool.resources) assert(resource.refs == 1);
    assert(VirtualFree(memory, 0, MEM_RELEASE));
}

static void Check()
{
    CheckStubs();
    CheckResourceOf();
    CheckCreationEpoch();
    CheckRealBlock();
    puts("PASS: view-resource hazard check (game block native vs patched, identical state and reference counts)");
}
}
