#pragma once
namespace TyreSmokeLatePlacementTests
{
using namespace IntegratedController;
static void World(float* world,const float* position)
{
    memset(world,0,64); world[0]=world[5]=world[10]=world[15]=1;
    for (unsigned a=0;a<3;++a) WriteWorldSplitTranslation(world,a,position[a],0);
}
static void ActorPose(uintptr_t actor,const float* position)
{
    float world[16]; World(world,position);
    const auto pose=WorldMatrixToNativeTransform({},world);
    assert(SafeCopyTo(actor+0x240,pose.low,0x10));
    assert(SafeCopyTo(actor+0x250,pose.matrix+12,0x10));
    assert(SafeCopyTo(actor+0x260,pose.matrix,0x30));
}
static void Check(CpuPresentationSnapshot& frame,uintptr_t emitter)
{
    const auto saved=frame.particleEmitters.at(emitter);
    const auto generation=frame.generation;
    uint8_t source[0x150],actorPose[0x50];
    assert(SafeCopyFrom(emitter,source,sizeof(source)));
    assert(SafeCopyFrom(saved.particleActor+0x240,actorPose,sizeof(actorPose)));
    // Native wheel resources stay at capture while both the attachment and
    // emitter advance half a metre. The visible source must not jump with it.
    const float late[3]{1010.5f,0,0},prior=1010;
    ActorPose(saved.particleActor,late);
    assert(SafeCopyTo(emitter+0x50,late,12) && SafeCopyTo(emitter+0xe0,&prior,4));
    ++frame.generation; WriteI64(g_callbackData+DataFrameGenerationOffset,frame.generation);
    CpuParticleEmitterHook(emitter,1.f/240); assert(ParticleEmitterTestSupport::privateInput);
    float position=0,displacement=0;
    assert(SafeRead(saved.state+0x30,&position) && SafeRead(saved.state+0x100,&displacement));
    assert(position==1009 && displacement==0);
    ++frame.generation; WriteI64(g_callbackData+DataFrameGenerationOffset,frame.generation);
    frame.particleEmitters.at(emitter).delta[0]=-.5f;
    assert(SafeCopyTo(emitter+0xe0,late,4));
    CpuParticleEmitterHook(emitter,1.f/240); assert(ParticleEmitterTestSupport::privateInput);
    assert(SafeRead(saved.state+0x30,&position) && SafeRead(saved.state+0x100,&displacement));
    assert(position==1009.5f && displacement==.5f);

    // Recorded burnout frame 49622: a late ~49-cm attachment update previously
    // rejected emission. Preserve its small authored contact offset at
    // large world coordinates, within the float resolution of the trace.
    const float capturePoint[3]{48252.9609375f,55490.28125f,1677.4832763671875f};
    const float captureActor[3]{48252.9453125f,55490.26171875f,1677.5804443359375f};
    const float livePoint[3]{48253.26171875f,55489.89453125f,1677.437744140625f};
    const float liveActor[3]{48253.24609375f,55489.875f,1677.5350341796875f};
    const float selected[3]{-.027725934982299805f,.035741984844207764f,.004203140735626221f};
    const float expected[3]{48252.93359375f,55490.31640625f,1677.4874267578125f};
    auto recorded=saved; World(recorded.attachmentWorld,captureActor);
    memcpy(recorded.nativeWorld+12,capturePoint,12); memcpy(recorded.delta,selected,12);
    ActorPose(saved.particleActor,liveActor);
    uint8_t input[0x150]; memcpy(input,source,sizeof(input)); memcpy(input+0x50,livePoint,12);
    float delta[3]; assert(SelectCpuTyreEmitterDelta(frame,recorded,input,delta));
    for (unsigned a=0;a<3;++a) assert(std::fabs((livePoint[a]+delta[a])-expected[a])<.006f);
    const float distant[3]{liveActor[0]+100,liveActor[1],liveActor[2]};
    ActorPose(saved.particleActor,distant); assert(!SelectCpuTyreEmitterDelta(frame,recorded,input,delta));
    assert(!memcmp(input+0x20,source+0x20,0x30)); // Basis stays native.
    assert(SafeCopyTo(saved.particleActor+0x240,actorPose,sizeof(actorPose)));
    assert(SafeCopyTo(emitter,source,sizeof(source)));
    frame.particleEmitters.at(emitter)=saved; frame.generation=generation;
    WriteI64(g_callbackData+DataFrameGenerationOffset,generation);
    g_cpuParticlePrevious.clear(); g_cpuParticleCurrent.clear(); g_cpuParticleGeneration=-1;
    puts("PASS: late tyre attachment publication, delivered displacement continuity, recorded large-world burnout placement and teleport fallback");
}
}
