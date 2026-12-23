#pragma once
namespace SurfaceProducerLifecycleTests
{
using namespace IntegratedController;
static uintptr_t state=0,operation=0,parameters=0;
static unsigned producerCalls=0;
static void __fastcall Dispatch(uintptr_t manager,float dt)
{
    assert(manager==123 && dt==.25f); ++producerCalls;
    CpuSurfaceMotionHook(manager,state,operation,parameters);
}
static void Check(CpuPresentationSnapshot& presentation,uintptr_t emitter)
{
    const auto sample=presentation.particleEmitters.at(emitter);
    const auto oldInput=g_cpuProducerInputs,oldPresentation=g_pendingCpuSnapshot;
    const auto oldProducer=g_cpuParticleProducerOriginal; const auto oldMotion=g_cpuSurfaceMotionOriginal;
    auto vehicles=std::move(g_vehicleLifetimes);
    const auto oldTestState=SurfaceWorldMotionTests::realState;
    const LONG64 generation=ReadI64(g_callbackData+DataFrameGenerationOffset);
    const LONG64 published=ReadI64(g_callbackData+DataPublishedGenerationOffset);
    uint8_t savedEmitter[0x150],savedState[0x180]; uintptr_t actorTable=0;
    state=sample.state;
    assert(SafeCopyFrom(emitter,savedEmitter,sizeof(savedEmitter)) && SafeCopyFrom(state,savedState,sizeof(savedState)) &&
        SafeRead(sample.actor,&actorTable));
    WritePtr(sample.actor,GameBuild::At(g_gameModuleBase,0x204bff0));
    g_vehicleLifetimes[sample.actor].actorId=sample.actorId;
    constexpr double step=1.0/60;
    PublishFrameClock(generation,19,20,19*step,20*step,19.5*step);
    WriteI64(g_callbackData+DataPublishedGenerationOffset,generation);
    alignas(16) uint8_t operators[0x90]{},retired[0x220]{},compacted[0x110]{};
    float parameter=1,points[6]{100,200,300,2,-1,.5f};
    operation=uintptr_t(operators); parameters=uintptr_t(&parameter);
    WritePtr(operation,GameBuild::At(g_gameModuleBase,0x166b810));
    const unsigned curve=0x80000010u,one=1,zero=0,two=2;
    assert(SafeCopyTo(operation+0x48,&curve,4) && SafeCopyTo(emitter+0x70,&one,4));
    WritePtr(emitter+0x68,operation); WritePtr(emitter+0x78,parameters); WritePtr(state+0xe0,uintptr_t(points));
    const float dt=.25f,displacement[4]{4,-2,1,0};
    assert(SafeCopyTo(state+0xc0,&dt,4) && SafeCopyTo(state+0x100,displacement,16) && SafeCopyTo(state+0x174,&parameter,4));
    SurfaceWorldMotionTests::realState=state; g_cpuSurfaceMotionOriginal=SurfaceWorldMotionTests::Integrate;
    g_cpuParticleProducerOriginal=Dispatch; producerCalls=0;
    const auto reset=[&]() { const float initial[6]{100,200,300,2,-1,.5f}; memcpy(points,initial,sizeof(points)); };
    const auto dispatch=[&]()
    {
        reset(); CpuParticleProducerHook(123,dt);
        assert(SurfaceWorldMotionTests::privateState && points[0]==100.5f && points[1]==199.75f && points[2]==300.125f);
        const auto input=CpuFrameForPhase(CpuFramePhase::ProducerInputs);
        assert(input && input->generation==generation && input->clock.tick==20 && input->clock.previousTick==19 &&
            input->clock.timeSeconds==19.5*step && input->clock.intervalEndSeconds==20*step);
        assert(ReadI64(g_callbackData+DataFrameGenerationOffset)==generation &&
            ReadI64(g_callbackData+DataPublishedGenerationOffset)==generation && g_pendingCpuSnapshot==oldPresentation);
        float native[4]; assert(SafeCopyFrom(state+0x100,native,16) && !memcmp(native,displacement,16));
    };
    // A new update/producer callback may run after the render join closed its
    // producer view. It must open its inputs before the native dispatch.
    EndCpuFrameInputs(); dispatch();
    const auto active=CpuFrameForPhase(CpuFramePhase::ProducerInputs);
    assert(active->particleEmitters.at(emitter).queueOffset==0x1398);
    // Native effect handoff moves the record and clears its asset key between
    // producer dispatches. The old view must fail; the refreshed global
    // view must capture the exact retired record without relaxing validation.
    assert(SafeCopyFrom(sample.queue,retired+0x110,0x110));
    WritePtr(uintptr_t(retired)+0x110+0x10,~0ull);
    WritePtr(sample.effectManager+0x1398,0); assert(SafeCopyTo(sample.effectManager+0x13a0,&zero,4));
    WritePtr(sample.effectManager+0x13a8,uintptr_t(retired)); assert(SafeCopyTo(sample.effectManager+0x13b0,&two,4));
    uint8_t copy[0x180]; assert(!PrepareCpuSurfaceMotion(state,operation,parameters,copy));
    dispatch();
    auto input=CpuFrameForPhase(CpuFramePhase::ProducerInputs);
    assert(input->particleEmitters.at(emitter).queue==uintptr_t(retired)+0x110 &&
        input->particleEmitters.at(emitter).queueOffset==0x13a8 && input->particleEmitters.at(emitter).asset==~0ull);
    // Removal of another retired effect compacts/reallocates the same native
    // list. A stable managed identity does not make the old record slot valid.
    memcpy(compacted,retired+0x110,0x110);
    WritePtr(sample.effectManager+0x13a8,uintptr_t(compacted)); assert(SafeCopyTo(sample.effectManager+0x13b0,&one,4));
    assert(!PrepareCpuSurfaceMotion(state,operation,parameters,copy)); dispatch();
    input=CpuFrameForPhase(CpuFramePhase::ProducerInputs);
    assert(input->particleEmitters.at(emitter).queue==uintptr_t(compacted));
    // Current-generation equality remains mandatory at the producer boundary.
    WriteI64(g_callbackData+DataPublishedGenerationOffset,generation+1);
    assert(!RefreshCpuFrameInputsForProduction() && !g_cpuProducerInputs);
    reset(); CpuParticleProducerHook(123,dt);
    assert(!SurfaceWorldMotionTests::privateState && points[0]==104.5f);
    WriteI64(g_callbackData+DataPublishedGenerationOffset,generation); dispatch();
    assert(producerCalls==5);
    // Disabled presentation must discard the previous producer bindings and
    // forward native work unchanged, then recover through the same lifecycle.
    const bool wasActive=g_presentationActive.exchange(false);
    reset(); CpuParticleProducerHook(123,dt);
    assert(!g_cpuProducerInputs && !SurfaceWorldMotionTests::privateState && points[0]==104.5f);
    g_presentationActive.store(wasActive); dispatch();
    assert(producerCalls==7);
    EndCpuFrameInputs(); assert(!PrepareCpuSurfaceMotion(state,operation,parameters,copy));
    WritePtr(sample.effectManager+0x1398,sample.queue); assert(SafeCopyTo(sample.effectManager+0x13a0,&one,4));
    WritePtr(sample.effectManager+0x13a8,0); assert(SafeCopyTo(sample.effectManager+0x13b0,&zero,4));
    WritePtr(sample.actor,actorTable);
    assert(SafeCopyTo(emitter,savedEmitter,sizeof(savedEmitter)) && SafeCopyTo(state,savedState,sizeof(savedState)));
    g_vehicleLifetimes=std::move(vehicles); g_cpuProducerInputs=oldInput;
    g_cpuParticleProducerOriginal=oldProducer; g_cpuSurfaceMotionOriginal=oldMotion;
    SurfaceWorldMotionTests::realState=oldTestState;
    WriteI64(g_callbackData+DataPublishedGenerationOffset,published);
    puts("PASS: native particle dispatch refreshes global inputs after render join, released-queue handoff/asset clear and compaction; strict generations, native birth displacement and presentation snapshot preserved");
}
}
