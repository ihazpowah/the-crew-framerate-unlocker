#pragma once

// Included inside IntegratedController by CpuInterpolation.h, in dependency order.
// The breadcrumb ribbon rebuilds at render cadence, but its first spline key follows
// the anchor vehicle's physics endpoint. Delivery moves that key's contribution onto
// the presented vehicle in a private vertex copy; the other keys already advance.
struct CpuRibbonBuilds
{
    static constexpr unsigned capacity=4;
    uintptr_t ribbon[capacity]{};
    uint32_t segments[capacity]{};
    unsigned count=0;
};
static CpuRibbonBuilds g_cpuRibbonBuilds; // g_presentationLock
static void CpuObserveRibbonBuild(uintptr_t ribbon,uint32_t segments) // g_presentationLock
{
    auto& builds=g_cpuRibbonBuilds;
    for (unsigned i=0;i<builds.count;++i) if (builds.ribbon[i]==ribbon) { builds.segments[i]=segments; return; }
    if (builds.count==CpuRibbonBuilds::capacity) return;
    builds.ribbon[builds.count]=ribbon; builds.segments[builds.count++]=segments;
}
// The first key's weight at spline parameter t in the native Kochanek-Bartels
// evaluation: uniform key times, with both end keys duplicated. Requires 3+ keys.
static float CpuRibbonFirstKeyWeight(float t,unsigned keys,float tension,float continuity,float bias)
{
    const float x=t*float(keys-1);
    if (!(x<2.f)) return 0;
    const unsigned segment=x<1.f ? 0 : 1;
    const float s=x-float(segment),s2=s*s,s3=s2*s,h10=s3-2*s2+s,scale=1-tension;
    if (segment) return -h10*.5f*scale*(1+continuity)*(1+bias);
    const float h00=2*s3-3*s2+1,h11=s3-s2;
    return h00-h10*scale*(1-continuity)*(1-bias)-h11*.5f*scale*(1-continuity)*(1+bias);
}
static void CaptureCpuRibbon(CpuPresentationSnapshot& frame,uintptr_t ribbon,uint32_t segments)
{
    static constexpr double maxAnchorDistanceSquared=100;
    uint64_t handle=~0ull; uintptr_t keysAddress=0; uint8_t built=0,dirty=0;
    uint32_t keys=0; float first[3],shape[3];
    const uintptr_t root=GameBuild::At(g_gameModuleBase, CpuRibbonRootRva);
    if (!segments || segments>0x10000 || !SafeRead(ribbon,&handle) || !SafeRead(ribbon+8,&built) || !built ||
        !SafeRead(ribbon+0x80,&keys) || keys<3 || !ReadNonNullPointer(ribbon+0x78,&keysAddress) ||
        !SafeCopyFrom(keysAddress,first,sizeof(first)) || !SafeCopyFrom(ribbon+0x100,shape,sizeof(shape)) ||
        !SafeRead(root+8,&dirty) || !Finite(shape[0]) || !Finite(shape[1]) || !Finite(shape[2])) return;
    // The first key sits horizontally close to its vehicle's root. A ribbon with no
    // vehicle there, or anchored to one without a blended pose, keeps native placement.
    const CpuVehicleRootSample* anchor=nullptr;
    double nearest=maxAnchorDistanceSquared;
    for (const auto& item:frame.vehicleRoots)
    {
        const double dx=first[0]-WorldMatrixPosition(item.second.world,0),dy=first[1]-WorldMatrixPosition(item.second.world,1);
        const double distance=dx*dx+dy*dy;
        if (distance<=nearest) { nearest=distance; anchor=&item.second; }
    }
    if (!anchor || !anchor->blended) return;
    double delta[3];
    for (int a=0;a<3;++a) delta[a]=WorldMatrixPosition(anchor->presented,a)-WorldMatrixPosition(anchor->world,a);
    if (!delta[0] && !delta[1] && !delta[2]) return; // A parked vehicle's native mesh is already correct.
    CpuRibbonSample sample;
    sample.handle=handle; sample.object=CpuResource(root,handle,dirty!=0);
    if (!sample.object || !SafeCopyFrom(sample.object,sample.mesh,sizeof(sample.mesh))) return;
    memcpy(&sample.vertices,sample.mesh+8,8); memcpy(&sample.count,sample.mesh+0x10,4);
    if (!sample.mesh[0x4d] || !sample.vertices || sample.count!=segments*6) return;
    sample.offset=uint32_t(frame.ribbonVertices.size());
    frame.ribbonVertices.resize(size_t(sample.offset)+sample.count);
    auto* output=frame.ribbonVertices.data()+sample.offset;
    if (!SafeCopyFrom(sample.vertices,output,size_t(sample.count)*sizeof(CpuRibbonVertex))) { frame.ribbonVertices.resize(sample.offset); return; }
    // Each quad holds two rings: vertices 0,2,3 at its start and 1,4,5 at its end.
    // Rings run from the far key (t=1) to the first key (t=0).
    sample.unchanged=sample.count;
    float end=CpuRibbonFirstKeyWeight(0,keys,shape[0],shape[1],shape[2]);
    for (uint32_t quad=segments;quad-->0;)
    {
        const float start=CpuRibbonFirstKeyWeight(1-float(quad)/segments,keys,shape[0],shape[1],shape[2]);
        if (start==0 && end==0) break;
        sample.unchanged=quad*6;
        auto* vertex=output+size_t(quad)*6;
        for (unsigned v=0;v<6;++v)
        {
            const float weight=v==1 || v==4 || v==5 ? end : start;
            for (unsigned a=0;a<3;++a) vertex[v].position[a]+=float(delta[a]*weight);
        }
        end=start;
    }
    frame.ribbons.push_back(sample);
}
static void CaptureCpuRibbons(CpuPresentationSnapshot& frame,const CpuRibbonBuilds& builds)
{
    for (unsigned i=0;i<builds.count;++i) CaptureCpuRibbon(frame,builds.ribbon[i],builds.segments[i]);
    // The arena no longer moves: publish each private mesh's vertex pointer.
    for (auto& sample:frame.ribbons)
    {
        const auto* vertices=frame.ribbonVertices.data()+sample.offset;
        memcpy(sample.mesh+8,&vertices,8);
    }
}
