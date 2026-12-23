#pragma once
namespace TyreSmokeTailTests
{
using namespace IntegratedController;
static void Check(CpuPresentationSnapshot& frame,uintptr_t emitter)
{
    const auto saved=frame.particleEmitters.at(emitter); const auto generation=frame.generation; const auto clock=frame.clock;
    const auto wheelPresented=frame.wheels.front().presented;
    uint8_t source[0x150],pose[0x50];
    assert(SafeCopyFrom(emitter,source,sizeof(source)) && SafeCopyFrom(saved.particleActor+0x240,pose,sizeof(pose)));
    // Recorded retired burnout emitter, geometry capture 2026-10-24, ticks 4819-4824.
    // Native positions are captured; four evenly spaced render phases per tick
    // are a synthetic replay clock, not recorded gameplay frame timings.
    const float points[][3]={
        {46524.9101562f,54469.46875f,1613.4309082f},
        {46524.96875f,54469.3203125f,1613.42260742f},
        {46525.0234375f,54469.1796875f,1613.41516113f},
        {46525.078125f,54469.0390625f,1613.40820312f},
        {46525.1210938f,54468.9023438f,1613.40136719f},
        {46525.1679688f,54468.765625f,1613.39526367f},
    };
    g_cpuTyreEmitterPrevious.clear(); g_cpuTyreEmitterCurrent.clear(); g_cpuTyreEmitterGeneration=-1;
    g_cpuParticlePrevious.clear(); g_cpuParticleCurrent.clear(); g_cpuParticleGeneration=-1;
    // Model the active wheel path's placement offset relative to the
    // emitter's own history. Releasing must preserve it without a snap.
    constexpr float activeOffset=.125f;
    float lastRaw[3],lastSelected[3]; memcpy(lastRaw,points[0],12); memcpy(lastSelected,points[0],12);
    lastSelected[0]+=activeOffset;
    for (unsigned tick=0;tick<9;++tick)
    {
        // Once detached, hold the last native point while the car's selected
        // wheel continues moving: the tail must never be dragged with it.
        const float* native=points[std::min(tick,5u)];
        const float* prior=points[std::min(tick ? tick-1 : 0u,5u)];
        if (tick==2)
        {
            WritePtr(saved.effectManager+0x1398,0); TyreSmokeRenderTests::WriteCount(saved.effectManager+0x13a0,0);
            WritePtr(saved.effectManager+0x13a8,saved.queue); TyreSmokeRenderTests::WriteCount(saved.effectManager+0x13b0,1);
            WritePtr(saved.queue+0x10,~0ull);
        }
        for (unsigned phase=0;phase<4;++phase)
        {
            ++frame.generation; WriteI64(g_callbackData+DataFrameGenerationOffset,frame.generation);
            const float movingWheel=7.f+tick+phase*.25f;
            memcpy(frame.wheels.front().presented.bytes+0x70,&movingWheel,4);
            frame.clock={frame.generation,LONG64(tick)-1,LONG64(tick),(double(tick)-1+phase*.25)/60,double(tick)/60,1.0/60};
            TyreSmokeLatePlacementTests::ActorPose(saved.particleActor,native);
            memcpy(reinterpret_cast<void*>(emitter+0x50),native,12); memcpy(reinterpret_cast<void*>(emitter+0xe0),lastRaw,12);
            float expected[3]; for (unsigned a=0;a<3;++a) expected[a]=float(double(prior[a])+(double(native[a])-prior[a])*(phase*.25));
            expected[0]+=activeOffset;
            frame.particleEmitters.clear();
            if (tick<2)
            {
                auto sample=saved; memcpy(sample.nativeWorld+12,native,12);
                TyreSmokeLatePlacementTests::World(sample.attachmentWorld,native);
                for (unsigned a=0;a<3;++a) sample.delta[a]=expected[a]-native[a];
                frame.particleEmitters.emplace(emitter,sample);
            }
            else
            {
                CaptureCpuTyreEmitters(frame);
                assert(frame.particleEmitters.size()==1 && !frame.particleEmitters.at(emitter).renderOnly);
                assert(frame.particleEmitters.at(emitter).queueOffset==0x13a8);
            }
            // Native release can omit this emitter's simulation callback for a
            // render even though it remains in the managed queue. Still capture
            // the cohort; other emitters may advance while this one is skipped.
            if (tick==2 && phase==0)
            {
                assert(g_cpuTyreEmitterCurrent.count(saved.state));
                assert(g_cpuTyreEmitterCurrent.at(saved.state).pose.previousTick>=0);
                memcpy(lastRaw,native,12); continue;
            }
            uint8_t untouched[0x150]; assert(SafeCopyFrom(emitter,untouched,sizeof(untouched)));
            CpuParticleEmitterHook(emitter,1.f/240); assert(ParticleEmitterTestSupport::privateInput);
            float selected[3],displacement[3];
            assert(SafeCopyFrom(saved.state+0x30,selected,12) && SafeCopyFrom(saved.state+0x100,displacement,12));
            for (unsigned a=0;a<3;++a)
            {
                assert(std::fabs(selected[a]-expected[a])<.006f);
                assert(std::fabs(displacement[a]-(selected[a]-lastSelected[a]))<.006f);
            }
            assert(!memcmp(reinterpret_cast<void*>(emitter),untouched,sizeof(untouched)));
            memcpy(lastRaw,native,12); memcpy(lastSelected,selected,12);
        }
    }
    // No wheel resources are needed for this emitter's own stationary history.
    auto wheels=std::move(frame.wheels); ++frame.generation; ++frame.clock.generation;
    WriteI64(g_callbackData+DataFrameGenerationOffset,frame.generation);
    frame.particleEmitters.clear(); CaptureCpuTyreEmitters(frame);
    CpuParticleEmitterHook(emitter,1.f/240); assert(ParticleEmitterTestSupport::privateInput);
    frame.wheels=std::move(wheels); frame.wheels.front().presented=wheelPresented;
    WritePtr(saved.particleActor+8,saved.particleId+1); CpuParticleEmitterHook(emitter,1.f/240); assert(!ParticleEmitterTestSupport::privateInput);
    WritePtr(saved.particleActor+8,saved.particleId);
    uint8_t removed=1; assert(SafeCopyTo(saved.queue+0x70,&removed,1));
    CpuParticleEmitterHook(emitter,1.f/240); assert(!ParticleEmitterTestSupport::privateInput);
    removed=0; assert(SafeCopyTo(saved.queue+0x70,&removed,1));
    frame.generation+=2; WriteI64(g_callbackData+DataFrameGenerationOffset,frame.generation);
    CpuParticleEmitterHook(emitter,1.f/240); assert(!ParticleEmitterTestSupport::privateInput); // No joined managed captures across this gap.
    ++frame.generation; WriteI64(g_callbackData+DataFrameGenerationOffset,frame.generation);
    TyreSmokeRenderTests::WriteCount(saved.effectManager+0x13b0,0);
    frame.particleEmitters.clear(); CaptureCpuTyreEmitters(frame);
    assert(!g_cpuTyreEmitterCurrent.count(saved.state)); // Actual lifetime absence retires history.
    ++frame.generation; WriteI64(g_callbackData+DataFrameGenerationOffset,frame.generation);
    TyreSmokeRenderTests::WriteCount(saved.effectManager+0x13b0,1);
    CaptureCpuTyreEmitters(frame); CpuParticleEmitterHook(emitter,1.f/240);
    assert(!ParticleEmitterTestSupport::privateInput); // Reappearing address must warm up again.
    assert(SafeCopyTo(emitter,source,sizeof(source)) && SafeCopyTo(saved.particleActor+0x240,pose,sizeof(pose)));
    WritePtr(saved.effectManager+0x1398,saved.queue); TyreSmokeRenderTests::WriteCount(saved.effectManager+0x13a0,1);
    WritePtr(saved.effectManager+0x13a8,0); TyreSmokeRenderTests::WriteCount(saved.effectManager+0x13b0,0); WritePtr(saved.queue+0x10,saved.asset);
    frame.particleEmitters.clear(); frame.particleEmitters.emplace(emitter,saved); frame.generation=generation; frame.clock=clock;
    WriteI64(g_callbackData+DataFrameGenerationOffset,generation);
    g_cpuTyreEmitterPrevious.clear(); g_cpuTyreEmitterCurrent.clear(); g_cpuTyreEmitterGeneration=-1;
    g_cpuParticlePrevious.clear(); g_cpuParticleCurrent.clear(); g_cpuParticleGeneration=-1;
    puts("PASS: recorded lingering burnout movement, missed release callback, continuous delivered displacement, detached stationary cloud and identity/gap guards");
}
}
