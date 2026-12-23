#pragma once

// Native NitroFX owns persistent managed particle references.
static constexpr uintptr_t CpuNitroActorVtableRva=0x2065f50;

static bool CpuNosPointDelta(const float* native,const float* presented,const float* point,float* delta)
{
    double basis[9],inverse[9],relative[3],local[3]{};
    for (unsigned r=0;r<3;++r)
    {
        relative[r]=double(point[r])-WorldMatrixPosition(native,r);
        if (!std::isfinite(relative[r]) || std::fabs(relative[r])>20) return false;
        for (unsigned c=0;c<3;++c)
        {
            basis[r*3+c]=native[r*4+c];
            if (!Finite(native[r*4+c]) || !Finite(presented[r*4+c])) return false;
        }
    }
    if (!interpolator::AffineBasisDetail::Inverse3(basis,inverse)) return false;
    for (unsigned r=0;r<3;++r) for (unsigned c=0;c<3;++c) local[r]+=inverse[r*3+c]*relative[c];
    for (unsigned r=0;r<3;++r)
    {
        double corrected=WorldMatrixPosition(presented,r);
        for (unsigned c=0;c<3;++c) corrected+=double(presented[r*4+c])*local[c];
        const double offset=corrected-point[r];
        if (!std::isfinite(offset) || std::fabs(offset)>10) return false;
        delta[r]=float(offset);
    }
    return true;
}
static bool CpuNosBodyDelta(const CpuPresentationSnapshot& frame,CpuParticleEmitterSample& attachment)
{
    bool found=false;
    // The attachment is already a single-precision world point. Independent
    // submesh histories can round its split origin differently, including
    // across axes under rotation. Agreement below that world-point resolution
    // intermittently rejects otherwise identical body corrections.
    float agreement=1e-4f;
    for (unsigned a=0;a<3;++a)
    {
        const float point=attachment.nativeWorld[12+a];
        if (!Finite(point)) return false;
        agreement=std::max(agreement,2.f*std::fabs(std::nextafter(point,INFINITY)-point));
    }
    agreement=std::min(agreement,.01f);
    for (const auto& body:frame.transforms)
    {
        if (body.owner.actor!=attachment.actor || body.owner.actorId!=attachment.actorId || body.poseIdentity!=attachment.parentId) continue;
        float native[16],presented[16],delta[3];
        if (!body.blended || !NativeTransformToWorldMatrix(body.native,native) ||
            !NativeTransformToWorldMatrix(body.presented,presented) ||
            !CpuNosPointDelta(native,presented,attachment.nativeWorld+12,delta)) return false;
        // Multiple body submeshes must select the same attachment correction.
        for (unsigned a=0;a<3;++a) if (found && std::fabs(delta[a]-attachment.delta[a])>agreement) return false;
        if (!found) attachment.transformHandle=body.transform;
        memcpy(attachment.delta,delta,sizeof(delta)); found=true;
    }
    return found;
}
#include "CpuNosMounts.h"
static bool ValidateCpuNosEmitter(const CpuPresentationSnapshot& frame,const CpuParticleEmitterSample& sample)
{
    uintptr_t table=0,binding=0,self=0,parent=0,particle=0,references=0; uint64_t id=~0ull,reference=~0ull; unsigned count=0;
    if (!SafeRead(sample.actor+8,&id) || id!=sample.actorId ||
        !SafeRead(sample.nitro+8,&id) || id!=sample.nitroId || !ReadNonNullPointer(sample.nitro,&table) || table!=GameBuild::At(g_gameModuleBase,CpuNitroActorVtableRva) ||
        !ReadNonNullPointer(sample.nitro+0x188,&binding) || !ReadNonNullPointer(binding,&table) || table!=GameBuild::At(g_gameModuleBase,0x205db40) ||
        !ReadNonNullPointer(binding+0xa0,&self) || self!=sample.nitro || !ReadNonNullPointer(binding+0xa8,&parent) || parent!=sample.parent ||
        !SafeRead(parent+8,&id) || id!=sample.parentId ||
        sample.type<0x370 || sample.type>0x410 || (sample.type-0x370)%0x20 ||
        !ReadNonNullPointer(sample.nitro+sample.type,&references) || !SafeRead(sample.nitro+sample.type+8,&count) ||
        sample.reference<references || (sample.reference-references)%0x18 || (sample.reference-references)/0x18>=count ||
        !SafeRead(sample.reference,&reference) || reference!=sample.particleId || !ReadNonNullPointer(sample.reference+8,&particle) || particle!=sample.particleActor ||
        !SafeRead(particle+8,&id) || id!=sample.particleId) return false;
    const auto body=frame.byTransform.find(sample.transformHandle);
    if (body==frame.byTransform.end() || body->second>=frame.transforms.size()) return false;
    const auto mount=frame.nosMounts.find(sample.nitro);
    if (mount!=frame.nosMounts.end() && (mount->second.transform!=sample.transformHandle || !CpuNosMountCurrent(mount->second,binding))) return false;
    NativeTransformResource confirm;
    const uintptr_t resource=CpuResource(GameBuild::At(g_gameModuleBase,0x26db030),sample.transformHandle,false);
    return resource && SafeCopyFrom(resource,&confirm,sizeof(confirm)) &&
        !memcmp(confirm.matrix,frame.transforms[body->second].native.matrix,0x50);
}
static bool SelectCpuNosAttachmentWorld(const CpuPresentationSnapshot& frame,const CpuParticleEmitterSample& sample,float* native,float* presented)
{
    const auto found=frame.byTransform.find(sample.transformHandle);
    if (found==frame.byTransform.end() || found->second>=frame.transforms.size()) return false;
    const auto& body=frame.transforms[found->second];
    if (!body.blended || body.owner.actor!=sample.actor || body.owner.actorId!=sample.actorId || body.poseIdentity!=sample.parentId ||
        !NativeTransformToWorldMatrix(body.presented,presented)) return false;
    const auto mount=frame.nosMounts.find(sample.nitro);
    if (mount==frame.nosMounts.end()) return ReadCpuParticleActorWorld(sample.parent,sample.parentId,native);
    if (mount->second.transform!=sample.transformHandle) return false;
    uintptr_t binding=0;
    // The native particle actor already contains the resolved live mount and
    // its binding offset. Preserve the emitter's authored offset from it while
    // presenting the same mount at the shared interpolation timestamp.
    return ReadNonNullPointer(sample.nitro+0x188,&binding) && CpuNosMountCurrent(mount->second,binding) &&
        ReadCpuParticleActorWorld(sample.particleActor,sample.particleId,native) &&
        CpuNosComposeWorld(presented,mount->second.presented,presented);
}
static bool SelectCpuNosEmitterDelta(const CpuPresentationSnapshot& frame,const CpuParticleEmitterSample& sample,const uint8_t* emitter,float* delta)
{
    // Resolve late native attachment publication against its live parent and
    // the immutable body selected at capture.
    float emitterWorld[16],native[16],presented[16];
    memcpy(emitterWorld,emitter+0x20,sizeof(emitterWorld));
    for (float value:emitterWorld) if (!Finite(value)) return false;
    return SelectCpuNosAttachmentWorld(frame,sample,native,presented) &&
        CpuNosPointDelta(native,presented,emitterWorld+12,delta);
}
static bool SelectCpuNosRenderWorld(const CpuPresentationSnapshot& frame,const CpuParticleEmitterSample& sample,const uint8_t* emitter,float* world)
{
    float emitterWorld[16],parent[16],presented[16],delta[3];
    memcpy(emitterWorld,emitter+0x20,sizeof(emitterWorld));
    for (float value:emitterWorld) if (!Finite(value)) return false;
    if (!SelectCpuNosAttachmentWorld(frame,sample,parent,presented) ||
        !CpuNosPointDelta(parent,presented,emitterWorld+12,delta)) return false;
    double basis[9],inverse[9],local[9]{};
    for (unsigned r=0;r<3;++r) for (unsigned c=0;c<3;++c) basis[r*3+c]=parent[r*4+c];
    if (!interpolator::AffineBasisDetail::Inverse3(basis,inverse)) return false;
    for (unsigned r=0;r<3;++r) for (unsigned c=0;c<3;++c) for (unsigned k=0;k<3;++k)
        local[r*3+c]+=inverse[r*3+k]*emitterWorld[c*4+k];
    memcpy(world,emitterWorld,sizeof(emitterWorld));
    for (unsigned r=0;r<3;++r) for (unsigned c=0;c<3;++c)
    {
        double value=0;
        for (unsigned k=0;k<3;++k) value+=double(presented[r*4+k])*local[k*3+c];
        world[c*4+r]=float(value);
    }
    for (unsigned a=0;a<3;++a) world[12+a]+=delta[a];
    for (unsigned i=0;i<16;++i) if (!Finite(world[i])) return false;
    return true;
}
static constexpr uintptr_t CpuNosReferenceGroups[]={0x370,0x390,0x3b0,0x3d0,0x3f0,0x410};
struct CpuNosCandidate { uintptr_t vehicle=0; uint64_t vehicleId=~0ull; uintptr_t nitro=0; };
// Certify every candidate's reference arrays, then their emitter arrays, in
// one OS query each instead of one per array. Metadata only: the ordered
// CpuDiscoverySpan checks in CaptureCpuNosActor still decide admission.
static void PrimeCpuNosArrays(const std::vector<CpuNosCandidate>& candidates)
{
    if (!g_cpuReadableSpans || candidates.empty()) return;
    CpuDiscoveryPageBatch batch;
    for (const auto& candidate:candidates)
        for (uintptr_t group:CpuNosReferenceGroups)
        {
            uintptr_t references=0; unsigned count=0;
            if (SafeRead(candidate.nitro+group+8,&count) && count && ReadNonNullPointer(candidate.nitro+group,&references)) batch.AddSpan(references,count,0x18);
        }
    batch.Flush();
    for (const auto& candidate:candidates)
        for (uintptr_t group:CpuNosReferenceGroups)
        {
            uintptr_t references=0; unsigned count=0;
            if (!SafeRead(candidate.nitro+group+8,&count) || !count || !ReadNonNullPointer(candidate.nitro+group,&references) ||
                !CpuArrayReadable(references,count,0x18)) continue;
            for (unsigned i=0;i<count;++i)
            {
                uintptr_t particle=0,emitters=0; unsigned emitterCount=0;
                if (ReadNonNullPointer(references+size_t(i)*0x18+8,&particle) && SafeRead(particle+0x3b0,&emitterCount) &&
                    emitterCount && ReadNonNullPointer(particle+0x3a8,&emitters)) batch.AddSpan(emitters,emitterCount,8);
            }
        }
    batch.Flush();
}
static void CaptureCpuNosActor(CpuPresentationSnapshot& frame,uintptr_t vehicle,uint64_t vehicleId,uintptr_t nitro)
{
    CpuParticleEmitterSample sample; sample.actor=vehicle; sample.actorId=vehicleId; sample.nitro=nitro;
    uintptr_t binding=0,self=0,table=0;
    if (!SafeRead(nitro+8,&sample.nitroId) || sample.nitroId==~0ull || !ReadNonNullPointer(nitro+0x188,&binding) ||
        !ReadNonNullPointer(binding,&table) || table!=GameBuild::At(g_gameModuleBase,0x205db40) ||
        !ReadNonNullPointer(binding+0xa0,&self) || self!=nitro || !ReadNonNullPointer(binding+0xa8,&sample.parent) ||
        !SafeRead(sample.parent+8,&sample.parentId) || sample.parentId==~0ull) return;
    CaptureCpuNosMount(frame,sample,binding);
    for (uintptr_t group:CpuNosReferenceGroups)
    {
        uintptr_t references=0; unsigned count=0; sample.type=unsigned(group);
        if (!CpuDiscoveryRead(nitro+group+8,&count) || (count && !CpuDiscoveryPtr(nitro+group,&references)) || !CpuDiscoverySpan(references,count,0x18)) continue;
        for (unsigned i=0;i<count;++i)
        {
            sample.reference=references+size_t(i)*0x18;
            uint64_t reference=~0ull;
            if (!CpuDiscoveryRead(sample.reference,&reference) || reference==~0ull ||
                !CpuDiscoveryPtr(sample.reference+8,&sample.particleActor) || !CpuDiscoveryRead(sample.particleActor+8,&sample.particleId) || sample.particleId!=reference) continue;
            uintptr_t emitters=0; unsigned emitterCount=0;
            if (!CpuDiscoveryRead(sample.particleActor+0x3b0,&emitterCount) ||
                (emitterCount && !CpuDiscoveryPtr(sample.particleActor+0x3a8,&emitters)) || !CpuDiscoverySpan(emitters,emitterCount,8)) continue;
            for (unsigned j=0;j<emitterCount;++j)
            {
                uintptr_t emitter=0;
                if (!CpuDiscoveryPtr(emitters+size_t(j)*8,&emitter) || !CpuDiscoveryPtr(emitter,&table) || table!=GameBuild::At(g_gameModuleBase,CpuParticleEmitterVtableRva) ||
                    !CpuDiscoveryPtr(emitter+0x60,&sample.state) || !SafeCopyFrom(emitter+0x20,sample.nativeWorld,sizeof(sample.nativeWorld))) continue;
                bool finite=true; for (float value:sample.nativeWorld) finite=finite && Finite(value);
                if (!finite || !CpuNosBodyDelta(frame,sample)) continue;
                const auto added=frame.particleEmitters.emplace(emitter,sample);
                if (!added.second)
                {
                    auto& old=added.first->second;
                    if (old.nitro!=nitro || old.nitroId!=sample.nitroId || old.parent!=sample.parent || old.parentId!=sample.parentId ||
                        old.actor!=vehicle || old.actorId!=vehicleId || old.particleActor!=sample.particleActor || old.particleId!=sample.particleId ||
                        old.state!=sample.state || memcmp(old.delta,sample.delta,sizeof(sample.delta))) old.ambiguous=true;
                }
            }
        }
    }
}
static void CaptureCpuNosEmitters(CpuPresentationSnapshot& frame)
{
    BeginCpuNosMountFrame(frame);
    if (!g_cpuParticleEmitterInstalled.load(std::memory_order_acquire) || frame.transforms.empty() || !GameBuild::Rva(CpuNitroActorVtableRva)) return;
    CpuArrayReadScope readable;
    // Walk scratch keeps its capacity; g_presentationLock serializes captures.
    static std::vector<uintptr_t> nodes; static CpuHandleIndex visited; static std::vector<CpuNosCandidate> candidates;
    const auto firstVisit=[&](uintptr_t node){ if (visited.Find(node)!=SIZE_MAX) return false; visited.Insert(node,0); return true; };
    candidates.clear();
    for (const auto& vehicle:frame.vehicleRoots)
    {
        nodes.assign(1,vehicle.first); visited.Clear(); visited.Insert(vehicle.first,0);
        for (size_t n=0;n<nodes.size();++n)
        {
            const uintptr_t node=nodes[n]; uintptr_t binding=0,table=0,self=0,children=0; unsigned count=0;
            if (!CpuDiscoveryPtr(node+0x188,&binding) || !CpuDiscoveryPtr(binding,&table) || table!=GameBuild::At(g_gameModuleBase,0x205db40) ||
                !CpuDiscoveryPtr(binding+0xa0,&self) || self!=node || !CpuDiscoveryRead(binding+0xc0,&count) ||
                (count && !CpuDiscoveryPtr(binding+0xb8,&children)) || !CpuDiscoverySpan(children,count,8)) continue;
            for (unsigned i=0;i<count;++i)
            {
                uintptr_t child=0,childBinding=0,parent=0;
                if (!CpuDiscoveryPtr(children+size_t(i)*8,&child) || !CpuDiscoveryPtr(child+0x188,&childBinding) ||
                    !CpuDiscoveryPtr(childBinding,&table) || table!=GameBuild::At(g_gameModuleBase,0x205db40) ||
                    !CpuDiscoveryPtr(childBinding+0xa0,&self) || self!=child || !CpuDiscoveryPtr(childBinding+0xa8,&parent) || parent!=node ||
                    !firstVisit(child)) continue;
                nodes.push_back(child);
                if (CpuDiscoveryPtr(child,&table) && table==GameBuild::At(g_gameModuleBase,CpuNitroActorVtableRva))
                    candidates.push_back({vehicle.first,vehicle.second.actorId,child});
            }
        }
    }
    // Capture in walk order once all candidate arrays are certified together.
    PrimeCpuNosArrays(candidates);
    for (const auto& candidate:candidates) CaptureCpuNosActor(frame,candidate.vehicle,candidate.vehicleId,candidate.nitro);
}
