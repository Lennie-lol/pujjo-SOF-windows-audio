// SPDX-License-Identifier: BSD-3-Clause
#include "driver.h"
#include <thread>
#include "PujjoParentLoader.h"
#include "PujjoParentLoader.inl"
static _FDO_CONTEXT f{};
static HDAC_STREAM streams[10]{};
static int maps, live, putCount, failAt, aliasAt, lossAt;
static bool direction[256];
static void put(PDMA_ADAPTER) { assert(!live && !idle); ++putCount; }
static Ops ops{put};
static Adapter adapter{&ops};
PDMA_ADAPTER IoGetDmaAdapter(PDEVICE_OBJECT pci, DEVICE_DESCRIPTION *d, ULONG *)
{
    assert(pci==&f && d->Version==3 && d->Master && d->ScatterGather);
    assert(d->InterfaceType==PCIBus && d->DmaAddressWidth==64);
    return &adapter;
}
extern "C" NTSTATUS PjMapPrivate(PDMA_ADAPTER a, ULONG n, BOOLEAN wide,
                                 BOOLEAN writes, SOF_MDL_DMA_BUFFER *m)
{
    assert(a==&adapter && wide && !locked && !m->Pages);
    if (++maps==failAt) return -50;
    if (maps==lossAt) InterlockedExchange(&f.Parent.Lost,1);
    direction[maps]=writes;
    m->MappedBytes=(n+4095u)&~4095u;
    m->SystemAddress=m->Pages=calloc(1,m->MappedBytes);
    m->LogicalAddress.QuadPart=maps==aliasAt ? f.Parent.Corb.LogicalAddress.QuadPart :
        0x300000000ULL + 0x100000ULL*maps;
    m->MappingCreated=true;
    ++live;
    return 0;
}
extern "C" void PjUnmapPrivate(PDMA_ADAPTER a, SOF_MDL_DMA_BUFFER *m)
{
    assert(!locked && a==&adapter && m->MappingCreated && live>0);
    free(m->Pages); *m={}; --live;
}
extern "C" NTSTATUS PjValidateImage(PUCHAR image, ULONG n, ULONG *offset, ULONG *length, USHORT *version)
{
    version[0]=2; version[1]=12; version[2]=0; version[3]=1;
    if(n!=1024 || image[0]!=5) return -20;
    *offset=128; *length=n-128; return 0;
}
static int irq(void *p) { assert(p==&f); return 1; }
int main()
{
    f.venId=0x8086; f.devId=0x54c8; f.m_BAR0.Len=0x4000;
    f.is64BitOK=true; f.WdfDevice=&f; f.streams=streams;
    f.captureStreams=f.playbackIndexOff=7; f.playbackStreams=3; f.numStreams=10;
    for(ULONG i=0;i<10;++i) {
        streams[i].idx=i; streams[i].FdoContext=&f;
        streams[i].streamTag=(i<7?i:i-7)+1;
    }
    assert(PjControllerAdmission(&f)==STATUS_NOT_SUPPORTED);
    PJ_BOOT_INTERFACE boot=PjBootInterface(&f);
    assert(boot.Header.Version==3 && boot.Header.Context==&f);
    PJ_STAGE_INTERFACE api=PjInterface(&f);
    assert(api.Header.Version==2 && api.Header.Context==&f);
    api.Header.InterfaceReference(&f);
    UCHAR image[1024]={}; PJ_TOKEN t{};
    auto stage=[&](){return api.Stage(&f,image,sizeof(image),&t);};
    assert(stage()==STATUS_DEVICE_NOT_READY);
    for(int i=1;i<=13;++i) {
        maps=0; failAt=i;
        assert(PjPrepare(&f)!=0);
        assert(!PjReleaseHardware(&f) && !PjReleaseHardware(&f));
        assert(putCount==i && !live);
    }
    maps=failAt=0; assert(!PjPrepare(&f) && live==13);
    assert(!direction[1] && direction[2] && direction[3] && !direction[4]);
    f.ControllerEnabled=true; assert(!PjOnline(&f));
    streams[7].PdoContext=&f;
    assert(stage()==STATUS_DEVICE_BUSY && !streams[0].Reserved && !idle);
    assert(!PjCodecBuffer(&streams[7],2,4096));
    assert(streams[7].bdl[1].highAddr==3 && streams[7].bdl[1].len==2048);
    assert(!PjFreeCodecBuffer(&streams[7],streams[7].mdlBuf,4096));
    streams[7].PdoContext=nullptr;
    idleStatus=1; assert(stage()!=0 && !idle); idleStatus=0;
    assert(stage()==-20 && live==13 && !idle);
    image[0]=5; image[128]=99;
    PJ_BOOT_RESULT result{};
    int before=maps;
    assert(boot.LoadFirmware(&f,image,sizeof(image),&result)==STATUS_NOT_SUPPORTED);
    assert(result.ExchangeStatus==STATUS_NOT_SUPPORTED && !result.PublishedMask);
    assert(maps==before && !idle);
    for(int i=1;i<=4;++i) {
        failAt=maps+i; assert(stage()!=0 && live==13 && !idle && !streams[7].Reserved);
    }
    failAt=0; aliasAt=maps+3;
    assert(stage()!=0 && live==13 && !idle);
    assert(!stage() && live==17 && idle==1 && streams[7].Reserved && streams[0].Reserved);
    assert(!direction[maps-3] && !direction[maps-2] && direction[maps-1] && !direction[maps]);
    auto b=(Entry *)f.Parent.FirmwareBdl.SystemAddress;
    assert(b[0].lowAddr==f.Parent.Firmware.LogicalAddress.LowPart && b[1].highAddr==3);
    assert(b[0].len+b[1].len==896 && b[1].lowAddr==b[0].lowAddr+b[0].len);
    assert(*(PUCHAR)f.Parent.Firmware.SystemAddress==99);
    assert(stage()==STATUS_DEVICE_BUSY);
    assert(!api.Subscribe(&f,t,irq,&f) && api.Subscribe(&f,t,irq,&f)!=0);
    assert(PjLegacyInterrupt(&f,nullptr,nullptr)!=0);
    PJ_TOKEN old=t;
    assert(api.Release(&f,{t.Epoch+1,t.Generation})!=0);
    std::atomic<bool> inside{false},leave{false},started{false};
    std::thread isr([&]{
        std::lock_guard<std::mutex> g(f.Interrupt);
        inside=true;
        while(!leave) std::this_thread::yield();
        assert(f.dspInterruptCallback(f.dspInterruptContext));
    });
    while(!inside) std::this_thread::yield();
    std::thread close([&]{started=true; assert(!api.Release(&f,t));});
    while(!started) std::this_thread::yield();
    leave=true; isr.join(); close.join();
    assert(flushes && !f.dspInterruptCallback && !f.dspInterruptContext && live==13);
    assert(api.Release(&f,t)!=0 && !stage() && api.Release(&f,old)!=0);
    PjRevoke(&f,false);
    assert(!idle && live==13 && stage()!=0 && !PjReleaseHardware(&f));
    assert(!PjPrepare(&f) && !PjOnline(&f) && !stage() && t.Epoch!=old.Epoch);
    assert(!api.Subscribe(&f,t,irq,&f));
    PjRevoke(&f,true); PjRevoke(&f,false);
    assert(!idle && !f.dspInterruptCallback && stage()!=0 && PjOnline(&f)!=0);
    assert(!PjReleaseHardware(&f) && !live && PjPrepare(&f)!=0);
    // New mock device. Loss in the middle of HAL allocation.
    f.Parent.Lost=0; assert(!PjPrepare(&f) && !PjOnline(&f));
    lossAt=maps+2; assert(stage()!=0 && !idle && live==13);
    assert(!PjReleaseHardware(&f) && !live);
    // Inject an unreachable exposed controller. Software failure must never
    // be misinterpreted as permission to put the adapter or reuse memory.
    f.Parent.Lost=0; assert(!PjPrepare(&f));
    f.Parent.Exposed=true;
    int putsBefore=putCount;
    PjRevoke(&f,true);
    assert(PjReleaseHardware(&f)==STATUS_DEVICE_NOT_READY);
    assert(live==13 && putCount==putsBefore && f.Parent.Adapter==&adapter);
    f.Parent.Exposed=false; // dispose of mock-only memory
    assert(!PjReleaseHardware(&f) && !live);
    api.Header.InterfaceDereference(&f); assert(!refs);
}
