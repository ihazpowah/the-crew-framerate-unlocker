#pragma once

// The cluster consume's batch build on the idle job pool while the render pool runs a job chain.
//
// The game's job system (0x355F458) has two pools of four workers here: +8 is pool 0
// (CJobSchedulerLow, queue types 3 and up: render work) and +0x10 is pool 1 (CJobSchedulerHigh, types
// up to 2: visibility and main-thread jobs). A pool works through the job sets pushed to it one at a
// time, in order: the next set becomes current only when every item of the current one has been handed
// out, and its workers wait at a set's barriers. At night the street-light update (0x171A890) pushes
// one set to pool 0, grid, vertex, edge and cluster jobs with a barrier after each of the first three,
// just before the cluster consume pushes its batch build (0x16E9D90's CALL at 0x16EA939) to the same
// pool and waits for it. The render thread therefore waited behind the whole street-light chain: 0.731
// ms per frame on the worst-case city route, while pool 1's workers were idle 94-100% (sampled,
// 2026-11-14).
//
// That CALL goes to Submit. While a set with a barrier (a chain like the street lights') is waiting or
// running on pool 0 and pool 1 has no work, the set moves to pool 1 (set+0x68 = 1), otherwise back to
// pool 0; then the game's submit (0x1606C40) pushes it to the pool that field names. The jobs are the
// same, and the game already runs batch-build jobs on pool 1 for some sets. Each pool numbers its
// workers from 0 and a set's per-worker events are made for its pool's worker count, so a set never
// moves to a pool with more workers than it has events. It moves only while it is idle and the pool it
// leaves no longer holds it as its current set, so two pools never work on one set. A set the game made
// for pool 1 is left alone.
//
// Pool 0 is also often busy at that point by day, mostly with 2-item sets (one job, end). Moving the
// batch build whenever pool 0 was busy left the daytime mean unchanged but cost p99 0.158 +/- 0.035 ms
// (on better in 3 of 14 pairs, 315 FPS): pool 1 also runs visibility and main-thread jobs. Hence the
// chain test.
//
// In-game A/B of this version (2026-11-14, 300 s each, from 20 s, measured): at the
// worst-case night city spot mean frame 4.843 to 4.570 ms (-0.273 +/- 0.009 ms, on faster in all 14
// pairs), p99 -0.227 +/- 0.016 ms (14 of 14), p99.9 -0.409 +/- 0.167 ms (11 of 14), 206.5 to 218.8 FPS;
// at a daylight spot (311 FPS) mean -0.003 +/- 0.003 ms and p99 +0.004 +/- 0.004 ms, both noise.
//
// It installs only when the call site, the submit, the job-set constructor and its event setup, the
// next-set function and the push match the Ubisoft build byte for byte and the CALL reaches the
// submit. A test build can switch it with A/B bit 28 (on by default). Released on 2026-11-14.
namespace IntegratedController::JobPools
{
using namespace CpuAb;

static std::atomic<uint64_t> installed{0};

// Job system: +8 pool 0, +0x10 pool 1. Pool: +0x40 current set, +0x48 ring of 16 sets pushed, +0xcc
// ring head, +0xd0 sets queued (the current one counts until a worker moves on), +0xd4 workers.
// Set: +0 item array, +8 items, +0x64 per-worker events, +0x68 pool index, +0x6c active (from its push
// until its last item is handed out). Item: 16 bytes, type 1 job, 3 barrier, 4 end.
static constexpr uintptr_t PoolSlot[2] = {8, 0x10};
static constexpr uintptr_t PoolCurrent = 0x40, PoolRing = 0x48, PoolHead = 0xcc, PoolQueued = 0xd0, PoolWorkers = 0xd4;
static constexpr uint32_t RingSize = 16;
static constexpr uintptr_t SetItems = 0, SetItemCount = 8, SetEvents = 0x64, SetPool = 0x68, SetActive = 0x6c;
static constexpr uint32_t BarrierItem = 3, ItemsRead = 16;

// A pool's work not yet handed out, other than the set being pushed: an active current set and the
// sets queued behind it. `chain` is that work including a set with a barrier.
struct PoolState
{
    uintptr_t current = 0;
    uint32_t workers = 0;
    bool busy = false;
    bool chain = false;
};

struct SetState
{
    uint32_t events = 0;
    uint32_t pool = 0;
    bool active = false;
};

// The pool for the set's push: 1 while pool 0 runs or holds a chain and pool 1 has no work, else 0.
static uint32_t Wanted(const PoolState pools[2], bool on)
{
    return on && pools[0].chain && !pools[1].busy ? 1u : 0u;
}

enum Outcome { High, Low, Plain, LowBusy, Held, Moves, Off, Foreign, Unfit, Unreadable, OutcomeCount };
static std::atomic<uint64_t> outcomes[OutcomeCount]{};
static void Count(Outcome outcome) { outcomes[outcome].fetch_add(1, std::memory_order_relaxed); }

// Whether the set may change from its pool to `to` now (Moves); otherwise it is pushed where it is.
static Outcome MoveCheck(const SetState& set, const PoolState pools[2], uintptr_t address, uint32_t to)
{
    if (to == 1 && set.events < pools[1].workers) return Unfit;
    if (set.active || pools[set.pool & 1].current == address) return Held;
    return Moves;
}

// Sets seen at the site. A slot holds the set's address (sets are 8-byte aligned) with the pool the
// game made it for in bit 0 and the pool it was last pushed to in bit 1. A set whose field no longer
// names that pool was made again by the game at the same address and is learnt again. A full table
// moves nothing new.
static std::atomic<uintptr_t> knownSets[16]{};

static std::atomic<uintptr_t>* Known(uintptr_t set, uint32_t pool)
{
    if (set & 7) return nullptr;
    const uintptr_t learnt = set | pool | uintptr_t(pool) << 1;
    for (std::atomic<uintptr_t>& slot : knownSets)
    {
        uintptr_t seen = slot.load(std::memory_order_relaxed);
        if (!seen && slot.compare_exchange_strong(seen, learnt, std::memory_order_relaxed)) return &slot;
        if ((seen & ~uintptr_t(7)) != set) continue;
        if ((seen >> 1 & 1) != pool) slot.store(learnt, std::memory_order_relaxed);
        return &slot;
    }
    return nullptr;
}

static_assert(SetPool == SetEvents + 4 && SetActive == SetEvents + 8, "one read covers the set's fields");
static bool ReadSet(uintptr_t set, SetState& state)
{
    uint8_t fields[9];
    if (!set || !SafeCopyFrom(set + SetEvents, fields, sizeof(fields))) return false;
    memcpy(&state.events, fields, 4);
    memcpy(&state.pool, fields + 4, 4);
    state.active = fields[8] != 0;
    return state.pool <= 1;
}

// The census of pool 0's waiting or running sets at each push, by item count (16 for 16 and more) and
// by whether a set has a barrier (test builds report it).
static std::atomic<uint64_t> pendingSets[2][ItemsRead + 1]{};

// Whether a pending set has a barrier among its first items; its item count for the census.
static bool HasBarrier(uintptr_t set, uint32_t& items)
{
    uint8_t header[12];
    if (!SafeCopyFrom(set + SetItems, header, sizeof(header))) return false;
    uintptr_t array = 0;
    memcpy(&array, header, sizeof(array));
    memcpy(&items, header + SetItemCount, 4);
    uint32_t types[ItemsRead * 4];
    const uint32_t read = (std::min)(items, ItemsRead);
    if (!array || !read || !SafeCopyFrom(array, types, read * 16)) return false;
    for (uint32_t i = 0; i < read; ++i)
        if (types[i * 4] == BarrierItem) return true;
    return false;
}

static_assert(PoolRing > PoolCurrent && PoolHead > PoolRing && PoolQueued == PoolHead + 4 && PoolWorkers == PoolQueued + 4,
    "one read covers the pool's fields");
static bool ReadPool(uintptr_t jobs, int index, uintptr_t set, PoolState& state)
{
    uintptr_t pool = 0;
    uint8_t fields[PoolWorkers + 4 - PoolCurrent];
    if (!jobs || !SafeCopyFrom(jobs + PoolSlot[index], &pool, sizeof(pool)) || !pool ||
        !SafeCopyFrom(pool + PoolCurrent, fields, sizeof(fields))) return false;
    const auto field = [&](uintptr_t offset, void* value, size_t size) { memcpy(value, fields + (offset - PoolCurrent), size); };
    uint32_t head = 0, queued = 0;
    field(PoolCurrent, &state.current, sizeof(state.current));
    field(PoolHead, &head, 4);
    field(PoolQueued, &queued, 4);
    field(PoolWorkers, &state.workers, 4);
    if (!state.workers || state.workers > 64 || queued > RingSize) return false;
    // The ring from its head: the current set first (once handed out it is no longer work), then the
    // sets queued behind it.
    for (uint32_t i = 0; i < queued; ++i)
    {
        uintptr_t pending = 0;
        field(PoolRing + ((head + i) % RingSize) * 8, &pending, sizeof(pending));
        if (!pending || pending == set) continue;
        if (i == 0 && pending == state.current)
        {
            uint8_t active = 0;
            if (!SafeCopyFrom(pending + SetActive, &active, sizeof(active))) return false;
            if (!active) continue;
        }
        state.busy = true;
        uint32_t items = 0;
        const bool barrier = HasBarrier(pending, items);
        state.chain = state.chain || barrier;
#ifdef THECREW_CPU_AB
        if (index == 0) pendingSets[barrier][(std::min)(items, ItemsRead)].fetch_add(1, std::memory_order_relaxed);
#endif
    }
    return true;
}

// Chooses the set's pool just before the game pushes it.
static void Route(uintptr_t jobs, uintptr_t set)
{
    SetState state;
    PoolState pools[2];
    if (!ReadSet(set, state) || !ReadPool(jobs, 0, set, pools[0]) || !ReadPool(jobs, 1, set, pools[1]))
    {
        Count(Unreadable);
        return;
    }
    std::atomic<uintptr_t>* known = Known(set, state.pool);
    if (!known || (known->load(std::memory_order_relaxed) & 1))
    {
        Count(Foreign);
        return;
    }
    const bool on = Enabled(JobPoolBit);
    const uint32_t to = Wanted(pools, on);
    if (to != state.pool)
    {
        const Outcome check = MoveCheck(state, pools, set, to);
        if (check != Moves) Count(check);
        else if (!SafeCopyTo(set + SetPool, &to, sizeof(to))) Count(Unreadable);
        else
        {
            Count(Moves);
            state.pool = to;
        }
    }
    known->store(set | uintptr_t(state.pool) << 1, std::memory_order_relaxed);
    Count(state.pool == 1 ? High : !on ? Off : pools[0].chain ? LowBusy : pools[0].busy ? Plain : Low);
}

using SubmitFunction = void(__fastcall*)(uintptr_t jobs, uintptr_t set, uintptr_t job, uint32_t count, uint8_t push, uint32_t grab);
static SubmitFunction submitNative = nullptr;
static uintptr_t stub = 0;

// In place of 0x1606C40 at the batch-build CALL: the same submit, after choosing the pool of a set
// that is being pushed.
static void __fastcall Submit(uintptr_t jobs, uintptr_t set, uintptr_t job, uint32_t count, uint8_t push, uint32_t grab)
{
    if (push) Route(jobs, set);
    submitNative(jobs, set, job, count, push, grab);
}

// The batch-build submit: from the set selection to the CALL's end (0x16EA8FE-0x16EA93E: cmp byte
// [rbp+0x198],0; the set from [rdi+0x118] or [rdi+0x110]; count, job, the job system, grab 1, push 1;
// call 0x1606C40).
static constexpr uintptr_t SiteCodeRva = 0x16ea8fe;
static constexpr uint32_t SiteCodeSize = 0x40;
static constexpr uint64_t SiteCodeHash = 0x46e99669fedb05ddull;
static constexpr uintptr_t CallRva = 0x16ea939;
// The job system pointer the site loads into RCX.
static constexpr uintptr_t JobSystemRva = 0x355f458;
struct Code
{
    uintptr_t rva;
    uint32_t size;
    uint64_t hash;
};
// The submit, the job-set constructor and its per-worker events, the next-set function (ring head and
// count), the push (ring tail and count) and its set-up (active flag, barrier and end items).
static constexpr uintptr_t SubmitRva = 0x1606c40;
static constexpr Code Checked[] = {
    {SubmitRva, 0x6f, 0x9e40b1748be26c8aull}, {0x1606490, 0x74, 0xe76d44e98a7e5543ull},
    {0x16065f0, 0x3c, 0x19839cc5d87c73f6ull}, {0x1606ad0, 0x41, 0xbabba188743b7327ull},
    {0x1606f90, 0x80, 0xec64dc4a4b0ec225ull}, {0x1606f00, 0x7d, 0xa8be2c48c32a3fdeull}};

// The step an install stopped at, and MinHook's answer, for the status line.
static const char* installStep = "not attempted";
static int installError = 0;

static void Install()
{
    installStep = "code differs";
    const uintptr_t code = GameBuild::At(g_gameModuleBase, SiteCodeRva);
    if (!RecordInit::CodeMatches(code, SiteCodeSize, SiteCodeHash)) return;
    for (const Code& checked : Checked)
        if (!RecordInit::CodeMatches(GameBuild::At(g_gameModuleBase, checked.rva), checked.size, checked.hash)) return;
    installStep = "call target differs";
    const uintptr_t submit = GameBuild::At(g_gameModuleBase, SubmitRva);
    const uintptr_t site = code + (CallRva - SiteCodeRva);
    int32_t displacement = 0;
    if (!SafeCopyFrom(site + 1, &displacement, sizeof(displacement)) || site + 5 + intptr_t(displacement) != submit) return;
    installStep = "no stub memory";
    const uintptr_t memory = AllocateNear(g_gameModuleBase);
    if (!memory) return;
    submitNative = reinterpret_cast<SubmitFunction>(submit);
    // Entered by MinHook's jump in place of the CALL: calls Submit with the CALL's registers and stack.
    const auto bytes = RecordInit::BuildStub(memory, reinterpret_cast<uintptr_t>(&Submit), site + 5);
    const int64_t distance = int64_t(site + 5) - int64_t(memory);
    void* target = reinterpret_cast<void*>(site);
    DWORD previous = 0;
    installStep = "stub not ready";
    if (distance > -0x7fff0000ll && distance < 0x7fff0000ll && bytes.size() <= AllocationSize)
    {
        memcpy(reinterpret_cast<void*>(memory), bytes.data(), bytes.size());
        if (VirtualProtect(reinterpret_cast<void*>(memory), AllocationSize, PAGE_EXECUTE_READ, &previous) &&
            FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(memory), AllocationSize))
        {
            installStep = "hook failed";
            installError = MH_CreateHook(target, reinterpret_cast<void*>(memory), nullptr);
            if (installError == MH_OK)
            {
                installError = MH_EnableHook(target);
                if (installError == MH_OK)
                {
                    installStep = "installed";
                    stub = memory;
                    installed.fetch_or(uint64_t(1) << JobPoolBit);
                    return;
                }
                MH_RemoveHook(target);
            }
        }
    }
    VirtualFree(reinterpret_cast<void*>(memory), 0, MEM_RELEASE);
}

#ifdef THECREW_CPU_AB
// Pushes since the plugin loaded:
//   high       on pool 1;
//   low        on pool 0 while it had no work;
//   plain      on pool 0 while it had work but no chain;
//   low_busy   on pool 0 while it had a chain (pool 1 busy, or the move held or unfit);
// then the guard's holds, pool changes, pushes with the switch off, the game's own pool-1 sets, sets
// with too few events, unreadable states and both pools' workers. A second line counts pool 0's
// waiting or running sets at the pushes, by item count (16: 16 or more), without and with a barrier.
static void Report(FILE* file)
{
    const auto n = [](Outcome outcome) { return static_cast<unsigned long long>(outcomes[outcome].load(std::memory_order_relaxed)); };
    uint32_t workers[2]{};
    uintptr_t jobs = 0;
    const uintptr_t global = g_gameModuleBase ? GameBuild::At(g_gameModuleBase, JobSystemRva) : 0;
    if (global && SafeCopyFrom(global, &jobs, sizeof(jobs)) && jobs)
        for (int i = 0; i < 2; ++i)
        {
            uintptr_t pool = 0;
            if (SafeCopyFrom(jobs + PoolSlot[i], &pool, sizeof(pool)) && pool) SafeCopyFrom(pool + PoolWorkers, &workers[i], 4);
        }
    fprintf(file, "job pools %s (MinHook %d) high %llu low %llu plain %llu low_busy %llu held %llu moves %llu off %llu foreign %llu unfit %llu unreadable %llu workers %u %u\n",
        installStep, installError, n(High), n(Low), n(Plain), n(LowBusy), n(Held), n(Moves), n(Off), n(Foreign), n(Unfit),
        n(Unreadable), workers[0], workers[1]);
    fprintf(file, "job pools pending");
    for (int barrier = 0; barrier < 2; ++barrier)
    {
        fprintf(file, barrier ? " | chain" : " plain");
        for (uint32_t items = 0; items <= ItemsRead; ++items)
            if (const uint64_t count = pendingSets[barrier][items].load(std::memory_order_relaxed))
                fprintf(file, " %u:%llu", items, static_cast<unsigned long long>(count));
    }
    fprintf(file, "\n");
}
#endif
}
