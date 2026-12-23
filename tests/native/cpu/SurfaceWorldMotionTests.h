#pragma once
namespace SurfaceWorldMotionTests
{
using namespace IntegratedController;
static uintptr_t realState=0;
static bool privateState=false;
static float ageFraction=0;
static void __fastcall Integrate(uintptr_t context,uintptr_t state,uintptr_t op,uintptr_t parameters)
{
    assert(context==123 && op && parameters);
    privateState=state!=realState;
    uintptr_t points=0; float dt=0,coefficient=0,displacement[3];
    assert(SafeRead(state+0xe0,&points) && SafeRead(state+0xc0,&dt) && SafeRead(state+0x174,&coefficient));
    assert(SafeCopyFrom(state+0x100,displacement,sizeof(displacement)));
    unsigned curve=0; assert(SafeRead(op+0x48,&curve));
    const uintptr_t curveValues=parameters+size_t((curve>>8)&0x7fffff)*4;
    float curveValue=0;
    if (curve&0x80000000u) assert(SafeRead(curveValues,&curveValue));
    else
    {
        const unsigned count=curve&255; assert(count>=2);
        const float index=ageFraction*float(count-1);
        const unsigned first=std::min(unsigned(index),count-2);
        float pair[2]; assert(SafeCopyFrom(curveValues+first*4,pair,sizeof(pair)));
        curveValue=pair[0]+(index-first)*(pair[1]-pair[0]);
    }
    coefficient*=curveValue;
    float values[6]; assert(SafeCopyFrom(points,values,sizeof(values)));
    // Synthetic movement oracle: keep independent world velocity while
    // reproducing constant and age-dependent emitter-follow coefficients.
    for (unsigned a=0;a<3;++a) values[a]+=values[3+a]*dt+displacement[a]*coefficient;
    assert(SafeCopyTo(points,values,sizeof(values)));
}
static void Check(CpuPresentationSnapshot& frame,uintptr_t emitter)
{
    const auto original=g_cpuSurfaceMotionOriginal;
    const auto oldProducer=g_cpuProducerInputs;
    const auto oldPhase=frame.phase;
    const auto oldClock=frame.clock;
    const LONG64 oldPublished=ReadI64(g_callbackData+DataPublishedGenerationOffset);
    const LONG64 generation=ReadI64(g_callbackData+DataFrameGenerationOffset);
    constexpr double step=1.0/60;
    PublishFrameClock(generation,9,10,9*step,10*step,9.5*step);
    LONG64 previous=-1,tick=-1; double alpha=0,duration=0,time=0,start=0,end=0;
    assert(ReadFrameClock(generation,&previous,&tick,&alpha,&duration,&time,&start,&end));
    frame.phase=CpuFramePhase::ProducerInputs;
    frame.clock={generation,previous,tick,time,end,duration};
    WriteI64(g_callbackData+DataPublishedGenerationOffset,generation);
    g_cpuProducerInputs=g_pendingCpuSnapshot;
    const auto sample=frame.particleEmitters.at(emitter);
    const uintptr_t state=sample.state,queue=sample.queue,manager=sample.effectManager;
    const auto originalIndex=frame.surfaceEmittersByState;
    uint8_t savedEmitter[0x150],savedState[0x180];
    assert(SafeCopyFrom(emitter,savedEmitter,sizeof(savedEmitter)) && SafeCopyFrom(state,savedState,sizeof(savedState)));
    alignas(16) uint8_t op[0x90]{}; float parameters[16]{1.f},points[6]{100,200,300,2,-1,.5f};
    const uintptr_t operation=uintptr_t(op),params=uintptr_t(parameters);
    WritePtr(operation,GameBuild::At(g_gameModuleBase,0x166b810));
    const unsigned constantCurve=0x80000010u; assert(SafeCopyTo(operation+0x48,&constantCurve,4));
    WritePtr(emitter+0x68,operation); unsigned count=1; assert(SafeCopyTo(emitter+0x70,&count,4));
    WritePtr(emitter+0x78,params); WritePtr(state+0xe0,uintptr_t(points));
    const float dt=.25f,displacement[4]{4,-2,1,0};
    assert(SafeCopyTo(state+0xc0,&dt,4) && SafeCopyTo(state+0x100,displacement,16));
    realState=state; g_cpuSurfaceMotionOriginal=Integrate;
    frame.surfaceEmittersByState[state]=emitter;
    const auto reset=[&]() { const float initial[6]{100,200,300,2,-1,.5f}; memcpy(points,initial,sizeof(points)); };
    for (float follow:{0.f,.25f,.56f,1.f})
    {
        reset(); assert(SafeCopyTo(state+0x174,&follow,4));
        uint8_t before[0x180],copy[0x180]; assert(SafeCopyFrom(state,before,sizeof(before)));
        assert(PrepareCpuSurfaceMotion(state,operation,params,copy));
        memset(before+0x100,0,16); assert(!memcmp(before,copy,sizeof(copy)));
        CpuSurfaceMotionHook(123,state,operation,params);
        assert(privateState && points[0]==100.5f && points[1]==199.75f && points[2]==300.125f);
        float retained[4]; assert(SafeCopyFrom(state+0x100,retained,16) && !memcmp(retained,displacement,16));
    }
    // Native birth/sweep consumers continue seeing the original displacement.
    // NOS-owned states must keep their following, including the unit curve
    // used by the independently tested NOS fade-out correction.
    const float follow=1.f; assert(SafeCopyTo(state+0x174,&follow,4));
    frame.particleEmitters.at(emitter).nitro=1;
    reset(); CpuSurfaceMotionHook(123,state,operation,params);
    assert(!privateState && points[0]==104.5f && points[1]==197.75f && points[2]==301.125f);
    frame.particleEmitters.at(emitter)=sample;
    uint8_t copy[0x180];
    // The remaining sticking cloud was queue type 5, asset 07941A04.
    // Read-only capture matched 51 particle pairs moving almost one-for-one
    // with the emitter. Replay its recorded age curve through the real hook.
    const float recordedCurve[16]={1,1,1,1,.999220669f,.996103168f,.992985606f,.989868164f,
        .986750662f,.983633161f,.980515659f,.96188724f,.940184593f,.918481946f,.783698738f,0};
    memcpy(parameters,recordedCurve,sizeof(parameters));
    const unsigned ageCurve=0x10,cloudType=5,foreignType=6;
    assert(SafeCopyTo(operation+0x48,&ageCurve,4) && SafeCopyTo(queue+0x74,&cloudType,4));
    frame.particleEmitters.at(emitter).type=5;
    for (float age:{0.f,.25f,.5f,.9f,1.f})
    {
        ageFraction=age; reset(); CpuSurfaceMotionHook(123,state,operation,params);
        assert(privateState && points[0]==100.5f && points[1]==199.75f && points[2]==300.125f);
    }
    ageFraction=0; assert(SafeCopyTo(queue+0x74,&foreignType,4));
    frame.particleEmitters.at(emitter).type=6; reset(); CpuSurfaceMotionHook(123,state,operation,params);
    assert(!privateState && points[0]==104.5f);
    assert(SafeCopyTo(queue+0x74,&sample.type,4) && SafeCopyTo(operation+0x48,&constantCurve,4));
    parameters[0]=1.f;
    frame.particleEmitters.at(emitter)=sample;
    assert(!PrepareCpuSurfaceMotion(state,operation+1,params,copy));
    assert(!PrepareCpuSurfaceMotion(state,operation,params+4,copy));
    frame.surfaceEmittersByState[state]=0; assert(!PrepareCpuSurfaceMotion(state,operation,params,copy));
    frame.surfaceEmittersByState[state]=emitter;
    frame.particleEmitters.at(emitter).ambiguous=true; assert(!PrepareCpuSurfaceMotion(state,operation,params,copy));
    frame.particleEmitters.at(emitter)=sample;
    uintptr_t config=0; assert(SafeRead(emitter+0x130,&config));
    *reinterpret_cast<uint8_t*>(config+1)=1; assert(!PrepareCpuSurfaceMotion(state,operation,params,copy));
    *reinterpret_cast<uint8_t*>(config+1)=0;
    *reinterpret_cast<uint8_t*>(state+0x178)=1; assert(!PrepareCpuSurfaceMotion(state,operation,params,copy));
    *reinterpret_cast<uint8_t*>(state+0x178)=0;
    WriteI64(g_callbackData+DataFrameGenerationOffset,generation+1); assert(!PrepareCpuSurfaceMotion(state,operation,params,copy));
    WriteI64(g_callbackData+DataFrameGenerationOffset,generation);
    // A new global producer phase works while the finalized render snapshot
    // still belongs to N-1. No old generation or physics interval is admitted.
    const auto presentation=g_pendingCpuSnapshot;
    auto older=std::make_shared<CpuPresentationSnapshot>(frame);
    older->phase=CpuFramePhase::Presentation; older->generation=generation-1;
    g_pendingCpuSnapshot=older;
    assert(PrepareCpuSurfaceMotion(state,operation,params,copy));
    assert(!CpuFrameForPhase(CpuFramePhase::Presentation));
    frame.generation=generation-1; assert(!PrepareCpuSurfaceMotion(state,operation,params,copy)); frame.generation=generation;
    frame.clock.tick++; assert(!PrepareCpuSurfaceMotion(state,operation,params,copy)); frame.clock.tick--;
    frame.clock.timeSeconds+=step; assert(!PrepareCpuSurfaceMotion(state,operation,params,copy)); frame.clock.timeSeconds=time;
    const auto epoch=frame.epoch;
    frame.epoch++; assert(!PrepareCpuSurfaceMotion(state,operation,params,copy)); frame.epoch=epoch;
    EndCpuFrameInputs(); assert(!PrepareCpuSurfaceMotion(state,operation,params,copy));
    g_cpuProducerInputs=presentation; g_pendingCpuSnapshot=presentation;
    WritePtr(sample.particleActor+8,sample.particleId+1); assert(!PrepareCpuSurfaceMotion(state,operation,params,copy));
    WritePtr(sample.particleActor+8,sample.particleId);
    // The released queue remains covered even with no wheel resources; type 7
    // body spray is admitted by effect ownership rather than a wheel index.
    const uintptr_t empty=0; const unsigned zero=0,one=1;
    WritePtr(manager+0x1398,empty); assert(SafeCopyTo(manager+0x13a0,&zero,4));
    WritePtr(manager+0x13a8,queue); assert(SafeCopyTo(manager+0x13b0,&one,4));
    frame.particleEmitters.at(emitter).queueOffset=0x13a8;
    assert(PrepareCpuSurfaceMotion(state,operation,params,copy));
    for (unsigned type:{5u,7u})
    {
        assert(SafeCopyTo(queue+0x74,&type,4)); frame.particleEmitters.at(emitter).type=type;
        assert(PrepareCpuSurfaceMotion(state,operation,params,copy));
    }
    assert(SafeCopyTo(queue+0x74,&sample.type,4));
    WritePtr(manager+0x1398,queue); assert(SafeCopyTo(manager+0x13a0,&one,4));
    WritePtr(manager+0x13a8,empty); assert(SafeCopyTo(manager+0x13b0,&zero,4));
    frame.particleEmitters.at(emitter)=sample;
    assert(SafeCopyTo(emitter,savedEmitter,sizeof(savedEmitter)) && SafeCopyTo(state,savedState,sizeof(savedState)));
    frame.surfaceEmittersByState=originalIndex; g_cpuSurfaceMotionOriginal=original;
    frame.phase=oldPhase; frame.clock=oldClock; g_cpuProducerInputs=oldProducer;
    WriteI64(g_callbackData+DataPublishedGenerationOffset,oldPublished);
    puts("PASS: surface world motion retains velocity, native birth displacement and simulation bytes; zero/partial/unit following removed; NOS/local/foreign/stale states preserved; released tails and body spray covered");
}
}
