#pragma once

// Both phases belong to the same global render generation and immutable
// physics interval. Producer inputs contain managed bindings, not poses from
// an older render. Presentation is finalized only after native producer join.
static bool CpuGlobalFrameClockMatches(const CpuPresentationSnapshot& frame)
{
    if (!g_callbackData || frame.generation<0 || frame.clock.generation!=frame.generation ||
        frame.generation!=ReadI64(g_callbackData+DataFrameGenerationOffset) ||
        frame.generation!=ReadI64(g_callbackData+DataPublishedGenerationOffset)) return false;
    LONG64 previous=-1,tick=-1; double alpha=0,step=0,time=0,start=0,end=0;
    return ReadFrameClock(frame.generation,&previous,&tick,&alpha,&step,&time,&start,&end) &&
        previous==frame.clock.previousTick && tick==frame.clock.tick && tick==previous+1 &&
        step==frame.clock.stepSeconds && time==frame.clock.timeSeconds && end==frame.clock.intervalEndSeconds &&
        step>0 && std::isfinite(step) && std::isfinite(time) && std::isfinite(end);
}
// Caller holds g_presentationLock, just as presentation delivery does.
static std::shared_ptr<const CpuPresentationSnapshot> CpuFrameForPhase(CpuFramePhase phase)
{
    const auto frame=phase==CpuFramePhase::ProducerInputs ? g_cpuProducerInputs : g_pendingCpuSnapshot;
    if (!CpuInterpolationEnabled() || !g_presentationActive.load() || !frame || frame->phase!=phase ||
        frame->epoch!=g_cpuPresentationEpoch.load() || !CpuGlobalFrameClockMatches(*frame) ||
        !CpuPublishedFrameMatches(*frame)) return {};
    return frame;
}
// Capture after native queue handoffs/compaction and before dispatch queues
// workers. Use the current global generation and clock without advancing either.
// Producer inputs keep one dedicated spare: reusing a presentation snapshot
// would free its palettes and emitter maps on every frame. A snapshot still
// held by a reader is never reused.
static std::shared_ptr<const CpuPresentationSnapshot> g_cpuProducerSpare; // g_presentationLock
static void RetireCpuProducerInputs() // g_presentationLock
{ if (g_cpuProducerInputs) g_cpuProducerSpare=std::exchange(g_cpuProducerInputs,{}); }
static std::shared_ptr<CpuPresentationSnapshot> AcquireCpuProducerSnapshot() // g_presentationLock
{
    if (g_cpuProducerSpare && g_cpuProducerSpare.use_count()==1)
    {
        std::atomic_thread_fence(std::memory_order_acquire);
        auto frame=std::const_pointer_cast<CpuPresentationSnapshot>(std::exchange(g_cpuProducerSpare,{}));
        frame->Recycle(); return frame;
    }
    return std::make_shared<CpuPresentationSnapshot>();
}
static bool RefreshCpuFrameInputsForProduction()
{
    PresentationLock lock(&g_presentationLock);
    RetireCpuProducerInputs();
    if (!CpuInterpolationEnabled() || !g_presentationActive.load() || !g_callbackData) return false;
    const LONG64 generation=ReadI64(g_callbackData+DataFrameGenerationOffset);
    if (generation!=ReadI64(g_callbackData+DataPublishedGenerationOffset)) return false;
    try
    {
        auto frame=AcquireCpuProducerSnapshot();
        frame->phase=CpuFramePhase::ProducerInputs; frame->epoch=g_cpuPresentationEpoch.load(); frame->generation=generation;
        LONG64 previous=-1,tick=-1; double alpha=0,step=0,time=0,start=0,end=0;
        if (!ReadFrameClock(generation,&previous,&tick,&alpha,&step,&time,&start,&end) || tick!=previous+1 ||
            step<=0 || !std::isfinite(step) || !std::isfinite(time) || !std::isfinite(end)) return false;
        frame->clock={generation,previous,tick,time,end,step};
        CpuArrayReadScope readable;
        CpuBootstrapVehicles();
        for (const auto& item:g_vehicleLifetimes)
        {
            uint64_t id=~0ull;
            if (CpuVehicleActor(item.first,&id)) frame->vehicleRoots[item.first].actorId=id;
        }
        CaptureCpuTyreEmitters(*frame);
        if (frame->epoch==g_cpuPresentationEpoch.load() &&
            generation==ReadI64(g_callbackData+DataPublishedGenerationOffset)) g_cpuProducerInputs=std::move(frame);
    }
    catch (...) { g_cpuProducerInputs.reset(); }
    return bool(CpuFrameForPhase(CpuFramePhase::ProducerInputs));
}
static void EndCpuFrameInputs()
{
    PresentationLock lock(&g_presentationLock);
    RetireCpuProducerInputs();
}
