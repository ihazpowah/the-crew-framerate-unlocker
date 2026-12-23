#pragma once
namespace TyreSmokeParticleTests
{
using namespace IntegratedController;
static uintptr_t emitter=0,particles=0,config=0;
static unsigned particleCount=1,calls=0;
static CpuTyreVertexFn caller=nullptr;
static float vertices[16],delivered[16],colors[16],normals[16];
static uint64_t uv[8]{};
static bool privatePositions=false,raise=false,foreignCaller=false,nested=false;
static unsigned depth=0;
static uintptr_t __fastcall Input(uintptr_t,unsigned index)
{ return index==0 ? particles : index==1 ? emitter+0x20 : index==2 ? config : 0; }
static uintptr_t __fastcall Scalar(uintptr_t,unsigned) { return (uintptr_t(0xfedcba98u)<<32)|particleCount; }
static void __fastcall Write(uintptr_t,const float* positions,const float* c,uintptr_t u,uintptr_t p,const float* n)
{
    ++calls; privatePositions=positions!=vertices; memcpy(delivered,positions,64);
    assert(c==colors && u==uintptr_t(uv) && p==particles+0xb0 && n==normals);
}
static void __fastcall Consume(uintptr_t)
{
    if (nested && !depth)
    {
        const auto* outer=g_cpuTyreParticleScope;
        ++depth; CpuNosRenderJobHook(1); --depth;
        assert(outer && g_cpuTyreParticleScope==outer);
    }
    if (foreignCaller) CpuTyreVertexHook(1,vertices,colors,uintptr_t(uv),particles+0xb0,normals);
    else caller(1,vertices,colors,uintptr_t(uv),particles+0xb0,normals);
    if (raise) RaiseException(0xE0425011,0,0,nullptr);
}
static bool ThrowingJob()
{
    __try { CpuNosRenderJobHook(1); }
    __except(GetExceptionCode()==0xE0425011 ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
    { return !g_cpuTyreParticleScope && !g_cpuNosRenderInput; }
    return false;
}
static CpuTyreVertexFn Caller()
{
    std::vector<uint8_t> code{0x48,0x83,0xec,0x38,0x48,0x8b,0x44,0x24,0x60,0x48,0x89,0x44,0x24,0x20,
        0x48,0x8b,0x44,0x24,0x68,0x48,0x89,0x44,0x24,0x28,0x48,0xb8};
    const auto hook=uintptr_t(&CpuTyreVertexHook);
    for (unsigned i=0;i<8;++i) code.push_back(uint8_t(hook>>(i*8)));
    code.insert(code.end(),{0xff,0xd0});
    const uintptr_t entry=GameBuild::At(g_gameModuleBase,0x170ea06)-code.size();
    code.insert(code.end(),{0x48,0x83,0xc4,0x38,0xc3}); DWORD protect=0;
    assert(VirtualProtect(reinterpret_cast<void*>(entry),code.size(),PAGE_READWRITE,&protect));
    memcpy(reinterpret_cast<void*>(entry),code.data(),code.size());
    assert(VirtualProtect(reinterpret_cast<void*>(entry),code.size(),PAGE_EXECUTE_READ,&protect));
    assert(FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(entry),code.size()));
    return reinterpret_cast<CpuTyreVertexFn>(entry);
}
static void ReplayCapturedTiming(CpuPresentationSnapshot& frame,uintptr_t smoke,uint8_t* data)
{
    // Endpoint trace: particle 54, consecutive frames 54850-54897. Its native
    // CPU age/position advance each render, including zero-physics-step frames.
    // Stamping these samples at the physics interval end distorts their speed.
    struct Row { LONG64 tick; double target,end,step; float age,high[3],low[3]; };
    const Row recorded[]={
        {15157,252.61398919438943,252.6166798416525,0.01666666753590107,0.007354292087256908f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.016797823831439018f,-0.0009984247153624892f,-0.001460884464904666f}},
        {15158,252.61858819425106,252.6333465091884,0.01666666753590107,0.011953292414546013f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.025485940277576447f,-0.0009339240496046841f,-0.002401163335889578f}},
        {15158,252.62307769432664,252.6333465091884,0.01666666753590107,0.016442792490124702f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.034050434827804565f,-0.0008733361610211432f,-0.0032561279367655516f}},
        {15158,252.62761899409816,252.6333465091884,0.01666666753590107,0.020984092727303505f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.04253008961677551f,-0.0019264528527855873f,-0.004359224811196327f}},
        {15158,252.63213829416782,252.6333465091884,0.01666666753590107,0.02550339326262474f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.05089540407061577f,-0.001870292006060481f,-0.005075047258287668f}},
        {15159,252.63673569448292,252.65001317672431,0.01666666753590107,0.03010079264640808f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.06029275804758072f,-0.0007036818424239755f,-0.006042669992893934f}},
        {15159,252.64127729460597,252.65001317672431,0.01666666753590107,0.03464239090681076f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.0684809684753418f,-0.0006521389004774392f,-0.0069326115772128105f}},
        {15159,252.6458294945769,252.65001317672431,0.01666666753590107,0.03919459134340286f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.0765657052397728f,-0.0017197108827531338f,-0.008031610399484634f}},
        {15160,252.6504700947553,252.66667984426022,0.01666666753590107,0.043835192918777466f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.08456624299287796f,-0.0016720754792913795f,-0.008721939288079739f}},
        {15160,252.6549584949389,252.66667984426022,0.01666666753590107,0.04832359403371811f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.09244994074106216f,-0.0016283782897517085f,-0.009601033292710781f}},
        {15160,252.659471495077,252.66667984426022,0.01666666753590107,0.052836593240499496f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.10023502260446548f,-0.0027085738256573677f,-0.0107273543253541f}},
        {15160,252.6640067952685,252.66667984426022,0.01666666753590107,0.05737189203500748f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.10792403668165207f,-0.0026691188104450703f,-0.011295693926513195f}},
        {15161,252.6685199951753,252.68334651179612,0.01666666753590107,0.06188509240746498f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.11664976179599762f,-0.002631512703374028f,-0.012217079289257526f}},
        {15161,252.67306669522077,252.68334651179612,0.01666666753590107,0.06643179059028625f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.12420813739299774f,-0.002595308469608426f,-0.013079555705189705f}},
        {15161,252.6776996953413,252.68334651179612,0.01666666753590107,0.071064792573452f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.13169708847999573f,-0.0036867931485176086f,-0.01417092140763998f}},
        {15161,252.6821310953237,252.68334651179612,0.01666666753590107,0.07549618929624557f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.13907697796821594f,-0.0036547735799103975f,-0.01488818321377039f}},
        {15162,252.6867056954652,252.70001317933202,0.01666666753590107,0.08007078617811203f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.1463945358991623f,-0.0036234213039278984f,-0.015842465683817863f}},
        {15162,252.69128059595823,252.70001317933202,0.01666666753590107,0.08464568853378296f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.15479016304016113f,-0.003593768924474716f,-0.01676890440285206f}},
        {15162,252.695803695824,252.70001317933202,0.01666666753590107,0.08916878700256348f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.16196852922439575f,-0.004697565920650959f,-0.01790628209710121f}},
        {15163,252.70053889602423,252.71667984686792,0.01666666753590107,0.09390398859977722f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.169077068567276f,-0.004670439753681421f,-0.01865626871585846f}},
        {15163,252.7049526963383,252.71667984686792,0.01666666753590107,0.09831778705120087f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.17725174129009247f,-0.004646738991141319f,-0.019579455256462097f}},
        {15163,252.70942149637267,252.71667984686792,0.01666666753590107,0.102786585688591f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.18421465158462524f,-0.005760516971349716f,-0.020694363862276077f}},
        {15163,252.71411459660158,252.71667984686792,0.01666666753590107,0.10747968405485153f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.19109849631786346f,-0.005738813430070877f,-0.021422995254397392f}},
        {15164,252.71947979647666,252.73334651440382,0.01666666753590107,0.11284488439559937f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.19787909090518951f,-0.005716342478990555f,-0.022579731419682503f}},
        {15164,252.72303329594433,252.73334651440382,0.01666666753590107,0.116398386657238f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.20694376528263092f,-0.005702154710888863f,-0.02347434312105179f}},
        {15164,252.72760039614514,252.73334651440382,0.01666666753590107,0.12096548825502396f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.21250520646572113f,-0.006825949065387249f,-0.0245345588773489f}},
        {15164,252.73215349623933,252.73334651440382,0.01666666753590107,0.1255185902118683f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.2191457897424698f,-0.0068099913187325f,-0.0253195408731699f}},
        {15165,252.73671739641577,252.75001318193972,0.01666666753590107,0.13008248805999756f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.22572341561317444f,-0.006795109715312719f,-0.02640375867486f}},
        {15165,252.74128559604287,252.75001318193972,0.01666666753590107,0.13465069234371185f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.23226670920848846f,-0.006781330332159996f,-0.027430981397628784f}},
        {15165,252.74584559584036,252.75001318193972,0.01666666753590107,0.13921068608760834f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.24103961884975433f,-0.007914348505437374f,-0.028612583875656128f}},
        {15166,252.75041169673204,252.76667984947562,0.01666666753590107,0.1437767893075943f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.24631260335445404f,-0.006757143419235945f,-0.029521415010094643f}},
        {15166,252.7548575969413,252.76667984947562,0.01666666753590107,0.1482226848602295f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.2527128756046295f,-0.006746959872543812f,-0.03056657686829567f}},
        {15166,252.7594284969382,252.76667984947562,0.01666666753590107,0.15279358625411987f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.25903651118278503f,-0.007888068445026875f,-0.03175376355648041f}},
        {15166,252.76394329685718,252.76667984947562,0.01666666753590107,0.15730838477611542f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.26645681262016296f,-0.007879921235144138f,-0.03269222751259804f}},
        {15167,252.76852799672633,252.78334651701152,0.01666666753590107,0.1618930846452713f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.27265405654907227f,-0.00787277240306139f,-0.03387186676263809f}},
        {15167,252.7730629965663,252.78334651701152,0.01666666753590107,0.1664280891418457f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.27882611751556396f,-0.007866800762712955f,-0.034984879195690155f}},
        {15167,252.77773739676923,252.78334651701152,0.01666666753590107,0.17110249400138855f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.28606486320495605f,-0.009017037227749825f,-0.03620932251214981f}},
        {15167,252.78216099692509,252.78334651701152,0.01666666753590107,0.17552609741687775f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.2921355068683624f,-0.009013365022838116f,-0.03721947968006134f}},
        {15168,252.78670329693705,252.80001318454742,0.01666666753590107,0.18006840348243713f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.29927679896354675f,-0.007855474948883057f,-0.03840962424874306f}},
        {15168,252.79134289734066,252.80001318454742,0.01666666753590107,0.18470799922943115f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.3052065968513489f,-0.007853901945054531f,-0.03956114128232002f}},
        {15168,252.79586049728096,252.80001318454742,0.01666666753590107,0.18922559916973114f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.3122625946998596f,-0.01017327606678009f,-0.04081117734313011f}},
        {15169,252.800437098369,252.81667985208333,0.01666666753590107,0.19380219280719757f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.3180824816226959f,-0.009014043025672436f,-0.04201415181159973f}},
        {15169,252.80494229868054,252.81667985208333,0.01666666753590107,0.19830739498138428f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.3238879144191742f,-0.009015792049467564f,-0.04321757331490517f}},
        {15169,252.80939459847286,252.81667985208333,0.01666666753590107,0.20275969803333282f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.32964831590652466f,-0.010183175094425678f,-0.044496361166238785f}},
        {15169,252.81397949857637,252.81667985208333,0.01666666753590107,0.20734459161758423f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.33647432923316956f,-0.010187171399593353f,-0.04563463479280472f}},
        {15170,252.81851099804044,252.83334651961923,0.01666666753590107,0.21187609434127808f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.34325480461120605f,-0.01019221916794777f,-0.04695771262049675f}},
        {15170,252.82303749769926,252.83334651961923,0.01666666753590107,0.2164025902748108f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.3488394618034363f,-0.01019835751503706f,-0.048185624182224274f}},
        {15170,252.82761719776317,252.83334651961923,0.01666666753590107,0.22098228335380554f,{45865.63671875f,54501.0078125f,1713.73876953125f},{0.3543451130390167f,-0.011374959722161293f,-0.04951252415776253f}},
    };
    const uint32_t id=54; const float life=.8478502035140991f;
    memcpy(data,&id,4); memcpy(data+8,&life,4);
    double previousNative[3]{},previousPresented[3]{}; bool first=true;
    CpuPoseHistory wrongHistory; unsigned wrongSamples=0;
    for (const auto& row:recorded)
    {
        ++frame.generation; WriteI64(g_callbackData+DataFrameGenerationOffset,frame.generation);
        frame.clock={frame.generation,row.tick-1,row.tick,row.target,row.end,row.step};
        memcpy(data+4,&row.age,4); memcpy(data+0x20,row.high,12); memcpy(data+0x30,row.low,12);
        float point[16]{},wrong[16]; point[0]=point[5]=point[10]=point[15]=1;
        for (unsigned a=0;a<3;++a)
        {
            const float native=row.high[a]+row.low[a];
            WriteWorldSplitTranslation(point,a,row.high[a],row.low[a]);
            for (unsigned v=0;v<4;++v) vertices[v*4+a]=native-row.high[a];
        }
        for (unsigned v=0;v<4;++v)
        { vertices[v*4]+=(v==0 || v==3 ? -1.f : 1.f); vertices[v*4+1]+=(v<2 ? -1.f : 1.f); vertices[v*4+3]=0; }
        RetainCpuTyreParticleFrame(frame); CpuNosRenderJobHook(1); assert(privatePositions);
        const bool wrongBlended=CpuInterpolate(wrongHistory,id,point,row.tick,row.end,row.target,wrong,AffineBasis);
        const auto& selected=frame.tyreParticles.at(smoke).points.at(id);
        for (unsigned a=0;a<3;++a)
        {
            const double expected=double(row.high[a])+row.low[a];
            double centre=0; for (unsigned v=0;v<4;++v) centre+=delivered[v*4+a]*.25;
            const double presented=double(row.high[a])+centre;
            assert(std::fabs(selected.world[a]-expected)<1e-8);
            assert(std::fabs(presented-expected)<1e-6);
            if (!first) assert(std::fabs((presented-previousPresented[a])-(expected-previousNative[a]))<2e-6);
            previousNative[a]=expected; previousPresented[a]=presented;
            if (wrongBlended && std::fabs(WorldMatrixPosition(wrong,a)-expected)>.001) ++wrongSamples;
        }
        first=false;
    }
    assert(wrongSamples>20); // Recorded regression rejects the former timestamp rule.
}
static void Check(CpuPresentationSnapshot& frame,uintptr_t smoke)
{
    const auto oldJob=g_cpuNosRenderJobOriginal; const auto oldInput=g_cpuNosRenderInputOriginal;
    const auto oldScalar=g_cpuTyreScalarOriginal; const auto oldWriter=g_cpuTyreVertexOriginal;
    const bool oldInstalled=g_cpuTyreVertexInstalled.exchange(true);
    const auto generation=frame.generation; const auto clock=frame.clock; const auto saved=frame.particleEmitters.at(smoke);
    uintptr_t oldConfig=0; assert(SafeRead(smoke+0x130,&oldConfig));
    alignas(16) uint8_t data[0x180]{},flags[0xa0]{};
    uintptr_t oldParticles=0; unsigned oldCount=0;
    assert(SafeRead(saved.state+0xe0,&oldParticles) && SafeRead(saved.state+0xe8,&oldCount));
    WritePtr(saved.state+0xe0,uintptr_t(data)); TyreSmokeRenderTests::WriteCount(saved.state+0xe8,1);
    emitter=smoke; particles=uintptr_t(data); config=uintptr_t(flags); WritePtr(smoke+0x130,config);
    g_cpuNosRenderInputOriginal=Input; g_cpuTyreScalarOriginal=Scalar;
    g_cpuNosRenderJobOriginal=Consume; g_cpuTyreVertexOriginal=Write;
    caller=Caller(); calls=0; raise=false; foreignCaller=false; particleCount=1;
    const uint32_t id=7; const float lifetime=5; memcpy(data,&id,4); memcpy(data+8,&lifetime,4);
    // Same particle, recorded world centers at native ticks 5933-5936 from the
    // draw-buffer capture. Replay timing is synthetic: four render phases/tick.
    const float points[][3]={
        {46257.21875f,54582.84765625f,1635.39465332f},
        {46257.01953125f,54582.83203125f,1635.397216797f},
        {46256.84765625f,54582.828125f,1635.384033203f},
        {46256.62109375f,54582.81640625f,1635.362426758f},
    };
    const float camera[3]{46000,54000,1600};
    auto publish=[&](unsigned tick,unsigned phase)
    {
        ++frame.generation; WriteI64(g_callbackData+DataFrameGenerationOffset,frame.generation);
        frame.clock={frame.generation,LONG64(tick)-1,LONG64(tick),(tick-1.0+phase*.25)/60,tick/60.0,1.0/60};
        const float age=1.f+float(tick*4+phase)/240; memcpy(data+4,&age,4);
        memcpy(data+0x20,points[tick],12); memset(data+0x30,0,16);
        // Native render-rate motion changes within the tick; the owned world
        // sample must retain that time; size/color/UV stay native.
        const float animation=phase*.03125f; memcpy(data+0x30,&animation,4);
        const float size=1.f+phase*.125f;
        for (unsigned v=0;v<4;++v)
        {
            for (unsigned a=0;a<3;++a) vertices[v*4+a]=(points[tick][a]+(a==0 ? animation : 0))-camera[a];
            vertices[v*4]+=(v==0 || v==3 ? -size : size);
            vertices[v*4+1]+=(v<2 ? -size : size); vertices[v*4+3]=0;
        }
        RetainCpuTyreParticleFrame(frame);
        if (tick==1 && phase==2)
        {
            // A worker sees later native integration than the joined capture.
            // Its motion must not become a new endpoint or stack on selection.
            float later=0; memcpy(&later,data+0x30,4); later+=.125f; memcpy(data+0x30,&later,4);
            for (unsigned v=0;v<4;++v) vertices[v*4]+=.125f;
        }
    };
    for (unsigned tick=0;tick<4;++tick) for (unsigned phase=0;phase<4;++phase)
    {
        publish(tick,phase);
        if (tick==2 && phase==2) continue; // Managed release with a missed render job.
        if (tick==2 && phase==1)
        {
            WritePtr(saved.effectManager+0x1398,0); TyreSmokeRenderTests::WriteCount(saved.effectManager+0x13a0,0);
            WritePtr(saved.effectManager+0x13a8,saved.queue); TyreSmokeRenderTests::WriteCount(saved.effectManager+0x13b0,1);
            WritePtr(saved.queue+0x10,~0ull); frame.particleEmitters.clear(); CaptureCpuTyreEmitters(frame);
            RetainCpuTyreParticleFrame(frame);
        }
        uint8_t before[sizeof(data)]; memcpy(before,data,sizeof(data)); float source[16]; memcpy(source,vertices,64);
        CpuNosRenderJobHook(1); assert(!g_cpuTyreParticleScope && !g_cpuNosRenderInput);
        assert(privatePositions);
        for (unsigned a=0;a<3;++a)
        {
            float center=0; for (unsigned v=0;v<4;++v) center+=delivered[v*4+a]*.25f;
            double expected=points[tick][a]+(a==0 ? phase*.03125 : 0);
            assert(std::fabs(center-float(expected-camera[a]))<.006f);
        }
        for (unsigned v=0;v<4;++v) assert(delivered[v*4+3]==source[v*4+3]);
        for (unsigned i=1;i<4;++i) for (unsigned a=0;a<3;++a)
            assert(std::fabs((delivered[i*4+a]-delivered[a])-(source[i*4+a]-source[a]))<.0001f);
        assert(!memcmp(data,before,sizeof(data)) && !memcmp(vertices,source,64));
        {
            float first[16]; memcpy(first,delivered,64);
            float later=0; memcpy(&later,data+0x30,4); later+=.0625f; memcpy(data+0x30,&later,4);
            for (unsigned v=0;v<4;++v) vertices[v*4]+=.0625f;
            CpuNosRenderJobHook(1);
            for (unsigned i=0;i<16;++i) assert(std::fabs(first[i]-delivered[i])<.006f);
            later-=.0625f; memcpy(data+0x30,&later,4);
            for (unsigned v=0;v<4;++v) vertices[v*4]-=.0625f;
        }
    }
    assert(calls==30); // 15 jobs and the same 15 immutable snapshot consumptions.
    // Projection capture: emitter 66A00, particle 413, frames 14664-14671.
    // Native motion continued every render. The first delayed-history frame
    // at tick 4236 introduced a 0.3498 m correction discontinuity at age 18 ms.
    // Keep the native render-time trajectory through the physics boundary.
    // No warmup switch, entry easing or second interpolation may move it.
    struct Captured { LONG64 tick; float age; double point[3]; };
    const Captured birth[]={
        {4235,.000303732231259346f,{46687.34166523069,54501.241547606885,1598.9039034582675}},
        {4235,.0049466323107481f,{46687.249349445105,54501.207868397236,1598.9109686128795}},
        {4235,.009419032372534275f,{46687.15462067723,54501.17435520142,1598.915093684569}},
        {4235,.013939732685685158f,{46687.065883517265,54501.138033121824,1598.926606811583}},
        {4236,.018437232822179794f,{46686.974553108215,54501.107592239976,1598.934513822198}},
        {4236,.022990232333540916f,{46686.88632231951,54501.07434120774,1598.9418652914464}},
        {4236,.027588631957769394f,{46686.792551636696,54501.03828856349,1598.9462255872786}},
        {4236,.03244863077998161f,{46686.70174151659,54501.005157738924,1598.9581039249897}},
    };
    const uint32_t capturedId=413; memcpy(data,&capturedId,4);
    for (unsigned i=0;i<8;++i)
    {
        const auto& row=birth[i];
        ++frame.generation; WriteI64(g_callbackData+DataFrameGenerationOffset,frame.generation);
        const double time=4234.0/60+double(row.age)-birth[0].age;
        frame.clock={frame.generation,row.tick-1,row.tick,time,row.tick/60.0,1.0/60};
        memcpy(data+4,&row.age,4);
        for (unsigned a=0;a<3;++a)
        {
            const float high=float(row.point[a]),low=float(row.point[a]-high);
            memcpy(data+0x20+a*4,&high,4); memcpy(data+0x30+a*4,&low,4);
        }
        for (unsigned v=0;v<4;++v)
        {
            for (unsigned a=0;a<3;++a) vertices[v*4+a]=float(row.point[a])-camera[a];
            vertices[v*4]+=(v==0 || v==3 ? -1.f : 1.f);
            vertices[v*4+1]+=(v<2 ? -1.f : 1.f); vertices[v*4+3]=0;
        }
        float source[16]; uint8_t before[sizeof(data)]; memcpy(source,vertices,64); memcpy(before,data,sizeof(data));
        RetainCpuTyreParticleFrame(frame); CpuNosRenderJobHook(1);
        assert(privatePositions);
        const auto& captured=frame.tyreParticles.at(smoke).points.at(capturedId);
        for (unsigned a=0;a<3;++a)
        {
            assert(std::fabs(captured.world[a]-row.point[a])<1e-8);
            float center=0; for (unsigned v=0;v<4;++v) center+=delivered[v*4+a]*.25f;
            assert(std::fabs(center-float(row.point[a]-camera[a]))<.0001f);
        }
        assert(!memcmp(data,before,sizeof(data)) && !memcmp(vertices,source,64));
        for (unsigned v=1;v<4;++v) for (unsigned a=0;a<4;++a)
            assert(std::fabs((delivered[v*4+a]-delivered[a])-(source[v*4+a]-source[a]))<.0001f);
    }
    // Recorded captures contain bases near 46/54 km with sub-millimetre offset
    // changes. Reproduce that scale with monotonic 0.5 mm render-frame motion.
    // Summing the source pair into one float used to hold several endpoints,
    // then jump by 3.9 mm; the ordinary split object path must retain them.
    const uint32_t slowId=29; memcpy(data,&slowId,4);
    const float base[3]{46054.7734375f,54514.01953125f,1659.0384521484375f};
    double previousPresented=-1;
    for (unsigned i=0;i<8;++i)
    {
        ++frame.generation; WriteI64(g_callbackData+DataFrameGenerationOffset,frame.generation);
        const LONG64 tick=8000+i/4; const double alpha=(i%4)*.25;
        frame.clock={frame.generation,tick-1,tick,(tick-1+alpha)/60,tick/60.0,1.0/60};
        const float age=.1f+i/240.f,offset=.0005f*(i+1); memcpy(data+4,&age,4);
        for (unsigned a=0;a<3;++a)
        {
            const float low=a==0 ? offset : 0;
            memcpy(data+0x20+a*4,base+a,4); memcpy(data+0x30+a*4,&low,4);
            const float rounded=base[a]+low;
            for (unsigned v=0;v<4;++v) vertices[v*4+a]=rounded-base[a];
        }
        for (unsigned v=0;v<4;++v)
        { vertices[v*4]+=(v==0 || v==3 ? -1.f : 1.f); vertices[v*4+1]+=(v<2 ? -1.f : 1.f); vertices[v*4+3]=0; }
        RetainCpuTyreParticleFrame(frame);
        const auto& captured=frame.tyreParticles.at(smoke).points.at(slowId);
        assert(std::fabs(captured.world[0]-(double(base[0])+offset))<1e-8);
        CpuNosRenderJobHook(1); assert(privatePositions);
        double centre=0; for (unsigned v=0;v<4;++v) centre+=delivered[v*4]*.25;
        assert(std::fabs(centre-offset)<1e-6);
        assert(centre>previousPresented); previousPresented=centre;
    }
    ReplayCapturedTiming(frame,smoke,data);
    foreignCaller=true; CpuNosRenderJobHook(1); assert(!privatePositions); foreignCaller=false;
    flags[1]=1; CpuNosRenderJobHook(1); assert(!privatePositions); flags[1]=0;
    const float resetAge=.01f; memcpy(data+4,&resetAge,4); CpuNosRenderJobHook(1); assert(!privatePositions);
    const uint32_t newborn=0x80000007u; memcpy(data,&newborn,4); CpuNosRenderJobHook(1); assert(!privatePositions); memcpy(data,&id,4);
    particleCount=0; CpuNosRenderJobHook(1); assert(!privatePositions); particleCount=1;
    g_highFpsPresentationEnabled.store(false); CpuNosRenderJobHook(1); assert(!privatePositions); g_highFpsPresentationEnabled.store(true);
    WriteI64(g_callbackData+DataFrameGenerationOffset,frame.generation+1); CpuNosRenderJobHook(1); assert(!privatePositions);
    WriteI64(g_callbackData+DataFrameGenerationOffset,frame.generation);
    // One reader owns capture and worker validation. Invalid records fall back
    // without publishing a partial position; duplicate IDs reject the emitter.
    uint8_t validParticle[0xc0];memcpy(validParticle,data,sizeof(validParticle));
    CpuTyreParticleRead read;
    assert(ReadCpuTyreParticle(uintptr_t(data),read));
    for (unsigned offset:{4u,8u,0x20u,0x30u})
    {
        const float nan=std::numeric_limits<float>::quiet_NaN();memcpy(data+offset,&nan,4);
        assert(!ReadCpuTyreParticle(uintptr_t(data),read));
        CpuNosRenderJobHook(1);assert(!privatePositions);
        memcpy(data,validParticle,sizeof(validParticle));
    }
    const float large=std::numeric_limits<float>::max();
    memcpy(data+0x20,&large,4);memcpy(data+0x30,&large,4);
    assert(!ReadCpuTyreParticle(uintptr_t(data),read));
    memcpy(data,validParticle,sizeof(validParticle));
    memcpy(data+0xc0,data,0xc0);TyreSmokeRenderTests::WriteCount(saved.state+0xe8,2);
    RetainCpuTyreParticleFrame(frame);assert(!frame.tyreParticles.count(smoke));
    CpuNosRenderJobHook(1);assert(!privatePositions);
    TyreSmokeRenderTests::WriteCount(saved.state+0xe8,1);RetainCpuTyreParticleFrame(frame);
    const double validStep=frame.clock.stepSeconds;
    frame.clock.stepSeconds=std::numeric_limits<double>::quiet_NaN();
    CpuNosRenderJobHook(1);assert(!privatePositions);frame.clock.stepSeconds=validStep;
    particleCount=CpuTyreParticleNative::maxCount+1;
    CpuNosRenderJobHook(1);assert(!privatePositions);particleCount=1;
    const auto owners=g_pendingCpuSnapshot.use_count();
    nested=true;CpuNosRenderJobHook(1);nested=false;
    assert(!g_cpuTyreParticleScope && !g_cpuNosRenderInput && g_pendingCpuSnapshot.use_count()==owners);
    raise=true; assert(ThrowingJob()); raise=false;
    assert(g_pendingCpuSnapshot.use_count()==owners);
    WritePtr(smoke+0x130,oldConfig); frame.generation=generation; frame.clock=clock;
    WritePtr(saved.state+0xe0,oldParticles); TyreSmokeRenderTests::WriteCount(saved.state+0xe8,oldCount);
    frame.tyreParticles.clear();
    WriteI64(g_callbackData+DataFrameGenerationOffset,generation);
    frame.particleEmitters.clear(); frame.particleEmitters.emplace(smoke,saved);
    WritePtr(saved.effectManager+0x1398,saved.queue); TyreSmokeRenderTests::WriteCount(saved.effectManager+0x13a0,1);
    WritePtr(saved.effectManager+0x13a8,0); TyreSmokeRenderTests::WriteCount(saved.effectManager+0x13b0,0); WritePtr(saved.queue+0x10,saved.asset);
    g_cpuNosRenderJobOriginal=oldJob; g_cpuNosRenderInputOriginal=oldInput;
    g_cpuTyreScalarOriginal=oldScalar; g_cpuTyreVertexOriginal=oldWriter; g_cpuTyreVertexInstalled.store(oldInstalled);
    puts("PASS: joined CPU particle capture, sub-millimetre split-position motion at 54 km, immutable repeated worker consumption, captured render-time trajectory without double interpolation, native sprite shape/arguments, release gap, ID reuse and SEH scope restoration");
}
}
