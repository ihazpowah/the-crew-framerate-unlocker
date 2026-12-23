#pragma once

// Native 212F70 / 164FD40 / 164FD70 resolve a binding's named mount:
// binding+B0 -> model, binding+50 -> key, model+30 -> A0-stride entries,
// model+40 -> count, entry+50 -> current local matrix. No native callbacks
// are executed here, including the model's lazy refresh path.
static bool CpuNosComposeWorld(const float* parent,const float* local,float* result)
{
    float composed[16]{}; composed[15]=1;
    for (unsigned r=0;r<3;++r)
    {
        double position=WorldMatrixPosition(parent,r);
        for (unsigned k=0;k<3;++k) position+=double(parent[r*4+k])*WorldMatrixPosition(local,k);
        WriteWorldSplitTranslation(composed,r,position,0);
        for (unsigned c=0;c<3;++c) for (unsigned k=0;k<3;++k)
            composed[r*4+c]+=parent[r*4+k]*local[k*4+c];
    }
    for (float value:composed) if (!Finite(value)) return false;
    if (!AffineBasisLooksValid(composed)) return false;
    memcpy(result,composed,sizeof(composed)); return true;
}
static bool CpuNosRelativeWorld(const float* parent,const float* world,float* result)
{
    double basis[9],inverse[9]; float local[16]{}; local[15]=1;
    for (unsigned r=0;r<3;++r) for (unsigned c=0;c<3;++c) basis[r*3+c]=parent[r*4+c];
    if (!interpolator::AffineBasisDetail::Inverse3(basis,inverse)) return false;
    for (unsigned r=0;r<3;++r)
    {
        double position=0;
        for (unsigned k=0;k<3;++k) position+=inverse[r*3+k]*(WorldMatrixPosition(world,k)-WorldMatrixPosition(parent,k));
        WriteWorldSplitTranslation(local,r,position,0);
        for (unsigned c=0;c<3;++c)
        {
            double value=0;
            for (unsigned k=0;k<3;++k) value+=inverse[r*3+k]*world[k*4+c];
            local[r*4+c]=float(value);
        }
    }
    for (float value:local) if (!Finite(value)) return false;
    if (!AffineBasisLooksValid(local)) return false;
    memcpy(result,local,sizeof(local)); return true;
}
static bool ReadCpuNosMount(uintptr_t binding,CpuNosMountSample& mount,float* local)
{
    uintptr_t entries=0; unsigned count=0; uint8_t ready=0,dirty=0;
    if (!SafeRead(binding+0x30,&mount.mode) || (mount.mode&8) ||
        !SafeRead(binding+0x50,&mount.key) || mount.key==~0u ||
        !ReadNonNullPointer(binding+0xb0,&mount.source) ||
        !SafeRead(mount.source+0x2a,&ready) || !SafeRead(mount.source+0x2b,&dirty) || (!ready && dirty) ||
        !SafeRead(mount.source+0x40,&count) || !count || !ReadNonNullPointer(mount.source+0x30,&entries) ||
        !CpuArrayReadable(entries,count,0xa0)) return false;
    mount.mode&=12;
    for (unsigned i=0;i<count;++i)
    {
        const uintptr_t entry=entries+size_t(i)*0xa0; uint32_t key=~0u;
        if (!SafeRead(entry,&key)) return false;
        if (key!=mount.key) continue;
        CpuBoneMatrix matrix;
        if (!SafeCopyFrom(entry+0x50,&matrix,sizeof(matrix)) || !CpuBoneWorld(matrix,local)) return false;
        if (mount.mode&4)
        {
            float offset[16];
            if (!SafeCopyFrom(binding+0x60,&matrix,sizeof(matrix)) || !CpuBoneWorld(matrix,offset) ||
                !CpuNosComposeWorld(local,offset,local)) return false;
        }
        for (unsigned a=0;a<3;++a) if (std::fabs(WorldMatrixPosition(local,a))>20) return false;
        mount.entry=entry; return true;
    }
    return false;
}
struct CpuNosMountHistory
{
    uintptr_t actor=0,parent=0,source=0,entry=0;
    uint64_t actorId=~0ull,parentId=~0ull,nitroId=~0ull;
    uint64_t transform=~0ull;
    uint32_t key=~0u,mode=0;
    CpuPoseHistory pose;
};
// Only consecutive capture cohorts survive. Absent/released attachments cannot
// accumulate, and resets/gaps never bridge a later recycled binding address.
static std::unordered_map<uintptr_t,CpuNosMountHistory> g_cpuNosMountPrevious,g_cpuNosMountCurrent;
static uint64_t g_cpuNosMountEpoch=~0ull;
static LONG64 g_cpuNosMountGeneration=-1;
static double g_cpuNosMountStep=0;
static void BeginCpuNosMountFrame(const CpuPresentationSnapshot& frame)
{
    if (g_cpuNosMountEpoch==frame.epoch && g_cpuNosMountGeneration==frame.generation && g_cpuNosMountStep==frame.clock.stepSeconds) return;
    if (g_cpuNosMountEpoch==frame.epoch && g_cpuNosMountGeneration+1==frame.generation && g_cpuNosMountStep==frame.clock.stepSeconds)
        g_cpuNosMountPrevious.swap(g_cpuNosMountCurrent);
    else g_cpuNosMountPrevious.clear();
    g_cpuNosMountCurrent.clear(); g_cpuNosMountEpoch=frame.epoch;
    g_cpuNosMountGeneration=frame.generation; g_cpuNosMountStep=frame.clock.stepSeconds;
}
static void CaptureCpuNosMount(CpuPresentationSnapshot& frame,const CpuParticleEmitterSample& sample,uintptr_t binding)
{
    if (frame.nosMounts.count(sample.nitro) || frame.clock.tick<0 || frame.clock.stepSeconds<=0) return;
    CpuNosMountSample mount; float local[16];
    if (!ReadCpuNosMount(binding,mount,local)) return;
    // The native mount is binding-parent-relative, whereas the render model
    // can already include a pivot/part transform. Convert through native world
    // before interpolating; composing the raw mount with that model applies
    // the pivot or damage rotation twice and creates a persistent offset.
    float parent[16],world[16],model[16]; bool selected=false;
    if (!ReadCpuParticleActorWorld(sample.parent,sample.parentId,parent) || !CpuNosComposeWorld(parent,local,world)) return;
    for (const auto& body:frame.transforms)
    {
        if (body.owner.actor!=sample.actor || body.owner.actorId!=sample.actorId || body.poseIdentity!=sample.parentId) continue;
        if (!NativeTransformToWorldMatrix(body.native,model) || !CpuNosRelativeWorld(model,world,local)) return;
        mount.transform=body.transform; selected=true; break;
    }
    if (!selected) return;
    CpuNosMountHistory history;
    const auto previous=g_cpuNosMountPrevious.find(sample.nitro);
    if (previous!=g_cpuNosMountPrevious.end())
    {
        const auto& old=previous->second;
        if (old.actor==sample.actor && old.actorId==sample.actorId && old.parent==sample.parent && old.parentId==sample.parentId &&
            old.nitroId==sample.nitroId && old.source==mount.source && old.entry==mount.entry && old.key==mount.key && old.mode==mount.mode && old.transform==mount.transform)
            history=old;
    }
    history.actor=sample.actor; history.actorId=sample.actorId; history.parent=sample.parent;
    history.parentId=sample.parentId; history.nitroId=sample.nitroId;
    history.source=mount.source; history.entry=mount.entry; history.key=mount.key; history.mode=mount.mode;
    history.transform=mount.transform;
    memcpy(mount.presented,local,sizeof(local));
    CpuInterpolate(history.pose,sample.nitroId,local,frame.clock.tick,frame.clock.intervalEndSeconds,
        frame.clock.timeSeconds,mount.presented,AffineBasis);
    g_cpuNosMountCurrent[sample.nitro]=std::move(history);
    frame.nosMounts.emplace(sample.nitro,mount);
}
static bool CpuNosMountCurrent(const CpuNosMountSample& captured,uintptr_t binding)
{
    uintptr_t source=0,entries=0; uint32_t key=~0u,mode=0,entryKey=~0u; unsigned count=0; uint8_t ready=0,dirty=0;
    // Consumption validates the captured record directly. Do not rescan every
    // model mount for each camera/matrix read in every particle job.
    return SafeRead(binding+0x30,&mode) && (mode&12)==captured.mode &&
        SafeRead(binding+0x50,&key) && key==captured.key && ReadNonNullPointer(binding+0xb0,&source) && source==captured.source &&
        SafeRead(source+0x2a,&ready) && SafeRead(source+0x2b,&dirty) && (ready || !dirty) &&
        ReadNonNullPointer(source+0x30,&entries) && SafeRead(source+0x40,&count) &&
        captured.entry>=entries && (captured.entry-entries)%0xa0==0 && (captured.entry-entries)/0xa0<count &&
        SafeRead(captured.entry,&entryKey) && entryKey==captured.key;
}
