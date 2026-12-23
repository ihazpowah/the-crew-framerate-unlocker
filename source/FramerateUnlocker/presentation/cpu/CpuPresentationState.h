#pragma once

// Included inside IntegratedController by CpuInterpolation.h, in dependency order.
static std::atomic<bool> g_cpuInterpolationHooksInstalled{false};
static std::atomic<uint64_t> g_cpuPresentationEpoch{0};
static bool CpuInterpolationEnabled()
{ return g_cpuInterpolationHooksInstalled.load(std::memory_order_acquire) && g_highFpsPresentationEnabled.load(std::memory_order_acquire); }

struct SelectedVehicleBinding { uintptr_t component=0, actor=0, physics=0; uint64_t actorId=0; };
struct CpuCameraBinding { uintptr_t owner=0, source=0; uint64_t handle=~0ull; };
struct alignas(16) NativeTransformResource { uint8_t header[16]; float matrix[16], low[4]; };
static_assert(sizeof(NativeTransformResource)==0x60);
using CpuPoseHistory=interpolator::EndpointHistory<16>;
struct CpuHistoryOwner
{
    uintptr_t actor=0,component=0;
    uint64_t actorId=~0ull;
    bool operator==(const CpuHistoryOwner& other) const
    { return actor==other.actor && component==other.component && actorId==other.actorId; }
};
struct CpuTransformSample
{
    uint64_t transform=~0ull, poseIdentity=0;
    NativeTransformResource native{}, presented{};
    bool blended=false;
    bool characterRoot=false; // Passes through while the root moves within a physics tick.
    CpuHistoryOwner owner;
};
static constexpr uintptr_t CpuPaletteRootRva=0x26da300;
struct alignas(16) CpuBoneMatrix { float values[16]{}; };
struct CpuPaletteResource { uintptr_t observers=0, matrices=0; uint32_t count=0, capacity=0; };
static_assert(sizeof(CpuPaletteResource)==0x18);
struct CpuPaletteSample
{
    uint64_t handle=~0ull, poseIdentity=0;
    CpuPaletteResource resource;
    std::vector<CpuBoneMatrix> native, presented;
    CpuHistoryOwner owner;
};
struct CpuPaletteHistory { uint64_t poseIdentity=0; std::vector<CpuPoseHistory> bones; };
static constexpr uintptr_t CpuWheelRootRva=0x26dc6d0;
struct alignas(16) CpuWheelResource { uint8_t bytes[0x130]{}; };
struct CpuWheelSample { uint64_t handle=~0ull,poseIdentity=0; CpuWheelResource native{},presented{}; bool blended=false; CpuHistoryOwner owner; uintptr_t wheelActor=0; };
struct CpuParticleEmitterSample
{
    uintptr_t actor=0,particleActor=0,state=0,queue=0;
    uint64_t actorId=~0ull,particleId=~0ull,asset=~0ull,wheelHandle=~0ull;
    unsigned wheel=0,type=0;
    // Managed NitroFX ownership and its native body attachment.
    uintptr_t nitro=0,parent=0,reference=0;
    uint64_t nitroId=~0ull,parentId=~0ull,transformHandle=~0ull;
    float nativeWorld[16]{},delta[3]{};
    bool ambiguous=false;
    uintptr_t effectManager=0;
    unsigned queueOffset=0;
    float attachmentWorld[16]{};
    bool renderOnly=false;
};
struct CpuTyreParticlePosition
{
    float age=0,lifetime=0;
    double world[3]{};
};
struct CpuTyreParticlePresentation
{
    uintptr_t state=0,config=0;
    std::unordered_map<uint32_t,CpuTyreParticlePosition> points;
};
struct CpuVehicleRootSample
{
    uint64_t actorId=~0ull;
    alignas(16) uint8_t native[0x50]{};
    float world[16]{},presented[16]{};
    bool blended=false;
};
struct CpuNosMountSample
{
    uintptr_t source=0,entry=0;
    uint64_t transform=~0ull;
    uint32_t key=~0u,mode=0;
    float presented[16]{}; // Mount relative to the selected render model.
};
static constexpr uintptr_t CpuRibbonRootRva=0x26da580;
struct CpuRibbonVertex { float position[3]; uint32_t attributes[5]; CpuRibbonVertex() {} }; // Filled by copy.
static_assert(sizeof(CpuRibbonVertex)==32);
struct CpuRibbonSample
{
    uint64_t handle=~0ull;
    uintptr_t object=0,vertices=0;
    uint32_t count=0,offset=0; // Range in the snapshot's vertex arena.
    uint32_t unchanged=0; // Leading vertices that still match the native mesh.
    alignas(16) uint8_t mesh[0x60]{}; // Private resource: native fields, private vertex pointer.
};
// Per-render handle -> sample index. One flat allocation per snapshot instead
// of a heap node per entry; emplace keeps the first index, like unordered_map.
class CpuSampleIndex
{
    using Slot=std::pair<uint64_t,size_t>;
    static constexpr size_t empty=SIZE_MAX;
    std::vector<Slot> slots;
    size_t used=0;
    size_t Home(uint64_t key) const { return size_t((key*0x9e3779b97f4a7c15ull)>>32)&(slots.size()-1); }
    void Grow(size_t capacity)
    {
        std::vector<Slot> old(capacity,Slot{0,empty}); old.swap(slots);
        for (const auto& slot:old) if (slot.second!=empty)
        { size_t i=Home(slot.first); while (slots[i].second!=empty) i=(i+1)&(slots.size()-1); slots[i]=slot; }
    }
public:
    using const_iterator=const Slot*;
    void reserve(size_t entries)
    { size_t capacity=16; while (capacity<entries*2) capacity*=2; if (capacity>slots.size()) Grow(capacity); }
    std::pair<const_iterator,bool> emplace(uint64_t key,size_t value)
    {
        if ((used+1)*2>slots.size()) reserve(used+1);
        size_t i=Home(key);
        for (;slots[i].second!=empty;i=(i+1)&(slots.size()-1)) if (slots[i].first==key) return {&slots[i],false};
        slots[i]={key,value}; ++used; return {&slots[i],true};
    }
    const_iterator find(uint64_t key) const
    {
        if (slots.empty()) return end();
        for (size_t i=Home(key);slots[i].second!=empty;i=(i+1)&(slots.size()-1)) if (slots[i].first==key) return &slots[i];
        return end();
    }
    // Like unordered_map: inserts 0 when absent. Never store SIZE_MAX.
    size_t& operator[](uint64_t key) { const auto slot=emplace(key,0).first; return slots[size_t(slot-slots.data())].second; }
    void clear() { std::fill(slots.begin(),slots.end(),Slot{0,empty}); used=0; }
    const_iterator end() const { return nullptr; }
    size_t at(uint64_t key) const
    { const auto found=find(key); if (found==end()) throw std::out_of_range("CpuSampleIndex"); return found->second; }
    size_t count(uint64_t key) const { return find(key)!=end(); }
    size_t size() const { return used; }
};
enum class CpuFramePhase { ProducerInputs, Presentation };
struct CpuPresentationSnapshot
{
    uint64_t epoch=0;
    LONG64 generation=-1;
    PresentationFrameClock clock;
    uintptr_t transformTable=0, cameraTable=0, paletteTable=0;
    std::vector<CpuTransformSample> transforms;
    CpuSampleIndex byTransform;
    std::vector<CpuPaletteSample> palettes;
    CpuSampleIndex byPalette;
    CpuCameraBinding camera;
    NativeCameraPose nativeCamera{}, presentedCamera{};
    bool cameraBlended=false;
    bool captured=false; // Built by CaptureCpuFrame: every transform passed admission.

    uintptr_t wheelTable=0;
    std::vector<CpuWheelSample> wheels;
    CpuSampleIndex byWheel;
    std::unordered_map<uintptr_t,CpuVehicleRootSample> vehicleRoots;
    std::unordered_map<uintptr_t,CpuParticleEmitterSample> particleEmitters;
    CpuSampleIndex surfaceEmittersByState; // state -> emitter, 0 when ambiguous
    std::unordered_map<uintptr_t,CpuTyreParticlePresentation> tyreParticles;
    std::unordered_map<uintptr_t,CpuNosMountSample> nosMounts;
    std::vector<CpuRibbonVertex> ribbonVertices;
    std::vector<CpuRibbonSample> ribbons;
    CpuFramePhase phase=CpuFramePhase::Presentation;
    // Return every field to its default while keeping container capacity.
    void Recycle()
    {
        epoch=0; generation=-1; clock={}; transformTable=cameraTable=paletteTable=0;
        transforms.clear(); byTransform.clear(); palettes.clear(); byPalette.clear();
        camera={}; nativeCamera={}; presentedCamera={}; cameraBlended=false; captured=false;
        wheelTable=0; wheels.clear(); byWheel.clear(); vehicleRoots.clear(); particleEmitters.clear();
        surfaceEmittersByState.clear(); tyreParticles.clear(); nosMounts.clear();
        ribbonVertices.clear(); ribbons.clear();
        phase=CpuFramePhase::Presentation;
    }
};
static_assert(sizeof(CpuPresentationSnapshot)==0x2e0,"Reset every new snapshot field in Recycle()");
static SelectedVehicleBinding g_selectedVehicleBinding;
static CpuCameraBinding g_cpuCamera;
struct VehicleLifetimeRecord
{
    uint64_t actorId=~0ull;
    uintptr_t component=0, componentTable=0, puzzle=0, body=0;
    uint64_t bodyId=~0ull;
};
// Native lifetime tracking survives interpolation/FPS resets. Constructors may
// run before an actor receives its managed identity or derived vtable.
static std::unordered_map<uintptr_t,VehicleLifetimeRecord> g_vehicleLifetimes; // g_presentationLock
struct PropLifetimeRecord { uintptr_t actor=0; uint64_t actorId=~0ull, revision=0; };
static std::unordered_map<uintptr_t,PropLifetimeRecord> g_propLifetimes; // component -> lifetime, g_presentationLock
struct CharacterLifetimeRecord { uint64_t actorId=~0ull, revision=0; };
static std::unordered_map<uintptr_t,CharacterLifetimeRecord> g_characterLifetimes; // actor -> lifetime, g_presentationLock
static uint64_t g_cpuPropRevision=0;
static uintptr_t g_cpuBootstrappedRegistry=0; // lifetime roster, not interpolation history
// Missed captures retain endpoints for at least 60 ticks AND one second.
// Active observations refresh age even when every native pose byte is stationary.
template <typename T> struct CpuResourceHistory : interpolator::CaptureObservation
{
    uint64_t handle=~0ull;
    CpuHistoryOwner owner;
    LONG64 nativeMotionTick=-2; // Last tick a character root moved within.
    // Transforms (CpuPresentModels): the last full presentation left equal endpoints for these
    // native matrix and low-position bytes (staticNative.matrix and .low).
    bool staticPose=false; NativeTransformResource staticNative{};
    // Consecutive presentations that left these same staticNative bytes still (saturates).
    uint8_t staticFrames=0;
    T value{};
};
// Native pool slot indices; a single multiply replaces byte-wise FNV hashing.
struct CpuSlotHash { size_t operator()(uint32_t slot) const { return size_t((uint64_t(slot)*0x9e3779b97f4a7c15ull)>>32); } };
template<class T> using CpuHistoryStore=interpolator::Session<uint32_t,CpuResourceHistory<T>,CpuSlotHash>;
static CpuHistoryStore<CpuPoseHistory> g_cpuTransformHistory,g_cpuWheelHistory;
static interpolator::Session<uintptr_t,CpuResourceHistory<CpuPoseHistory>> g_cpuVehicleRootHistory;
static CpuHistoryStore<CpuPaletteHistory> g_cpuPaletteHistory;
static uint64_t g_cpuHistoryCaptureId=0;
static LONG64 g_cpuHistoryTick=-1;
static ULONGLONG g_cpuHistoryMilliseconds=0;
template <typename T>
static CpuResourceHistory<T>& CpuHistoryFor(CpuHistoryStore<T>& histories,uint64_t handle)
{
    auto& entry=histories.Observe(uint32_t(handle));
    if (entry.handle!=handle) { entry={}; entry.handle=handle; }
    return entry;
}
template <typename T>
static void MarkCpuHistoryObserved(CpuResourceHistory<T>& entry,const CpuHistoryOwner& owner,LONG64 tick,ULONGLONG now)
{
    if (entry.lastSeenTick<0) entry.owner=owner;
    else if (!(entry.owner==owner)) entry.owner={}; // Shared/ambiguous ownership stays conservative until generation replacement.
    entry.Observe(tick,now,g_cpuHistoryCaptureId);
}
template <typename T>
static void CpuRetireOwner(CpuHistoryStore<T>& histories,const CpuHistoryOwner& owner,bool componentOnly)
{
    for (auto it=histories.begin();it!=histories.end();)
    {
        const auto& old=it->second.owner;
        if (owner.actor && old.actor==owner.actor && old.actorId==owner.actorId &&
            (!componentOnly || old.component==owner.component))
        { it=histories.erase(it); }
        else ++it;
    }
}
static void CpuRetireOwner(const CpuHistoryOwner& owner,bool componentOnly=false) // g_presentationLock
{
    if(!componentOnly)
    {
        const auto root=g_cpuVehicleRootHistory.find(owner.actor);
        if(root!=g_cpuVehicleRootHistory.end() && root->second.owner.actorId==owner.actorId)
        { g_cpuVehicleRootHistory.erase(root); }
    }
    CpuRetireOwner(g_cpuTransformHistory,owner,componentOnly);
    CpuRetireOwner(g_cpuWheelHistory,owner,componentOnly);
    CpuRetireOwner(g_cpuPaletteHistory,owner,componentOnly);
}
static CpuPoseHistory g_cpuCameraHistory;
static double g_cpuTickStepSeconds=0;
static std::shared_ptr<const CpuPresentationSnapshot> g_pendingCpuSnapshot;
// Retired publications. Reused only once no reader holds a reference; readers
// copy published snapshots under g_presentationLock and never reach this pool.
static std::vector<std::shared_ptr<const CpuPresentationSnapshot>> g_cpuSnapshotSpares; // g_presentationLock
static std::shared_ptr<CpuPresentationSnapshot> AcquireCpuSnapshot() // g_presentationLock
{
    for (auto& spare:g_cpuSnapshotSpares) if (spare.use_count()==1)
    {
        std::atomic_thread_fence(std::memory_order_acquire);
        auto frame=std::const_pointer_cast<CpuPresentationSnapshot>(std::move(spare));
        spare=std::move(g_cpuSnapshotSpares.back()); g_cpuSnapshotSpares.pop_back();
        frame->Recycle(); return frame;
    }
    return std::make_shared<CpuPresentationSnapshot>();
}
static void RetireCpuSnapshot(std::shared_ptr<const CpuPresentationSnapshot> frame) // g_presentationLock
{ if (frame && frame->phase==CpuFramePhase::Presentation && g_cpuSnapshotSpares.size()<4) g_cpuSnapshotSpares.push_back(std::move(frame)); }
static std::shared_ptr<const CpuPresentationSnapshot> g_cpuProducerInputs;
static thread_local bool g_inCpuRenderScope=false;
static thread_local std::shared_ptr<const CpuPresentationSnapshot> g_renderCpuSnapshot;
