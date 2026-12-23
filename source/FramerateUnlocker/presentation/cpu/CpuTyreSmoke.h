#pragma once
// Active tyre emission follows its wheel; released emitters retain their own motion.
static bool ValidateCpuTyreEmitter(const CpuPresentationSnapshot& frame,const CpuParticleEmitterSample& sample,bool rendering)
{
    uintptr_t game=0,manager=0,records=0,particle=0,actor=0;
    uint64_t id=~0ull,asset=~0ull; unsigned count=0,type=0,wheel=0; uint8_t flags=0;
    if ((sample.queueOffset!=0x1398 && sample.queueOffset!=0x13a8) ||
        !ReadNonNullPointer(GameBuild::At(g_gameModuleBase,0x2c98a40),&game) ||
        !ReadNonNullPointer(game+0x1fb0,&manager) || manager!=sample.effectManager ||
        !ReadNonNullPointer(manager+sample.queueOffset,&records) || !SafeRead(manager+sample.queueOffset+8,&count) ||
        sample.queue<records || (sample.queue-records)%0x110 || (sample.queue-records)/0x110>=count ||
        !SafeRead(sample.queue+0x70,&flags) || (flags&1) ||
        !SafeRead(sample.actor+8,&id) || id!=sample.actorId || !SafeRead(sample.particleActor+8,&id) || id!=sample.particleId ||
        !SafeRead(sample.queue+0x10,&asset) || asset!=sample.asset || !SafeRead(sample.queue+0x60,&actor) || actor!=sample.actor ||
        !SafeRead(sample.queue+0x48,&particle) || particle!=sample.particleActor ||
        !SafeRead(sample.queue+0x74,&type) || type!=sample.type || !SafeRead(sample.queue+0x78,&wheel) || wheel!=sample.wheel) return false;
    // Particle rendering uses its captured world positions independently of
    // wheel resources. Released emission follows its own motion history.
    if (rendering) return true;
    if (sample.renderOnly) return false;
    if (sample.queueOffset==0x13a8) return true;
    if (sample.asset==~0ull) return false;
    const auto wheelSample=frame.byWheel.find(sample.wheelHandle);
    CpuWheelResource wheelConfirm;
    if (wheelSample==frame.byWheel.end() || wheelSample->second>=frame.wheels.size()) return false;
    const uintptr_t wheelSource=CpuResource(GameBuild::At(g_gameModuleBase,CpuWheelRootRva),sample.wheelHandle,false);
    return wheelSource && SafeCopyFrom(wheelSource,&wheelConfirm,sizeof(wheelConfirm)) &&
        !memcmp(&wheelConfirm,&frame.wheels[wheelSample->second].native,sizeof(wheelConfirm));
}
struct CpuTyreEmitterHistory
{
    uintptr_t actor=0,particle=0,state=0;
    uint64_t actorId=~0ull,particleId=~0ull;
    unsigned wheel=0,type=0;
    CpuPoseHistory pose;
    float selected[3]{},evaluated[3]{},releaseOffset[3]{};
    bool delivered=false,motionReady=false,released=false;
};
// Capture and delivery run under g_presentationLock. Consecutive managed
// cohorts retain history even if native simulation skips a release update.
static std::unordered_map<uintptr_t,CpuTyreEmitterHistory> g_cpuTyreEmitterPrevious,g_cpuTyreEmitterCurrent;
static uint64_t g_cpuTyreEmitterEpoch=~0ull;
static LONG64 g_cpuTyreEmitterGeneration=-1;
static double g_cpuTyreEmitterStep=0;
static bool CpuTyreEmitterHistoryMatches(const CpuTyreEmitterHistory& old,const CpuParticleEmitterSample& sample)
{
    return old.actor==sample.actor && old.actorId==sample.actorId && old.particle==sample.particleActor &&
        old.particleId==sample.particleId && old.state==sample.state && old.wheel==sample.wheel && old.type==sample.type;
}
static void BeginCpuTyreEmitterFrame(const CpuPresentationSnapshot& frame)
{
    if (g_cpuTyreEmitterEpoch!=frame.epoch || g_cpuTyreEmitterGeneration!=frame.generation || g_cpuTyreEmitterStep!=frame.clock.stepSeconds)
    {
        if (g_cpuTyreEmitterEpoch==frame.epoch && g_cpuTyreEmitterGeneration+1==frame.generation && g_cpuTyreEmitterStep==frame.clock.stepSeconds)
            g_cpuTyreEmitterPrevious.swap(g_cpuTyreEmitterCurrent);
        else g_cpuTyreEmitterPrevious.clear();
        g_cpuTyreEmitterCurrent.clear(); g_cpuTyreEmitterEpoch=frame.epoch;
        g_cpuTyreEmitterGeneration=frame.generation; g_cpuTyreEmitterStep=frame.clock.stepSeconds;
    }
}
static bool CpuTyreEmitterMotion(const CpuPresentationSnapshot& frame,const CpuParticleEmitterSample& sample,const float* world,float* delta)
{
    if (frame.clock.tick<0 || !std::isfinite(frame.clock.stepSeconds) || frame.clock.stepSeconds<=0) return false;
    BeginCpuTyreEmitterFrame(frame);
    CpuTyreEmitterHistory history;
    const auto previous=g_cpuTyreEmitterPrevious.find(sample.state);
    if (previous!=g_cpuTyreEmitterPrevious.end())
    {
        const auto& old=previous->second;
        if (CpuTyreEmitterHistoryMatches(old,sample)) history=old;
    }
    history.actor=sample.actor; history.actorId=sample.actorId; history.particle=sample.particleActor;
    history.particleId=sample.particleId; history.state=sample.state; history.wheel=sample.wheel; history.type=sample.type;
    float point[16]{},presented[16]; point[0]=point[5]=point[10]=point[15]=1;
    for (unsigned a=0;a<3;++a) WriteWorldSplitTranslation(point,a,world[12+a],0);
    const bool blended=CpuInterpolate(history.pose,sample.particleId,point,frame.clock.tick,
        frame.clock.intervalEndSeconds,frame.clock.timeSeconds,presented,AffineBasis);
    if (sample.queueOffset==0x13a8 && !history.released && history.delivered && history.motionReady)
    {
        // Preserve the active path's placement when switching to this emitter's
        // own motion. The fixed offset cancels from subsequent displacement.
        for (unsigned a=0;a<3;++a) history.releaseOffset[a]=history.selected[a]-history.evaluated[a];
        history.released=true;
    }
    if (sample.queueOffset==0x1398) { history.released=false; memset(history.releaseOffset,0,sizeof(history.releaseOffset)); }
    history.motionReady=blended;
    for (unsigned a=0;a<3;++a)
    {
        history.evaluated[a]=float(WorldMatrixPosition(presented,a));
        const double correction=double(history.evaluated[a])+history.releaseOffset[a]-double(world[12+a]);
        if (!std::isfinite(correction) || std::fabs(correction)>10) return false;
        delta[a]=float(correction);
    }
    g_cpuTyreEmitterCurrent[sample.state]=std::move(history);
    return blended;
}
static void RecordCpuTyreEmitterDelivery(const CpuParticleEmitterSample& sample,uint8_t* emitter)
{
    const auto found=g_cpuTyreEmitterCurrent.find(sample.state);
    if (found==g_cpuTyreEmitterCurrent.end() || !CpuTyreEmitterHistoryMatches(found->second,sample)) return;
    auto& history=found->second;
    if (sample.queueOffset==0x13a8 && history.delivered) memcpy(emitter+0xe0,history.selected,sizeof(history.selected));
    memcpy(history.selected,emitter+0x50,sizeof(history.selected)); history.delivered=true;
}
static bool SelectCpuTyreEmitterDelta(const CpuPresentationSnapshot& frame,const CpuParticleEmitterSample& sample,const uint8_t* emitter,float* delta)
{
    float live[16],world[16];
    if (sample.renderOnly || !ReadCpuParticleActorWorld(sample.particleActor,sample.particleId,live)) return false;
    memcpy(world,emitter+0x20,sizeof(world));
    for (float value:world) if (!Finite(value)) return false;
    float motion[3];
    const bool moving=CpuTyreEmitterMotion(frame,sample,world,motion);
    if (sample.queueOffset==0x13a8)
    {
        // Released world-space particles can still inherit emitter displacement.
        // Interpolate that emitter's own native points, never the current wheel:
        // a genuinely detached, stationary emitter must remain stationary.
        for (unsigned a=0;a<3;++a) if (std::fabs(double(world[12+a])-WorldMatrixPosition(live,a))>20) return false;
        if (!moving) return false;
        memcpy(delta,motion,sizeof(motion)); return true;
    }
    // Attachment publication can advance after capture while wheel resources
    // remain unchanged. Rebase the final emitter point through its live actor
    // onto the captured actor plus the selected wheel translation. Keep its
    // native orientation/contact offset and leave existing particles alone.
    for (unsigned a=0;a<3;++a)
    {
        const double capturedPosition=WorldMatrixPosition(sample.attachmentWorld,a);
        const double livePosition=WorldMatrixPosition(live,a);
        const double offset=double(sample.delta[a])+capturedPosition-livePosition;
        if (!std::isfinite(offset) || std::fabs(offset)>10 ||
            std::fabs(double(sample.nativeWorld[12+a])-capturedPosition)>20 ||
            std::fabs(double(world[12+a])-livePosition)>20) return false;
        delta[a]=float(offset);
    }
    return true;
}
static bool CpuTyreWheelDelta(const CpuPresentationSnapshot& frame,uintptr_t actor,unsigned wheel,float* delta,uint64_t* handle=nullptr)
{
    bool found=false;
    for (const auto& sample:frame.wheels)
    {
        if (sample.owner.actor!=actor || !sample.wheelActor) continue;
        uintptr_t binding=0,self=0,parent=0; uint64_t id=~0ull; unsigned index=~0u;
        if (!SafeRead(sample.wheelActor+8,&id) || id!=sample.poseIdentity ||
            !ReadNonNullPointer(sample.wheelActor+0x188,&binding) ||
            !ReadNonNullPointer(binding+0xa0,&self) || self!=sample.wheelActor ||
            !ReadNonNullPointer(binding+0xa8,&parent) || parent!=actor ||
            !SafeRead(binding+0x54,&index) || index!=wheel) continue;
        if (!sample.blended) return false;
        float current[3];
        for (unsigned a=0;a<3;++a)
        {
            float nativeLow=0,nativeHigh=0,low=0,high=0;
            memcpy(&nativeLow,sample.native.bytes+0x70+a*4,4); memcpy(&nativeHigh,sample.native.bytes+0x90+a*4,4);
            memcpy(&low,sample.presented.bytes+0x70+a*4,4); memcpy(&high,sample.presented.bytes+0x90+a*4,4);
            const double value=(double(high)+low)-(double(nativeHigh)+nativeLow);
            if (!std::isfinite(value) || std::fabs(value)>10) return false;
            current[a]=float(value);
            // Tyre/rim variants share a wheel index. They must agree; never
            // choose a nearby wheel or average unrelated render resources.
            if (found && std::fabs(current[a]-delta[a])>1e-4f) return false;
        }
        if (!found && handle) *handle=sample.handle;
        memcpy(delta,current,sizeof(current)); found=true;
    }
    return found;
}
static void CaptureCpuTyreEmitters(CpuPresentationSnapshot& frame)
{
    frame.surfaceEmittersByState.clear();
    if (!g_cpuParticleEmitterInstalled.load(std::memory_order_acquire)) return;
    if (frame.phase==CpuFramePhase::Presentation) BeginCpuTyreEmitterFrame(frame);
    uintptr_t game=0,manager=0;
    if (!ReadNonNullPointer(GameBuild::At(g_gameModuleBase,0x2c98a40),&game) ||
        !ReadNonNullPointer(game+0x1fb0,&manager)) return;
    static constexpr unsigned queues[]={0x1398u,0x13a8u};
    {
        // Certify both record queues, then every record's emitter array, in
        // one OS query each. The ordered span checks below still admit.
        CpuDiscoveryPageBatch batch; uintptr_t arrays[std::size(queues)]{}; unsigned counts[std::size(queues)]{};
        for (size_t q=0;q<std::size(queues);++q)
            if (SafeRead(manager+queues[q]+8,&counts[q]) && counts[q] && ReadNonNullPointer(manager+queues[q],&arrays[q])) batch.AddSpan(arrays[q],counts[q],0x110);
        batch.Flush();
        for (size_t q=0;q<std::size(queues);++q)
        {
            if (!arrays[q] || !CpuArrayReadable(arrays[q],counts[q],0x110)) continue;
            for (unsigned i=0;i<counts[q];++i)
            {
                uintptr_t particle=0,emitters=0; unsigned emitterCount=0;
                if (ReadNonNullPointer(arrays[q]+size_t(i)*0x110+0x48,&particle) && SafeRead(particle+0x3b0,&emitterCount) &&
                    emitterCount && ReadNonNullPointer(particle+0x3a8,&emitters)) batch.AddSpan(emitters,emitterCount,8);
            }
        }
        batch.Flush();
    }
    // +1398 owns attached, emitting effects. +13A8 contains released tails.
    for (unsigned queueOffset:queues)
    {
        uintptr_t records=0; unsigned count=0;
        if (!SafeRead(manager+queueOffset+8,&count) ||
            (count && !ReadNonNullPointer(manager+queueOffset,&records)) || !CpuDiscoverySpan(records,count,0x110)) continue;
        for (unsigned i=0;i<count;++i)
        {
            const uintptr_t record=records+size_t(i)*0x110;
            CpuParticleEmitterSample sample; uint8_t flags=0;
            if (!SafeRead(record+0x70,&flags) || (flags&1) || !SafeRead(record+0x10,&sample.asset) ||
                !ReadNonNullPointer(record+0x60,&sample.actor) || !SafeRead(record+0x74,&sample.type) ||
                sample.type<1 || sample.type>7 || !SafeRead(record+0x78,&sample.wheel)) continue;
            const auto vehicle=frame.vehicleRoots.find(sample.actor);
            if (vehicle==frame.vehicleRoots.end()) continue;
            sample.actorId=vehicle->second.actorId; sample.queue=record;
            sample.effectManager=manager; sample.queueOffset=queueOffset;
            sample.renderOnly=frame.phase==CpuFramePhase::ProducerInputs || sample.type==7 ||
                (queueOffset==0x1398 && sample.asset==~0ull);
            uintptr_t tyre=0,parent=0; unsigned wheels=0;
            if (queueOffset==0x1398 && !sample.renderOnly && (!ReadNonNullPointer(sample.actor+0x5c8,&tyre) || !ReadNonNullPointer(tyre+0x18,&parent) || parent!=sample.actor ||
                !SafeRead(tyre+0x24,&wheels) || sample.wheel>=wheels || !CpuTyreWheelDelta(frame,sample.actor,sample.wheel,sample.delta,&sample.wheelHandle))) sample.renderOnly=true;
            if (!ReadNonNullPointer(record+0x48,&sample.particleActor) || !SafeRead(sample.particleActor+8,&sample.particleId) || sample.particleId==~0ull) continue;
            if (!sample.renderOnly && !ReadCpuParticleActorWorld(sample.particleActor,sample.particleId,sample.attachmentWorld)) sample.renderOnly=true;
            uintptr_t emitters=0; unsigned emitterCount=0;
            if (!SafeRead(sample.particleActor+0x3b0,&emitterCount) ||
                (emitterCount && !ReadNonNullPointer(sample.particleActor+0x3a8,&emitters)) || !CpuDiscoverySpan(emitters,emitterCount,8)) continue;
            for (unsigned j=0;j<emitterCount;++j)
            {
                uintptr_t emitter=0,table=0;
                if (!ReadNonNullPointer(emitters+size_t(j)*8,&emitter) || !ReadNonNullPointer(emitter,&table) ||
                    table!=GameBuild::At(g_gameModuleBase,CpuParticleEmitterVtableRva) ||
                    !ReadNonNullPointer(emitter+0x60,&sample.state) || !SafeCopyFrom(emitter+0x20,sample.nativeWorld,sizeof(sample.nativeWorld))) continue;
                bool finite=true; for (float value:sample.nativeWorld) finite=finite && Finite(value);
                if (!finite) continue;
                const auto inserted=frame.particleEmitters.emplace(emitter,sample);
                if (!inserted.second)
                {
                    auto& old=inserted.first->second;
                    if (old.nitro || old.actor!=sample.actor || old.actorId!=sample.actorId || old.wheel!=sample.wheel ||
                        old.effectManager!=manager || old.queueOffset!=queueOffset || old.queue!=record || old.asset!=sample.asset || old.renderOnly!=sample.renderOnly ||
                        old.particleActor!=sample.particleActor || old.particleId!=sample.particleId || old.state!=sample.state ||
                        memcmp(old.delta,sample.delta,sizeof(sample.delta))) old.ambiguous=true;
                }
            }
        }
    }
    for (const auto& item:frame.particleEmitters)
    {
        const auto& sample=item.second;
        if (sample.nitro || sample.ambiguous) continue;
        const auto inserted=frame.surfaceEmittersByState.emplace(sample.state,item.first);
        if (!inserted.second && inserted.first->second!=item.first) frame.surfaceEmittersByState[sample.state]=0;
        if (sample.renderOnly) continue;
        const auto previous=g_cpuTyreEmitterPrevious.find(sample.state);
        if (previous!=g_cpuTyreEmitterPrevious.end() && CpuTyreEmitterHistoryMatches(previous->second,sample))
            g_cpuTyreEmitterCurrent.emplace(sample.state,previous->second);
    }
}
