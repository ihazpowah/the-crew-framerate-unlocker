#pragma once
#include "ParticleEmitterTestSupport.h"
#include "TyreSmokeRenderTests.h"
#include "TyreSmokeLatePlacementTests.h"
#include "TyreSmokeTailTests.h"
#include "TyreSmokeParticleTests.h"
#include "SurfaceWorldMotionTests.h"
#include "SurfaceProducerLifecycleTests.h"
namespace TyreSmokePresentationTests
{
using namespace IntegratedController;
static void WriteI32(uintptr_t address,int value) { assert(SafeCopyTo(address,&value,sizeof(value))); }
using namespace ParticleEmitterTestSupport;
static void Check()
{
    const auto oldBase=g_gameModuleBase,oldData=g_callbackData;
    const bool oldInstalled=g_cpuInterpolationHooksInstalled.exchange(true),oldActive=g_presentationActive.exchange(true),oldHigh=g_highFpsPresentationEnabled.exchange(true);
    const bool oldSmoke=g_cpuParticleEmitterInstalled.exchange(true);
    const auto oldOriginal=g_cpuParticleEmitterOriginal;
    auto* image=static_cast<uint8_t*>(VirtualAlloc(nullptr,0x2ca0000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE)); assert(image);
    g_gameModuleBase=uintptr_t(image);
    alignas(16) uint8_t data[0x1000]{},actor[0x600]{},tyre[0x28]{},particle[0x3b8]{},queue[0x110]{},manager[0x13b8]{},game[0x1fb8]{};
    alignas(16) uint8_t emitter[0x150]{},state[0x180]{},wheelActor[0x190]{},binding[0xb0]{},config[0xa0]{};
    g_callbackData=uintptr_t(data); realEmitter=uintptr_t(emitter); g_cpuParticleEmitterOriginal=Advance;
    WritePtr(g_gameModuleBase+0x2c98a40,uintptr_t(game)); WritePtr(uintptr_t(game)+0x1fb0,uintptr_t(manager));
    WritePtr(uintptr_t(manager)+0x1398,uintptr_t(queue)); WriteI32(uintptr_t(manager)+0x13a0,1);
    WritePtr(uintptr_t(actor)+8,100); WritePtr(uintptr_t(actor)+0x5c8,uintptr_t(tyre));
    WritePtr(uintptr_t(tyre)+0x18,uintptr_t(actor)); WriteI32(uintptr_t(tyre)+0x24,4);
    WritePtr(uintptr_t(queue)+0x10,42); WritePtr(uintptr_t(queue)+0x48,uintptr_t(particle)); WritePtr(uintptr_t(queue)+0x60,uintptr_t(actor));
    WriteI32(uintptr_t(queue)+0x74,2); WriteI32(uintptr_t(queue)+0x78,1);
    uintptr_t emitterList[]={uintptr_t(emitter)};
    WritePtr(uintptr_t(particle)+8,200); WritePtr(uintptr_t(particle)+0x3a8,uintptr_t(emitterList)); WriteI32(uintptr_t(particle)+0x3b0,1);
    WritePtr(uintptr_t(emitter),g_gameModuleBase+CpuParticleEmitterVtableRva); WriteI32(uintptr_t(emitter)+0x1c,1);
    WritePtr(uintptr_t(emitter)+0x60,uintptr_t(state)); state[0xd0]=1;
    float world[16]{}; world[0]=world[5]=world[10]=world[15]=1; world[12]=1010;
    TyreSmokeLatePlacementTests::ActorPose(uintptr_t(particle),world+12);
    WritePtr(uintptr_t(emitter)+0x130,uintptr_t(config));
    memcpy(emitter+0x20,world,64); const float previous=1009; memcpy(emitter+0xe0,&previous,4);
    WritePtr(uintptr_t(wheelActor)+8,300); WritePtr(uintptr_t(wheelActor)+0x188,uintptr_t(binding));
    WritePtr(uintptr_t(binding)+0xa0,uintptr_t(wheelActor)); WritePtr(uintptr_t(binding)+0xa8,uintptr_t(actor)); WriteI32(uintptr_t(binding)+0x54,1);
    CpuWheelResource native{}; float high=1000,low=10,presented=7;
    memcpy(native.bytes+0x70,&low,4); memcpy(native.bytes+0x90,&high,4);
    CpuInterpolationTests::Table table{uintptr_t(&native)}; table.Bind(g_gameModuleBase+CpuWheelRootRva);
    auto frame=std::make_shared<CpuPresentationSnapshot>(); frame->epoch=g_cpuPresentationEpoch.load(); frame->generation=100;
    frame->wheelTable=uintptr_t(&table); frame->vehicleRoots[uintptr_t(actor)].actorId=100;
    CpuWheelSample wheel; wheel.handle=uint64_t(7)<<32; wheel.poseIdentity=300; wheel.owner={uintptr_t(actor),0,100}; wheel.wheelActor=uintptr_t(wheelActor);
    wheel.native=wheel.presented=native; wheel.blended=true; memcpy(wheel.presented.bytes+0x70,&presented,4);
    frame->wheels.push_back(wheel); frame->byWheel.emplace(wheel.handle,0);
    CaptureCpuTyreEmitters(*frame); assert(frame->particleEmitters.size()==1);
    g_pendingCpuSnapshot=frame; WriteI64(g_callbackData+DataFrameGenerationOffset,100);
    g_cpuParticlePrevious.clear(); g_cpuParticleCurrent.clear(); g_cpuParticleGeneration=-1;
    const auto source=std::vector<uint8_t>(emitter,emitter+sizeof(emitter));
    CpuParticleEmitterHook(realEmitter,1.f/240); assert(privateInput);
    float output=0,displacement=0; memcpy(&output,state+0x30,4); memcpy(&displacement,state+0x100,4);
    assert(output==1007 && displacement==1 && !memcmp(emitter,source.data(),source.size()));
    // Repeated consumers in one frame select the same private input.
    CpuParticleEmitterHook(realEmitter,1.f/240); assert(privateInput);
    memcpy(&output,state+0x30,4); assert(output==1007);
    // A zero-physics-step render changes placement and displacement together.
    frame->generation=101; WriteI64(g_callbackData+DataFrameGenerationOffset,101);
    frame->particleEmitters.begin()->second.delta[0]=-1; memcpy(emitter+0xe0,&world[12],4);
    CpuParticleEmitterHook(realEmitter,1.f/240); assert(privateInput);
    memcpy(&output,state+0x30,4); memcpy(&displacement,state+0x100,4);
    assert(output==1009 && displacement==2);
    TyreSmokeLatePlacementTests::Check(*frame,realEmitter);
    TyreSmokeRenderTests::Check(*frame,realEmitter);
    TyreSmokeTailTests::Check(*frame,realEmitter);
    TyreSmokeParticleTests::Check(*frame,realEmitter);
    SurfaceWorldMotionTests::Check(*frame,realEmitter);
    SurfaceProducerLifecycleTests::Check(*frame,realEmitter);
    // Native delay handling must operate on the original object.
    const float delay=.1f; memcpy(emitter+0x13c,&delay,4); CpuParticleEmitterHook(realEmitter,.02f); assert(!privateInput);
    memcpy(&output,emitter+0x13c,4); assert(std::fabs(output-.08f)<1e-6); memset(emitter+0x13c,0,4);
    // An uncaptured release, recycled owner, changed wheel, stale generation and
    // disabled high-FPS mode must all use the native input.
    WritePtr(uintptr_t(queue)+0x10,~0ull); CpuParticleEmitterHook(realEmitter,.01f); assert(!privateInput); WritePtr(uintptr_t(queue)+0x10,42);
    WritePtr(uintptr_t(particle)+8,201); CpuParticleEmitterHook(realEmitter,.01f); assert(!privateInput); WritePtr(uintptr_t(particle)+8,200);
    native.bytes[0x110]^=1; CpuParticleEmitterHook(realEmitter,.01f); assert(!privateInput); native.bytes[0x110]^=1;
    WriteI64(g_callbackData+DataFrameGenerationOffset,102); CpuParticleEmitterHook(realEmitter,.01f); assert(!privateInput); WriteI64(g_callbackData+DataFrameGenerationOffset,101);
    g_highFpsPresentationEnabled.store(false); CpuParticleEmitterHook(realEmitter,.01f); assert(!privateInput); g_highFpsPresentationEnabled.store(true);
    frame->particleEmitters.clear(); WritePtr(uintptr_t(manager)+0x1398,0); WriteI32(uintptr_t(manager)+0x13a0,0);
    WritePtr(uintptr_t(manager)+0x13a8,uintptr_t(queue)); WriteI32(uintptr_t(manager)+0x13b0,1);
    CaptureCpuTyreEmitters(*frame); assert(frame->particleEmitters.size()==1 && !frame->particleEmitters.at(realEmitter).renderOnly);
    CpuParticleEmitterHook(realEmitter,.01f); assert(!privateInput); // No motion endpoints/clock yet.
    // Shared tyre/rim indices must agree, and native/warmup wheels stay native.
    auto duplicate=wheel; presented=8; memcpy(duplicate.presented.bytes+0x70,&presented,4); frame->wheels.push_back(duplicate);
    float delta[3]{}; assert(!CpuTyreWheelDelta(*frame,uintptr_t(actor),1,delta)); frame->wheels.pop_back();
    frame->wheels[0].blended=false; assert(!CpuTyreWheelDelta(*frame,uintptr_t(actor),1,delta));
    g_pendingCpuSnapshot.reset(); g_cpuParticlePrevious.clear(); g_cpuParticleCurrent.clear(); g_cpuParticleGeneration=-1;
    g_gameModuleBase=oldBase; g_callbackData=oldData; g_cpuParticleEmitterOriginal=oldOriginal;
    g_cpuInterpolationHooksInstalled.store(oldInstalled); g_presentationActive.store(oldActive); g_highFpsPresentationEnabled.store(oldHigh); g_cpuParticleEmitterInstalled.store(oldSmoke);
    assert(VirtualFree(image,0,MEM_RELEASE));
    puts("PASS: tyre emission follows private wheel translation, displacement continuity, native timers, detached tails and identity/frame guards");
}
}
