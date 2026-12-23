#pragma once
#include "PlayerTagNative.h"

// Flash builds owned batches before car publication. Correct a private copy at
// the final draw builder using the car snapshot latched by this render frame.
static PlayerTagNative::MovieFn g_playerTagMovieOriginal=nullptr;
static PlayerTagNative::BeginFn g_playerTagBeginOriginal=nullptr;
static PlayerTagNative::BatchFn g_playerTagBatchOriginal=nullptr;
static PlayerTagNative::DrawFn g_playerTagDrawOriginal=nullptr;

struct PlayerTagBinding
{
    uintptr_t parent=0;
    uint64_t actorId=~0ull,epoch=0;
    float offset[4]{};
    double nativeAnchor[3]{};
    bool hologram=false;
    float nativeParent[16]{};
};
struct PlayerTagBatch
{
    PlayerTagBinding binding;
    PlayerTagNative::Pose pose{};
    unsigned mode=0;
    uint8_t flags[3]{};
    bool valid=false,occupied=false;
};
static SRWLOCK g_playerTagBatchLock=SRWLOCK_INIT;
struct PlayerTagBatchLock
{
    PlayerTagBatchLock() { AcquireSRWLockExclusive(&g_playerTagBatchLock); }
    ~PlayerTagBatchLock() { ReleaseSRWLockExclusive(&g_playerTagBatchLock); }
    PlayerTagBatchLock(const PlayerTagBatchLock&)=delete;
    PlayerTagBatchLock& operator=(const PlayerTagBatchLock&)=delete;
};
static std::unordered_map<uintptr_t,std::vector<PlayerTagBatch>> g_playerTagBatches;
static thread_local const PlayerTagBinding* g_playerTagBinding=nullptr;

static bool ReadHolographicsParent(uintptr_t actor,unsigned requiredFlags,uintptr_t& binding,uintptr_t& parent)
{
    uintptr_t vt=0,self=0;
    unsigned flags=0;
    return ReadNonNullPointer(actor+0x188,&binding) && ReadNonNullPointer(binding,&vt) &&
        vt==GameBuild::At(g_gameModuleBase,0x205db40) &&
        ReadNonNullPointer(binding+0x18,&self) && self==actor &&
        ReadNonNullPointer(binding+0xa0,&self) && self==actor &&
        SafeRead(binding+0x30,&flags) && (flags&requiredFlags)==requiredFlags &&
        ReadNonNullPointer(binding+0xa8,&parent);
}
static bool CaptureHolographicsBinding(uintptr_t movie,PlayerTagBinding& out)
{
    uintptr_t component=0,actor=0,vt=0,linkedMovie=0;
    if (!CpuInterpolationEnabled() || !g_presentationActive.load() ||
        !ReadNonNullPointer(movie+0xd0,&component) || !ReadNonNullPointer(component,&vt) ||
        vt!=GameBuild::At(g_gameModuleBase,0x2100df0) ||
        !ReadNonNullPointer(component+0x138,&linkedMovie) || linkedMovie!=movie ||
        !ReadNonNullPointer(component+0x18,&actor) || !ReadNonNullPointer(actor,&vt)) return false;

    // Capture into fresh state so failed or reused output cannot mix billboard
    // anchors with a vehicle-relative panel pose.
    PlayerTagBinding captured;
    captured.epoch=g_cpuPresentationEpoch.load();
    if (vt==GameBuild::At(g_gameModuleBase,0x20865a0))
    {
        uintptr_t binding=0,localPose=0;
        uint8_t ancestor=0;
        if (!SafeRead(component+0x94,&ancestor) || ancestor ||
            !SafeRead(component+0x178,&localPose) || localPose ||
            !ReadHolographicsParent(actor,7,binding,captured.parent) ||
            !CpuVehicleActor(captured.parent,&captured.actorId) ||
            !SafeCopyFrom(binding+0x90,captured.offset,sizeof(captured.offset)) || captured.offset[3]!=1) return false;

        // A null optional pose is the supported billboard mode.
        float anchor[8];
        if (!SafeCopyFrom(actor+0x240,anchor,sizeof(anchor))) return false;
        for (unsigned c=0;c<3;++c)
        {
            if (!Finite(captured.offset[c]) || std::fabs(captured.offset[c])>20 ||
                !Finite(anchor[c]) || !Finite(anchor[c+4])) return false;
            captured.nativeAnchor[c]=double(anchor[c])+anchor[c+4];
        }
        out=captured;
        return true;
    }
    if (vt!=GameBuild::At(g_gameModuleBase,0x2085a60) &&
        vt!=GameBuild::At(g_gameModuleBase,0x20a61e0)) return false;

    // Dashboards can attach through body/handlebar actors. Follow reciprocal
    // links only, with a bounded cycle guard. Bit 2 is optional on this chain;
    // the resolved attachment still requires bits 0 and 1 at every link.
    std::array<uintptr_t,64> visited{};
    size_t count=0;
    while (count<visited.size())
    {
        for (size_t i=0;i<count;++i) if (visited[i]==actor) return false;
        visited[count++]=actor;
        uintptr_t binding=0,parent=0;
        if (!ReadHolographicsParent(actor,3,binding,parent)) return false;
        if (CpuVehicleActor(parent,&captured.actorId))
        {
            CpuVehicleRootSample root;
            if (!ReadCpuActorRoot(parent,captured.actorId,root)) return false;
            captured.parent=parent;
            captured.hologram=true;
            memcpy(captured.nativeParent,root.world,sizeof(root.world));
            out=captured;
            return true;
        }
        actor=parent;
    }
    return false;
}
static void InvokePlayerTagMovie(uintptr_t movie,uintptr_t renderer,const PlayerTagBinding* binding)
{
    const auto previous=g_playerTagBinding;
    g_playerTagBinding=binding;
    __try { g_playerTagMovieOriginal(movie,renderer); }
    __finally { g_playerTagBinding=previous; }
}
static void __fastcall PlayerTagMovieHook(uintptr_t movie,uintptr_t renderer)
{
    PlayerTagBinding binding;
    const bool captured=CaptureHolographicsBinding(movie,binding);
    InvokePlayerTagMovie(movie,renderer,captured?&binding:nullptr);
}
static void __fastcall PlayerTagBeginHook(uintptr_t provider)
{
    // The native worker resets these same batch arrays at this boundary.
    {
        PlayerTagBatchLock lock;
        g_playerTagBatches.clear();
    }
    g_playerTagBeginOriginal(provider);
}
static void RememberPlayerTagBatch(uintptr_t resource,const PlayerTagBinding* binding)
{
    uintptr_t records=0;
    unsigned count=0;
    if (!ReadNonNullPointer(resource+PlayerTagNative::batchArrayOffset,&records) ||
        !SafeRead(resource+PlayerTagNative::batchCountOffset,&count) ||
        !count || count>PlayerTagNative::maxBatchesPerResource) return;

    const uintptr_t record=records+size_t(count-1)*sizeof(PlayerTagNative::Batch);
    PlayerTagBatch entry;
    if (!SafeCopyFrom(record+offsetof(PlayerTagNative::Batch,pose),&entry.pose,sizeof(entry.pose)) ||
        !SafeRead(record+offsetof(PlayerTagNative::Batch,mode),&entry.mode) ||
        !SafeCopyFrom(record+offsetof(PlayerTagNative::Batch,flags),entry.flags,sizeof(entry.flags))) return;
    entry.occupied=true;
    entry.valid=binding && entry.flags[0];
    if (binding) entry.binding=*binding;

    PlayerTagBatchLock lock;
    if (g_playerTagBatches.size()>=PlayerTagNative::maxTrackedResources && !g_playerTagBatches.count(resource)) return;
    auto& entries=g_playerTagBatches[resource];
    if (entries.size()<count) entries.resize(count);
    auto& old=entries[count-1];
    // Native deduplication can share a batch between movies. Ambiguous owners
    // stay native, even when a later glyph from either movie reuses the batch.
    if (old.occupied)
    {
        if (!old.valid || !entry.valid || memcmp(&old.pose,&entry.pose,sizeof(entry.pose)) ||
            old.mode!=entry.mode || memcmp(old.flags,entry.flags,sizeof(entry.flags)) ||
            old.binding.parent!=entry.binding.parent || old.binding.actorId!=entry.binding.actorId ||
            old.binding.epoch!=entry.binding.epoch ||
            old.binding.hologram!=entry.binding.hologram ||
            memcmp(old.binding.nativeParent,entry.binding.nativeParent,sizeof(entry.binding.nativeParent)) ||
            memcmp(old.binding.offset,entry.binding.offset,sizeof(entry.binding.offset)) ||
            memcmp(old.binding.nativeAnchor,entry.binding.nativeAnchor,sizeof(entry.binding.nativeAnchor))) old.valid=false;
        return;
    }
    old=entry;
}
static void __fastcall PlayerTagBatchHook(uintptr_t resource,int mode,uint8_t world,const float* matrix,
    const float* low,uint8_t flag1,uint8_t flag2,int flags)
{
    g_playerTagBatchOriginal(resource,mode,world,matrix,low,flag1,flag2,flags);
    try { RememberPlayerTagBatch(resource,world?g_playerTagBinding:nullptr); }
    catch (...)
    {
        PlayerTagBatchLock lock;
        g_playerTagBatches.erase(resource);
    }
}
static bool PresentVehicleHologram(const PlayerTagBinding& binding,const float* parent,PlayerTagNative::Pose& pose)
{
    NativeTransformResource native{};
    memcpy(native.matrix,pose.matrix,sizeof(native.matrix));
    memcpy(native.low,pose.low,sizeof(native.low));
    float world[16],selected[16],delta[9]{};
    if (!CameraRigidBasis(binding.nativeParent) || !NativeTransformToWorldMatrix(native,world)) return false;
    memcpy(selected,world,sizeof(selected));
    // P * inverse(N): preserve the panel's local scale, rotation, attachment
    // offset and glyph placement while moving it to the selected vehicle pose.
    for (unsigned r=0;r<3;++r) for (unsigned c=0;c<3;++c) for (unsigned k=0;k<3;++k)
        delta[r*3+c]+=parent[r*4+k]*binding.nativeParent[c*4+k];
    for (unsigned r=0;r<3;++r)
    {
        for (unsigned c=0;c<3;++c)
        {
            selected[r*4+c]=0;
            for (unsigned k=0;k<3;++k) selected[r*4+c]+=delta[r*3+k]*world[k*4+c];
        }
        double position=WorldMatrixPosition(parent,r);
        for (unsigned k=0;k<3;++k) position+=delta[r*3+k]*
            (WorldMatrixPosition(world,k)-WorldMatrixPosition(binding.nativeParent,k));
        selected[12+r]=float(position-double(selected[3+r*4]));
        if (!std::isfinite(position) || std::fabs(position)>10000000 || !Finite(selected[12+r])) return false;
    }
    if (!AffineBasisLooksValid(selected)) return false;
    const auto presented=WorldMatrixToNativeTransform(native,selected);
    memcpy(pose.matrix,presented.matrix,sizeof(pose.matrix));
    memcpy(pose.low,presented.low,sizeof(pose.low));
    return true;
}
static bool SelectPlayerTagBatch(uintptr_t resource,uintptr_t record,PlayerTagNative::Batch& output)
{
    if (!CpuFrameCurrent()) return false;
    uintptr_t records=0;
    unsigned count=0;
    if (!ReadNonNullPointer(resource+PlayerTagNative::batchArrayOffset,&records) ||
        !SafeRead(resource+PlayerTagNative::batchCountOffset,&count) ||
        count>PlayerTagNative::maxBatchesPerResource || record<records ||
        (record-records)%sizeof(PlayerTagNative::Batch) ||
        (record-records)/sizeof(PlayerTagNative::Batch)>=count) return false;

    PlayerTagBatch entry;
    {
        PlayerTagBatchLock lock;
        const auto found=g_playerTagBatches.find(resource);
        const auto index=(record-records)/sizeof(PlayerTagNative::Batch);
        if (found==g_playerTagBatches.end() || index>=found->second.size() || !found->second[index].valid) return false;
        entry=found->second[index];
    }
    if (!SafeCopyFrom(record,&output,sizeof(output)) || memcmp(&output.pose,&entry.pose,sizeof(entry.pose)) ||
        output.mode!=entry.mode || memcmp(output.flags,entry.flags,sizeof(entry.flags))) return false;

    const auto& frame=*g_renderCpuSnapshot;
    if (entry.binding.epoch!=frame.epoch) return false;
    const auto root=frame.vehicleRoots.find(entry.binding.parent);
    if (root==frame.vehicleRoots.end() || root->second.actorId!=entry.binding.actorId ||
        !root->second.blended || !CameraRigidBasis(root->second.presented)) return false;
    if (entry.binding.hologram)
        return PresentVehicleHologram(entry.binding,root->second.presented,output.pose);
    for (unsigned c=0;c<3;++c)
    {
        double selected=WorldMatrixPosition(root->second.presented,c);
        for (unsigned axis=0;axis<3;++axis) selected+=root->second.presented[c*4+axis]*entry.binding.offset[axis];
        // Preserve the native billboard basis/scale and screen-dependent lift.
        selected+=double(entry.pose.matrix[12+c])+entry.pose.low[c]-entry.binding.nativeAnchor[c];
        const float low=float(selected-entry.pose.matrix[12+c]);
        if (!std::isfinite(selected) || std::fabs(selected)>10000000 || !Finite(low)) return false;
        output.pose.low[c]=low;
    }
    return true;
}
static void __fastcall PlayerTagDrawHook(uintptr_t pipeline,uintptr_t view,uintptr_t resource,uintptr_t record,
    uintptr_t span,uintptr_t flags,uintptr_t vertices,uintptr_t indices,uintptr_t state,uintptr_t a10,uintptr_t a11,uintptr_t a12)
{
    PlayerTagNative::Batch selected;
    const uintptr_t input=SelectPlayerTagBatch(resource,record,selected)?reinterpret_cast<uintptr_t>(&selected):record;
    g_playerTagDrawOriginal(pipeline,view,resource,input,span,flags,vertices,indices,state,a10,a11,a12);
}
