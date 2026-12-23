#pragma once

// Run per-frame game work less often where its result cannot change that often.
//
// Task gates: the main loop walks task lists and calls each node through the pointer at
// node+0x28 on every rendered frame, whether or not a physics tick happened. A gate replaces
// that pointer and forwards only when the task's interval has passed; the list runner ignores
// the result of a skipped call. Time, not the tick counter, drives these gates, so a task
// keeps running when physics stops in menus and pauses. No game code changes.
//
// Task 0 polls display settings and first checks whether TheCrew.cfg exists, which costs a
// file-system call per frame. An interval of 100 ms still notices the file and any display
// change almost at once. Task 1 services network sockets and reads no per-frame time step
// itself. Its 15 ms interval is deliberately under one 60 FPS frame, so at 60 FPS or below
// it runs every frame as native; a full 16.667 ms would skip frames that arrive slightly early.
//
// Pacing (below): three more items, measured together while driving at 0.31 ms per frame
// saved. The skill-zone task uses the same pointer swap, driven by physics ticks. The network
// player update, the DLC answers and the protection pass hook game code.
//
// Do not add a task that reads a per-frame time step without giving it the elapsed time:
// it would receive only part of the real time and run in slow motion. In-game A/B tests
// found that in 0x2CB180 (menus), 0x459C40 and 0x4C66A0. 0xDC63B0 crashed, and 0x2BCA80,
// 0x449980, 0x449890 and 0x149F9C0 capped rendering at 60 FPS.
//
// PermutationLookup answers the render thread's shader permutation lookup from a remembered
// position, with the same result as the game's search. Measured at a night city view, where the
// render side limits: 0.051 ms per frame saved; while driving at 345 FPS, no change.
//
// The load budget (Budget, below the tick slots) lets a due gated run wait for a lighter frame:
// when the frame is already late at the gate, or ahead of TCU's predicted once-a-second spike.
//
// Left out for now, with their test code in benchmarks/game-cpu-profile/FINDINGS.md:
// CComputeGridJob (0x1719940) at 60 Hz, because what its grid feeds is unknown, and the
// object activation scan (0x44A270) at 15 ms, because it saved only 0.02 ms.
//
// Compiling with THECREW_CPU_AB adds a control file for in-game A/B tests of everything
// here. It is not part of a release build.
namespace IntegratedController::TaskGate
{
using Callback = uintptr_t(__fastcall*)(uintptr_t, uintptr_t, uintptr_t, uintptr_t);

// Completed physics ticks, counting substeps of an outer physics callback still running.
static int64_t PhysicsTick()
{
    int64_t tick = ReadI64(g_callbackData + DataPhysicsTickCounterOffset);
    if (ReadI64(g_callbackData + DataPhysicsActiveOffset) > 0)
    {
        uintptr_t subsystem = 0;
        uint32_t substeps = 0;
        if (SafeRead(g_callbackData + DataPhysicsSubsystemOffset, &subsystem) && subsystem &&
            SafeRead(subsystem + 0x5e9a8, &substeps))
            tick += substeps;
    }
    return tick;
}

// Gated work stays off a physics tick's own iteration and off each other's. That iteration
// already carries the physics step (0x455C80, about 0.33 ms); gated runs stacked on it made those
// frames 71-84% of the slowest 1% while driving. Each gate has a slot, the first iteration after
// a tick in which its runs may happen: the skill task and the countdown slot 1, the UI task slot
// 2, so the UI task (0.42 ms per run) no longer meets the skill task (0.41 ms). In-game A/B while
// driving (2026-11-10, measured): slot 1 against no spread, p99 -0.205 ms (14 of 14 pairs); the
// UI task in slot 2, another -0.079 ms (10 of 14). A third slot for the countdown and the 15 ms
// network task stacked them there and lost.
//
// InSlot runs once per main-loop iteration with the current tick. A slot past the first keeps one
// iteration in hand against the previous tick period, so a period one iteration shorter still
// reaches it. At or below the tick rate every iteration brings a tick and nothing waits.
struct TickSpread
{
    int64_t lastTick = INT64_MIN;
    int position = 0; // iterations since the last new tick; 0 is the tick's own iteration
    int period = 1;   // iterations the previous tick period had
};

static void Advance(TickSpread& spread, int64_t tick)
{
    if (tick != spread.lastTick)
    {
        spread.lastTick = tick;
        spread.period = spread.position + 1;
        spread.position = 0;
    }
    else if (spread.position < 1 << 20)
        ++spread.position;
}

static int UsableSlot(const TickSpread& spread, int slot)
{
    if (slot <= 0 || spread.period <= 1) return 0;
    if (slot == 1) return 1;
    const int last = spread.period - 2 > 1 ? spread.period - 2 : 1;
    return slot < last ? slot : last;
}

static bool InSlot(TickSpread& spread, int64_t tick, int slot)
{
    Advance(spread, tick);
    return spread.position >= UsableSlot(spread, slot);
}

// Load budget. The slots place gated runs by the tick alone, but the slowest frames also stack
// gated runs on other occasional main-thread work. A frame's main-thread work runs from one render
// handoff (the game's render callback, inside the physics chain of task 0x2BCA80 in list +0x208) to
// the next. The skill task, the countdown, the UI task and the 15 ms network task run just after a
// handoff; the input task runs just before the next one, after list +0x1F0, which holds TCU's
// once-a-second task. A due run waits:
// - one iteration when the time since the handoff is already 0.5 ms over this gate's usual time,
//   once per due run;
// - while the current window is expected to end within 3 ms of a predicted heavy one, at most
//   10 ms, so it lands just after it. A window 0.7 ms over the usual one that repeats 990-1010 ms
//   later (TCU's task runs every 1000.15 ms) sets the rhythm; four predictions in a row that are
//   not heavy drop it.
// Nothing waits when the usual window is over 12 ms (about 80 FPS or below), more than 50 ms into a
// window (menus, loading), on input-driven or paused UI frames or with a skill zone attached. A
// skill run waits only while the next iteration still belongs to its tick period. A waiting run
// later runs with the steps summed meanwhile, so the work moves rather than disappears.
//
// In-game A/B while driving (2026-11-13, 300 s, measured from 20 s on): mean frame unchanged
// (-0.005 ms), 0.1% low 247.2 to 271.0 FPS, 1% low 310.6 to 320.9 FPS, pooled p99.9 3.555 to
// 3.293 ms; per-window pairs leaned the same way without being consistent (6-9 of 13).
namespace Budget
{
// Limits in microseconds; Us converts them to QPC ticks.
static constexpr int64_t LongWindowUs = 50000;  // longer windows (menus, loading) are not timed
static constexpr int64_t SlowWindowUs = 12000;  // with a usual window over this, nothing waits
static constexpr int64_t HeavyUs = 700;         // a window this much over the usual one is heavy
static constexpr int64_t LateUs = 500;          // a gate called this much later than usual waits once
static constexpr int64_t NearUs = 3000;         // how close to a predicted heavy window counts
static constexpr int64_t MaxWaitUs = 10000;     // the longest wait
static constexpr int64_t PeriodMinUs = 990000, PeriodMaxUs = 1010000;
static constexpr int MaxMisses = 3;

static int64_t perMs = 0; // QPC ticks per millisecond, set by Maintain; 0 lets every run go ahead

struct Window
{
    int64_t seen = 0;       // the latest handoff taken in
    int64_t typical = 0;    // streaming median of handoff-to-handoff time
    int64_t heavy[16] = {}; // handoffs that ended heavy windows
    unsigned next = 0;
    int64_t period = 0;     // repeat interval of a heavy window, 0 while none is known
    int64_t predicted = 0;  // the expected handoff ending the next one
    int misses = 0;
};

struct Waiter
{
    int64_t typical = 0;   // streaming median of the time since the handoff when the gate is called
    int64_t heldSince = 0; // when the current due run first waited, 0 when it has not
    bool waited = false;   // the current due run has already waited once for a late call
};

static Window window;

// Counted for a test build's status file only.
enum Event { Windows, Reactive, Periodic, Forced, Found, Confirmed, Missed, EventCount };
#ifdef THECREW_CPU_AB
static std::atomic<uint64_t> events[EventCount]{};
static std::atomic<int64_t> reportPeriod{0}, reportWindow{0};
static void Count(Event event) { events[event].fetch_add(1, std::memory_order_relaxed); }
#else
static void Count(Event) {}
#endif

static int64_t Us(int64_t us) { return perMs * us / 1000; }

// Whether a time `since` the latest handoff can be judged at all.
static bool Timed(const Window& w, int64_t since)
{
    return perMs && w.seen && since >= 0 && since <= Us(LongWindowUs);
}

// Moves a median estimate 5 us toward each value, so single spikes barely move it.
static void Track(int64_t& median, int64_t value)
{
    const int64_t step = Us(5) > 0 ? Us(5) : 1;
    if (!median) median = value;
    else if (value > median) median += step;
    else if (value < median) median -= step;
}

// Takes in a handoff: the window it ends, whether that window was heavy, and the rhythm.
static void Sync(Window& w, int64_t handoff)
{
    if (!perMs || !handoff || handoff == w.seen) return;
    const int64_t previous = w.seen;
    w.seen = handoff;
    const int64_t length = handoff - previous;
    if (!previous || length <= 0 || length > Us(LongWindowUs)) return;
    Count(Windows);
    const bool heavy = w.typical && length > w.typical + Us(HeavyUs);
    Track(w.typical, length);
    if (w.predicted && handoff > w.predicted + Us(NearUs))
    {
        Count(Missed);
        w.predicted += w.period;
        if (++w.misses > MaxMisses) w.period = w.predicted = 0, w.misses = 0;
    }
    if (heavy)
    {
        if (w.predicted && handoff >= w.predicted - Us(NearUs))
        {
            Count(Confirmed);
            w.predicted = handoff + w.period;
            w.misses = 0;
        }
        else if (!w.period)
        {
            for (const int64_t earlier : w.heavy)
            {
                const int64_t gap = handoff - earlier;
                if (!earlier || gap < Us(PeriodMinUs) || gap > Us(PeriodMaxUs)) continue;
                Count(Found);
                w.period = gap;
                w.predicted = handoff + gap;
                w.misses = 0;
                break;
            }
        }
        w.heavy[w.next++ % std::size(w.heavy)] = handoff;
    }
#ifdef THECREW_CPU_AB
    reportWindow.store(w.typical, std::memory_order_relaxed);
    reportPeriod.store(w.period, std::memory_order_relaxed);
#endif
}

// Every call of a gate, due or not, so the usual position covers every iteration.
static void Observe(Waiter& gate, const Window& w, int64_t now)
{
    if (Timed(w, now - w.seen)) Track(gate.typical, now - w.seen);
}

static bool GoAhead(Waiter& gate)
{
    gate.heldSince = 0;
    gate.waited = false;
    return false;
}

// Whether a due run waits one more iteration. Going ahead clears the waiting state.
static bool Hold(Waiter& gate, const Window& w, int64_t now)
{
    const int64_t since = now - w.seen;
    if (!Timed(w, since) || !w.typical || w.typical > Us(SlowWindowUs)) return GoAhead(gate);
    if (gate.heldSince && now - gate.heldSince >= Us(MaxWaitUs))
    {
        Count(Forced);
        return GoAhead(gate);
    }
    const bool late = !gate.waited && gate.typical && since > gate.typical + Us(LateUs);
    const int64_t end = w.seen + w.typical; // when this window is expected to end
    const bool nearHeavy = w.predicted && end >= w.predicted - Us(NearUs) && end <= w.predicted + Us(NearUs);
    if (!late && !nearHeavy) return GoAhead(gate);
    if (late) gate.waited = true;
    Count(late ? Reactive : Periodic);
    if (!gate.heldSince) gate.heldSince = now;
    return true;
}

// Called on every call of a gate: takes in the latest handoff and this gate's position, then says
// whether a due run waits.
static bool Holds(Waiter& gate, int64_t now, bool due)
{
    Sync(window, g_renderHandoffQpc.load(std::memory_order_relaxed));
    Observe(gate, window, now);
    if (!due) return false;
    return CpuAb::Enabled(CpuAb::BudgetBit, now) ? Hold(gate, window, now) : GoAhead(gate);
}
}

struct Task
{
    uintptr_t listOffset;
    uintptr_t callbackRva;
    uint32_t intervalUs;
    Callback original;
    uintptr_t node;
    int64_t intervalTicks;
    int64_t nextRun;
    Budget::Waiter waiter{};
};

static Task tasks[] = {
    {0x1f0, 0x3c4e80, 100000},
    {0x340, 0x4164c0, 15000},
};
static constexpr size_t TaskCount = std::size(tasks);

// A/B switches and their bits live in runtime/CpuAb.h.
using namespace CpuAb;

// Keeps the average rate at high frame rates instead of rounding each wait up to a frame.
static bool ShouldRun(Task& task, int64_t now)
{
    if (now < task.nextRun) return false;
    task.nextRun += task.intervalTicks;
    if (task.nextRun <= now) task.nextRun = now + task.intervalTicks;
    return true;
}

template <size_t Index>
static uintptr_t __fastcall Gate(uintptr_t first, uintptr_t second, uintptr_t third, uintptr_t fourth)
{
    Task& task = tasks[Index];
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    if (!Enabled(int(Index), now.QuadPart)) return task.original(first, second, third, fourth);
    // Only the network task (1) may wait for a lighter frame; the display poll is cheap.
    if constexpr (Index == 1)
        if (Budget::Holds(task.waiter, now.QuadPart, now.QuadPart >= task.nextRun)) return 0;
    return ShouldRun(task, now.QuadPart) ? task.original(first, second, third, fourth) : 0;
}

template <size_t... Indices>
static constexpr std::array<Callback, sizeof...(Indices)> MakeGates(std::index_sequence<Indices...>)
{
    return {&Gate<Indices>...};
}
static const std::array<Callback, TaskCount> gates = MakeGates(std::make_index_sequence<TaskCount>{});

static uintptr_t GateAddress(size_t index)
{
    return reinterpret_cast<uintptr_t>(gates[index]);
}

// Separated from game validation so regressions can gate a fixture node.
static bool InstallAt(size_t index, uintptr_t node, uintptr_t expected)
{
    if (index >= TaskCount || !node || !expected) return false;
    Task& task = tasks[index];
    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    task.intervalTicks = int64_t(task.intervalUs) * frequency.QuadPart / 1000000;
    task.nextRun = 0;
    task.original = reinterpret_cast<Callback>(expected);
    if (!ReplaceCallback(node + 0x28, expected, GateAddress(index))) return false;
    task.node = node;
    return true;
}

static bool IsAttached(size_t index)
{
    uintptr_t callback = 0;
    return tasks[index].node && SafeRead(tasks[index].node + 0x28, &callback) && callback == GateAddress(index);
}

namespace Pacing
{
static int64_t qpcPerMs = 0;
static std::atomic<uint64_t> installed{0};

static int64_t Now()
{
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return now.QuadPart;
}

static bool DueEvery(int64_t& next, int64_t now, int64_t interval)
{
    if (now < next) return false;
    next = now + interval;
    return true;
}

// Skill zones: 0x4BE0C0 (list +0x2F8) costs 0.40 ms per frame while playing, almost all in
// protected code, and its sibling 0x4BDB30 checks for an attached CITEntitySkillZone. Rendered
// frames are blends of the last two physics ticks, so with no new tick there is no new
// position to test. It runs after the physics callback, so it can tell. Once per new tick it
// runs in TickSpread slot 1, one iteration after the tick, still with that tick's positions. Whenever
// a zone is attached it runs every frame, so a skill being scored cannot lose time if the
// protected code reads a time step. The 100 ms fallback covers menus and pauses, where physics
// stops.
struct SkillCadence
{
    int64_t tick = INT64_MIN;
    int64_t lastRun = 0;
    TickSpread spread;
};

// Whether the skill task is due this iteration. It advances the spread, so it is called once per
// iteration; SkillRan records a run that went ahead.
static bool SkillDue(SkillCadence& cadence, bool zoneAttached, int64_t tick, int64_t now, int64_t fallback, bool spread)
{
    const bool away = InSlot(cadence.spread, tick, spread ? 1 : 0);
    return zoneAttached || now - cadence.lastRun >= fallback || (tick != cadence.tick && away);
}

static void SkillRan(SkillCadence& cadence, int64_t tick, int64_t now)
{
    cadence.tick = tick;
    cadence.lastRun = now;
}

// A skill run may wait for a lighter frame (Budget) only while the next iteration still belongs to
// this tick period, keeping one iteration in hand as the slots do, so no tick goes untested.
static bool SkillMayWait(const TickSpread& spread)
{
    return spread.period >= 3 && spread.position + 2 < spread.period;
}

static constexpr uintptr_t SkillListOffset = 0x2f8;
static constexpr uintptr_t SkillCallbackRva = 0x4be0c0;
static constexpr uint8_t SkillCode[] = {0x40,0x53,0x48,0x83,0xec,0x20,0x80,0xb9,0x98,0x02,0x00,0x00,0x00,0x48,0x8b,0xd9};
static Callback skillOriginal = nullptr;
static uintptr_t skillNode = 0;
static SkillCadence skillCadence;
static Budget::Waiter skillWaiter;

static uintptr_t __fastcall SkillZoneGate(uintptr_t owner, uintptr_t second, uintptr_t third, uintptr_t fourth)
{
    const int64_t now = Now();
    if (!Enabled(SkillZoneBit, now)) return skillOriginal(owner, second, third, fourth);
    uintptr_t zone = 0;
    const bool attached = !SafeRead(owner + 0x2c0, &zone) || zone;
    const int64_t tick = PhysicsTick();
    const bool due = SkillDue(skillCadence, attached, tick, now, 100 * qpcPerMs, Enabled(TickSpreadBit, now));
    if (Budget::Holds(skillWaiter, now, due && !attached && SkillMayWait(skillCadence.spread)) || !due) return 0;
    SkillRan(skillCadence, tick, now);
    return skillOriginal(owner, second, third, fourth);
}

static void MaintainSkillGate()
{
    uintptr_t callback = 0;
    if (skillNode && SafeRead(skillNode + 0x28, &callback) && callback == reinterpret_cast<uintptr_t>(&SkillZoneGate)) return;
    skillNode = 0;
    const uintptr_t expected = GameBuild::At(g_gameModuleBase, SkillCallbackRva);
    uint8_t code[sizeof(SkillCode)]{};
    if (!expected || !SafeCopyFrom(expected, code, sizeof(code)) ||
        !GameBuild::Matches(SkillCallbackRva, code, SkillCode, sizeof(code))) return;
    Stage stage = {SkillListOffset, SkillCallbackRva, 0};
    if (!TryFindStageNode(g_gameModuleBase, g_manager, &stage, 0)) return;
    skillOriginal = reinterpret_cast<Callback>(expected);
    if (ReplaceCallback(stage.node + 0x28, expected, reinterpret_cast<uintptr_t>(&SkillZoneGate)))
    {
        skillNode = stage.node;
        installed.fetch_or(uint64_t(1) << SkillZoneBit);
    }
}

// Network player: CITEntityComponentNetworkHumanPlayer's batch update (0x893DB0 -> 0x8B12B0)
// polls the player's PvP league records through a protected accessor and copies changes into
// replicated state. It ignores the time step and feeds no positions, so it runs at most every
// 33 ms, the game's own rate in its native 30 FPS mode.
using BatchFunction = uintptr_t(__fastcall*)(uintptr_t, uintptr_t, uintptr_t, float);
static constexpr uintptr_t NetworkBatchRva = 0x893db0;
static constexpr uint8_t NetworkBatchCode[] = {0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x30,0x49,0x8d,0x78,0xff};
static BatchFunction networkOriginal = nullptr;
static int64_t networkNext = 0;

static uintptr_t __fastcall NetworkPlayerDetour(uintptr_t self, uintptr_t objects, uintptr_t count, float dt)
{
    const int64_t now = Now();
    if (!Enabled(NetworkPlayerBit, now) || DueEvery(networkNext, now, 33 * qpcPerMs))
        return networkOriginal(self, objects, count, dt);
    return 0;
}

// DLC answers: the add-on ownership check (protected 0xF79B0) and the Wild Run state check
// (protected 0xF7530) run in the protector's VM, and the game asks them every frame: add-on
// ownership at 0x2CB484 (HUD), 0x76075B and 0x4E5DA2, Wild Run at 0xF8177. 0x4E5DA2 is in the map
// and minimap icon code (0x4E5D70, under 0x4CC800), which asks once per icon unless manager+0x1AE3
// is set; it asks the same question of the same manager, so it shares the add-on answer.
//
// Each check runs once per owner (the manager, so once a session), and its return value is
// returned unchanged from then on; a new owner asks again. Nothing is answered without the real
// check, but an answer that changes later in a session, or a first answer given before the game
// knows the account's entitlements, holds until the game restarts.
//
// Measured in game: the open world map went from 181 to 387 FPS, p99.9 7.02 to 3.82 ms, with no
// change while driving (2026-11-10, then refreshed every 500 ms). Never refreshing measured the
// same as that 500 ms refresh at a parked city view (2026-11-11, 30 pairs).
using AnswerFunction = uintptr_t(__fastcall*)(uintptr_t);
static constexpr uintptr_t AddOnCheckRva = 0xf79b0;
static constexpr uintptr_t WildRunCheckRva = 0xf7530;

struct CachedAnswer
{
    AnswerFunction native;
    uintptr_t owner;
    uintptr_t value;
    bool known;
};
static CachedAnswer addOn = {};
static CachedAnswer wildRun = {};

static uintptr_t Answer(CachedAnswer& cached, uintptr_t owner)
{
    if (!cached.known || owner != cached.owner)
    {
        cached.value = cached.native(owner);
        cached.owner = owner;
        cached.known = true;
    }
    return cached.value;
}

static uintptr_t __fastcall CachedAddOn(uintptr_t owner) { return Answer(addOn, owner); }
static uintptr_t __fastcall CachedWildRun(uintptr_t owner) { return Answer(wildRun, owner); }

// Entered by a jump in place of a five-byte CALL: calls the helper with the call site's own
// stack and arguments, then resumes after the CALL.
static std::vector<uint8_t> BuildCallSiteStub(uintptr_t stub, uintptr_t helper, uintptr_t resume)
{
    std::vector<uint8_t> bytes;
    Add(bytes, 0x48, 0xb8);
    AddInt64(bytes, helper);
    Add(bytes, 0xff, 0xd0);
    AddRelativeBranch(bytes, stub, resume, 0xe9);
    return bytes;
}

// A redirected CALL: the bytes checked from guardRva, the CALL inside them, the protected check
// it must reach and the helper that answers in its place.
struct CallSite
{
    uintptr_t guardRva;
    const uint8_t* code;
    size_t size;
    uintptr_t callRva;
    uintptr_t checkRva;
    AnswerFunction helper;
};
static constexpr uint8_t AddOnHudCode[] = {0x48,0x8b,0x0d,0xbc,0xd5,0x9c,0x02,0xe8,0x27,0xc5,0xe2,0xff,0x84,0xc0,0x0f,0x94,0xc0};
static constexpr uint8_t AddOnTreeCode[] = {0x48,0x8b,0x0d,0xe5,0x82,0x53,0x02,0xe8,0x50,0x72,0x99,0xff,0x84,0xc0};
// From the manager flag test through the call: 0x4E5D87 to 0x4E5DA7.
static constexpr uint8_t IconAddOnCode[] = {0x80,0xb9,0xe3,0x1a,0x00,0x00,0x00,0x74,0x0d,0xb0,0x01,0x48,0x8b,0x5c,0x24,0x38,
                                            0x48,0x83,0xc4,0x20,0x5f,0xc3,0x48,0x89,0x74,0x24,0x30,0xe8,0x09,0x1c,0xc1,0xff};
static constexpr uint8_t WildRunCode[] = {0x48,0x8b,0xcb,0x48,0x89,0x74,0x24,0x48,0x40,0x32,0xff,0x4c,0x89,0x74,0x24,0x50,0xe8,0xb4,0xf3,0xff,0xff};

static constexpr CallSite AnswerSites[] = {
    {0x2cb47d, AddOnHudCode, sizeof(AddOnHudCode), 0x2cb484, AddOnCheckRva, &CachedAddOn},
    {0x760754, AddOnTreeCode, sizeof(AddOnTreeCode), 0x76075b, AddOnCheckRva, &CachedAddOn},
    {0xf8167, WildRunCode, sizeof(WildRunCode), 0xf8177, WildRunCheckRva, &CachedWildRun},
    {0x4e5d87, IconAddOnCode, sizeof(IconAddOnCode), 0x4e5da2, AddOnCheckRva, &CachedAddOn},
};
static constexpr uintptr_t AnswerStubStride = 0x40;
static_assert(std::size(AnswerSites) * AnswerStubStride <= AllocationSize, "the stubs share one allocation");

// True when the site's bytes match this build and the CALL inside them reaches its check.
static bool SiteMatches(const CallSite& site)
{
    uint8_t code[32]{};
    const uintptr_t guard = GameBuild::At(g_gameModuleBase, site.guardRva);
    const uintptr_t call = GameBuild::At(g_gameModuleBase, site.callRva);
    const uintptr_t check = GameBuild::At(g_gameModuleBase, site.checkRva);
    if (!guard || !call || !check || site.size > sizeof(code) || call < guard || call - guard + 5 > site.size ||
        !SafeCopyFrom(guard, code, site.size) || !GameBuild::Matches(site.guardRva, code, site.code, site.size))
        return false;
    const uint8_t* instruction = code + (call - guard);
    int32_t displacement = 0;
    memcpy(&displacement, instruction + 1, sizeof(displacement));
    return instruction[0] == 0xe8 && call + 5 + intptr_t(displacement) == check;
}

static void InstallAnswerCache()
{
    // All four or none, so one question never mixes cached and native answers.
    for (const CallSite& site : AnswerSites)
        if (!SiteMatches(site)) return;
    addOn.native = reinterpret_cast<AnswerFunction>(GameBuild::At(g_gameModuleBase, AddOnCheckRva));
    wildRun.native = reinterpret_cast<AnswerFunction>(GameBuild::At(g_gameModuleBase, WildRunCheckRva));
    const uintptr_t allocation = AllocateNear(g_gameModuleBase);
    if (!allocation) return;
    for (size_t i = 0; i < std::size(AnswerSites); ++i)
    {
        const uintptr_t stub = allocation + i * AnswerStubStride;
        const auto bytes = BuildCallSiteStub(stub, reinterpret_cast<uintptr_t>(AnswerSites[i].helper),
                                             GameBuild::At(g_gameModuleBase, AnswerSites[i].callRva) + 5);
        memcpy(reinterpret_cast<void*>(stub), bytes.data(), bytes.size());
    }
    DWORD previous = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(allocation), AllocationSize, PAGE_EXECUTE_READ, &previous) ||
        !FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(allocation), AllocationSize))
    {
        VirtualFree(reinterpret_cast<void*>(allocation), 0, MEM_RELEASE);
        return;
    }
    void* targets[std::size(AnswerSites)]{};
    for (size_t i = 0; i < std::size(AnswerSites); ++i)
    {
        targets[i] = reinterpret_cast<void*>(GameBuild::At(g_gameModuleBase, AnswerSites[i].callRva));
        const MH_STATUS created = MH_CreateHook(targets[i], reinterpret_cast<void*>(allocation + i * AnswerStubStride), nullptr);
        if (created != MH_OK || MH_QueueEnableHook(targets[i]) != MH_OK)
        {
            // Only the hooks made here: a site someone else already hooked keeps its hook.
            const size_t made = created == MH_OK ? i + 1 : i;
            for (size_t j = 0; j < made; ++j) MH_RemoveHook(targets[j]);
            VirtualFree(reinterpret_cast<void*>(allocation), 0, MEM_RELEASE);
            return;
        }
    }
    if (MH_ApplyQueued() == MH_OK) installed.fetch_or(uint64_t(1) << AnswerBit);
}

// Protection pass: protected 0xBC9A0, called once per main-loop iteration at 0xF7E99 in the
// manager's update 0xF7DA0 with RCX = manager+0x1F08. It costs 1.0-1.08 ms on the main thread in
// every capture, whatever the scene (measured, sampled), about a third of a driving frame. It is
// the virtualized part of a protection block that also re-registers an exception handler and
// moves a 64 KB block between seven slots; what it checks is unknown (FINDINGS.md, "0xBC9A0
// dissected"). Its result is unused. The five-byte CALL is skipped: MinHook's jump in its place
// goes straight to the next instruction, so the pass never runs, at any frame rate and while
// physics stops. The volatile registers keep their values instead of the call's, which the
// caller cannot rely on. Until 2026-11-11 it ran once per physics tick (in-game A/B against every
// frame while driving, measured: mean frame 2.848 to 2.490 ms); never running it has not been
// A/B-measured against that.
//
// From the table load through the flag test after the call: 0xF7E8F to 0xF7EA5.
static constexpr uintptr_t ProtectionGuardRva = 0xf7e8f;
static constexpr uintptr_t ProtectionCallRva = 0xf7e99;
static constexpr uintptr_t ProtectionPassRva = 0xbc9a0;
static constexpr uint8_t ProtectionCode[] = {0x48,0x8d,0xbb,0x08,0x1f,0x00,0x00,0x48,0x8b,0xcf,0xe8,0x02,0x4b,0xfc,0xff,
                                             0x80,0xbb,0xd0,0x1a,0x00,0x00,0x00};

static void InstallProtectionSkip()
{
    const uintptr_t guard = GameBuild::At(g_gameModuleBase, ProtectionGuardRva);
    const uintptr_t call = GameBuild::At(g_gameModuleBase, ProtectionCallRva);
    const uintptr_t target = GameBuild::At(g_gameModuleBase, ProtectionPassRva);
    uint8_t code[sizeof(ProtectionCode)]{};
    if (!guard || !target || call != guard + 10 || !SafeCopyFrom(guard, code, sizeof(code)) ||
        !GameBuild::Matches(ProtectionGuardRva, code, ProtectionCode, sizeof(code))) return;
    // Only the CALL that reaches the protected function in this build.
    int32_t displacement = 0;
    memcpy(&displacement, code + 11, sizeof(displacement));
    if (call + 5 + intptr_t(displacement) != target) return;
    void* site = reinterpret_cast<void*>(call);
    if (MH_CreateHook(site, reinterpret_cast<void*>(call + 5), nullptr) != MH_OK) return;
    if (MH_EnableHook(site) != MH_OK)
    {
        MH_RemoveHook(site);
        return;
    }
    installed.fetch_or(uint64_t(1) << ProtectionSkipBit);
}

template <typename Function>
static bool HookFunction(uintptr_t rva, const uint8_t* expected, size_t size, void* detour, Function* original)
{
    uint8_t code[32]{};
    const uintptr_t target = GameBuild::At(g_gameModuleBase, rva);
    if (!target || size > sizeof(code) || !SafeCopyFrom(target, code, size) ||
        !GameBuild::Matches(rva, code, expected, size)) return false;
    void* trampoline = nullptr;
    if (MH_CreateHook(reinterpret_cast<void*>(target), detour, &trampoline) != MH_OK) return false;
    *original = reinterpret_cast<Function>(trampoline);
    if (MH_EnableHook(reinterpret_cast<void*>(target)) == MH_OK) return true;
    MH_RemoveHook(reinterpret_cast<void*>(target));
    *original = nullptr;
    return false;
}

// Time-step tasks: these read the game's per-frame time step, so a plain skip made them run
// slow. Here each runs at most every 15 ms and sees the time that passed since its last run:
// a gate adds up the clock's real step every frame, and a hook on the clock's getter returns
// that sum, but only for this clock, on the calling thread and only while the gated task runs.
// Every other reader gets the real step. The tasks read the clock at manager table index byte
// 0, sub-object +0x90, vtable slot 2: 0x7203B0, movss xmm0,[rcx+0x14]. That getter is shared
// by unrelated objects, hence the owner check. Measured while driving:
// - 0x459C40 (list +0x268) reads the step once and hands it to a dozen update functions, and
//   0x4C66A0 (list +0x2F8) counts an obfuscated timer down by the step: 0.11 ms per frame.
// - 0x2CB180 (list +0x340) is the Scaleform UI: it feeds input to every UI movie, then advances
//   and captures them and runs the HUD lists and job: 0.165 ms per frame. Menu movies read a
//   second clock, +0x70 of the same entry, which keeps running while the game clock is paused,
//   so both are summed. Input lasts one frame, so the task also runs on every frame that
//   carries input (see UiInput) and whenever the game clock is stopped.
// - 0x343670 (list +0x268, beside 0x459C40) is the store service SvcMarketplace's update, a jump
//   into protected code: 0.031-0.037 ms per frame in every capture, with or without a tick, its
//   result unused. Whether it reads the step cannot be seen, so it gets the summed step in case it
//   asks this getter. It feeds no positions; it runs on slot 1 and as native while a menu, a pause
//   or the map may be showing (shared/MenuActivity.h), so store screens keep their own rate.
namespace Elapsed
{
static constexpr uintptr_t StepGetterRva = 0x7203b0;
static constexpr uint8_t StepGetterCode[] = {0xf3,0x0f,0x10,0x41,0x14,0xc3};
using StepFunction = float(__fastcall*)(uintptr_t);
static StepFunction stepOriginal = nullptr;
// Sub-objects of the clock entry. The game clock stops in pauses; the menu clock keeps running.
static constexpr uintptr_t GameClockOffset = 0x90;
static constexpr uintptr_t MenuClockOffset = 0x70;
static thread_local uintptr_t t_gameOwner = 0;
static thread_local float t_gameValue = 0;
static thread_local uintptr_t t_menuOwner = 0;
static thread_local float t_menuValue = 0;

static float __fastcall StepDetour(uintptr_t self)
{
    if (self)
    {
        if (self == t_gameOwner) return t_gameValue;
        if (self == t_menuOwner) return t_menuValue;
    }
    return stepOriginal(self);
}

static uintptr_t ClockOwner()
{
    uintptr_t indices = 0, table = 0, entry = 0;
    uint8_t index = 0;
    if (!g_manager || !SafeRead(g_manager + 0x1f18, &indices) || !indices || !SafeRead(indices, &index) ||
        !SafeRead(g_manager + 0x1f08, &table) || !table || !SafeRead(table + uintptr_t(index) * 8, &entry) || !entry)
        return 0;
    return entry + GameClockOffset;
}

static uintptr_t MenuClock(uintptr_t gameClock)
{
    return gameClock ? gameClock - GameClockOffset + MenuClockOffset : 0;
}

static bool UsesStepGetter(uintptr_t clock)
{
    uintptr_t table = 0, slot = 0;
    return clock && SafeRead(clock, &table) && table && SafeRead(table + 0x10, &slot) &&
        slot == GameBuild::At(g_gameModuleBase, StepGetterRva);
}

// Tells whether a frame the UI gate would skip must run, by reading the game's input state.
// Reads only, exception-contained; anything unreadable or out of range runs the task as native.
// Input states set +0x00 (and +0x40) for one frame on a press and on a release, and hold +0x34
// while down. A frame runs as native when:
// - a movie would get an event from the task's input pass. These copy the native checks:
//   bound actions (0x775000: a press binding on +0x00 with +0x34 clear, a release binding on
//   +0x40 with +0x34 set, the action, its context and its state enabled as in 0xBA270), held
//   stick groups (0x774A40), mouse states for a movie with a cursor (0x775490: a static table
//   of three buttons, movement and wheel) and text entry (0x7752B0). Movies qualify as in
//   0x76B280 and 0x76BBC0. Native refinements left out, such as the mouse-capture movie, can
//   only add native frames.
// - any input state sets +0x00. Game code in the task reads states directly, for tab switching,
//   opening the pause menu and some confirms. The states hang off the input root, manager table
//   index byte 1, +0x68 (0x2C833A): maps at +0x50 (0x14BB410), states at map +0x48 (0x14B9F80).
//   While driving, 5% of frames had one.
// - the world map is open. Its cursor task (0x5660F0, outside this task) works out the cursor's
//   movement every frame, and only this task applies it. Open is the map task's own test (+0xAF1
//   and +0x588 set, +0xAF0 clear), on the map the cursor hook saw within the last second.
namespace UiInput
{
// Menu: a task kept native in menus found one may be showing; the UI task never gives it.
enum Reason : int { Skip, Timer, Paused, Keys, Sticks, Mouse, Text, InputEdge, Map, Unreadable, Menu, ReasonCount };
static constexpr uintptr_t MoviesOffset = 0x430, MovieCountOffset = 0x438;
static constexpr uint32_t MaxMovies = 512, MaxBindings = 4096;
// The ten {data, count} binding arrays of a movie's input handler, 16 bytes per binding.
static constexpr uintptr_t BindingLists[] = {0x20, 0x30, 0x40, 0x50, 0x60, 0x70, 0x80, 0x90, 0xb0, 0xa0};
static constexpr uintptr_t StickGroups[] = {0xc0, 0xe0};
static constexpr uintptr_t MouseTableRva = 0x266d4c0;
static constexpr int MouseEntries = 5;
static uintptr_t mouseTable = 0;
static constexpr uint32_t MaxMaps = 256, MaxStates = 1024;

template <typename T>
static T Load(uintptr_t address)
{
    return *reinterpret_cast<const T*>(address);
}

// The action's state when the action, its input context and the state are all enabled.
static uintptr_t LiveState(uintptr_t action)
{
    if (!action || !Load<uint8_t>(action + 0x10) || !Load<uint8_t>(action + 0x12)) return 0;
    const uintptr_t context = Load<uintptr_t>(action);
    if (!Load<uint8_t>(context + 0x10) || !Load<uint8_t>(context + 0x11)) return 0;
    const uintptr_t state = Load<uintptr_t>(action + 8);
    return Load<uint8_t>(state + 0x41) ? state : 0;
}

static bool Held(uintptr_t state)
{
    return Load<int8_t>(state + 0x34) != 0;
}

static bool Edge(uintptr_t state, bool press)
{
    return press ? Load<uint8_t>(state) && !Held(state) : Load<uint8_t>(state + 0x40) && Held(state);
}

static Reason HandlerReason(uintptr_t handler)
{
    for (const uintptr_t list : BindingLists)
    {
        const uintptr_t data = Load<uintptr_t>(handler + list);
        const uint32_t count = Load<uint32_t>(handler + list + 8);
        if (!count) continue;
        if (!data || count > MaxBindings) return Unreadable;
        for (uint32_t i = 0; i < count; ++i)
        {
            const uintptr_t binding = data + uintptr_t(i) * 16;
            const uintptr_t state = LiveState(Load<uintptr_t>(binding));
            if (state && Edge(state, Load<uint8_t>(binding + 12) != 0)) return Keys;
        }
    }
    for (const uintptr_t group : StickGroups)
    {
        bool complete = true;
        for (uintptr_t i = 0; i < 4; ++i) complete = complete && Load<uintptr_t>(handler + group + i * 8);
        if (!complete) continue;
        for (uintptr_t i = 0; i < 4; ++i)
        {
            const uintptr_t state = LiveState(Load<uintptr_t>(handler + group + i * 8));
            if (state && Held(state)) return Sticks;
        }
    }
    return Skip;
}

static bool MouseEvent()
{
    if (!mouseTable) return true;
    for (int i = 0; i < MouseEntries; ++i)
    {
        const uintptr_t entry = mouseTable + uintptr_t(i) * 0x18;
        const uintptr_t state = Load<uintptr_t>(entry + 0x10);
        if (!state || !Load<uint8_t>(state + 0x41)) continue;
        const int32_t type = Load<int32_t>(entry);
        if (type >= 0 && type <= 2 && (Edge(state, false) || Edge(state, true))) return true;
        if (type == 3 && Held(state)) return true;
        if (type == 4 && Load<float>(state + 0x30) != 0.0f) return true;
    }
    return false;
}

static Reason ScanMovies(uintptr_t ui)
{
    const uint32_t count = Load<uint32_t>(ui + MovieCountOffset);
    if (!count) return Skip;
    const uintptr_t movies = Load<uintptr_t>(ui + MoviesOffset);
    if (!movies || count > MaxMovies) return Unreadable;
    int mouse = -1;
    for (uint32_t i = 0; i < count; ++i)
    {
        const uintptr_t movie = Load<uintptr_t>(movies + uintptr_t(i) * 8);
        if (!movie) return Unreadable;
        const uintptr_t handler = Load<uintptr_t>(movie + 0x68);
        if (!handler || !(Load<uint8_t>(movie + 8) & 1)) continue;
        if ((Load<uint8_t>(movie + 0xb0) & 0x80) && (!g_manager || Load<uint8_t>(g_manager + 0x1a8a))) return Text;
        const Reason reason = HandlerReason(handler);
        if (reason != Skip) return reason;
        if (!Load<uint8_t>(movie + 2)) continue;
        if (Load<uint8_t>(movie + 4)) return Mouse;
        if (mouse < 0) mouse = MouseEvent() ? 1 : 0;
        if (mouse) return Mouse;
    }
    return Skip;
}

static Reason ScanStates()
{
    if (!g_manager) return Unreadable;
    const uintptr_t indices = Load<uintptr_t>(g_manager + 0x1f18);
    const uintptr_t table = Load<uintptr_t>(g_manager + 0x1f08);
    if (!indices || !table) return Unreadable;
    const uintptr_t entry = Load<uintptr_t>(table + uintptr_t(Load<uint8_t>(indices + 1)) * 8);
    const uintptr_t root = entry ? Load<uintptr_t>(entry + 0x68) : 0;
    if (!root) return Unreadable;
    const uintptr_t maps = Load<uintptr_t>(root + 0x50);
    const uint32_t mapCount = Load<uint32_t>(root + 0x58);
    if ((mapCount && !maps) || mapCount > MaxMaps) return Unreadable;
    for (uint32_t i = 0; i < mapCount; ++i)
    {
        const uintptr_t map = Load<uintptr_t>(maps + uintptr_t(i) * 8);
        if (!map) return Unreadable;
        const uintptr_t states = Load<uintptr_t>(map + 0x48);
        const uint32_t count = Load<uint32_t>(map + 0x50);
        if ((count && !states) || count > MaxStates) return Unreadable;
        for (uint32_t k = 0; k < count; ++k)
        {
            const uintptr_t state = Load<uintptr_t>(states + uintptr_t(k) * 8);
            if (!state) return Unreadable;
            if (Load<uint8_t>(state) && Load<uint8_t>(state + 0x41)) return InputEdge;
        }
    }
    return Skip;
}

static bool MapOpen(int64_t now)
{
    const uintptr_t map = MapCursor::lastOwner.load(std::memory_order_relaxed);
    if (!map || now - MapCursor::lastSeen.load(std::memory_order_relaxed) > 1000 * qpcPerMs) return false;
    return Load<uint8_t>(map + 0xaf1) && Load<uintptr_t>(map + 0x588) && !Load<uint8_t>(map + 0xaf0);
}

static Reason ScanAll(uintptr_t ui, int64_t now)
{
    if (!ui) return Unreadable;
    if (MapOpen(now)) return Map;
    const Reason movies = ScanMovies(ui);
    return movies != Skip ? movies : ScanStates();
}

// Main thread only. After a fault the task runs as native without reading for a second, so a
// pointer that stays bad costs one exception a second, not one a frame.
static int64_t suspendedUntil = 0;

static Reason Scan(uintptr_t ui, int64_t now)
{
    if (now < suspendedUntil) return Unreadable;
    __try
    {
        return ScanAll(ui, now);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
    }
    // The map pointer is the one most likely to outlive its object; the hook sets it again.
    MapCursor::lastOwner.store(0, std::memory_order_relaxed);
    suspendedUntil = now + 1000 * qpcPerMs;
    return Unreadable;
}

// What other plugins' menu hooks learn from a frame the gate read (shared/MenuActivity.h):
// a menu, a pause or the world map may be showing. Input edges also come from driving, so
// they do not count; an unreadable state does.
static bool ShowsMenu(Reason reason)
{
    return reason != Skip && reason != InputEdge && reason != Timer;
}

// Code whose layout the scan copies, as FNV-1a 64 of each build's bytes (Ubisoft, Steam). None
// of these ranges holds a relocation. The Steam ranges (GameBuild) have the same instructions;
// only call and RIP-relative displacements differ (compared 2026-11-09).
struct CodeRange
{
    uintptr_t rva;
    uint32_t size;
    uint64_t hash, steamHash;
};
static constexpr CodeRange Code[] = {
    {0x2cb559, 0x75, 0x54f332ba3b7f931eull, 0x155fd275eb9e318bull},  // 0x2CB180: reads both clocks
    {0x2cb662, 0x64, 0x580741055f0dd87bull, 0x781a650da8f41b7bull},  // 0x2CB180: input pass over the movies
    {0x76b280, 0x77, 0x3c2a94302561be7aull, 0x28a04518d270386aull},  // movie input, text flag
    {0x76bbc0, 0x22, 0xf8d777bedd15b142ull, 0x27725914a3363575ull},  // movie mouse
    {0x774a40, 0xbc, 0xd2e463502684fd94ull, 0x3c5795b69963b53cull},  // first stick group
    {0x774d25, 0x74, 0x2f27864eade80d23ull, 0xbbf8a1f006d25884ull},  // second stick group
    {0x775000, 0x1bb, 0x68f5ff048b532726ull, 0x68f5ff048b532726ull}, // bound actions
    {0x7751c0, 0xe5, 0xcc082dc820b64646ull, 0xcc082dc820b64646ull},  // binding lists
    {0x775490, 0x1b8, 0x056e10ede28f1100ull, 0x39d13dc30ed5761dull}, // mouse table
    {0xba270, 0x34, 0x4d20c7c8eeda799full, 0x4d20c7c8eeda799full},   // action enabled and held
    {0x2c833a, 0x3a, 0xc4bc5f2f338f1a8cull, 0x6fc07e78aa323a4bull},  // input root from manager table index byte 1
    {0x14bb410, 0x6f, 0xdad3e56533f7e65aull, 0x09d07854bdfc1903ull}, // input root's maps
    {0x14b9f80, 0x6f, 0xb467b45dd058780eull, 0xb467b45dd058780eull}, // a map's states
    {0x566103, 0x2b, 0x0e30162a9ec628f5ull, 0x0e30162a9ec628f5ull},  // world map task's open test
    {0x56654e, 0x20, 0x2938dc162b0b73f2ull, 0x17db84902b32f22dull},  // world map task passes itself to the cursor step
};
static uint64_t BuildHash(uint64_t ubisoft, uint64_t steam) { return GameBuild::alternate.load() ? steam : ubisoft; }

static uint64_t Fnv1a(const uint8_t* bytes, size_t size)
{
    uint64_t hash = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < size; ++i) hash = (hash ^ bytes[i]) * 0x100000001b3ull;
    return hash;
}

static bool Ready()
{
    static int ready = -1;
    if (ready >= 0) return ready != 0;
    ready = 0;
    for (const CodeRange& range : Code)
    {
        uint8_t bytes[0x200]{};
        const uintptr_t address = GameBuild::At(g_gameModuleBase, range.rva);
        if (!address || range.size > sizeof(bytes) || !SafeCopyFrom(address, bytes, range.size) ||
            Fnv1a(bytes, range.size) != BuildHash(range.hash, range.steamHash)) return false;
    }
    mouseTable = GameBuild::At(g_gameModuleBase, MouseTableRva);
    ready = mouseTable ? 1 : 0;
    return ready != 0;
}

#ifdef THECREW_CPU_AB
// Frames by what the UI gate decided, since the last status report.
static std::atomic<uint64_t> counts[ReasonCount]{};
static void Count(Reason reason) { counts[reason].fetch_add(1, std::memory_order_relaxed); }
#else
static void Count(Reason) {}
#endif
}

struct StepTask
{
    uintptr_t listOffset;
    uintptr_t callbackRva;
    const uint8_t* code;
    size_t size;
    int bit;
    // The UI task: sums the menu clock too and runs on input frames and while paused.
    bool ui;
    // TickSpread slot of its interval runs; 0 runs them wherever they fall.
    int slot;
    // Runs as native while a menu, a pause or the map may be showing (shared/MenuActivity.h).
    bool menus;
    Callback original;
    uintptr_t node;
    int64_t nextRun;
    float pending;
    float pendingMenu;
    TickSpread spread;
    Budget::Waiter waiter;
};
static constexpr uint8_t HudCode[] = {0x48,0x8b,0xc4,0x55,0x48,0x8d,0xa8,0x68,0xfd,0xff,0xff,0x48,0x81,0xec,0x90,0x03};
static constexpr uint8_t InputCode[] = {0x40,0x56,0x48,0x83,0xec,0x40,0x48,0x8b,0xf1,0x48,0x8d,0x4c,0x24,0x20,0xba,0x05};
static constexpr uint8_t CountdownCode[] = {0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0xd9,0x48,0x8b,0x0d,0x90,0x23,0x7d,0x02};
// The protector's jump into its VM, the same on disk and in memory; the Steam stub has its own
// target (GameBuild signature). Its owner's constructor 0x3233E0 stores it at 0x323669.
static constexpr uint8_t MarketplaceCode[] = {0xe9,0xb9,0x6a,0x8b,0x03};
static StepTask stepTasks[] = {
    {0x268, 0x459c40, InputCode, sizeof(InputCode), InputStepBit, false, 0},
    {0x2f8, 0x4c66a0, CountdownCode, sizeof(CountdownCode), CountdownStepBit, false, 1},
    {0x340, 0x2cb180, HudCode, sizeof(HudCode), HudStepBit, true, 2},
    {0x268, 0x343670, MarketplaceCode, sizeof(MarketplaceCode), MarketplaceStepBit, false, 1, true},
};
static constexpr size_t StepTaskCount = std::size(stepTasks);

// Calls of a task kept native in menus, since the last status report: native (switch off or no
// clock), skipped, run on its interval, run because a menu may be showing.
enum MenuTaskOutcome { MenuNative, MenuSkipped, MenuInterval, MenuShowing, MenuOutcomeCount };
#ifdef THECREW_CPU_AB
static std::atomic<uint64_t> menuTaskCounts[MenuOutcomeCount]{};
static void CountMenuTask(const StepTask& task, MenuTaskOutcome outcome)
{
    if (task.menus) menuTaskCounts[outcome].fetch_add(1, std::memory_order_relaxed);
}
#else
static void CountMenuTask(const StepTask&, MenuTaskOutcome) {}
#endif

struct StepOverride
{
    uintptr_t gameOwner, menuOwner;
    float gameValue, menuValue;
    StepOverride(uintptr_t game, float gameStep, uintptr_t menu, float menuStep)
        : gameOwner(t_gameOwner), menuOwner(t_menuOwner), gameValue(t_gameValue), menuValue(t_menuValue)
    {
        t_gameOwner = game;
        t_gameValue = gameStep;
        t_menuOwner = menu;
        t_menuValue = menuStep;
    }
    ~StepOverride()
    {
        t_gameOwner = gameOwner;
        t_gameValue = gameValue;
        t_menuOwner = menuOwner;
        t_menuValue = menuValue;
    }
};

// Why a frame the interval would skip must run anyway: input or a pause for the UI task, and a
// menu that may be showing for a task kept native in menus.
static UiInput::Reason MustRun(const StepTask& task, uintptr_t ui, float step, int64_t now)
{
    if (task.menus) return MenuActivity::MayBeOpen(GetTickCount64()) ? UiInput::Menu : UiInput::Skip;
    if (!task.ui) return UiInput::Skip;
    if (step == 0.0f) return UiInput::Paused;
    return UiInput::Scan(ui, now);
}

static uintptr_t RunStepTask(StepTask& task, uintptr_t first, uintptr_t second, uintptr_t third, uintptr_t fourth)
{
    const int64_t now = Now();
    const uintptr_t owner = ClockOwner();
    const uintptr_t menuOwner = task.ui ? MenuClock(owner) : 0;
    float step = 0, menuStep = 0;
    if (!owner || !stepOriginal || !Enabled(task.bit, now) || !SafeRead(owner + 0x14, &step) ||
        (task.ui && !SafeRead(menuOwner + 0x14, &menuStep)))
    {
        task.pending = 0;
        task.pendingMenu = 0;
        task.nextRun = 0;
        CountMenuTask(task, MenuNative);
        return task.original(first, second, third, fourth);
    }
    task.pending += step;
    task.pendingMenu += menuStep;
    // Every call, so the spread sees each iteration; a due run before its slot is treated like
    // a frame within the interval (input still runs the UI task at once).
    int slot = Enabled(TickSpreadBit, now) ? task.slot : 0;
    if (slot > 1 && !Enabled(HudSlotBit, now)) slot = 1;
    const bool inSlot = InSlot(task.spread, PhysicsTick(), slot);
    UiInput::Reason reason = UiInput::Timer;
    if (now < task.nextRun || !inSlot) reason = MustRun(task, first, step, now);
    // Only an interval run may wait for a lighter frame (Budget); input-driven and paused UI frames
    // run at once. A waiting run keeps its pending steps and is due again next iteration.
    const bool held = Budget::Holds(task.waiter, now, reason == UiInput::Timer);
    if (task.ui && !held)
    {
        UiInput::Count(reason);
        // Frames that run on the interval read nothing, so they publish nothing.
        if (reason != UiInput::Timer) MenuActivity::Publish(GetTickCount64(), UiInput::ShowsMenu(reason));
    }
    if (reason == UiInput::Skip || held)
    {
        CountMenuTask(task, MenuSkipped);
        return 0;
    }
    CountMenuTask(task, reason == UiInput::Menu ? MenuShowing : MenuInterval);
    task.nextRun = now + 15 * qpcPerMs;
    StepOverride elapsed(owner, task.pending, menuOwner, task.pendingMenu);
    task.pending = 0;
    task.pendingMenu = 0;
    return task.original(first, second, third, fourth);
}

template <size_t Index>
static uintptr_t __fastcall StepGate(uintptr_t first, uintptr_t second, uintptr_t third, uintptr_t fourth)
{
    return RunStepTask(stepTasks[Index], first, second, third, fourth);
}

template <size_t... Indices>
static constexpr std::array<Callback, sizeof...(Indices)> MakeStepGates(std::index_sequence<Indices...>)
{
    return {&StepGate<Indices>...};
}
static const std::array<Callback, StepTaskCount> stepGates = MakeStepGates(std::make_index_sequence<StepTaskCount>{});

static void Install()
{
    // Only when the clock the tasks read really uses this getter.
    if (!UsesStepGetter(ClockOwner())) return;
    // Before the UI gate can attach: its frames publish whether a menu may be showing.
    MenuActivity::Attach();
    if (HookFunction(StepGetterRva, StepGetterCode, sizeof(StepGetterCode), reinterpret_cast<void*>(&StepDetour), &stepOriginal))
        installed.fetch_or(uint64_t(1) << StepHookBit);
}

static void MaintainNodes()
{
    if (!stepOriginal) return;
    for (size_t i = 0; i < StepTaskCount; ++i)
    {
        StepTask& task = stepTasks[i];
        const uintptr_t gate = reinterpret_cast<uintptr_t>(stepGates[i]);
        uintptr_t callback = 0;
        if (task.node && SafeRead(task.node + 0x28, &callback) && callback == gate) continue;
        task.node = 0;
        const uintptr_t expected = GameBuild::At(g_gameModuleBase, task.callbackRva);
        uint8_t code[16]{};
        if (!expected || task.size > sizeof(code) || !SafeCopyFrom(expected, code, task.size) ||
            !GameBuild::Matches(task.callbackRva, code, task.code, task.size)) continue;
        // The UI gate also needs the code its input scan copies, a menu clock on the hooked getter
        // and the cursor hook that tells it which world map to watch.
        if (task.ui && (!UiInput::Ready() || !MapCursor::installed || !UsesStepGetter(MenuClock(ClockOwner()))))
            continue;
        Stage stage = {task.listOffset, task.callbackRva, 0};
        if (!TryFindStageNode(g_gameModuleBase, g_manager, &stage, 0)) continue;
        task.original = reinterpret_cast<Callback>(expected);
        task.pending = 0;
        task.pendingMenu = 0;
        task.nextRun = 0;
        if (ReplaceCallback(stage.node + 0x28, expected, gate))
        {
            task.node = stage.node;
            installed.fetch_or(uint64_t(1) << task.bit);
        }
    }
}
}

// Shader permutation lookup 0x16478D0, called once per render record on the render thread:
// 0.10-0.19 ms per frame (measured, sampled), 77% of it in a binary search. It masks the
// record's flags into a key (0x16451F0), checks a one-entry cache (key 0x355FF00, value
// 0x355FF08), then searches the owner's sorted array of {key, entry} pairs (+0x08, count +0x10).
// The game rebuilds that array with std::sort and std::unique on unsigned keys (0x1645210), so
// keys are unique and ascending. A direct-mapped table, indexed by the record's flags, remembers
// where the key was found and the entry's object. A remembered index is used only while the live
// array still holds the key and that object there and the key before it is smaller, which is
// exactly the position the game's search returns, so nothing needs invalidating. Indexing by the
// flags and keeping the object lets the table and object reads start before the key is known.
// Entries still to be created or loaded go through the game's own function; a found, loaded
// entry is answered and cached as the game does.
namespace PermutationLookup
{
struct Entry
{
    uint64_t key;
    uintptr_t object;
};
static constexpr uint32_t SlotBits = 12;
static constexpr uint32_t NotFound = UINT32_MAX;

struct alignas(16) Slot
{
    // Remembered index plus one (zero is empty) and the entry's object when it was found. The
    // two are read without a lock; a mixed pair fails the check against the live array.
    std::atomic<uint32_t> index{0};
    std::atomic<uintptr_t> object{0};
};

struct Table
{
    Slot slots[size_t(1) << SlotBits];
};

struct Found
{
    uint32_t index;
    uintptr_t object;
};

static size_t SlotOf(uintptr_t owner, uint64_t flags)
{
    return size_t(((flags ^ owner) * 0x9e3779b97f4a7c15ull) >> (64 - SlotBits));
}

// The game's search: the first entry whose key is not below the key, compared unsigned.
static uint32_t LowerBound(const Entry* entries, uint32_t count, uint64_t key)
{
    uint32_t first = 0;
    int64_t length = count;
    while (length > 0)
    {
        const int64_t half = length / 2;
        if (entries[first + half].key < key)
        {
            first += uint32_t(half) + 1;
            length -= half + 1;
        }
        else length = half;
    }
    return first;
}

// The key's index and object, or NotFound: the same answer as the game's search and its
// equality test. The flags only choose the slot.
static Found Find(Table& table, uintptr_t owner, const Entry* entries, uint32_t count, uint64_t flags, uint64_t key, bool* remembered)
{
    Slot& slot = table.slots[SlotOf(owner, flags)];
    const uint32_t index = slot.index.load(std::memory_order_relaxed) - 1;
    const uintptr_t object = slot.object.load(std::memory_order_relaxed);
    if (index < count && entries[index].key == key && entries[index].object == object &&
        (index == 0 || entries[index - 1].key < key))
    {
        *remembered = true;
        return {index, object};
    }
    *remembered = false;
    const uint32_t found = LowerBound(entries, count, key);
    if (found == count || entries[found].key != key) return {NotFound, 0};
    const uintptr_t current = entries[found].object;
    slot.index.store(found + 1, std::memory_order_relaxed);
    slot.object.store(current, std::memory_order_relaxed);
    return {found, current};
}

using LookupFunction = uintptr_t(__fastcall*)(uintptr_t, uintptr_t, uintptr_t, uintptr_t);
using KeyFunction = uint64_t(__fastcall*)(uintptr_t, uintptr_t);
static constexpr uintptr_t LookupRva = 0x16478d0;
static constexpr uintptr_t KeyRva = 0x16451f0;
static constexpr uintptr_t LastKeyRva = 0x355ff00;
static constexpr uintptr_t LastValueRva = 0x355ff08;
static constexpr uint8_t LookupCode[] = {0x48,0x89,0x6c,0x24,0x18,0x56,0x48,0x83,0xec,0x20,0x48,0x8b,0xf1,0xe8,0x0e,0xd9};
// FNV-1a 64 of the whole lookup and of the key function in each build (Ubisoft, Steam), which
// pins the one-entry cache addresses too. Neither range holds a relocation.
static constexpr uint32_t LookupSize = 0x14e;
static constexpr uint64_t LookupHash = 0x928fb54c8a37e833ull, LookupSteamHash = 0x762ebaadf8d4b63bull;
static constexpr uint32_t KeySize = 0x18;
static constexpr uint64_t KeyHash = 0x6605f25f643d7115ull, KeySteamHash = 0x6605f25f643d7115ull;

static LookupFunction lookupOriginal = nullptr;
static KeyFunction keyFunction = nullptr;
static volatile uint64_t* lastKey = nullptr;
static volatile uintptr_t* lastValue = nullptr;
static Table table;

#ifdef THECREW_CPU_AB
// Calls by outcome since the plugin loaded. Plain increments: the render thread is the only
// caller seen, and a lost count elsewhere only affects this report.
enum Outcome { Native, LastHit, Remembered, Searched, Absent, GameCreates, OutcomeCount };
static std::atomic<uint64_t> outcomes[OutcomeCount]{};
static void Count(Outcome outcome)
{
    outcomes[outcome].store(outcomes[outcome].load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
}

// The switch is read every 256 calls, so the A/B clock read costs nothing per call.
static bool Active()
{
    static thread_local uint32_t calls = 0;
    static thread_local bool active = false;
    if ((calls++ & 255) == 0) active = Enabled(PermutationLookupBit);
    return active;
}
#else
enum Outcome { Native, LastHit, Remembered, Searched, Absent, GameCreates };
static void Count(Outcome) {}
static constexpr bool Active() { return true; }
#endif

static uintptr_t __fastcall LookupDetour(uintptr_t owner, uintptr_t flags, uintptr_t third, uintptr_t fourth)
{
    if (!Active())
    {
        Count(Native);
        return lookupOriginal(owner, flags, third, fourth);
    }
    const uint64_t key = keyFunction(owner, flags);
    if (key == *lastKey)
    {
        Count(LastHit);
        return *lastValue;
    }
    const Entry* entries = *reinterpret_cast<const Entry* const*>(owner + 8);
    const uint32_t count = *reinterpret_cast<const uint32_t*>(owner + 0x10);
    bool remembered = false;
    const Found found = Find(table, owner, entries, count, flags, key, &remembered);
    if (found.index == NotFound)
    {
        Count(Absent);
        return 0;
    }
    Count(remembered ? Remembered : Searched);
    const uintptr_t object = found.object;
    // Flags 2, 4 and 8 mean loading has started or finished; anything else is the game's to do.
    if (!object || !(*reinterpret_cast<const volatile uint8_t*>(object + 8) & 0x0e))
    {
        Count(GameCreates);
        return lookupOriginal(owner, flags, third, fourth);
    }
    if (*reinterpret_cast<const volatile uint8_t*>(object + 0x10)) return 0;
    const uintptr_t value = *reinterpret_cast<const volatile uintptr_t*>(object);
    if (value)
    {
        *lastKey = key;
        *lastValue = value;
    }
    return value;
}

static void Install()
{
    const uintptr_t lookup = GameBuild::At(g_gameModuleBase, LookupRva);
    const uintptr_t keyCode = GameBuild::At(g_gameModuleBase, KeyRva);
    const uintptr_t lastKeyAddress = GameBuild::At(g_gameModuleBase, LastKeyRva);
    const uintptr_t lastValueAddress = GameBuild::At(g_gameModuleBase, LastValueRva);
    uint8_t bytes[LookupSize]{};
    if (!lookup || !keyCode || !lastKeyAddress || !lastValueAddress ||
        !SafeCopyFrom(lookup, bytes, LookupSize) ||
        Elapsed::UiInput::Fnv1a(bytes, LookupSize) != Elapsed::UiInput::BuildHash(LookupHash, LookupSteamHash) ||
        !SafeCopyFrom(keyCode, bytes, KeySize) ||
        Elapsed::UiInput::Fnv1a(bytes, KeySize) != Elapsed::UiInput::BuildHash(KeyHash, KeySteamHash)) return;
    keyFunction = reinterpret_cast<KeyFunction>(keyCode);
    lastKey = reinterpret_cast<volatile uint64_t*>(lastKeyAddress);
    lastValue = reinterpret_cast<volatile uintptr_t*>(lastValueAddress);
    if (HookFunction(LookupRva, LookupCode, sizeof(LookupCode), reinterpret_cast<void*>(&LookupDetour), &lookupOriginal))
        installed.fetch_or(uint64_t(1) << PermutationLookupBit);
}
}

#ifdef THECREW_CPU_AB
// Reports what installed in TheCrew.CpuAb.status.txt beside the plugin, with the UI gate's
// frames since the last report (Maintain runs every 2 s): why each ran, or that it was skipped.
static void ReportInstalled()
{
    using namespace Elapsed::UiInput;
    const uint64_t now = installed.load() | BatchBuild::installed.load() | ViewResource::installed.load() | RecordInit::installed.load() |
        JobPools::installed.load() | FieldCopy::installed.load();
    uint64_t ui[ReasonCount]{};
    for (int i = 0; i < ReasonCount; ++i) ui[i] = counts[i].exchange(0, std::memory_order_relaxed);
    HMODULE self = nullptr;
    wchar_t path[MAX_PATH * 2]{};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&ReportInstalled), &self) ||
        !GetModuleFileNameW(self, path, DWORD(std::size(path)))) return;
    if (wchar_t* slash = wcsrchr(path, L'\\')) wcscpy_s(slash + 1, std::size(path) - size_t(slash + 1 - path), L"TheCrew.CpuAb.status.txt");
    FILE* file = nullptr;
    if (_wfopen_s(&file, path, L"w") || !file) return;
    fprintf(file, "installed %llx\n", static_cast<unsigned long long>(now));
    const auto n = [&](Reason reason) { return static_cast<unsigned long long>(ui[reason]); };
    fprintf(file, "ui skipped %llu timer %llu paused %llu keys %llu sticks %llu mouse %llu text %llu edge %llu map %llu unreadable %llu\n",
        n(Skip), n(Timer), n(Paused), n(Keys), n(Sticks), n(Mouse), n(Text), n(InputEdge), n(Map), n(Unreadable));
    {
        // The store service's calls since the last report (Elapsed::MenuTaskOutcome).
        using namespace Elapsed;
        const auto m = [](MenuTaskOutcome outcome) { return static_cast<unsigned long long>(menuTaskCounts[outcome].exchange(0, std::memory_order_relaxed)); };
        const unsigned long long native = m(MenuNative), skipped = m(MenuSkipped), interval = m(MenuInterval), menu = m(MenuShowing);
        fprintf(file, "marketplace native %llu skipped %llu interval %llu menu %llu\n", native, skipped, interval, menu);
    }
    using namespace PermutationLookup;
    const auto lookups = [](Outcome outcome) { return static_cast<unsigned long long>(outcomes[outcome].load(std::memory_order_relaxed)); };
    fprintf(file, "lookup native %llu last %llu remembered %llu searched %llu absent %llu game %llu\n",
        lookups(Native), lookups(LastHit), lookups(Remembered), lookups(Searched), lookups(Absent), lookups(GameCreates));
    {
        // Since the plugin loaded: frame windows seen, held iterations by reason, forced runs, and
        // the once-a-second rhythm found, confirmed and missed; then the current period and window.
        const auto e = [](Budget::Event event) { return static_cast<unsigned long long>(Budget::events[event].load(std::memory_order_relaxed)); };
        const auto us = [](int64_t ticks) { return static_cast<long long>(Budget::perMs ? ticks * 1000 / Budget::perMs : 0); };
        fprintf(file, "budget windows %llu reactive %llu periodic %llu forced %llu found %llu confirmed %llu missed %llu period_us %lld window_us %lld\n",
            e(Budget::Windows), e(Budget::Reactive), e(Budget::Periodic), e(Budget::Forced), e(Budget::Found), e(Budget::Confirmed),
            e(Budget::Missed), us(Budget::reportPeriod.load(std::memory_order_relaxed)), us(Budget::reportWindow.load(std::memory_order_relaxed)));
    }
    BatchBuild::Report(file);
    ViewResource::Report(file);
    RecordInit::Report(file);
    JobPools::Report(file);
    FieldCopy::Report(file);
    fclose(file);
}
#endif

// Installs the hooks once, then keeps the skill-zone gate attached when the game rebuilds
// its lists. Each item installs only when its code matches the Ubisoft build.
static void Maintain()
{
    static bool attempted = false;
    if (!g_gameModuleBase || !g_manager || !g_callbackData) return;
    if (!attempted)
    {
        attempted = true;
        LARGE_INTEGER frequency;
        QueryPerformanceFrequency(&frequency);
        qpcPerMs = frequency.QuadPart / 1000;
        Budget::perMs = qpcPerMs;
        if (HookFunction(NetworkBatchRva, NetworkBatchCode, sizeof(NetworkBatchCode),
                reinterpret_cast<void*>(&NetworkPlayerDetour), &networkOriginal))
            installed.fetch_or(uint64_t(1) << NetworkPlayerBit);
        InstallAnswerCache();
        InstallProtectionSkip();
        Elapsed::Install();
        PermutationLookup::Install();
        BatchBuild::Install();
        ViewResource::Install();
        RecordInit::Install();
        JobPools::Install();
        FieldCopy::Install();
    }
    MaintainSkillGate();
    Elapsed::MaintainNodes();
    ViewResource::Maintain();
#ifdef THECREW_CPU_AB
    ReportInstalled();
#endif
}
}

// Finds each node in its list, and again whenever the game has rebuilt the list. A node
// that is gone only reads as detached; a task whose node is absent stays native.
static void Maintain()
{
    if (!g_gameModuleBase || !g_manager) return;
    for (size_t index = 0; index < TaskCount; ++index)
    {
        if (IsAttached(index)) continue;
        Task& task = tasks[index];
        task.node = 0;
        const uintptr_t expected = GameBuild::At(g_gameModuleBase, task.callbackRva);
        Stage stage = {task.listOffset, task.callbackRva, 0};
        if (expected && TryFindStageNode(g_gameModuleBase, g_manager, &stage, 0))
            InstallAt(index, stage.node, expected);
    }
    Pacing::Maintain();
}
}
