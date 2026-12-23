#pragma once

// Render-target hazard check of the render workers' binding commit, without reference counts.
//
// 0x1639540 commits the game's dirty binding ranges to a D3D11 deferred context while the four
// render workers replay draw records (0x1691D80). Whenever render targets or pixel-shader views are
// dirty, its first block asks every bound render-target view, the depth view and each bound
// pixel-shader view outside the dirty range for its resource (ID3D11View::GetResource, an AddRef),
// unbinds a shader view whose resource is a current target, and releases every resource again.
// Those reference-count round trips cost 0.036-0.049 ms per worker per frame at the city spot and
// in the bad city view (measured, sampled, 2026-11-11), on the replay that the render thread waits
// for.
//
// Here the block's three GetResource calls ask ResourceOf, which answers from a per-worker cache
// without a reference, and its three Release calls are skipped. A view's resource never changes, so
// a cached answer is the same pointer the game would get, the comparisons and unbinds are the same,
// and every resource's count ends where the native AddRef and Release would leave it. A cached
// answer is used only while no view has been created anywhere since it was cached (creation hooks
// on the device bump an epoch), so a view freed and replaced at the same address can never be
// answered with the old view's resource. Until those hooks are in place, and with the A/B switch
// off, ResourceOf asks the view and releases at once.
//
// All six sites are patched together or none. A worker inside the block at that moment can keep
// one resource reference it took natively; nothing else changes.
//
// In-game A/B while driving in a heavy city area (2026-11-11, about 220 FPS, 300 s, measured
// from 20 s on, 13 pairs): mean frame -0.028 +/- 0.006 ms (12 of 13 pairs), p99 -0.072 +/- 0.029 ms.
// 96% of lookups were
// answered from the cache at about 2.1 million per second, with views created about 220 times a
// second. It installs only when the block's code matches the Ubisoft build.
namespace IntegratedController::ViewResource
{
using namespace CpuAb;

static std::atomic<uint64_t> installed{0};

enum Counter { Hits, Misses, Asked, CounterCount };
struct alignas(64) CounterBlock
{
    std::atomic<uint64_t> values[CounterCount]{};
};
static constexpr size_t CounterBlocks = 64;
static CounterBlock counterBlocks[CounterBlocks];
static std::atomic<uint32_t> counterBlocksUsed{0};

#ifdef THECREW_CPU_AB
static void Count(Counter counter)
{
    static thread_local CounterBlock* block = nullptr;
    if (!block)
    {
        const uint32_t index = counterBlocksUsed.fetch_add(1, std::memory_order_relaxed);
        block = &counterBlocks[index < CounterBlocks ? index : CounterBlocks - 1];
    }
    std::atomic<uint64_t>& value = block->values[counter];
    value.store(value.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
}
// The switch is read every 64 calls, so the A/B clock read costs nothing per call.
static bool Active()
{
    static thread_local uint32_t calls = 0;
    static thread_local bool active = false;
    if ((calls++ & 63) == 0) active = Enabled(ViewResourceBit);
    return active;
}
#else
static void Count(Counter) {}
static constexpr bool Active() { return true; }
#endif

// COM through vtable slots, so the plugin needs no D3D11 headers: IUnknown Release (2),
// ID3D11DeviceChild::GetDevice (3), ID3D11View::GetResource (7).
using QueryFunction = HRESULT(STDMETHODCALLTYPE*)(void*, const GUID&, void**);
using ReleaseFunction = ULONG(STDMETHODCALLTYPE*)(void*);
using GetFunction = void(STDMETHODCALLTYPE*)(void*, void**);
static inline void** Vtable(void* object) { return *static_cast<void***>(object); }
static inline void Release(void* object) { reinterpret_cast<ReleaseFunction>(Vtable(object)[2])(object); }

// The view's resource as GetResource reports it, with the reference returned at once.
static inline void* AskResource(void* view)
{
    void* resource = nullptr;
    reinterpret_cast<GetFunction>(Vtable(view)[7])(view, &resource);
    if (resource) Release(resource);
    return resource;
}

// Bumped after every view created on the device; a cached answer belongs to one epoch.
static std::atomic<uint64_t> epoch{1};
static std::atomic<bool> creationHooked{false};
static std::atomic<void*> device{nullptr};

struct CacheEntry
{
    void* view;
    void* resource;
    uint64_t epoch;
};
static constexpr size_t CacheBits = 10;
struct ThreadCache
{
    CacheEntry entries[size_t(1) << CacheBits];
};
// Allocated on a thread's first lookup, so only the render workers carry one.
static thread_local std::unique_ptr<ThreadCache> t_cache;

static inline size_t SlotOf(void* view)
{
    return size_t(((uintptr_t(view) >> 4) * 0x9e3779b97f4a7c15ull) >> (64 - CacheBits));
}

// The first view seen names the game's device for the creation hooks (installed by Maintain).
static void NoteDevice(void* view)
{
    if (device.load(std::memory_order_relaxed)) return;
    void* owner = nullptr;
    reinterpret_cast<GetFunction>(Vtable(view)[3])(view, &owner);
    if (!owner) return;
    void* expected = nullptr;
    device.compare_exchange_strong(expected, owner);
    Release(owner);
}

// Called by the patched sites in place of view->GetResource(out): the same pointer, no reference.
static void __fastcall ResourceOf(void* view, void** out)
{
    if (!creationHooked.load(std::memory_order_acquire) || !Active())
    {
        if (!creationHooked.load(std::memory_order_relaxed)) NoteDevice(view);
        *out = AskResource(view);
        Count(Asked);
        return;
    }
    if (!t_cache) t_cache.reset(new (std::nothrow) ThreadCache{});
    if (!t_cache)
    {
        *out = AskResource(view);
        Count(Asked);
        return;
    }
    const uint64_t now = epoch.load(std::memory_order_acquire);
    CacheEntry& entry = t_cache->entries[SlotOf(view)];
    if (entry.view == view && entry.epoch == now)
    {
        *out = entry.resource;
        Count(Hits);
        return;
    }
    void* resource = AskResource(view);
    entry = {view, resource, now};
    *out = resource;
    Count(Misses);
}

// ---- Device view creation: every successful creation ends the current epoch.
using CreateViewFunction = HRESULT(STDMETHODCALLTYPE*)(void*, void*, const void*, void**);
static constexpr size_t CreationHooks = 7;
static CreateViewFunction originalCreate[CreationHooks]{};

template <size_t K>
static HRESULT STDMETHODCALLTYPE CreateViewDetour(void* owner, void* resource, const void* desc, void** out)
{
    const HRESULT hr = originalCreate[K](owner, resource, desc, out);
    if (SUCCEEDED(hr) && out && *out) epoch.fetch_add(1, std::memory_order_acq_rel);
    return hr;
}

static void* const CreationDetours[CreationHooks] = {
    reinterpret_cast<void*>(&CreateViewDetour<0>), reinterpret_cast<void*>(&CreateViewDetour<1>),
    reinterpret_cast<void*>(&CreateViewDetour<2>), reinterpret_cast<void*>(&CreateViewDetour<3>),
    reinterpret_cast<void*>(&CreateViewDetour<4>), reinterpret_cast<void*>(&CreateViewDetour<5>),
    reinterpret_cast<void*>(&CreateViewDetour<6>)};

// ID3D11Device: CreateShaderResourceView, CreateUnorderedAccessView, CreateRenderTargetView,
// CreateDepthStencilView (7-10); ID3D11Device3: CreateShaderResourceView1, CreateUnorderedAccessView1,
// CreateRenderTargetView1 (57-59). Another plugin's MinHook on the same functions chains.
static constexpr GUID Device3Iid = {0xa05c8c37, 0xd2c6, 0x4732, {0xb3, 0xa0, 0x9c, 0xe0, 0xb0, 0xdc, 0x9a, 0xe6}};

static bool HookCreation(void* owner)
{
    void* targets[CreationHooks]{};
    void** table = Vtable(owner);
    for (size_t i = 0; i < 4; ++i) targets[i] = table[7 + i];
    void* device3 = nullptr;
    if (SUCCEEDED(reinterpret_cast<QueryFunction>(table[0])(owner, Device3Iid, &device3)) && device3)
    {
        void** table3 = Vtable(device3);
        for (size_t i = 0; i < 3; ++i) targets[4 + i] = table3[57 + i];
        Release(device3);
    }
    size_t created = 0;
    void* hooked[CreationHooks]{};
    for (size_t i = 0; i < CreationHooks; ++i)
    {
        if (!targets[i]) continue;
        bool duplicate = false;
        for (size_t j = 0; j < created; ++j) duplicate = duplicate || hooked[j] == targets[i];
        if (duplicate) continue;
        if (MH_CreateHook(targets[i], CreationDetours[i], reinterpret_cast<void**>(&originalCreate[i])) != MH_OK ||
            MH_QueueEnableHook(targets[i]) != MH_OK)
        {
            for (size_t j = 0; j < created; ++j) MH_RemoveHook(hooked[j]);
            if (originalCreate[i]) MH_RemoveHook(targets[i]);
            return false;
        }
        hooked[created++] = targets[i];
    }
    if (MH_ApplyQueued() != MH_OK)
    {
        for (size_t j = 0; j < created; ++j) MH_RemoveHook(hooked[j]);
        return false;
    }
    return true;
}

// ---- The six sites in 0x1639540 (Ubisoft build).
// The block from the function's entry to its first context call, 0x1639540 to 0x1639748.
static constexpr uintptr_t BlockRva = 0x1639540;
static constexpr uint8_t BlockCode[] = {
    0x40,0x55,0x53,0x57,0x41,0x57,0x48,0x8b,0xec,0x48,0x83,0xec,0x78,0x45,0x33,0xff,0xf6,0x41,0x04,0x10,0x48,0x8b,0xfa,0x48,
    0x8b,0xd9,0x75,0x0e,0x8b,0x01,0xa8,0x01,0x75,0x08,0xa8,0x10,0x0f,0x84,0xde,0x01,0x00,0x00,0x48,0x89,0xb4,0x24,0xa8,0x00,
    0x00,0x00,0x4c,0x89,0x74,0x24,0x70,0x4c,0x89,0x7d,0xc8,0x41,0xbe,0x06,0x00,0x00,0x00,0x4c,0x89,0x7d,0xd0,0x4c,0x89,0x7d,
    0xd8,0x4c,0x89,0x7d,0xe0,0x4c,0x89,0x7d,0xe8,0x4c,0x89,0x7d,0xf0,0x48,0x8d,0x75,0xc8,0x0f,0x1f,0x80,0x00,0x00,0x00,0x00,
    0x48,0x8b,0x0e,0x48,0x85,0xc9,0x74,0x09,0x48,0x8b,0x01,0xff,0x50,0x10,0x4c,0x89,0x3e,0x48,0x83,0xc6,0x08,0x49,0xff,0xce,
    0x75,0xe6,0x4c,0x89,0x7d,0x28,0x41,0x8b,0xf7,0x4c,0x8d,0x73,0x20,0x49,0x8b,0x0e,0x48,0x85,0xc9,0x74,0x12,0x4c,0x8b,0x01,
    0x48,0x63,0xc6,0x48,0x8d,0x55,0xc8,0x48,0x8d,0x14,0xc2,0x41,0xff,0x50,0x38,0xff,0xc6,0x49,0x83,0xc6,0x08,0x83,0xfe,0x06,
    0x72,0xdb,0x48,0x8b,0x4b,0x50,0x48,0x85,0xc9,0x74,0x0a,0x48,0x8b,0x01,0x48,0x8d,0x55,0x28,0xff,0x50,0x38,0x48,0x8b,0x45,
    0x28,0x41,0x8b,0xf7,0x4c,0x8d,0xb3,0x28,0x02,0x00,0x00,0x0f,0x1f,0x44,0x00,0x00,0x8b,0x53,0x04,0x8b,0xca,0xc1,0xe9,0x05,
    0x83,0xe1,0x1f,0x3b,0xf1,0x72,0x0e,0xc1,0xea,0x0a,0x83,0xe2,0x1f,0x3b,0xf2,0x0f,0x86,0xbe,0x00,0x00,0x00,0x49,0x8b,0x0e,
    0x48,0x85,0xc9,0x0f,0x84,0xb2,0x00,0x00,0x00,0x4c,0x89,0x7d,0x38,0x48,0x8b,0x01,0x48,0x8d,0x55,0x38,0xff,0x50,0x38,0x48,
    0x8b,0x4d,0x38,0x45,0x32,0xc0,0x41,0x8b,0xd7,0x48,0x8d,0x45,0xc8,0x48,0x3b,0x08,0x74,0x0d,0xff,0xc2,0x48,0x83,0xc0,0x08,
    0x83,0xfa,0x06,0x72,0xf0,0xeb,0x03,0x41,0xb0,0x01,0x48,0x8b,0x45,0x28,0x48,0x3b,0xc8,0x74,0x05,0x45,0x84,0xc0,0x74,0x64,
    0x8b,0xd6,0x4c,0x39,0xbc,0xd3,0x28,0x02,0x00,0x00,0x74,0x58,0x4c,0x89,0xbc,0xd3,0x28,0x02,0x00,0x00,0x8b,0x53,0x04,0x44,
    0x8b,0xce,0xc1,0xea,0x05,0x44,0x8b,0xc6,0x83,0xe2,0x1f,0x3b,0xd6,0x44,0x0f,0x42,0xca,0x41,0xc1,0xe1,0x05,0x44,0x33,0x4b,
    0x04,0x41,0x81,0xe1,0xe0,0x03,0x00,0x00,0x44,0x33,0x4b,0x04,0x41,0x8b,0xd1,0xc1,0xea,0x0a,0x83,0xe2,0x1f,0x3b,0xd6,0x44,
    0x0f,0x47,0xc2,0x41,0xc1,0xe0,0x0a,0x45,0x33,0xc1,0x41,0x81,0xe0,0x00,0x7c,0x00,0x00,0x45,0x33,0xc1,0x41,0x83,0xc8,0x10,
    0x44,0x89,0x43,0x04,0x48,0x85,0xc9,0x74,0x0a,0x48,0x8b,0x01,0xff,0x50,0x10,0x48,0x8b,0x45,0x28,0xff,0xc6,0x49,0x83,0xc6,
    0x08,0x83,0xfe,0x12,0x0f,0x82,0x16,0xff,0xff,0xff,0x48,0x85,0xc0,0x74,0x0d,0x48,0x8b,0x10,0x48,0x8b,0xc8,0xff,0x52,0x10,
    0x4c,0x89,0x7d,0x28,0x48,0x8d,0x75,0xf8,0x41,0xbe,0x05,0x00,0x00,0x00,0x66,0x66,0x0f,0x1f,0x84,0x00,0x00,0x00,0x00,0x00,
    0x48,0x8b,0x4e,0xf8,0x48,0x8d,0x76,0xf8,0x48,0x85,0xc9,0x74,0x09,0x48,0x8b,0x01,0xff,0x50,0x10,0x4c,0x89,0x3e,0x41,0xff,
    0xce,0x79,0xe5,0x4c,0x8b,0x74,0x24,0x70,0x48,0x8b,0xb4,0x24,0xa8,0x00,0x00,0x00
};
static_assert(sizeof(BlockCode) == 0x208, "hazard block size");

struct Site
{
    uintptr_t rva;     // first byte MinHook replaces
    uint8_t prefix;    // bytes of a displaced lea the stub runs before the call (0: a skipped Release)
    uintptr_t resume;  // the instruction after the native call
};
// GetResource of a render-target view (lea rdx,[rdx+rax*8]; call [r8+0x38]), of the depth view
// (lea rdx,[rbp+0x28]; call [rax+0x38]) and of a pixel-shader view (lea rdx,[rbp+0x38]; call
// [rax+0x38]); then the Release of a shader view's, the depth view's and each target's resource.
static constexpr Site Sites[] = {
    {0x16395d7, 4, 0x16395df}, {0x16395f6, 4, 0x16395fd}, {0x1639640, 4, 0x1639647},
    {0x16396e1, 0, 0x16396e7}, {0x16396ff, 0, 0x1639708}, {0x163972d, 0, 0x1639733},
};

// A GetResource site: entered by MinHook's jump with the CALL's stack (RSP 16-aligned) and RCX =
// view; runs the displaced lea that sets RDX = out, calls ResourceOf, resumes after the CALL.
static std::vector<uint8_t> BuildCallStub(uintptr_t stub, const uint8_t* prefix, size_t prefixSize, uintptr_t helper, uintptr_t resume)
{
    std::vector<uint8_t> bytes(prefix, prefix + prefixSize);
    Add(bytes, 0x48, 0xb8); // mov rax, helper
    AddInt64(bytes, helper);
    Add(bytes, 0xff, 0xd0); // call rax
    AddRelativeBranch(bytes, stub, resume, 0xe9);
    return bytes;
}

// A Release site: the vtable load and CALL are skipped.
static std::vector<uint8_t> BuildSkipStub(uintptr_t stub, uintptr_t resume)
{
    std::vector<uint8_t> bytes;
    AddRelativeBranch(bytes, stub, resume, 0xe9);
    return bytes;
}

static bool NearBranch(uintptr_t from, uintptr_t to)
{
    const int64_t distance = int64_t(to) - int64_t(from);
    return distance > -0x7fff0000ll && distance < 0x7fff0000ll;
}

// Stubs for a copy of the block at `block` (the game's, or a test's), written at `allocation`.
static bool WriteStubs(uintptr_t block, uintptr_t allocation, uintptr_t helper, uintptr_t stubs[std::size(Sites)])
{
    std::vector<uint8_t> all;
    for (size_t i = 0; i < std::size(Sites); ++i)
    {
        const Site& site = Sites[i];
        const uintptr_t address = allocation + i * 0x40;
        const uintptr_t at = block + (site.rva - BlockRva), resume = block + (site.resume - BlockRva);
        const auto bytes = site.prefix ? BuildCallStub(address, reinterpret_cast<const uint8_t*>(at), site.prefix, helper, resume)
                                       : BuildSkipStub(address, resume);
        if (bytes.size() > 0x40 || !NearBranch(address, resume)) return false;
        memcpy(reinterpret_cast<void*>(address), bytes.data(), bytes.size());
        stubs[i] = address;
    }
    return true;
}

static void InstallSites()
{
    const uintptr_t block = GameBuild::At(g_gameModuleBase, BlockRva);
    if (!block) return;
    for (const Site& site : Sites)
        if (GameBuild::At(g_gameModuleBase, site.rva) != block + (site.rva - BlockRva)) return;
    uint8_t code[sizeof(BlockCode)]{};
    if (!SafeCopyFrom(block, code, sizeof(code)) || memcmp(code, BlockCode, sizeof(code))) return;
    const uintptr_t allocation = AllocateNear(g_gameModuleBase);
    if (!allocation) return;
    const auto release = [&] { VirtualFree(reinterpret_cast<void*>(allocation), 0, MEM_RELEASE); };
    uintptr_t stubs[std::size(Sites)]{};
    DWORD previous = 0;
    if (!WriteStubs(block, allocation, reinterpret_cast<uintptr_t>(&ResourceOf), stubs) ||
        !VirtualProtect(reinterpret_cast<void*>(allocation), AllocationSize, PAGE_EXECUTE_READ, &previous) ||
        !FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(allocation), AllocationSize))
    {
        release();
        return;
    }
    void* targets[std::size(Sites)]{};
    for (size_t i = 0; i < std::size(Sites); ++i)
    {
        targets[i] = reinterpret_cast<void*>(block + (Sites[i].rva - BlockRva));
        if (MH_CreateHook(targets[i], reinterpret_cast<void*>(stubs[i]), nullptr) != MH_OK || MH_QueueEnableHook(targets[i]) != MH_OK)
        {
            for (size_t j = 0; j <= i; ++j) MH_RemoveHook(targets[j]);
            release();
            return;
        }
    }
    // All six at once: GetResource without a reference and the skipped Release belong together.
    if (MH_ApplyQueued() != MH_OK)
    {
        for (void* target : targets) MH_RemoveHook(target);
        release();
        return;
    }
    installed.fetch_or(uint64_t(1) << ViewResourceBit);
}

static void Install() { InstallSites(); }

// Called every Maintain: once the sites have named the device, hooks view creation and lets
// ResourceOf use its cache. A test build hooks only once bit 20 is on, so a control file that
// starts the game with it off leaves view creation untouched.
static void Maintain()
{
    static bool attempted = false;
    if (attempted || creationHooked.load(std::memory_order_relaxed)) return;
    void* owner = device.load(std::memory_order_acquire);
    if (!owner || !Enabled(ViewResourceBit)) return;
    attempted = true;
    if (HookCreation(owner)) creationHooked.store(true, std::memory_order_release);
}

#ifdef THECREW_CPU_AB
static uint64_t Total(Counter counter)
{
    uint64_t sum = 0;
    const uint32_t used = std::min<uint32_t>(counterBlocksUsed.load(std::memory_order_relaxed), uint32_t(CounterBlocks));
    for (uint32_t i = 0; i < used; ++i) sum += counterBlocks[i].values[counter].load(std::memory_order_relaxed);
    return sum;
}

static void Report(FILE* file)
{
    fprintf(file, "view resource hooked %d epoch %llu hits %llu misses %llu asked %llu\n", creationHooked.load() ? 1 : 0,
        static_cast<unsigned long long>(epoch.load()), static_cast<unsigned long long>(Total(Hits)),
        static_cast<unsigned long long>(Total(Misses)), static_cast<unsigned long long>(Total(Asked)));
}
#endif
}
