#pragma once

// Render records of the render thread's cluster consume, without their dead initialisation.
//
// After the batch-build join, 0x16EAC90 walks every view's batches on the render thread and, for
// each mesh part, allocates a 0xB8-byte render record from the thread's frame allocator (0x165A5B0,
// called at 0x16EAE71) and at once copies the part's 0xB8-byte record template over all of it:
// sixteen-byte moves plus an eight-byte tail when both are aligned, memcpy(record, template, 0xB8)
// otherwise, with nothing read from the record in between. The allocator first fills the record's
// header and zeroes 0x88 bytes through the protector's memset import stub, all of which the copy
// overwrites. That initialisation cost 0.016-0.058 ms of the allocation's 0.023-0.081 ms per frame on
// the render thread (measured, sampled, 2026-11-11: driving, a city spot, the bad night
// city view).
//
// Here that call site gets the record from AllocateRecord, which does the allocator's own bump
// (alignment from +8, cursor +0x20, end +0x28) and leaves the bytes as they are; a refill goes to the
// game's allocator. The record the copy fills is the one the game would have allocated, so the result
// is the same byte for byte. The allocator's other callers fill records field by field and rely on
// its zeroed count, so they stay native. The consume allocates about 8,400 records per frame in a
// heavy city, so each skipped initialisation saves about 22 ns, more than the profile suggested.
// In-game A/B, worst-case city driving (2026-11-11, 300 s from 20 s, 13 pairs,
// measured): mean frame 4.413 to 4.224 ms (-0.190 +/- 0.003 ms, on better in all 13 pairs), p99
// -0.268 ms (13 of 13), p99.9 within noise, 226.6 to 236.4 FPS.
//
// It installs only when the call site with its copy and the allocator match the Ubisoft build byte
// for byte and the CALL reaches the allocator. A test build can switch it with A/B bit 22 (on by
// default).
namespace IntegratedController::RecordInit
{
using namespace CpuAb;

static std::atomic<uint64_t> installed{0};

enum Counter { Skipped, Refills, Native, CounterCount };
struct alignas(64) CounterBlock
{
    std::atomic<uint64_t> values[CounterCount]{};
};
static constexpr size_t CounterBlocks = 16;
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
    if ((calls++ & 63) == 0) active = Enabled(RecordInitBit);
    return active;
}
#else
static void Count(Counter) {}
static constexpr bool Active() { return true; }
#endif

using AllocateFunction = void*(__fastcall*)(uintptr_t allocator, uintptr_t second);
static AllocateFunction allocateNative = nullptr;
static constexpr uintptr_t RecordSize = 0xb8;

// In place of 0x165A5B0 at the consume's call: the same record, uninitialised (the game's allocator
// with the switch off).
static void* __fastcall AllocateRecord(uintptr_t allocator, uintptr_t second)
{
    if (!Active())
    {
        Count(Native);
        return allocateNative(allocator, second);
    }
    const uint64_t alignment = *reinterpret_cast<const uint32_t*>(allocator + 8);
    const uintptr_t cursor = *reinterpret_cast<const uintptr_t*>(allocator + 0x20);
    const uintptr_t record = (cursor - 1 + alignment) & ~(alignment - 1);
    if (record + RecordSize > *reinterpret_cast<const uintptr_t*>(allocator + 0x28))
    {
        Count(Refills);
        return allocateNative(allocator, second); // the game's refill, then its initialisation
    }
    *reinterpret_cast<uintptr_t*>(allocator + 0x20) = record + RecordSize;
    Count(Skipped);
    return reinterpret_cast<void*>(record);
}

// From the allocator argument through the copy's end: 0x16EAE6B (mov rcx,[r14+0x50]; xor edx,edx;
// call 0x165A5B0) to 0x16EAF13, both copy paths included.
static constexpr uintptr_t SiteCodeRva = 0x16eae6b;
static constexpr uint32_t SiteCodeSize = 0xa8;
static constexpr uint64_t SiteCodeHash = 0x2e62789c23c54655ull;
static constexpr uintptr_t CallRva = 0x16eae71;
static constexpr uintptr_t AllocatorRva = 0x165a5b0;
static constexpr uint32_t AllocatorSize = 0xb5;
static constexpr uint64_t AllocatorHash = 0x53d532ccc269b98bull;

static uint64_t Fnv1a(const uint8_t* bytes, size_t size)
{
    uint64_t hash = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < size; ++i) hash = (hash ^ bytes[i]) * 0x100000001b3ull;
    return hash;
}

// Entered by MinHook's jump in place of the five-byte CALL, with the CALL's stack (RSP 16-aligned)
// and arguments: calls the helper, resumes after the CALL with its result in RAX.
static std::vector<uint8_t> BuildStub(uintptr_t stub, uintptr_t helper, uintptr_t resume)
{
    std::vector<uint8_t> bytes;
    Add(bytes, 0x48, 0xb8); // mov rax, helper
    AddInt64(bytes, helper);
    Add(bytes, 0xff, 0xd0); // call rax
    AddRelativeBranch(bytes, stub, resume, 0xe9);
    return bytes;
}

static bool CodeMatches(uintptr_t address, uint32_t size, uint64_t hash)
{
    std::vector<uint8_t> bytes(size);
    return address && SafeCopyFrom(address, bytes.data(), size) && Fnv1a(bytes.data(), size) == hash;
}

static void Install()
{
    const uintptr_t code = GameBuild::At(g_gameModuleBase, SiteCodeRva);
    const uintptr_t allocator = GameBuild::At(g_gameModuleBase, AllocatorRva);
    if (!CodeMatches(code, SiteCodeSize, SiteCodeHash) || !CodeMatches(allocator, AllocatorSize, AllocatorHash)) return;
    // The CALL must reach the allocator in this build too.
    const uintptr_t site = code + (CallRva - SiteCodeRva);
    int32_t displacement = 0;
    if (!SafeCopyFrom(site + 1, &displacement, sizeof(displacement)) || site + 5 + intptr_t(displacement) != allocator) return;
    allocateNative = reinterpret_cast<AllocateFunction>(allocator);
    const uintptr_t stub = AllocateNear(g_gameModuleBase);
    if (!stub) return;
    const auto bytes = BuildStub(stub, reinterpret_cast<uintptr_t>(&AllocateRecord), site + 5);
    const int64_t distance = int64_t(site + 5) - int64_t(stub);
    void* target = reinterpret_cast<void*>(site);
    DWORD previous = 0;
    if (distance > -0x7fff0000ll && distance < 0x7fff0000ll && bytes.size() <= AllocationSize)
    {
        memcpy(reinterpret_cast<void*>(stub), bytes.data(), bytes.size());
        if (VirtualProtect(reinterpret_cast<void*>(stub), AllocationSize, PAGE_EXECUTE_READ, &previous) &&
            FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(stub), AllocationSize) &&
            MH_CreateHook(target, reinterpret_cast<void*>(stub), nullptr) == MH_OK)
        {
            if (MH_EnableHook(target) == MH_OK)
            {
                installed.fetch_or(uint64_t(1) << RecordInitBit);
                return;
            }
            MH_RemoveHook(target);
        }
    }
    VirtualFree(reinterpret_cast<void*>(stub), 0, MEM_RELEASE);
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
    fprintf(file, "record init skipped %llu refills %llu native %llu\n", static_cast<unsigned long long>(Total(Skipped)),
        static_cast<unsigned long long>(Total(Refills)), static_cast<unsigned long long>(Total(Native)));
}
#endif
}
