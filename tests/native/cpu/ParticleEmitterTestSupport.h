#pragma once
namespace ParticleEmitterTestSupport
{
static uintptr_t realEmitter=0;
static bool privateInput=false;
static void __fastcall Advance(uintptr_t emitter,float dt)
{
    privateInput=emitter!=realEmitter;
    float delay=0; memcpy(&delay,reinterpret_cast<void*>(emitter+0x13c),4);
    if (delay>0) { delay-=dt; memcpy(reinterpret_cast<void*>(emitter+0x13c),&delay,4); return; }
    uintptr_t state=0; memcpy(&state,reinterpret_cast<void*>(emitter+0x60),8);
    memcpy(reinterpret_cast<void*>(state),reinterpret_cast<void*>(emitter+0x20),64);
    for (unsigned a=0;a<3;++a)
    {
        float current=0,previous=0;
        memcpy(&current,reinterpret_cast<void*>(emitter+0x50+a*4),4);
        memcpy(&previous,reinterpret_cast<void*>(emitter+0xe0+a*4),4);
        const float displacement=current-previous;
        memcpy(reinterpret_cast<void*>(state+0x100+a*4),&displacement,4);
    }
}
}
