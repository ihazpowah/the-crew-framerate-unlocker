#pragma once
// Included inside NosFlamePresentationTests with its native job fixtures.
static void CheckRecordedDamagedMountComposition()
{
    // Captured during the broken-bumper trace. Validate the native split pose
    // and named-mount basis convention independently of the analytic fixture.
    const float body[]={64010.f,49848.f,350.f,0.f,0.178588867f,0.0891113281f,0.983123779f,0.f,-0.181377932f,0.982685208f,-0.0378448218f,0.f,-0.982750535f,-0.179708406f,0.0436644442f,0.f,0.0361073688f,0.0451117717f,0.998329163f,0.f};
    const float mount[]={-0.995536804f,-0.057332769f,-0.0749623403f,0.f,0.0649828315f,-0.992457092f,-0.103951991f,0.f,-0.0684370622f,-0.1083593f,0.99175328f,0.f,-0.357795507f,-2.08214831f,0.0425491855f,1.f};
    const float expected[]={64012.f,49848.f,350.f,0.f,0.291253805f,0.113609992f,0.94822669f,0.f,0.234205529f,-0.97137779f,-0.0396645777f,0.f,0.959797859f,0.237521082f,-0.149572656f,0.f,0.154712737f,-0.00303926691f,0.987954736f,0.f};
    NativeTransformResource pose{}; memcpy(pose.low,body,16); memcpy(pose.matrix+12,body+4,16); memcpy(pose.matrix,body+8,48);
    CpuBoneMatrix matrix; memcpy(matrix.values,mount,64); float root[16],local[16],world[16];
    assert(NativeTransformToWorldMatrix(pose,root) && CpuBoneWorld(matrix,local) && CpuNosComposeWorld(root,local,world));
    for (unsigned a=0;a<3;++a) assert(std::fabs(WorldMatrixPosition(world,a)-double(expected[a])-expected[4+a])<.002);
    for (unsigned r=0;r<3;++r) for (unsigned c=0;c<3;++c) assert(std::fabs(world[r*4+c]-expected[8+c*4+r])<.002);
}
static void CheckDamagedMount(const CpuPresentationSnapshot& original,uintptr_t emitter,uintptr_t binding)
{
    CheckRecordedDamagedMountComposition();
    const auto oldFrame=g_pendingCpuSnapshot;
    const LONG64 oldGeneration=ReadI64(g_callbackData+DataFrameGenerationOffset);
    const auto originalSample=original.particleEmitters.at(emitter);
    const uintptr_t parent=originalSample.parent,particle=originalSample.particleActor,nitro=originalSample.nitro;
    uintptr_t oldSource=0; unsigned oldMode=0,oldKey=0;
    assert(SafeRead(binding+0xb0,&oldSource) && SafeRead(binding+0x30,&oldMode) && SafeRead(binding+0x50,&oldKey));
    uint8_t oldParent[0x50],oldParticle[0x50],oldEmitter[0x150],oldOffset[64];
    assert(SafeCopyFrom(parent+0x240,oldParent,sizeof(oldParent)) && SafeCopyFrom(particle+0x240,oldParticle,sizeof(oldParticle)) &&
        SafeCopyFrom(emitter,oldEmitter,sizeof(oldEmitter)) && SafeCopyFrom(binding+0x60,oldOffset,sizeof(oldOffset)));
    const uint8_t oldLocal=*reinterpret_cast<uint8_t*>(renderConfig+1);
    *reinterpret_cast<uint8_t*>(renderConfig+1)=1;
    alignas(16) uint8_t model[0x50]{},entries[0x140]{};
    const uint32_t key=0xd7795e6b;
    WritePtr(binding+0xb0,uintptr_t(model)); U32(binding+0x50,key); U32(binding+0x30,0x23);
    WritePtr(uintptr_t(model)+0x30,uintptr_t(entries)); U32(uintptr_t(model)+0x40,1); U32(uintptr_t(entries),key);
    float bodyWorld[16]; assert(NativeTransformToWorldMatrix(original.transforms[0].native,bodyWorld));
    NativeTransformResource modelNative=original.transforms[0].native,oldResource;
    const uintptr_t bodyResource=CpuResource(GameBuild::At(g_gameModuleBase,0x26db030),original.transforms[0].transform,false);
    assert(bodyResource && SafeCopyFrom(bodyResource,&oldResource,sizeof(oldResource)));
    const auto actorPose=[&](uintptr_t actor,const float* world)
    {
        NativeTransformResource pose=WorldMatrixToNativeTransform({},world);
        assert(SafeCopyTo(actor+0x240,pose.low,16) && SafeCopyTo(actor+0x250,pose.matrix+12,16) && SafeCopyTo(actor+0x260,pose.matrix,0x30));
    };
    actorPose(parent,bodyWorld);
    const auto publishMount=[&](double angle,double y,double z)
    {
        float mount[16]{}; mount[0]=mount[5]=float(std::cos(angle)); mount[1]=float(std::sin(angle)); mount[4]=-mount[1];
        mount[10]=mount[15]=1; mount[13]=float(y); mount[14]=float(z);
        uintptr_t active=0; assert(SafeRead(uintptr_t(model)+0x30,&active)); assert(SafeCopyTo(active+0x50,mount,64));
        CpuBoneMatrix raw; memcpy(raw.values,mount,64); float local[16],resolved[16],offset[16]{};
        assert(CpuBoneWorld(raw,local) && CpuNosComposeWorld(bodyWorld,local,resolved));
        actorPose(particle,resolved);
        offset[0]=offset[5]=offset[10]=offset[15]=1; WriteWorldSplitTranslation(offset,1,-.5,0);
        float flame[16]; assert(CpuNosComposeWorld(resolved,offset,flame));
        for (unsigned c=0;c<3;++c) for (unsigned r=0;r<3;++r) raw.values[c*4+r]=flame[r*4+c];
        for (unsigned a=0;a<3;++a) raw.values[12+a]=float(WorldMatrixPosition(flame,a)); raw.values[15]=1;
        assert(SafeCopyTo(emitter+0x20,raw.values,64));
    };
    const double step=1.0/60,pi=3.14159265358979323846;
    const auto capture=[&](LONG64 generation,LONG64 tick,double target,double interval=1.0/60)
    {
        auto frame=std::make_shared<CpuPresentationSnapshot>(original);
        frame->generation=generation; frame->clock={generation,tick-1,tick,target,tick*interval,interval};
        frame->transforms[0].native=modelNative; frame->transforms[0].presented=modelNative;
        frame->particleEmitters.clear(); frame->nosMounts.clear(); CaptureCpuNosEmitters(*frame);
        assert(frame->nosMounts.size()==1 && frame->particleEmitters.size()==1);
        g_pendingCpuSnapshot=frame; WriteI64(g_callbackData+DataFrameGenerationOffset,generation); return frame;
    };
    publishMount(0,-2,0); capture(300,1,step);
    publishMount(pi/2,-3,-.5); auto frame=capture(301,2,1.5*step);
    // The chassis is stationary while the bumper drops and swings 90 degrees.
    // Halfway presentation must use its 45-degree mount, not its latest pose.
    CpuNosRenderJobHook(2);
    const double half=std::sqrt(.5);
    const double expectedX=WorldMatrixPosition(bodyWorld,0)+.5*half;
    assert(renderPrivate && std::fabs(renderedWorld[12]-expectedX)<2e-4 &&
        std::fabs(renderedWorld[13]+2.5+.5*half)<2e-4 && std::fabs(renderedWorld[14]+.25)<1e-5 &&
        std::fabs(renderedWorld[0]-half)<1e-5 && std::fabs(renderedWorld[1]-half)<1e-5);
    uint8_t nativeBefore[0x150]; assert(SafeCopyFrom(emitter,nativeBefore,sizeof(nativeBefore)));
    CpuNosRenderJobHook(2); assert(!memcmp(nativeBefore,reinterpret_cast<void*>(emitter),sizeof(nativeBefore)));
    // A late native mount publication must not leak its newer skew into this
    // frame. Derive the emitter offset from the live resolved particle actor.
    publishMount(2*pi/3,-4,-1); CpuNosRenderJobHook(2);
    assert(renderPrivate && std::fabs(renderedWorld[12]-expectedX)<2e-4 && std::fabs(renderedWorld[14]+.25)<1e-5);
    float delta[3],point[3]; assert(SafeCopyFrom(emitter+0x50,point,sizeof(point)));
    assert(SelectCpuNosEmitterDelta(*frame,frame->particleEmitters.at(emitter),reinterpret_cast<uint8_t*>(emitter),delta));
    assert(std::fabs(point[0]+delta[0]-expectedX)<2e-4 && std::fabs(point[2]+delta[2]+.25)<1e-5);
    // Another render without a physics tick advances the mount on the same clock.
    publishMount(pi/2,-3,-.5); frame=capture(302,2,1.75*step); CpuNosRenderJobHook(2);
    const double x=.5*std::sin(3*pi/8),y=-2.75-.5*std::cos(3*pi/8);
    assert(renderPrivate && std::fabs(renderedWorld[12]-WorldMatrixPosition(bodyWorld,0)-x)<2e-4 &&
        std::fabs(renderedWorld[13]-y)<2e-4 && std::fabs(renderedWorld[14]+.375)<1e-5);
    // Body turning and the bumper's independent swing compose, rather than one
    // replacing the other. Camera correction remains shared with the same job.
    float turned[16]{}; turned[1]=-1; turned[4]=turned[10]=turned[15]=1;
    WriteWorldSplitTranslation(turned,0,1001,0); WriteWorldSplitTranslation(turned,1,4,0);
    frame->transforms[0].presented=WorldMatrixToNativeTransform(frame->transforms[0].native,turned);
    CpuNosRenderJobHook(2); assert(renderPrivate && cameraPrivate && std::fabs(renderedWorld[12]-(1001-y))<2e-4 && std::fabs(renderedWorld[13]-(4+x))<2e-4);
    U32(binding+0x50,key+1); CpuNosRenderJobHook(2); assert(!renderPrivate && !cameraPrivate); U32(binding+0x50,key);
    model[0x2b]=1; CpuNosRenderJobHook(2); assert(!renderPrivate && !cameraPrivate); model[0x2b]=0;
    // Reallocation/reuse cannot borrow the previous record's mount history.
    memcpy(entries+0xa0,entries,0xa0); WritePtr(uintptr_t(model)+0x30,uintptr_t(entries+0xa0));
    CpuNosRenderJobHook(2); assert(!renderPrivate);
    frame=capture(303,2,1.75*step); CpuNosRenderJobHook(2);
    assert(renderPrivate && std::fabs(renderedWorld[12]-WorldMatrixPosition(bodyWorld,0)-.5)<2e-4 && std::fabs(renderedWorld[14]+.5)<1e-5);
    WritePtr(nitro+8,originalSample.nitroId+1); CpuNosRenderJobHook(2); assert(!renderPrivate && !cameraPrivate);
    frame=capture(304,2,1.75*step); CpuNosRenderJobHook(2);
    assert(renderPrivate && std::fabs(renderedWorld[14]+.5)<1e-5); WritePtr(nitro+8,originalSample.nitroId);
    CpuNosMountSample decoded; float local[16];
    float authored[16]{}; authored[0]=authored[5]=authored[10]=authored[15]=1; authored[12]=.25f;
    assert(SafeCopyTo(binding+0x60,authored,sizeof(authored))); U32(binding+0x30,4);
    assert(ReadCpuNosMount(binding,decoded,local) && std::fabs(WorldMatrixPosition(local,1)+2.75)<1e-5);
    U32(binding+0x30,8); assert(!ReadCpuNosMount(binding,decoded,local)); U32(binding+0x30,0x23);
    // The render model has a different origin/basis from its binding actor.
    // Applying the raw named mount to that model doubles this pivot, causing
    // flames to follow the bumper correctly but remain visibly offset.
    float pivot[16]{}; pivot[1]=-1; pivot[4]=pivot[10]=pivot[15]=1;
    WriteWorldSplitTranslation(pivot,0,1000,0); WriteWorldSplitTranslation(pivot,1,-1,0);
    modelNative=WorldMatrixToNativeTransform(modelNative,pivot);
    assert(SafeCopyTo(bodyResource,&modelNative,sizeof(modelNative)));
    publishMount(pi/2,-3,-.5); frame=capture(400,3,3*step); CpuNosRenderJobHook(2);
    assert(renderPrivate && std::fabs(renderedWorld[12]-1000.5)<2e-4 && std::fabs(renderedWorld[13]+3)<2e-4 && std::fabs(renderedWorld[14]+.5)<1e-5);
    const auto& relative=frame->nosMounts.at(nitro);
    assert(std::fabs(WorldMatrixPosition(relative.presented,0)+2)<1e-5 && std::fabs(WorldMatrixPosition(relative.presented,1))<1e-5);
    // A subsequent body presentation change moves that same authored offset
    // once, without reintroducing the model pivot into the mount's history.
    float presentedPivot[16]{}; const float c=float(-std::sqrt(.5)),s=float(std::sqrt(.5));
    presentedPivot[0]=presentedPivot[5]=c; presentedPivot[1]=-s; presentedPivot[4]=s;
    presentedPivot[10]=presentedPivot[15]=1; WriteWorldSplitTranslation(presentedPivot,0,1001,0); WriteWorldSplitTranslation(presentedPivot,1,-1,0);
    frame->transforms[0].presented=WorldMatrixToNativeTransform(modelNative,presentedPivot);
    CpuNosRenderJobHook(2);
    assert(renderPrivate && std::fabs(renderedWorld[12]-(1001-2*c+.5*s))<2e-4 && std::fabs(renderedWorld[13]-(-1-2*s-.5*c))<2e-4);
    // Two absent cohorts release all histories; a later object starts fresh.
    CpuPresentationSnapshot empty; empty.epoch=frame->epoch; empty.clock=frame->clock; empty.generation=401;
    BeginCpuNosMountFrame(empty); assert(g_cpuNosMountCurrent.empty());
    empty.generation=402; BeginCpuNosMountFrame(empty); assert(g_cpuNosMountPrevious.empty() && g_cpuNosMountCurrent.empty());
    g_cpuNosMountEpoch=~0ull; g_cpuNosMountGeneration=-1; g_cpuNosMountStep=0;
    WritePtr(binding+0xb0,oldSource); U32(binding+0x30,oldMode); U32(binding+0x50,oldKey);
    assert(SafeCopyTo(bodyResource,&oldResource,sizeof(oldResource)) && SafeCopyTo(binding+0x60,oldOffset,sizeof(oldOffset)) && SafeCopyTo(parent+0x240,oldParent,sizeof(oldParent)) &&
        SafeCopyTo(particle+0x240,oldParticle,sizeof(oldParticle)) && SafeCopyTo(emitter,oldEmitter,sizeof(oldEmitter)));
    *reinterpret_cast<uint8_t*>(renderConfig+1)=oldLocal;
    g_pendingCpuSnapshot=oldFrame; WriteI64(g_callbackData+DataFrameGenerationOffset,oldGeneration);
    puts("PASS: damaged exhaust mount drop/swing, body turning, distinct actor/model pivots, zero-step renders, late publication, authored offsets, stale/recycled records and bounded mount lifetime");
}
