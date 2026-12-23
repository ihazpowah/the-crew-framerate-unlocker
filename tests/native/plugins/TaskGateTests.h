#pragma once

namespace TaskGateTests
{
using namespace IntegratedController::TaskGate;

static int g_calls = 0;
static uintptr_t g_lastOwner = 0;

static uintptr_t __fastcall CountCall(uintptr_t owner, uintptr_t, uintptr_t, uintptr_t)
{
    ++g_calls;
    g_lastOwner = owner;
    return 77;
}

static uintptr_t __fastcall OtherCall(uintptr_t, uintptr_t, uintptr_t, uintptr_t)
{
    return 88;
}

static void CheckCadence()
{
    Task task = {};
    task.intervalTicks = 100;
    assert(ShouldRun(task, 1000));
    assert(task.nextRun == 1100);
    assert(!ShouldRun(task, 1050));
    assert(ShouldRun(task, 1100));
    // A frame arriving late must not stretch the average interval.
    assert(!ShouldRun(task, 1199));
    assert(ShouldRun(task, 1230));
    assert(task.nextRun == 1300);
    // A long stop resumes from now instead of running a backlog.
    assert(ShouldRun(task, 5000));
    assert(task.nextRun == 5100);
    assert(!ShouldRun(task, 5001));
}

// The network task's interval, in microsecond ticks, at the rates that matter.
static void CheckNetworkRate()
{
    assert(tasks[1].intervalUs < 16667);
    Task capped = {};
    capped.intervalTicks = tasks[1].intervalUs;
    // At a 60 FPS cap it must run every frame, including slightly early ones.
    for (int64_t frame = 1; frame <= 600; ++frame)
        assert(ShouldRun(capped, frame * 16667 + (frame % 2 ? 500 : -500)));

    Task uncapped = {};
    uncapped.intervalTicks = tasks[1].intervalUs;
    int runs = 0;
    for (int64_t now = 1000000; now < 2000000; now += 3300) runs += ShouldRun(uncapped, now);
    // Uncapped, it stays limited to about one run per interval.
    assert(runs >= 60 && runs <= 70);
}

static void CheckFixtureNode()
{
    const Task saved = tasks[0];
    alignas(16) uintptr_t node[8] = {};
    const uintptr_t native = reinterpret_cast<uintptr_t>(&CountCall);
    const uintptr_t other = reinterpret_cast<uintptr_t>(&OtherCall);
    node[5] = native;
    g_calls = 0;

    // Only the exact native callback may be replaced.
    assert(!InstallAt(0, reinterpret_cast<uintptr_t>(node), other));
    assert(node[5] == native);
    assert(!InstallAt(0, 0, native));
    assert(!InstallAt(TaskCount, reinterpret_cast<uintptr_t>(node), native));

    tasks[0].intervalUs = 3600000000u;
    assert(InstallAt(0, reinterpret_cast<uintptr_t>(node), native));
    assert(node[5] == GateAddress(0));
    assert(IsAttached(0));

    // The list runner's calls: the first forwards everything, the next is skipped.
    const auto call = reinterpret_cast<Callback>(node[5]);
    assert(call(0x1234, 0, 0, 0) == 77);
    assert(g_calls == 1 && g_lastOwner == 0x1234);
    assert(call(0x1234, 0, 0, 0) == 0);
    assert(g_calls == 1);

    // The game replacing or rebuilding the callback reads as detached.
    node[5] = other;
    assert(!IsAttached(0));
    tasks[0] = saved;
}

static void CheckNoGame()
{
    const auto oldBase = g_gameModuleBase;
    const auto oldManager = g_manager;
    const Task saved = tasks[0];
    g_gameModuleBase = 0;
    g_manager = 0;
    Maintain();
    assert(!tasks[0].node);
    g_gameModuleBase = oldBase;
    g_manager = oldManager;
    tasks[0] = saved;
}

static int g_answers = 0;

static uintptr_t __fastcall CountAnswer(uintptr_t owner)
{
    ++g_answers;
    return owner + 1;
}

// The cached answer is always one the real check gave: asked once per owner, then reused for good.
static void CheckCachedAnswer()
{
    Pacing::CachedAnswer answer = {&CountAnswer, 0, 0, false};
    g_answers = 0;
    assert(Pacing::Answer(answer, 7) == 8 && g_answers == 1);
    for (int i = 0; i < 1000; ++i) assert(Pacing::Answer(answer, 7) == 8);
    assert(g_answers == 1);
    assert(Pacing::Answer(answer, 9) == 10 && g_answers == 2);
    assert(Pacing::Answer(answer, 9) == 10 && g_answers == 2);
    // A zero answer, and a zero owner, are kept as well.
    Pacing::CachedAnswer zero = {&CountAnswer, 0, 0, false};
    assert(Pacing::Answer(zero, UINTPTR_MAX) == 0 && g_answers == 3);
    assert(Pacing::Answer(zero, UINTPTR_MAX) == 0 && g_answers == 3);
    Pacing::CachedAnswer nullOwner = {&CountAnswer, 0, 0, false};
    assert(Pacing::Answer(nullOwner, 0) == 1 && g_answers == 4);
    assert(Pacing::Answer(nullOwner, 0) == 1 && g_answers == 4);
#ifdef THECREW_CPU_AB
    // Bit 5 only reports the install; a test build has no refresh path to switch to.
    assert(!((ReleaseBits >> AnswerBit) & 1));
    const uint64_t savedAlways = abAlways.load();
    abAlways.store(savedAlways & ~(uint64_t(1) << AnswerBit));
    assert(Pacing::Answer(answer, 9) == 10 && g_answers == 4);
    abAlways.store(savedAlways);
#endif
}

// Installation into a reserved stand-in image: all four CALLs are redirected, or none is when
// any site's bytes differ or a site is already hooked, and that other hook is left alone. Each
// CALL must lie inside its checked bytes and reach the check it replaces.
static void CheckAnswerCacheInstallation()
{
    const auto savedBase = g_gameModuleBase;
    const bool alternate = GameBuild::alternate.load();
    const uint64_t savedInstalled = Pacing::installed.load();
    const uint64_t bit = uint64_t(1) << AnswerBit;
    assert(GameBuild::Select(0x535a000, 0x58bef6d2));
    const auto initialized = MH_Initialize();
    assert(initialized == MH_OK || initialized == MH_ERROR_ALREADY_INITIALIZED);
    auto* image = static_cast<uint8_t*>(VirtualAlloc(nullptr, GameBuild::ImageSize(), MEM_RESERVE, PAGE_NOACCESS));
    assert(image);
    g_gameModuleBase = uintptr_t(image);
    for (const Pacing::CallSite& site : Pacing::AnswerSites)
    {
        uint8_t* page = image + (site.guardRva & ~uintptr_t(4095));
        assert(((site.guardRva + site.size - 1) & ~uintptr_t(4095)) == (site.guardRva & ~uintptr_t(4095)));
        assert(VirtualAlloc(page, 4096, MEM_COMMIT, PAGE_READWRITE));
        memcpy(image + site.guardRva, site.code, site.size);
        DWORD old = 0;
        assert(VirtualProtect(page, 4096, PAGE_EXECUTE_READ, &old));
        assert(Pacing::SiteMatches(site));
    }
    const auto flip = [&](uintptr_t rva)
    {
        DWORD previous = 0;
        assert(VirtualProtect(image + rva, 1, PAGE_EXECUTE_READWRITE, &previous));
        image[rva] ^= 0x80;
        assert(VirtualProtect(image + rva, 1, previous, &previous));
    };
    const auto untouched = [&]
    {
        for (const Pacing::CallSite& site : Pacing::AnswerSites)
            if (image[site.callRva] != 0xe8 || memcmp(image + site.guardRva, site.code, site.size)) return false;
        return true;
    };

    // A CALL to another function, or one running past the checked bytes, does not match.
    Pacing::CallSite wrong = Pacing::AnswerSites[0];
    wrong.checkRva = Pacing::WildRunCheckRva;
    assert(!Pacing::SiteMatches(wrong));
    wrong = Pacing::AnswerSites[0];
    wrong.callRva = wrong.guardRva + wrong.size - 4;
    assert(!Pacing::SiteMatches(wrong));

    Pacing::installed.fetch_and(~bit);
    // One changed byte at any site, here its CALL's displacement, installs nothing anywhere.
    for (const Pacing::CallSite& site : Pacing::AnswerSites)
    {
        flip(site.callRva + 1);
        Pacing::InstallAnswerCache();
        flip(site.callRva + 1);
        assert(!(Pacing::installed.load() & bit) && untouched());
    }
    void* taken = image + Pacing::AnswerSites[2].callRva;
    assert(MH_CreateHook(taken, reinterpret_cast<void*>(&CountAnswer), nullptr) == MH_OK);
    Pacing::InstallAnswerCache();
    assert(!(Pacing::installed.load() & bit) && untouched());
    assert(MH_RemoveHook(taken) == MH_OK); // the other hook was left in place

    Pacing::InstallAnswerCache();
    assert(Pacing::installed.load() & bit);
    assert(reinterpret_cast<uintptr_t>(Pacing::addOn.native) == uintptr_t(image) + Pacing::AddOnCheckRva);
    assert(reinterpret_cast<uintptr_t>(Pacing::wildRun.native) == uintptr_t(image) + Pacing::WildRunCheckRva);
    for (const Pacing::CallSite& site : Pacing::AnswerSites)
    {
        void* call = image + site.callRva;
        assert(*static_cast<uint8_t*>(call) == 0xe9);
        assert(MH_DisableHook(call) == MH_OK && MH_RemoveHook(call) == MH_OK);
    }
    assert(untouched());
    Pacing::addOn = {};
    Pacing::wildRun = {};
    Pacing::installed.store(savedInstalled);
    VirtualFree(image, 0, MEM_RELEASE);
    g_gameModuleBase = savedBase;
    GameBuild::Select(alternate ? 0x5252000 : 0x535a000, alternate ? 0x58bf0020 : 0x58bef6d2);
    if (initialized == MH_OK) assert(MH_Uninitialize() == MH_OK);
}

// The iterations of each tick period in which a gate with this slot may run ('x'), over ticks
// whose periods have the given numbers of iterations.
static std::string Allowed(int slot, std::initializer_list<int> periods)
{
    TickSpread spread;
    std::string out;
    int64_t tick = 0;
    for (int period : periods)
    {
        ++tick;
        for (int i = 0; i < period; ++i) out += InSlot(spread, tick, slot) ? 'x' : '.';
        out += '|';
    }
    return out;
}

// A gated run waits for its slot after a new tick only while the loop outruns the ticks;
// back-to-back ticks (at or below the tick rate) never wait, and the slots narrow to fit the
// previous tick period with one iteration in hand.
static void CheckTickSpread()
{
    TickSpread spread;
    assert(InSlot(spread, 5, 1));   // the first tick seen: no period before it
    assert(InSlot(spread, 5, 1));   // no new tick
    assert(!InSlot(spread, 6, 1));  // a new tick after a calm iteration waits
    assert(InSlot(spread, 6, 1));   // the next iteration
    assert(!InSlot(spread, 7, 1));
    assert(InSlot(spread, 8, 1));   // back-to-back ticks do not wait
    assert(InSlot(spread, 9, 1));

    // About 300 FPS: five iterations per tick.
    assert(Allowed(0, {5, 5}) == "xxxxx|xxxxx|");
    assert(Allowed(1, {5, 5}) == "xxxxx|.xxxx|");
    assert(Allowed(2, {5, 5}) == "xxxxx|..xxx|");
    assert(Allowed(3, {5, 5, 6}) == "xxxxx|...xx|...xxx|");
    // A period one iteration shorter still reaches the slot; then it narrows.
    assert(Allowed(3, {5, 5, 4, 4}) == "xxxxx|...xx|...x|..xx|");
    // Lower frame rates narrow the slots; at or below the tick rate nothing waits.
    assert(Allowed(3, {4, 4}) == "xxxx|..xx|");
    assert(Allowed(3, {3, 3}) == "xxx|.xx|");
    assert(Allowed(2, {2, 2}) == "xx|.x|");
    assert(Allowed(3, {1, 1, 1}) == "x|x|x|");
}

// The skill gate's cadence without the budget: SkillDue, then SkillRan when the run goes ahead.
static bool SkillShouldRun(Pacing::SkillCadence& cadence, bool attached, int64_t tick, int64_t now, int64_t fallback,
                           bool spread = true)
{
    if (!Pacing::SkillDue(cadence, attached, tick, now, fallback, spread)) return false;
    Pacing::SkillRan(cadence, tick, now);
    return true;
}

// Skill zones run once per new tick, one iteration after the tick's own while the loop outruns
// the ticks, every frame while a zone is attached, and at least every fallback interval when
// physics stops.
static void CheckSkillCadence()
{
    Pacing::SkillCadence cadence;
    assert(SkillShouldRun(cadence, false, 10, 1000, 100));
    assert(!SkillShouldRun(cadence, false, 10, 1010, 100));
    assert(SkillShouldRun(cadence, true, 10, 1020, 100));
    assert(!SkillShouldRun(cadence, false, 10, 1030, 100));
    assert(!SkillShouldRun(cadence, false, 11, 1040, 100)); // tick 11's own iteration
    assert(SkillShouldRun(cadence, false, 11, 1043, 100));  // the next one runs it
    assert(!SkillShouldRun(cadence, false, 11, 1046, 100));
    assert(SkillShouldRun(cadence, true, 12, 1050, 100));   // an attached zone never waits
    assert(!SkillShouldRun(cadence, false, 12, 1149, 100));
    assert(SkillShouldRun(cadence, false, 12, 1150, 100));  // fallback while physics stops
    // At or below the tick rate every iteration brings a tick, and each one runs.
    Pacing::SkillCadence slow;
    for (int64_t i = 0; i < 6; ++i) assert(SkillShouldRun(slow, false, 100 + i, 2000 + 20 * i, 100));
    // A tick arriving while one waits runs at once: never later than one iteration.
    Pacing::SkillCadence mixed;
    assert(SkillShouldRun(mixed, false, 1, 0, 100));
    assert(!SkillShouldRun(mixed, false, 1, 3, 100));
    assert(!SkillShouldRun(mixed, false, 2, 6, 100));
    assert(SkillShouldRun(mixed, false, 3, 9, 100));
    // With the spread switched off (an A/B window), a tick's own iteration runs it, as before.
    Pacing::SkillCadence off;
    assert(SkillShouldRun(off, false, 1, 0, 100, false));
    assert(!SkillShouldRun(off, false, 1, 3, 100, false));
    assert(SkillShouldRun(off, false, 2, 6, 100, false));
}

static void CheckDueEvery()
{
    int64_t next = 0;
    assert(Pacing::DueEvery(next, 500, 33));
    assert(next == 533);
    assert(!Pacing::DueEvery(next, 532, 33));
    assert(Pacing::DueEvery(next, 533, 33));
    assert(next == 566);
}

static void CheckCallSiteStub()
{
    const uintptr_t stub = 0x140001000, helper = 0x7ff612345678, resume = 0x140200005;
    const auto bytes = Pacing::BuildCallSiteStub(stub, helper, resume);
    assert(bytes.size() == 17);
    assert(bytes[0] == 0x48 && bytes[1] == 0xb8);
    uint64_t encoded = 0;
    memcpy(&encoded, bytes.data() + 2, sizeof(encoded));
    assert(encoded == helper);
    assert(bytes[10] == 0xff && bytes[11] == 0xd0 && bytes[12] == 0xe9);
    int32_t displacement = 0;
    memcpy(&displacement, bytes.data() + 13, sizeof(displacement));
    assert(stub + 17 + displacement == resume);
}

static uintptr_t g_protectionTable = 0;
static int g_protectionCalls = 0;

static uintptr_t __fastcall FakeProtectionPass(uintptr_t table)
{
    g_protectionTable = table;
    ++g_protectionCalls;
    return 0x5678;
}

// The protection pass CALL skipped as the plugin skips it: MinHook's jump in place of the CALL
// goes to the next instruction, so the target never runs and the caller carries on.
static void CheckProtectionSkip()
{
    auto* memory = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    assert(memory);
    const uintptr_t invoker = uintptr_t(memory), target = invoker + 0x600;
    std::vector<uint8_t> call;
    Add(call, 0x48, 0x83, 0xec, 0x28);              // as at the game's CALL: RSP 16-aligned
    Add(call, 0x48, 0xb9); AddInt64(call, 0x1f08);  // mov rcx, table
    const uintptr_t site = invoker + call.size();
    AddRelativeBranch(call, invoker, target, 0xe8); // call target, five bytes
    Add(call, 0xb8); AddInt32(call, 0x1234);        // mov eax, 0x1234: the caller carries on
    Add(call, 0x48, 0x83, 0xc4, 0x28, 0xc3);        // add rsp, 0x28; ret
    std::vector<uint8_t> enter;                     // near target, as the game's function is
    Add(enter, 0x48, 0xb8); AddInt64(enter, reinterpret_cast<uintptr_t>(&FakeProtectionPass)); Add(enter, 0xff, 0xe0);
    memcpy(memory, call.data(), call.size());
    memcpy(reinterpret_cast<void*>(target), enter.data(), enter.size());
    DWORD old = 0;
    assert(VirtualProtect(memory, 0x1000, PAGE_EXECUTE_READ, &old));
    assert(FlushInstructionCache(GetCurrentProcess(), memory, 0x1000));
    const auto invoke = reinterpret_cast<uintptr_t (*)()>(invoker);
    g_protectionCalls = 0;
    assert(invoke() == 0x1234 && g_protectionCalls == 1 && g_protectionTable == 0x1f08);
    const auto initialized = MH_Initialize();
    assert(initialized == MH_OK || initialized == MH_ERROR_ALREADY_INITIALIZED);
    void* hooked = reinterpret_cast<void*>(site);
    assert(MH_CreateHook(hooked, reinterpret_cast<void*>(site + 5), nullptr) == MH_OK);
    assert(MH_EnableHook(hooked) == MH_OK);
    for (int i = 0; i < 3; ++i) assert(invoke() == 0x1234);
    assert(g_protectionCalls == 1);
    assert(MH_DisableHook(hooked) == MH_OK && MH_RemoveHook(hooked) == MH_OK);
    assert(invoke() == 0x1234 && g_protectionCalls == 2);
    if (initialized == MH_OK) assert(MH_Uninitialize() == MH_OK);
    assert(VirtualFree(memory, 0, MEM_RELEASE));
}

// Installation into a reserved stand-in image: only the matching guard bytes, whose CALL reaches
// the protected function, are skipped, and a site someone else hooked is left alone.
static void CheckProtectionSkipInstallation()
{
    const auto savedBase = g_gameModuleBase;
    const bool alternate = GameBuild::alternate.load();
    const uint64_t savedInstalled = Pacing::installed.load();
    const uint64_t bit = uint64_t(1) << ProtectionSkipBit;
    assert(GameBuild::Select(0x535a000, 0x58bef6d2));
    const auto initialized = MH_Initialize();
    assert(initialized == MH_OK || initialized == MH_ERROR_ALREADY_INITIALIZED);
    auto* image = static_cast<uint8_t*>(VirtualAlloc(nullptr, GameBuild::ImageSize(), MEM_RESERVE, PAGE_NOACCESS));
    assert(image);
    g_gameModuleBase = uintptr_t(image);
    uint8_t* page = image + (Pacing::ProtectionGuardRva & ~uintptr_t(4095));
    assert(((Pacing::ProtectionGuardRva + sizeof(Pacing::ProtectionCode) - 1) & ~uintptr_t(4095)) ==
           (Pacing::ProtectionGuardRva & ~uintptr_t(4095)));
    assert(VirtualAlloc(page, 4096, MEM_COMMIT, PAGE_READWRITE));
    memcpy(image + Pacing::ProtectionGuardRva, Pacing::ProtectionCode, sizeof(Pacing::ProtectionCode));
    DWORD old = 0;
    assert(VirtualProtect(page, 4096, PAGE_EXECUTE_READ, &old));
    const auto flip = [&](uintptr_t rva)
    {
        DWORD previous = 0;
        assert(VirtualProtect(image + rva, 1, PAGE_EXECUTE_READWRITE, &previous));
        image[rva] ^= 0x80;
        assert(VirtualProtect(image + rva, 1, previous, &previous));
    };
    auto* site = image + Pacing::ProtectionCallRva;
    assert(site == image + Pacing::ProtectionGuardRva + 10 && *site == 0xe8);
    Pacing::installed.fetch_and(~bit);
    // The guard's first byte, the CALL's displacement and the flag test after it.
    for (uintptr_t offset : {0, 12, int(sizeof(Pacing::ProtectionCode)) - 1})
    {
        flip(Pacing::ProtectionGuardRva + offset);
        Pacing::InstallProtectionSkip();
        flip(Pacing::ProtectionGuardRva + offset);
        assert(!(Pacing::installed.load() & bit) && *site == 0xe8);
    }
    assert(MH_CreateHook(site, reinterpret_cast<void*>(&FakeProtectionPass), nullptr) == MH_OK);
    Pacing::InstallProtectionSkip();
    assert(!(Pacing::installed.load() & bit));
    assert(MH_RemoveHook(site) == MH_OK); // the other hook was left in place
    Pacing::InstallProtectionSkip();
    assert((Pacing::installed.load() & bit) && *site == 0xe9);
    assert(MH_DisableHook(site) == MH_OK && MH_RemoveHook(site) == MH_OK);
    assert(!memcmp(image + Pacing::ProtectionGuardRva, Pacing::ProtectionCode, sizeof(Pacing::ProtectionCode)));
    Pacing::installed.store(savedInstalled);
    VirtualFree(image, 0, MEM_RELEASE);
    g_gameModuleBase = savedBase;
    GameBuild::Select(alternate ? 0x5252000 : 0x535a000, alternate ? 0x58bf0020 : 0x58bef6d2);
    if (initialized == MH_OK) assert(MH_Uninitialize() == MH_OK);
}

static float __fastcall FakeStep(uintptr_t) { return 1.0f; }
static float g_seenStep = 0;
static uintptr_t g_stepOwner = 0;
static uintptr_t __fastcall ReadStepTask(uintptr_t, uintptr_t, uintptr_t, uintptr_t)
{
    g_seenStep = Pacing::Elapsed::StepDetour(g_stepOwner);
    ++g_calls;
    return 5;
}

// A gated time-step task sees the real steps summed since its last run; every other read,
// and every read once it returns, gets the clock's own value.
static void CheckElapsedStep()
{
    using namespace Pacing::Elapsed;
    alignas(16) uint8_t clock[0xb0]{};
    const float frame = 0.004f;
    memcpy(clock + 0x90 + 0x14, &frame, 4);
    uintptr_t table[1] = {uintptr_t(clock)};
    uint8_t index[8]{};
    alignas(16) static uint8_t manager[0x1f20]{};
    const uintptr_t indices = uintptr_t(index), entries = uintptr_t(table);
    memcpy(manager + 0x1f18, &indices, 8);
    memcpy(manager + 0x1f08, &entries, 8);
    const auto savedManager = g_manager;
    const auto savedOriginal = stepOriginal;
    const auto savedRate = Pacing::qpcPerMs;
    const auto savedTask = stepTasks[0];
    g_manager = uintptr_t(manager);
    stepOriginal = &FakeStep;
    g_stepOwner = uintptr_t(clock) + 0x90;
    assert(ClockOwner() == g_stepOwner);
    assert(StepDetour(g_stepOwner) == 1.0f);
#ifdef THECREW_CPU_AB
    const uint64_t savedAlways = abAlways.load();
    abAlways.store(savedAlways | (uint64_t(1) << InputStepBit));
#endif
    StepTask& task = stepTasks[0];
    assert(task.callbackRva == 0x459c40);
    task.original = &ReadStepTask;
    task.pending = 0;
    task.nextRun = 0;
    Pacing::qpcPerMs = 1000000000;
    g_calls = 0;
    assert(StepGate<0>(0, 0, 0, 0) == 5 && g_calls == 1 && std::fabs(g_seenStep - 0.004f) < 1e-7f);
    assert(StepGate<0>(0, 0, 0, 0) == 0 && g_calls == 1);
    assert(StepGate<0>(0, 0, 0, 0) == 0 && g_calls == 1);
    task.nextRun = 0;
    assert(StepGate<0>(0, 0, 0, 0) == 5 && g_calls == 2 && std::fabs(g_seenStep - 0.012f) < 1e-6f);
    assert(StepDetour(g_stepOwner) == 1.0f);
    assert(StepDetour(g_stepOwner + 8) == 1.0f);

#ifdef THECREW_CPU_AB
    // With its bit off the task runs every call and reads the real getter.
    abAlways.store(savedAlways & ~(uint64_t(1) << InputStepBit));
    assert(StepGate<0>(0, 0, 0, 0) == 5 && g_calls == 3 && g_seenStep == 1.0f);
    abAlways.store(savedAlways);
#endif
    stepTasks[0] = savedTask;
    Pacing::qpcPerMs = savedRate;
    stepOriginal = savedOriginal;
    g_manager = savedManager;
}

// The countdown task's due run on a new tick's own iteration waits one iteration and then runs
// with the steps summed meanwhile; the input task never waits.
static void CheckStepSpread()
{
    using namespace Pacing::Elapsed;
    alignas(16) uint8_t clock[0xb0]{};
    const float frame = 0.004f;
    memcpy(clock + 0x90 + 0x14, &frame, 4);
    uintptr_t table[1] = {uintptr_t(clock)};
    uint8_t index[8]{};
    alignas(16) static uint8_t manager[0x1f20]{};
    alignas(16) static uint8_t data[0x300]{};
    const uintptr_t indices = uintptr_t(index), entries = uintptr_t(table);
    memcpy(manager + 0x1f18, &indices, 8);
    memcpy(manager + 0x1f08, &entries, 8);
    const auto savedManager = g_manager;
    const auto savedData = g_callbackData;
    const auto savedOriginal = stepOriginal;
    const auto savedRate = Pacing::qpcPerMs;
    g_manager = uintptr_t(manager);
    g_callbackData = uintptr_t(data);
    stepOriginal = &FakeStep;
    g_stepOwner = uintptr_t(clock) + 0x90;
    Pacing::qpcPerMs = 1000000000; // the 15 ms interval never elapses on its own here
    const auto tick = [](int64_t value) { memcpy(data + DataPhysicsTickCounterOffset, &value, 8); };
#ifdef THECREW_CPU_AB
    const uint64_t savedAlways = abAlways.load();
    abAlways.store(savedAlways | (uint64_t(1) << CountdownStepBit) | (uint64_t(1) << InputStepBit));
#endif
    assert(stepTasks[0].callbackRva == 0x459c40 && stepTasks[0].slot == 0);
    assert(stepTasks[1].callbackRva == 0x4c66a0 && stepTasks[1].slot == 1);
    assert(stepTasks[2].callbackRva == 0x2cb180 && stepTasks[2].slot == 2);
    StepTask task = stepTasks[1];
    task.original = &ReadStepTask;
    task.nextRun = 0;
    task.pending = task.pendingMenu = 0;
    task.spread = {};
    g_calls = 0;
    tick(1);
    assert(RunStepTask(task, 0, 0, 0, 0) == 5 && g_calls == 1);   // first call
    assert(RunStepTask(task, 0, 0, 0, 0) == 0 && g_calls == 1);   // within the interval, calm
    task.nextRun = 0;                                              // due again
    tick(2);
    assert(RunStepTask(task, 0, 0, 0, 0) == 0 && g_calls == 1);   // tick 2's own iteration waits
    assert(RunStepTask(task, 0, 0, 0, 0) == 5 && g_calls == 2);   // the next iteration runs it
    assert(std::fabs(g_seenStep - 0.012f) < 1e-6f);               // with the steps of all three calls
    task.nextRun = 0;
    tick(3);
    assert(RunStepTask(task, 0, 0, 0, 0) == 0 && g_calls == 2);   // waits
    tick(4);
    assert(RunStepTask(task, 0, 0, 0, 0) == 5 && g_calls == 3);   // the next tick at once: no second wait
    // At five iterations per tick, a slot-2 run (the UI task's slot, here on the countdown's
    // path) due on the tick's own iteration waits two iterations and then takes the steps of
    // every call since the last run.
    task.slot = stepTasks[2].slot;
    task.spread = {};
    tick(20);
    for (int i = 0; i < 5; ++i) assert(RunStepTask(task, 0, 0, 0, 0) == 0);
    task.nextRun = 0;
    tick(21);
    for (int i = 0; i < 2; ++i) assert(RunStepTask(task, 0, 0, 0, 0) == 0 && g_calls == 3);
    assert(RunStepTask(task, 0, 0, 0, 0) == 5 && g_calls == 4);
    assert(std::fabs(g_seenStep - 0.032f) < 1e-6f);
    assert(RunStepTask(task, 0, 0, 0, 0) == 0 && g_calls == 4);
#ifdef THECREW_CPU_AB
    // With its slot switch off (an A/B window) it takes slot 1, as before.
    abAlways.store(abAlways.load() & ~(uint64_t(1) << HudSlotBit));
    task.nextRun = 0;
    tick(22);
    assert(RunStepTask(task, 0, 0, 0, 0) == 0 && g_calls == 4);
    assert(RunStepTask(task, 0, 0, 0, 0) == 5 && g_calls == 5);
    abAlways.store(abAlways.load() | (uint64_t(1) << HudSlotBit));
#endif
    // The input task runs on a tick's own iteration as before.
    StepTask input = stepTasks[0];
    input.original = &ReadStepTask;
    input.nextRun = 0;
    input.pending = input.pendingMenu = 0;
    input.spread = {};
    g_calls = 0;
    tick(30);
    for (int i = 0; i < 4; ++i) RunStepTask(input, 0, 0, 0, 0);
    assert(g_calls == 1);
    input.nextRun = 0;
    tick(31);
    assert(RunStepTask(input, 0, 0, 0, 0) == 5 && g_calls == 2);
#ifdef THECREW_CPU_AB
    abAlways.store(savedAlways);
#endif
    Pacing::qpcPerMs = savedRate;
    stepOriginal = savedOriginal;
    g_callbackData = savedData;
    g_manager = savedManager;
}

// The store service's update (SvcMarketplace) is a slot-1 time-step task beside the input task.
// With no menu showing it skips within its interval; while a menu may be showing, the menu
// signal is stale or missing, or its switch is off, it runs every call, and each run sees the
// steps summed since the last one.
static void CheckMarketplaceStep()
{
    using namespace Pacing::Elapsed;
    alignas(16) uint8_t clock[0xb0]{};
    const float frame = 0.004f;
    memcpy(clock + 0x90 + 0x14, &frame, 4);
    uintptr_t table[1] = {uintptr_t(clock)};
    uint8_t index[8]{};
    alignas(16) static uint8_t manager[0x1f20]{};
    alignas(16) static uint8_t data[0x300]{};
    const uintptr_t indices = uintptr_t(index), entries = uintptr_t(table);
    memcpy(manager + 0x1f18, &indices, 8);
    memcpy(manager + 0x1f08, &entries, 8);
    const auto savedManager = g_manager;
    const auto savedData = g_callbackData;
    const auto savedOriginal = stepOriginal;
    const auto savedRate = Pacing::qpcPerMs;
    MenuActivity::State* const savedActivity = MenuActivity::state;
    g_manager = uintptr_t(manager);
    g_callbackData = uintptr_t(data);
    stepOriginal = &FakeStep;
    g_stepOwner = uintptr_t(clock) + 0x90;
    Pacing::qpcPerMs = 1000000000; // the 15 ms interval never elapses on its own here
#ifdef THECREW_CPU_AB
    // Released: a test build without a control file gates it.
    assert((ReleaseBits >> MarketplaceStepBit) & 1);
    const uint64_t savedAlways = abAlways.load();
    abAlways.store(savedAlways | (uint64_t(1) << MarketplaceStepBit));
#endif
    const StepTask* entry = nullptr;
    for (const StepTask& candidate : stepTasks)
        if (candidate.callbackRva == 0x343670) entry = &candidate;
    assert(entry && entry->listOffset == 0x268 && entry->bit == MarketplaceStepBit && entry->slot == 1);
    assert(entry->menus && !entry->ui && entry->size == 5 && entry->code[0] == 0xe9);
    for (const StepTask& other : stepTasks) assert(&other == entry || !other.menus);
    const auto stepNear = [](float value, float expected) { return std::fabs(value - expected) < 1e-6f; };
    StepTask task = *entry;
    task.original = &ReadStepTask;
    task.nextRun = 0;
    task.pending = task.pendingMenu = 0;
    task.spread = {};
    MenuActivity::State published{};
    MenuActivity::state = &published;
    const auto closed = [&] { published.decided.store(GetTickCount64()); published.active.store(0); };
    closed();
    g_calls = 0;
    assert(RunStepTask(task, 0, 0, 0, 0) == 5 && g_calls == 1 && stepNear(g_seenStep, 0.004f)); // first call
    assert(RunStepTask(task, 0, 0, 0, 0) == 0 && g_calls == 1);                            // within the interval
    assert(RunStepTask(task, 0, 0, 0, 0) == 0 && g_calls == 1);
    // A menu that may be showing runs it at once, with the steps of the skipped calls too.
    published.active.store(GetTickCount64());
    assert(RunStepTask(task, 0, 0, 0, 0) == 5 && g_calls == 2 && stepNear(g_seenStep, 0.012f));
    assert(RunStepTask(task, 0, 0, 0, 0) == 5 && g_calls == 3 && stepNear(g_seenStep, 0.004f));
    closed();
    assert(RunStepTask(task, 0, 0, 0, 0) == 0 && g_calls == 3);
    // A publisher that has not decided recently, or none at all, counts as a menu.
    published.decided.store(GetTickCount64() - MenuActivity::kStaleMs - 100);
    assert(RunStepTask(task, 0, 0, 0, 0) == 5 && g_calls == 4 && stepNear(g_seenStep, 0.008f));
    MenuActivity::state = nullptr;
    assert(RunStepTask(task, 0, 0, 0, 0) == 5 && g_calls == 5);
    MenuActivity::state = &published;
    closed();
    assert(RunStepTask(task, 0, 0, 0, 0) == 0 && g_calls == 5);
    // Once due, it runs on the interval again.
    task.nextRun = 0;
    assert(RunStepTask(task, 0, 0, 0, 0) == 5 && g_calls == 6 && stepNear(g_seenStep, 0.008f));
    assert(StepDetour(g_stepOwner) == 1.0f);
#ifdef THECREW_CPU_AB
    // With its bit off it runs every call and reads the real getter.
    abAlways.store(savedAlways & ~(uint64_t(1) << MarketplaceStepBit));
    assert(RunStepTask(task, 0, 0, 0, 0) == 5 && g_calls == 7 && g_seenStep == 1.0f);
    assert(RunStepTask(task, 0, 0, 0, 0) == 5 && g_calls == 8 && g_seenStep == 1.0f);
    abAlways.store(savedAlways);
#endif
    MenuActivity::state = savedActivity;
    Pacing::qpcPerMs = savedRate;
    stepOriginal = savedOriginal;
    g_callbackData = savedData;
    g_manager = savedManager;
}

// The load budget: the frame-window median, a once-a-second heavy window found, confirmed and
// dropped, the reactive and periodic waits with their limits, and the skill's tick guard.
static void CheckBudget()
{
    using namespace Budget;
    const int64_t savedRate = perMs;
    perMs = 1000; // one tick per microsecond
    Window w;
    int64_t t = 1000000;
    const auto handoff = [&](int64_t length) { t += length; Sync(w, t); };
    Sync(w, t);
    for (int i = 0; i < 2000; ++i) handoff(3000);
    assert(w.typical == 3000 && !w.period && !w.predicted);
    handoff(60000); // over 50 ms (a menu or loading): ignored
    assert(w.typical == 3000);
    handoff(3000);
    handoff(4000);  // heavy: over 3000 + 700
    const int64_t first = t;
    assert(!w.period && w.heavy[(w.next - 1) % std::size(w.heavy)] == first);
    handoff(3600);  // not heavy
    assert(w.heavy[(w.next - 1) % std::size(w.heavy)] == first);
    // Heavy again 1000.15 ms later: the rhythm is found and the next one predicted.
    while (t + 3000 < first + 1000150 - 4000) handoff(3000);
    handoff(first + 1000150 - t);
    assert(t == first + 1000150 && w.period == 1000150 && w.predicted == t + 1000150);
    const int64_t predicted = w.predicted;
    // Far from it nothing waits; a window expected to end within 3 ms of it does, until 10 ms.
    Waiter gate;
    while (t + 3000 < predicted - 9000) handoff(3000);
    assert(!Hold(gate, w, t + 200));
    while (t + w.typical < predicted - 2000) handoff(3000);
    assert(t + w.typical >= predicted - 2000 && t + w.typical < predicted + 1000);
    assert(Hold(gate, w, t + 200) && gate.heldSince == t + 200);
    assert(Hold(gate, w, t + 400) && gate.heldSince == t + 200);
    assert(!Hold(gate, w, t + 10200) && !gate.heldSince); // the 10 ms limit
    // The heavy window arrives within 3 ms of the prediction: confirmed, next one a period later.
    handoff(4500);
    assert(t >= predicted - 3000 && t <= predicted + 3000);
    assert(w.predicted == t + 1000150 && w.misses == 0);
    assert(!Hold(gate, w, t + 200));
    // Four predicted windows that are not heavy drop the rhythm; the first miss keeps it.
    const int64_t next = w.predicted;
    while (t < next + 3500) handoff(3000);
    assert(w.period && w.predicted == next + 1000150 && w.misses == 1);
    while (w.period) handoff(3000);
    assert(!w.predicted && t > next + 3 * 1000150);
    // Reactive: a due run waits once when the time since the handoff is 0.5 ms over the usual.
    Waiter reactive;
    for (int i = 0; i < 400; ++i) Observe(reactive, w, w.seen + 800);
    assert(reactive.typical == 800);
    assert(!Hold(reactive, w, w.seen + 1250));  // within the margin
    assert(Hold(reactive, w, w.seen + 1400) && reactive.waited);
    assert(!Hold(reactive, w, w.seen + 1400));  // that run then goes ahead
    assert(!reactive.waited && !reactive.heldSince);
    assert(Hold(reactive, w, w.seen + 1400));   // a new due run may wait again
    // Limits: past 50 ms into a window, about 80 FPS or below, and before Maintain set the rate.
    assert(!Hold(reactive, w, w.seen + 60000));
    Window slow = w;
    slow.typical = 16000;
    assert(!Hold(reactive, slow, slow.seen + 20000));
    perMs = 0;
    assert(!Hold(reactive, w, w.seen + 1400));
    Sync(w, t + 3000);
    assert(w.seen == t);
    perMs = 1000;
    // Before any handoff nothing waits, and a gate's position is not tracked.
    Window none;
    Waiter fresh;
    Observe(fresh, none, 5000);
    assert(!fresh.typical && !Hold(fresh, none, 5000));
    // A skill run may wait only while the next iteration keeps its tick period.
    TickSpread spread;
    spread.period = 5;
    spread.position = 1;
    assert(Pacing::SkillMayWait(spread));
    spread.position = 2;
    assert(Pacing::SkillMayWait(spread));
    spread.position = 3;
    assert(!Pacing::SkillMayWait(spread));
    spread.period = 2;
    spread.position = 0;
    assert(!Pacing::SkillMayWait(spread));
    perMs = savedRate;
    puts("PASS: load budget window median, once-a-second rhythm, reactive and periodic waits and their limits");
}

// The step gate's wiring: a due run in a frame already past its usual position waits one iteration
// and then runs with both calls' steps; in a test build with bit 25 off it runs at once.
static void CheckBudgetWiring()
{
    using namespace Pacing::Elapsed;
    alignas(16) uint8_t clock[0xb0]{};
    const float frame = 0.004f;
    memcpy(clock + 0x90 + 0x14, &frame, 4);
    uintptr_t table[1] = {uintptr_t(clock)};
    uint8_t index[8]{};
    alignas(16) static uint8_t manager[0x1f20]{};
    alignas(16) static uint8_t data[0x300]{};
    const uintptr_t indices = uintptr_t(index), entries = uintptr_t(table);
    memcpy(manager + 0x1f18, &indices, 8);
    memcpy(manager + 0x1f08, &entries, 8);
    const auto savedManager = g_manager;
    const auto savedData = g_callbackData;
    const auto savedOriginal = stepOriginal;
    const auto savedRate = Pacing::qpcPerMs;
    const auto savedBudgetRate = Budget::perMs;
    const auto windowBefore = Budget::window;
    const auto savedHandoff = g_renderHandoffQpc.load();
#ifdef THECREW_CPU_AB
    const uint64_t savedAlways = abAlways.load();
    abAlways.store(savedAlways | (uint64_t(1) << CountdownStepBit) | (uint64_t(1) << BudgetBit));
#endif
    g_manager = uintptr_t(manager);
    g_callbackData = uintptr_t(data);
    stepOriginal = &FakeStep;
    g_stepOwner = uintptr_t(clock) + 0x90;
    Pacing::qpcPerMs = 1000000000; // the 15 ms interval never elapses on its own here
    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    Budget::perMs = frequency.QuadPart / 1000;
    // A frame window that began 5 ms ago, with a usual window of 3 ms.
    const int64_t handoff = Pacing::Now() - 5 * Budget::perMs;
    g_renderHandoffQpc.store(handoff);
    Budget::window = {};
    Budget::window.seen = handoff;
    Budget::window.typical = 3 * Budget::perMs;
    StepTask task = stepTasks[1];
    task.original = &ReadStepTask;
    task.slot = 0;
    task.nextRun = 0;
    task.pending = task.pendingMenu = 0;
    task.spread = {};
    task.waiter = {};
    task.waiter.typical = 1; // this gate usually runs right after the handoff
    g_calls = 0;
    assert(RunStepTask(task, 0, 0, 0, 0) == 0 && g_calls == 0);   // due, in a heavy frame: waits
    assert(task.waiter.waited);
    assert(RunStepTask(task, 0, 0, 0, 0) == 5 && g_calls == 1);   // the next iteration runs it
    assert(std::fabs(g_seenStep - 0.008f) < 1e-6f);               // with both calls' steps
    assert(!task.waiter.waited && !task.waiter.heldSince);
#ifdef THECREW_CPU_AB
    abAlways.store(abAlways.load() & ~(uint64_t(1) << BudgetBit));
    task.nextRun = 0;
    assert(RunStepTask(task, 0, 0, 0, 0) == 5 && g_calls == 2);   // switched off: runs at once
    abAlways.store(savedAlways);
#endif
    g_renderHandoffQpc.store(savedHandoff);
    Budget::window = windowBefore;
    Budget::perMs = savedBudgetRate;
    Pacing::qpcPerMs = savedRate;
    stepOriginal = savedOriginal;
    g_callbackData = savedData;
    g_manager = savedManager;
    puts("PASS: a due step run waits one iteration in a heavy frame, then runs with the summed steps");
}

// A UI manager with one movie, its input handler, one binding to one action, and the mouse
// table, laid out as the UI task's input pass reads them.
struct FakeUi
{
    alignas(16) uint8_t ui[0x440]{};
    alignas(16) uint8_t movie[0xc0]{};
    alignas(16) uint8_t handler[0x100]{};
    alignas(16) uint8_t context[0x20]{};
    alignas(16) uint8_t action[0x20]{};
    alignas(16) uint8_t state[0x48]{};
    alignas(16) uint8_t binding[16]{};
    alignas(16) uint8_t mouse[0x18 * 5]{};
    alignas(16) uint8_t mouseState[0x48]{};
    uintptr_t movies[1]{};
    // The input tree: manager table entry (index byte 1) +0x68 -> root -> maps -> states.
    alignas(16) uint8_t inputEntry[0x70]{};
    alignas(16) uint8_t inputRoot[0x60]{};
    alignas(16) uint8_t inputMap[0x58]{};
    alignas(16) uint8_t treeState[0x48]{};
    uintptr_t maps[1]{};
    uintptr_t states[1]{};
    uintptr_t table[2]{};
    uint8_t indices[8]{};
};

template <typename T>
static void Put(uint8_t* base, size_t offset, T value)
{
    memcpy(base + offset, &value, sizeof(T));
}

static void Wire(FakeUi& f)
{
    f = FakeUi{};
    f.movies[0] = uintptr_t(f.movie);
    Put(f.ui, 0x430, uintptr_t(f.movies));
    Put<uint32_t>(f.ui, 0x438, 1);
    Put(f.movie, 0x68, uintptr_t(f.handler));
    f.movie[8] = 1;
    Put(f.handler, 0x20, uintptr_t(f.binding));
    Put<uint32_t>(f.handler, 0x28, 1);
    Put(f.binding, 0, uintptr_t(f.action));
    f.binding[12] = 1;
    Put(f.action, 0, uintptr_t(f.context));
    Put(f.action, 8, uintptr_t(f.state));
    f.action[0x10] = f.action[0x12] = 1;
    f.context[0x10] = f.context[0x11] = 1;
    f.state[0x41] = 1;
    for (int i = 0; i < 5; ++i) Put<int32_t>(f.mouse, size_t(i) * 0x18, i);
    f.mouseState[0x41] = 1;
    f.indices[1] = 1;
    f.table[1] = uintptr_t(f.inputEntry);
    Put(f.inputEntry, 0x68, uintptr_t(f.inputRoot));
    f.maps[0] = uintptr_t(f.inputMap);
    Put(f.inputRoot, 0x50, uintptr_t(f.maps));
    Put<uint32_t>(f.inputRoot, 0x58, 1);
    f.states[0] = uintptr_t(f.treeState);
    Put(f.inputMap, 0x48, uintptr_t(f.states));
    Put<uint32_t>(f.inputMap, 0x50, 1);
    f.treeState[0x41] = 1;
}

static void UseManager(FakeUi& f, uint8_t* manager)
{
    Put(manager, 0x1f18, uintptr_t(f.indices));
    Put(manager, 0x1f08, uintptr_t(f.table));
}

static void UseMouseEntry(FakeUi& f, int entry)
{
    for (int i = 0; i < 5; ++i) Put(f.mouse, size_t(i) * 0x18 + 0x10, uintptr_t(i == entry ? f.mouseState : nullptr));
}

// The UI gate runs the task as native on exactly the frames where its input pass would send
// a movie an event, and whenever the input state cannot be read.
static void CheckUiInput()
{
    using namespace Pacing::Elapsed::UiInput;
    static FakeUi f;
    alignas(16) static uint8_t manager[0x1f20]{};
    Wire(f);
    UseManager(f, manager);
    // Earlier suites may leave the cursor hook's last map pointing at a finished fixture.
    const uintptr_t savedMap = IntegratedController::MapCursor::lastOwner.exchange(0);
    const uintptr_t savedTable = mouseTable;
    const auto savedManager = g_manager;
    const auto savedRate = Pacing::qpcPerMs;
    g_manager = uintptr_t(manager);
    mouseTable = uintptr_t(f.mouse);
    Pacing::qpcPerMs = 1000;
    suspendedUntil = 0;
    const int64_t now = 5000000, second = 1000 * Pacing::qpcPerMs;
    const uintptr_t ui = uintptr_t(f.ui);

    assert(Scan(ui, now) == Skip);
    // A press binding sends on the press flag only while the held flag is clear.
    f.state[0] = 1;
    assert(Scan(ui, now) == Keys);
    f.state[0x34] = 1;
    assert(Scan(ui, now) == Skip);
    // A release binding sends on the release flag only while the held flag is set.
    f.state[0] = 0;
    f.binding[12] = 0;
    f.state[0x40] = 1;
    assert(Scan(ui, now) == Keys);
    f.state[0x34] = 0;
    assert(Scan(ui, now) == Skip);
    f.state[0x34] = 1;
    // A disabled context, action, state or movie input sends nothing.
    f.context[0x11] = 0;
    assert(Scan(ui, now) == Skip);
    f.context[0x11] = 1;
    f.action[0x12] = 0;
    assert(Scan(ui, now) == Skip);
    f.action[0x12] = 1;
    f.state[0x41] = 0;
    assert(Scan(ui, now) == Skip);
    f.state[0x41] = 1;
    f.movie[8] = 0;
    assert(Scan(ui, now) == Skip);
    f.movie[8] = 1;
    assert(Scan(ui, now) == Keys);
    f.state[0x40] = 0;
    assert(Scan(ui, now) == Skip);

    // A held stick direction sends every frame, from a complete group of four only.
    Put<uint32_t>(f.handler, 0x28, 0);
    for (int i = 0; i < 3; ++i) Put(f.handler, 0xe0 + size_t(i) * 8, uintptr_t(f.action));
    assert(Scan(ui, now) == Skip);
    Put(f.handler, 0xe0 + 3 * 8, uintptr_t(f.action));
    assert(Scan(ui, now) == Sticks);
    f.state[0x34] = 0;
    assert(Scan(ui, now) == Skip);

    // Mouse events count only for a movie with its cursor flag.
    UseMouseEntry(f, 3);
    f.mouseState[0x34] = 1;
    assert(Scan(ui, now) == Skip);
    f.movie[2] = 1;
    assert(Scan(ui, now) == Mouse);
    f.mouseState[0x34] = 0;
    assert(Scan(ui, now) == Skip);
    f.movie[4] = 1;
    assert(Scan(ui, now) == Mouse);
    f.movie[4] = 0;
    UseMouseEntry(f, 4);
    Put(f.mouseState, 0x30, 1.0f);
    assert(Scan(ui, now) == Mouse);
    Put(f.mouseState, 0x30, 0.0f);
    assert(Scan(ui, now) == Skip);
    UseMouseEntry(f, 1);
    f.mouseState[0] = 1;
    assert(Scan(ui, now) == Mouse);
    f.mouseState[0] = 0;
    f.mouseState[0x34] = 1;
    f.mouseState[0x40] = 1;
    assert(Scan(ui, now) == Mouse);
    f.mouseState[0x40] = 0;
    assert(Scan(ui, now) == Skip);
    f.mouseState[0x41] = 0;
    f.mouseState[0] = 1;
    f.mouseState[0x34] = 0;
    assert(Scan(ui, now) == Skip);
    f.movie[2] = 0;

    // A movie that takes text keeps the task native while the game accepts typing.
    f.movie[0xb0] = 0x80;
    assert(Scan(ui, now) == Skip);
    manager[0x1a8a] = 1;
    assert(Scan(ui, now) == Text);
    f.movie[8] = 0;
    assert(Scan(ui, now) == Skip);
    f.movie[8] = 1;
    f.movie[0xb0] = 0;
    manager[0x1a8a] = 0;

    // Implausible counts and unreadable pointers run the task as native.
    Put<uint32_t>(f.ui, 0x438, MaxMovies + 1);
    assert(Scan(ui, now) == Unreadable);
    Put<uint32_t>(f.ui, 0x438, 1);
    assert(Scan(0, now) == Unreadable);
    // A fault suspends reading for a second and forgets the map pointer.
    IntegratedController::MapCursor::lastOwner.store(0x10);
    Put(f.handler, 0x30, uintptr_t(0x10));
    Put<uint32_t>(f.handler, 0x38, 1);
    assert(Scan(ui, now) == Unreadable);
    assert(IntegratedController::MapCursor::lastOwner.load() == 0);
    Put<uint32_t>(f.handler, 0x38, 0);
    assert(Scan(ui, now + second - 1) == Unreadable);
    assert(Scan(ui, now + second) == Skip);
    suspendedUntil = 0;
    assert(Scan(ui, now) == Skip);

    // Any enabled input state's change flag runs it: game code reads states directly.
    f.treeState[0] = 1;
    assert(Scan(ui, now) == InputEdge);
    f.treeState[0x41] = 0;
    assert(Scan(ui, now) == Skip);
    f.treeState[0x41] = 1;
    f.treeState[0] = 0;
    f.treeState[0x40] = 1;
    f.treeState[0x34] = 1;
    assert(Scan(ui, now) == Skip);
    f.treeState[0x40] = 0;
    f.treeState[0x34] = 0;
    // A missing or implausible input tree runs it as native.
    Put<uint32_t>(f.inputMap, 0x50, MaxStates + 1);
    assert(Scan(ui, now) == Unreadable);
    Put<uint32_t>(f.inputMap, 0x50, 1);
    Put<uint32_t>(f.inputRoot, 0x58, MaxMaps + 1);
    assert(Scan(ui, now) == Unreadable);
    Put<uint32_t>(f.inputRoot, 0x58, 1);
    Put(f.inputEntry, 0x68, uintptr_t(0));
    assert(Scan(ui, now) == Unreadable);
    Put(f.inputEntry, 0x68, uintptr_t(f.inputRoot));
    f.states[0] = 0;
    assert(Scan(ui, now) == Unreadable);
    f.states[0] = uintptr_t(f.treeState);
    assert(Scan(ui, now) == Skip);

    // The world map the cursor hook last saw runs it while open, by the map task's own test,
    // for a second after the hook's last step.
    alignas(16) static uint8_t map[0xb00]{};
    const int64_t savedSeen = IntegratedController::MapCursor::lastSeen.load();
    IntegratedController::MapCursor::lastOwner.store(uintptr_t(map));
    IntegratedController::MapCursor::lastSeen.store(now);
    assert(Scan(ui, now) == Skip);
    map[0xaf1] = 1;
    assert(Scan(ui, now) == Skip);
    Put(map, 0x588, uintptr_t(map));
    assert(Scan(ui, now) == Map);
    assert(Scan(ui, now + second) == Map);
    assert(Scan(ui, now + second + 1) == Skip);
    map[0xaf0] = 1;
    assert(Scan(ui, now) == Skip);
    map[0xaf0] = 0;
    map[0xaf1] = 0;
    assert(Scan(ui, now) == Skip);
    IntegratedController::MapCursor::lastOwner.store(savedMap);
    IntegratedController::MapCursor::lastSeen.store(savedSeen);

    // The code check's hash is FNV-1a 64.
    const uint8_t letter[] = {'a'};
    assert(Fnv1a(letter, 0) == 0xcbf29ce484222325ull);
    assert(Fnv1a(letter, 1) == 0xaf63dc4c8601ec8cull);

    mouseTable = savedTable;
    g_manager = savedManager;
    Pacing::qpcPerMs = savedRate;
}

static float g_seenMenu = 0;
static uintptr_t g_menuOwner = 0;
static uintptr_t __fastcall ReadBothSteps(uintptr_t, uintptr_t, uintptr_t, uintptr_t)
{
    g_seenStep = Pacing::Elapsed::StepDetour(g_stepOwner);
    g_seenMenu = Pacing::Elapsed::StepDetour(g_menuOwner);
    ++g_calls;
    return 6;
}

static bool Near(float value, float expected)
{
    return std::fabs(value - expected) < 1e-6f;
}

// The UI gate sums both clocks, runs at once on an input frame and every frame while the game
// clock is stopped; a task without the UI flag never touches the menu clock.
static void CheckUiElapsed()
{
    using namespace Pacing::Elapsed;
    alignas(16) uint8_t clock[0xb0]{};
    const float gameStep = 0.004f, menuStep = 0.005f, stopped = 0.0f;
    memcpy(clock + GameClockOffset + 0x14, &gameStep, 4);
    memcpy(clock + MenuClockOffset + 0x14, &menuStep, 4);
    alignas(16) static uint8_t manager[0x1f20]{};
    static FakeUi f;
    Wire(f);
    f.table[0] = uintptr_t(clock);
    UseManager(f, manager);
    const uintptr_t savedMap = IntegratedController::MapCursor::lastOwner.exchange(0);
    const auto savedManager = g_manager;
    const auto savedOriginal = stepOriginal;
    const auto savedRate = Pacing::qpcPerMs;
    const auto savedTable = UiInput::mouseTable;
    g_manager = uintptr_t(manager);
    stepOriginal = &FakeStep;
    Pacing::qpcPerMs = 1000000000;
    UiInput::mouseTable = uintptr_t(f.mouse);
    UiInput::suspendedUntil = 0;
    g_stepOwner = uintptr_t(clock) + GameClockOffset;
    g_menuOwner = uintptr_t(clock) + MenuClockOffset;
    assert(ClockOwner() == g_stepOwner);
    assert(MenuClock(g_stepOwner) == g_menuOwner);
    assert(MenuClock(0) == 0);
#ifdef THECREW_CPU_AB
    // Released: a build without a control file gates the UI task.
    assert((ReleaseBits >> HudStepBit) & 1);
    const uint64_t savedAlways = abAlways.load();
    abAlways.store(savedAlways | (uint64_t(1) << HudStepBit));
#endif
    // The release table carries the UI task, flagged as the UI.
    const StepTask* released = nullptr;
    for (const StepTask& entry : stepTasks)
        if (entry.callbackRva == 0x2cb180) released = &entry;
    assert(released && released->ui && released->listOffset == 0x340 && released->bit == HudStepBit);
    StepTask task = {0x340, 0x2cb180, HudCode, sizeof(HudCode), HudStepBit, true};
    task.original = &ReadBothSteps;
    const uintptr_t ui = uintptr_t(f.ui);
    g_calls = 0;
    // Each frame the gate reads the UI state is published for other plugins' menu hooks
    // (shared/MenuActivity.h); only menus, a pause, the map or unreadable state count as active.
    MenuActivity::State* const savedActivity = MenuActivity::state;
    MenuActivity::State published{};
    MenuActivity::state = &published;
    for (int reason = 0; reason < UiInput::ReasonCount; ++reason)
        assert(UiInput::ShowsMenu(UiInput::Reason(reason)) ==
            (reason != UiInput::Skip && reason != UiInput::InputEdge && reason != UiInput::Timer));

    assert(RunStepTask(task, ui, 0, 0, 0) == 6 && g_calls == 1);
    assert(Near(g_seenStep, 0.004f) && Near(g_seenMenu, 0.005f));
    assert(published.decided.load() == 0); // An interval frame reads nothing.
    assert(RunStepTask(task, ui, 0, 0, 0) == 0 && g_calls == 1);
    assert(published.decided.load() != 0 && published.active.load() == 0);
    assert(RunStepTask(task, ui, 0, 0, 0) == 0 && g_calls == 1);
    // A press runs it on its own frame, with both clocks' time since the last run.
    f.state[0] = 1;
    assert(RunStepTask(task, ui, 0, 0, 0) == 6 && g_calls == 2);
    assert(Near(g_seenStep, 0.012f) && Near(g_seenMenu, 0.015f));
    assert(published.active.load() != 0); // A menu movie's bound press is a menu.
    f.state[0] = 0;
    assert(RunStepTask(task, ui, 0, 0, 0) == 0 && g_calls == 2);
    published.active.store(0);
    // A stopped game clock runs it every frame; the menu clock keeps its sum.
    memcpy(clock + GameClockOffset + 0x14, &stopped, 4);
    assert(RunStepTask(task, ui, 0, 0, 0) == 6 && g_calls == 3);
    assert(published.active.load() != 0 && published.active.load() == published.decided.load());
    assert(Near(g_seenStep, 0.004f) && Near(g_seenMenu, 0.010f));
    assert(RunStepTask(task, ui, 0, 0, 0) == 6 && g_calls == 4);
    assert(g_seenStep == 0.0f && Near(g_seenMenu, 0.005f));
    // Once it returns, every reader gets the real getter again.
    assert(StepDetour(g_stepOwner) == 1.0f && StepDetour(g_menuOwner) == 1.0f);

    // Unreadable input state runs it too.
    memcpy(clock + GameClockOffset + 0x14, &gameStep, 4);
    Put<uint32_t>(f.ui, 0x438, UiInput::MaxMovies + 1);
    assert(RunStepTask(task, ui, 0, 0, 0) == 6 && g_calls == 5);
    Put<uint32_t>(f.ui, 0x438, 1);
    assert(RunStepTask(task, ui, 0, 0, 0) == 0 && g_calls == 5);

    // Without the UI flag, input does not run the task and the menu clock reads as real.
    StepTask plain = task;
    plain.ui = false;
    plain.nextRun = 0;
    plain.pending = plain.pendingMenu = 0;
    assert(RunStepTask(plain, ui, 0, 0, 0) == 6 && g_calls == 6);
    assert(Near(g_seenStep, 0.004f) && g_seenMenu == 1.0f);
    published.decided.store(0); published.active.store(0);
    f.state[0] = 1;
    assert(RunStepTask(plain, ui, 0, 0, 0) == 0 && g_calls == 6);
    f.state[0] = 0;
    assert(published.decided.load() == 0); // Only the UI task publishes.

#ifdef THECREW_CPU_AB
    // With its bit off the task runs every call and reads the real getter.
    abAlways.store(savedAlways & ~(uint64_t(1) << HudStepBit));
    assert(RunStepTask(task, ui, 0, 0, 0) == 6 && g_calls == 7 && g_seenStep == 1.0f && g_seenMenu == 1.0f);
    abAlways.store(savedAlways);
#endif
    // An input state's edge runs the task as native, but driving makes those, so it is not a menu.
    published.decided.store(0); published.active.store(0);
    const auto callsBeforeEdge = g_calls;
    task.nextRun = INT64_MAX; // Within the interval, so the gate reads the state.
    f.treeState[0] = 1;
    assert(RunStepTask(task, ui, 0, 0, 0) == 6 && g_calls == callsBeforeEdge + 1);
    assert(published.decided.load() != 0 && published.active.load() == 0);
    f.treeState[0] = 0;
    assert(RunStepTask(task, ui, 0, 0, 0) == 0 && published.active.load() == 0);
    MenuActivity::state = savedActivity;
    UiInput::mouseTable = savedTable;
    IntegratedController::MapCursor::lastOwner.store(savedMap);
    Pacing::qpcPerMs = savedRate;
    stepOriginal = savedOriginal;
    g_manager = savedManager;
}

namespace Lookup
{
using namespace IntegratedController::TaskGate::Pacing::PermutationLookup;

static uint32_t Reference(const Entry* entries, uint32_t count, uint64_t key)
{
    const Entry* it = std::lower_bound(entries, entries + count, key, [](const Entry& entry, uint64_t value) { return entry.key < value; });
    return it != entries + count && it->key == key ? uint32_t(it - entries) : NotFound;
}

static uint64_t g_random = 0x9e3779b97f4a7c15ull;
static uint64_t Random()
{
    g_random ^= g_random << 13;
    g_random ^= g_random >> 7;
    g_random ^= g_random << 17;
    return g_random;
}

static void Sorted(std::vector<Entry>& entries)
{
    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.key < b.key; });
}

// Find's index, after checking that the object it returns is the live entry's.
static uint32_t FindIndex(Table& table, uintptr_t owner, const Entry* entries, uint32_t count, uint64_t flags, uint64_t key, bool* remembered)
{
    const Found found = Find(table, owner, entries, count, flags, key, remembered);
    assert(found.index == NotFound ? found.object == 0 : found.object == entries[found.index].object);
    return found.index;
}

// The remembered index never changes an answer: big arrays (more keys than slots), keys with the
// top bit set, several flag values per key, an array that shifts or shrinks under remembered
// indexes, an entry whose object changed, and duplicates.
static void CheckFind()
{
    for (uint32_t count = 0; count < 40; ++count)
    {
        std::vector<Entry> ladder;
        for (uint32_t i = 0; i < count; ++i) ladder.push_back({uint64_t(i) * 3 + 1, 0});
        for (uint64_t key = 0; key < uint64_t(count) * 3 + 4; ++key)
        {
            const uint32_t expected = Reference(ladder.data(), count, key);
            const uint32_t found = LowerBound(ladder.data(), count, key);
            assert(expected == NotFound ? found == count || ladder[found].key != key : found == expected);
        }
    }

    static Table fresh;
    const uintptr_t owner = 0x10000;
    std::vector<Entry> entries;
    for (int i = 0; i < 10000; ++i) entries.push_back({Random() | (i % 3 ? 0 : 0x8000000000000000ull), 0});
    Sorted(entries);
    entries.erase(std::unique(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.key == b.key; }), entries.end());
    std::vector<uint64_t> queries;
    for (const Entry& entry : entries) queries.push_back(entry.key);
    for (int i = 0; i < 3000; ++i) queries.push_back(Random());
    size_t rememberedCount = 0;
    for (int round = 0; round < 3; ++round)
    {
        for (int pass = 0; pass < 2; ++pass)
            for (size_t i = 0; i < queries.size(); ++i)
            {
                const uint64_t key = queries[(i * 7919) % queries.size()];
                bool remembered = false;
                const uint64_t flags = key ^ (uint64_t(i % 3) << 60);
                assert(FindIndex(fresh, owner, entries.data(), uint32_t(entries.size()), flags, key, &remembered) ==
                    Reference(entries.data(), uint32_t(entries.size()), key));
                rememberedCount += remembered;
            }
        // Shift every remembered index: new keys below and among the old ones.
        for (int i = 0; i < 500; ++i) entries.push_back({Random() >> (i % 4), 0});
        Sorted(entries);
        entries.erase(std::unique(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.key == b.key; }), entries.end());
    }
    assert(rememberedCount > 0);

    // Keys that fit the table are answered from it on the second pass.
    static Table fitting;
    std::vector<Entry> few;
    for (uint64_t i = 0; i < 1000; ++i) few.push_back({i * 0x10001 + 3, 0});
    size_t secondPass = 0;
    for (int pass = 0; pass < 2; ++pass)
        for (const Entry& entry : few)
        {
            bool remembered = false;
            assert(FindIndex(fitting, owner, few.data(), uint32_t(few.size()), entry.key, entry.key, &remembered) ==
                Reference(few.data(), uint32_t(few.size()), entry.key));
            secondPass += pass && remembered;
        }
    assert(secondPass > 800);

    // Remembered indexes past a shrunken array, and a second owner sharing the table.
    const uint32_t shrunk = uint32_t(entries.size() / 3);
    for (const uint64_t key : queries)
    {
        bool remembered = false;
        assert(FindIndex(fresh, owner, entries.data(), shrunk, key, key, &remembered) == Reference(entries.data(), shrunk, key));
        assert(FindIndex(fresh, owner + 0x40, entries.data() + 5, shrunk, key, key, &remembered) == Reference(entries.data() + 5, shrunk, key));
    }

    // The game creating an entry's object makes a remembered slot stale; the new object is found.
    {
        static Table created;
        std::vector<Entry> live = {{2, 0}, {4, 0}, {6, 0x1000}};
        bool remembered = false;
        assert(FindIndex(created, owner, live.data(), 3, 0x77, 4, &remembered) == 1 && !remembered);
        assert(FindIndex(created, owner, live.data(), 3, 0x77, 4, &remembered) == 1 && remembered);
        live[1].object = 0x2000;
        assert(FindIndex(created, owner, live.data(), 3, 0x77, 4, &remembered) == 1 && !remembered);
        assert(FindIndex(created, owner, live.data(), 3, 0x77, 4, &remembered) == 1 && remembered);
        // Another key whose flags share the slot never borrows its entry.
        assert(FindIndex(created, owner, live.data(), 3, 0x77, 6, &remembered) == 2 && !remembered);
    }

    // With equal keys the search returns the first; a remembered later copy is refused.
    std::vector<Entry> repeated = {{1, 0}, {5, 0}, {5, 0}, {5, 0}, {9, 0}};
    static Table duplicates;
    duplicates.slots[SlotOf(owner, 5)].index.store(3 + 1);
    bool remembered = true;
    assert(FindIndex(duplicates, owner, repeated.data(), 5, 5, 5, &remembered) == 1 && !remembered);
    assert(FindIndex(duplicates, owner, repeated.data(), 5, 5, 5, &remembered) == 1 && remembered);
}

// A world for the lookup: the owner's fields at the offsets the game uses, entry objects and the
// one-entry cache.
struct FakeObject
{
    uintptr_t value;
    uint8_t flags;
    uint8_t padding[7];
    uint8_t failed;
};
struct FakeOwner
{
    uint64_t header;
    Entry* entries;
    uint32_t count;
    uint32_t spare;
    const uintptr_t* categories;
    uint8_t padding[0xb0 - 0x20];
    int32_t loads;
};
static_assert(offsetof(FakeObject, flags) == 8 && offsetof(FakeObject, failed) == 0x10, "game object layout");
static_assert(offsetof(FakeOwner, entries) == 8 && offsetof(FakeOwner, count) == 0x10 && offsetof(FakeOwner, categories) == 0x18 &&
    offsetof(FakeOwner, loads) == 0xb0, "game owner layout");

// Every category keeps all flags but bits 8-11, as FakeKey does; the low byte picks the category.
struct Category
{
    uint8_t padding[0x250];
    uint64_t mask = ~uint64_t(0xf00);
};
static Category g_category;

struct World
{
    FakeOwner owner{};
    std::vector<uintptr_t> categories = std::vector<uintptr_t>(255, reinterpret_cast<uintptr_t>(&g_category));
    std::vector<Entry> entries;
    std::vector<FakeObject> pool;
    size_t created = 0;
    uint64_t lastKey = 0;
    uintptr_t lastValue = 0;
    int nativeCalls = 0;
};
static World* g_world = nullptr;

static uint64_t __fastcall FakeKey(uintptr_t, uintptr_t flags)
{
    return flags & ~uint64_t(0xf00);
}

// The game's 0x16478D0 in C++: one-entry cache, search, lazy creation, first load, answer.
// Keys whose bit 4 is set fail to load and stay unloaded; bit 5 marks an entry as failed.
static uintptr_t __fastcall FakeNative(uintptr_t ownerAddress, uintptr_t flags, uintptr_t, uintptr_t)
{
    World& world = *g_world;
    ++world.nativeCalls;
    const uint64_t key = FakeKey(ownerAddress, flags);
    if (key == world.lastKey) return world.lastValue;
    FakeOwner& owner = *reinterpret_cast<FakeOwner*>(ownerAddress);
    const uint32_t index = Reference(owner.entries, owner.count, key);
    if (index == NotFound) return 0;
    Entry& entry = owner.entries[index];
    if (!entry.object)
    {
        FakeObject& object = world.pool[world.created++];
        object = {};
        entry.object = reinterpret_cast<uintptr_t>(&object);
    }
    FakeObject& object = *reinterpret_cast<FakeObject*>(entry.object);
    if (!(object.flags & 0x0e))
    {
        ++owner.loads;
        if (key & 0x10) --owner.loads;
        else
        {
            object.flags |= 2;
            object.value = key & 0x40 ? 0 : 0x1000 + key;
            object.failed = (key & 0x20) ? 1 : 0;
        }
    }
    if (object.failed) return 0;
    const uintptr_t value = object.value;
    if (value)
    {
        world.lastKey = key;
        world.lastValue = value;
    }
    return value;
}

static void Build(World& world)
{
    world.pool.resize(256);
    for (uint64_t key = 1; key < 200; key += 2) world.entries.push_back({key << 1, 0});
    // Some entries exist already: loaded, loading and unloaded.
    for (size_t i = 0; i < world.entries.size(); i += 5)
    {
        FakeObject& object = world.pool[world.created++];
        object = {};
        object.flags = i % 3 ? 4 : 0;
        object.value = 0x5000 + i;
        world.entries[i].object = reinterpret_cast<uintptr_t>(&object);
    }
    world.owner.entries = world.entries.data();
    world.owner.count = uint32_t(world.entries.size());
    world.owner.categories = world.categories.data();
}

// The detour against the game's own behaviour, call by call, from identical worlds.
static void CheckDetour()
{
    const auto savedOriginal = lookupOriginal;
    const auto savedKey = keyFunction;
    const auto savedLastKey = lastKey;
    const auto savedLastValue = lastValue;
#ifdef THECREW_CPU_AB
    const uint64_t savedAlways = IntegratedController::CpuAb::abAlways.load();
    IntegratedController::CpuAb::abAlways.store(savedAlways | (uint64_t(1) << IntegratedController::CpuAb::PermutationLookupBit));
#endif
    World native, hooked;
    Build(native);
    Build(hooked);
    lookupOriginal = &FakeNative;
    keyFunction = &FakeKey;
    lastKey = &hooked.lastKey;
    lastValue = &hooked.lastValue;
    const uintptr_t nativeOwner = reinterpret_cast<uintptr_t>(&native.owner);
    const uintptr_t hookedOwner = reinterpret_cast<uintptr_t>(&hooked.owner);
    for (int call = 0; call < 20000; ++call)
    {
        // Mostly present keys, some absent, and runs of the same key for the one-entry cache.
        uint64_t flags = (Random() % 420) | (Random() & 0xf00);
        if (call % 7 == 0) flags = native.lastKey | 0x300;
        // The game's key function reads category (low byte - 1); records never carry zero there.
        if (!(flags & 0xff)) flags |= 1;
        g_world = &native;
        const uintptr_t expected = FakeNative(nativeOwner, flags, 1, 0);
        g_world = &hooked;
        assert(LookupDetour(hookedOwner, flags, 1, 0) == expected);
        assert(hooked.lastKey == native.lastKey && hooked.lastValue == native.lastValue);
        assert(hooked.owner.loads == native.owner.loads && hooked.created == native.created);
    }
    for (size_t i = 0; i < native.entries.size(); ++i)
    {
        assert(!native.entries[i].object == !hooked.entries[i].object);
        if (!native.entries[i].object) continue;
        const auto& a = *reinterpret_cast<const FakeObject*>(native.entries[i].object);
        const auto& b = *reinterpret_cast<const FakeObject*>(hooked.entries[i].object);
        assert(a.value == b.value && a.flags == b.flags && a.failed == b.failed);
    }
    // Loaded entries were answered without the game's function.
    assert(hooked.nativeCalls < native.nativeCalls / 2);
    g_world = nullptr;
    lookupOriginal = savedOriginal;
    keyFunction = savedKey;
    lastKey = savedLastKey;
    lastValue = savedLastValue;
#ifdef THECREW_CPU_AB
    IntegratedController::CpuAb::abAlways.store(savedAlways);
#endif
}

static void Check()
{
    CheckFind();
    CheckDetour();
}
}

static void Check()
{
    CheckCadence();
    CheckNetworkRate();
    CheckFixtureNode();
    CheckNoGame();
    CheckCachedAnswer();
    CheckAnswerCacheInstallation();
    CheckTickSpread();
    CheckSkillCadence();
    CheckDueEvery();
    CheckCallSiteStub();
    CheckProtectionSkip();
    CheckProtectionSkipInstallation();
    CheckElapsedStep();
    CheckStepSpread();
    CheckMarketplaceStep();
    CheckBudget();
    CheckBudgetWiring();
    CheckUiInput();
    CheckUiElapsed();
    Lookup::Check();
}
}
