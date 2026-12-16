// SPDX-License-Identifier: BSD-3-Clause
#include "parent_fixture.h"
#include "PujjoParent.cpp" // access private functions, never replace the production gate
#include <cstdio>
#include <string>

// Exercise child preparation, D0 and interface lifetime without mocking
// admission. The public entry must fail before attempting to open a file.
using WDFDEVICE = void *;
using WDFCMRESLIST = void *;
using WDF_POWER_DEVICE_STATE = int;
#define WdfPowerDeviceD3Final 5
#define UNREFERENCED_PARAMETER(v) ((void)(v))
#define DbgPrintEx(...) ((void)0)
#define PjChild(d) ((PJ_BOOT_CHILD *)(d))
static bool board, wrongVersion;
static int queried, GUID_PUJJO_PRIVATE_BOOT;
static bool PujjoBoardIdentityMatches() { return board; }
static NTSTATUS WdfFdoQueryForInterface(WDFDEVICE, int *id, INTERFACE *header,
                                        USHORT bytes, USHORT version, PVOID extra) {
    assert(id==&GUID_PUJJO_PRIVATE_BOOT && version==3 && bytes==sizeof(PJ_BOOT_INTERFACE) && !extra);
    auto api=PjBootInterface(&f);
    api.Header.InterfaceReference(api.Header.Context);
    if(wrongVersion) api.Header.Version=2;
    memcpy(header,&api,bytes);
    ++queried;
    return STATUS_SUCCESS;
}
#include "callbacks.inl"
static void checkChild() {
    PJ_BOOT_CHILD child{};
    assert(PjPrepareChild(&child,nullptr,nullptr)==STATUS_DEVICE_CONFIGURATION_ERROR && !queried);
    board=true;wrongVersion=true;
    assert(PjPrepareChild(&child,nullptr,nullptr)==STATUS_DEVICE_CONFIGURATION_ERROR && refs==1);
    assert(!PjReleaseChild(&child,nullptr) && !refs);
    wrongVersion=false;
    assert(!PjPrepareChild(&child,nullptr,nullptr) && refs==1);
    assert(PjEnterChild(&child,3)==STATUS_DEVICE_NOT_READY);
    assert(PjEnterChild(&child,WdfPowerDeviceD3Final)==STATUS_NOT_SUPPORTED);
    assert(PjEnterChild(&child,WdfPowerDeviceD3Final)==STATUS_DEVICE_NOT_READY);
    assert(!PjReleaseChild(&child,nullptr) && !refs);
    child={};
    assert(!PjPrepareChild(&child,nullptr,nullptr));
    PjLostChild(&child);
    assert(PjEnterChild(&child,WdfPowerDeviceD3Final)==STATUS_DEVICE_NOT_READY);
    assert(!PjReleaseChild(&child,nullptr) && !PjReleaseChild(&child,nullptr) && !refs);
    puts("PASS: client identity, v3 query, denied D0, no retry, child loss and balanced references");
}

static UCHAR image[707036];
static constexpr ULONG offset = 2524, bytes = sizeof(image)-offset;
// CNG and the manifest parser have independent pinned-file tests. This
// double verifies that the parent validates a private snapshot.
extern "C" NTSTATUS PjValidateImage(PUCHAR copy, ULONG n, ULONG *start, ULONG *length, USHORT *v)
{
    assert(n == sizeof(image) && copy != image && !memcmp(copy, image, n));
    *start = offset; *length = bytes;
    v[0] = 2; v[1] = 12; v[2] = 0; v[3] = 1;
    return STATUS_SUCCESS;
}
namespace {
enum Mode {
    normal, lateDone, lateReply, wrongBuild, malformed, oversized, badStatus, wrongType,
    staleReady, badReady, duplicateReady, noReady, noPurge, noEnter, noDone, noReply,
    lostLow, lostCapture, lostAck, lostMailbox, closing, stuckRun, foreignBdl,
    brokenReset, badCapability, staleStatus, timeoutFlush, staleBase, badPosition,
    irqOwner, busySibling, readFailure, halted, failedPower, extraStream, syncSet, changedGcap, last
};
alignas(8) UCHAR hda[0x4000], dsp[0x100000];
Mode mode;
unsigned accessCount, ackCount, doneCount, reads, queries, flushed;
bool waiting, failed;
std::atomic<bool> pauseRom, proceed;
static constexpr ULONG busy = 0x80000000u;
ULONG get(PUCHAR p) { ULONG v; memcpy(&v,p,4); return v; }
void set(PUCHAR p, ULONG v) { memcpy(p,&v,4); }
void reply() {
    set(dsp+0xc0,mode==wrongType ? 0xe4000000u : (mode==badStatus ? 0xe3000001u : 0xe3000000u));
    set(dsp+0xc8,mode==oversized ? 0x30701004 : 0x30700010);
    set(dsp+0x81000,0);
    set(dsp+0x81004,mode==malformed ? 9 : 8);
    set(dsp+0x81008,0x000c0002);
    set(dsp+0x8100c,mode==wrongBuild ? 0x00020000 : 0x00010000);
}
void ready() {
    set(dsp+0xc0,0x9b080000);
    set(dsp+0xc8,mode==badReady ? 1 : 0);
}
void lose() {
    failed=true;
    InterlockedExchange(&f.Parent.Lost,1);
}
void io(void *ptr,unsigned width,ULONG value,bool write) {
    assert(!locked && !failed && idle==1 && !f.Parent.Lost);
    ++accessCount;
    auto reg=(PUCHAR)ptr;
    auto addr=(uintptr_t)reg;
    bool bar4=addr-(uintptr_t)dsp<sizeof(dsp);
    unsigned i=unsigned(addr-(uintptr_t)(bar4?dsp:hda));
    assert(i+width <= (bar4?sizeof(dsp):sizeof(hda)) && !(i%width));
    if(!write) {
        if(bar4 && i>=0x81000) {
            assert(i<0x81010 && (get(dsp+0xc0)&busy) && queries==1 && ackCount==1);
            ++reads;
            if(mode==lostMailbox) lose();
        }
        if(bar4 && i==0xd4 && waiting && ticks) {
            waiting=false;
            if(mode==lateDone) set(dsp+0xd4,busy);
            if(mode==lateReply) reply();
        }
        if(bar4 && i==0xe8 && mode==readFailure && ackCount==1) {
            set(reg,0xffffffff); failed=true;
        }
        return;
    }
    ULONG old=get(reg);
    if(bar4) {
        assert(width==4);
        if(i==4) {
            set(reg,(value & ~0x01000000u) | ((value & 0x10000u)<<8));
            if(mode==failedPower && (value&0x10000)) set(reg,value&~0x01000000u);
            if((value&0x1010101)==0x1010000 && get(dsp+0xd0)==0x81004000) {
                if(mode==closing) {
                    pauseRom=true;
                    while(!proceed) std::this_thread::yield();
                }
                if(mode!=noPurge) {
                    set(dsp+0xd0,0);set(dsp+0xd4,busy);set(dsp+0x80000,1);
                    if(mode==staleReady) ready();
                }
            }
        } else if(i==0xd0 && value==0x81004000) {
            assert(get(dsp+4)==(mode==normal ? 0x01010f0fu : 0x01010101u) && (get(hda+0x80)&2) && !(get(hda+0x160)&2));
            set(reg,value);
        } else if(i==0xd4) {
            assert(old==busy && value==busy);
            ++doneCount; set(reg,0);
        } else if(i==0xc0) {
            assert((old&busy) && value==busy);
            set(reg,0);
            if(mode==lostAck) lose();
        } else if(i==0xc4) {
            assert(value==busy && !(get(dsp+0xc0)&busy));
            ++ackCount;
            if(mode==duplicateReady) ready();
            if(ackCount==2 && mode==changedGcap) set(hda,0x4701);
            if(ackCount==2) memset(dsp+0x81000,0xee,16); // ACK invalidates the inbox
        } else if(i==0xd8) {
            assert(ackCount==1 && value==0x20701000);
            set(reg,value);
        } else {
            assert(i==0xd0 && value==0xc3000000 && get(dsp+0xd8)==0x20701000);
            assert(ackCount==1 && doneCount==1 && ++queries==1);
            if(mode!=lateDone && mode!=noDone) set(dsp+0xd4,busy);
            if(mode!=lateReply && mode!=noReply) reply();
            waiting=true;
        }
        return;
    }
    assert(i < 0x40 || i >= 0x60); // no CORB/RIRB writes
    if(i==0x70 || i==0x74) {
        assert(f.Parent.PositionPublished && !get(hda+0x178) && !get(hda+0x98));
        assert(!(get(hda+0x80)&3) && !(get(hda+0x160)&3));
        if(i==0x70) assert(!(value&1));
    }
    if(i==8 && (value&2)) {
        assert(get(hda+0x70)==f.Parent.Position.LogicalAddress.LowPart);
        assert(get(hda+0x74)==3 && get(dsp+4)==(mode==normal ? 0xf0fu : 0x101u));
        assert(!get(hda+0x178) && !get(hda+0x98));
        for(auto &s:streams) assert(s.Reserved);
        if(mode!=timeoutFlush) set(hda+0x10,2);
        ++flushed;
    }
    if(i==0x10) {
        assert(width==2 && value==2 && old==2);
        set(reg,0);return;
    }
    if(i==0x163 || i==0x83) {
        assert(width==1 && value==0x1c); *reg=0; return;
    }
    if((i==0x178 || i==0x98) && value) {
        auto &p=f.Parent;
        assert(p.BootPublished & (i==0x178 ? 128u : 1u));
        auto &bdl=i==0x178?p.FirmwareBdl:p.SinkBdl;
        assert(value==bdl.LogicalAddress.LowPart);
        if((mode==lostLow && i==0x178) || (mode==lostCapture && i==0x98)) lose();
    }
    if(i==0x160 || i==0x80) {
        assert(width==2);
        if(mode==brokenReset && value==1 && f.Parent.BootPublished) return;
        if(mode==stuckRun && i==0x160 && value==0 && (old&2)) return;
        if(value==1) { assert(!(old&2)); memset(reg,0,32); }
        if(value==2) {
            assert(get(reg+0x1c)==3 && (get(reg+12)&65535)==1);
            assert(get(reg+8)==(i==0x80 ? PAGE_SIZE : bytes));
            if(i==0x160) {
                assert(get(hda+0x640)==bytes && (get(hda+0x604)&128));
                assert((old&0xf00000)==0x100000 && (get(reg+0x10)>>16)==0x40);
                assert(!memcmp(f.Parent.Firmware.SystemAddress,image+offset,bytes));
                assert((get(hda+0x504)&0x40000081)==0x40000081 && doneCount==1);
                if(mode!=noEnter) set(dsp+0x80000,mode==halted ? 0x80000005 : 5);
                if(mode!=noReady && mode!=noEnter) ready();
                if(mode==foreignBdl) set(hda+0x178,0x12340000);
            } else assert(hda[0x1048]==0x9f);
        }
    }
    memcpy(reg,&value,width);
}
void preparePrivate() {
    f.venId=0x8086; f.devId=0x54c8; f.m_BAR0.Len=sizeof(hda); f.m_BAR4.Len=sizeof(dsp);
    f.m_BAR0.Base.baseptr=hda; f.m_BAR4.Base.baseptr=dsp;
    f.ppcap=hda+0x500; f.spbcap=hda+0x600; f.is64BitOK=true; f.WdfDevice=&f;
    f.streams=streams; f.captureStreams=f.playbackIndexOff=7; f.playbackStreams=3; f.numStreams=10;
    for(ULONG i=0;i<10;++i) {
        streams[i]={}; streams[i].idx=i; streams[i].FdoContext=&f;
        streams[i].streamTag=(i<7?i:i-7)+1;
    }
    maps=0;
    auto &p=f.Parent;
    assert(!PjPrepareBoot(&f) && !live && !maps && !p.Exposed);
    assert(!PjOnline(&f));
}
// No BAR access or firmware exchange. Inject loss during each allocation,
// then revoke the complete private set on orderly stop and surprise loss.
void checkOwnership() {
    accessHook=[](void *,unsigned,ULONG,bool){assert(false && "unexpected MMIO");};
    for(int cause=0;cause<2;++cause) {
        for(int index=1;index<=6;++index) {
            preparePrivate();
            int previous=putCount;
            PJ_TOKEN t{};
            assert(PjInterface(&f).Stage(&f,image,sizeof(image),&t)==STATUS_NOT_SUPPORTED);
            assert(!maps && !live && !idle);
            if(index<=5) (cause ? lossAt : failAt)=index;
            {
                Guard lock(&f);
                NTSTATUS s=StageLocked(&f,image,sizeof(image),&t);
                if(index<=5) {
                    assert(s!=STATUS_SUCCESS && maps==index && !idle && !live);
                    assert(!!f.Parent.Lost==!!cause);
                } else assert(!s && idle==1 && live==5 && maps==5);
            }
            PjRevoke(&f,cause!=0);
            assert(!idle && !live && !streams[0].Reserved && !streams[7].Reserved);
            assert(!PjReleaseHardware(&f) && !PjReleaseHardware(&f) && putCount==previous+1);
            failAt=lossAt=0;
            f.Parent.Lost=0; // new fixture
        }
    }
    accessHook=nullptr;
    puts("PASS: 5 mapping failures, 5 losses, orderly and surprise private teardown without MMIO");
}
void execute(Mode test) {
    mode=test;
    accessCount=ackCount=doneCount=reads=queries=flushed=0;
    waiting=failed=false; ticks=0;
    memset(hda,0,sizeof(hda));memset(dsp,0,sizeof(dsp));
    preparePrivate();
    auto &p=f.Parent;
    set(hda,0x3701);set(hda+8,1);
    // The existing successful case now starts from the measured Pujjo state.
    if(mode==normal) {
        set(hda+0x504,0x40000000); set(dsp+4,0x00000f0f);
        set(hda+0x80,0x40000); set(hda+0x160,0x40000);
    }
    set(f.ppcap,3u<<16); set(f.spbcap,4u<<16);
    hda[0x1048]=0x82;
    if(mode==extraStream) set(hda,0x3709);
    if(mode==syncSet) set(hda+0x38,128);
    if(mode==badCapability) f.spbcap=hda+0x3ffc;
    if(mode==badPosition) set(hda+0x70,0x12340001);
    if(mode==staleStatus) set(hda+0x10,2);
    if(mode==staleBase) set(hda+0x178,0xbad000);
    if(mode==irqOwner) set(dsp+0xe8,3);
    if(mode==busySibling) streams[2].PdoContext=&f;
    PJ_BOOT_RESULT r{};
    accessHook=io;
    assert(PjBootInterface(&f).LoadFirmware(&f,&r)==STATUS_NOT_SUPPORTED);
    assert(!accessCount && !idle && !live && !maps);
    r={};
    std::thread revoke;
    if(mode==closing) {
        revoke=std::thread([] {
            while(!pauseRom) std::this_thread::yield();
            PjRevoke(&f,false);
        });
    }
    std::thread resume;
    if(mode==closing) resume=std::thread([] {
        while(!Closing(&f)) std::this_thread::yield();
        proceed=true;
    });
    NTSTATUS status;
    {
        Guard lock(&f);
        status=BootLocked(&f,image,sizeof(image),&r);
    }
    if(revoke.joinable()) {revoke.join();resume.join();}
    assert(!idle && status!=STATUS_SUCCESS && r.PublishedMask==p.BootPublished);
    if(mode==normal || mode==lateDone || mode==lateReply || mode==timeoutFlush) {
        assert(!r.ExchangeStatus && r.ReadyAcknowledged && r.VersionAcknowledged);
        assert(r.Version[0]==2 && r.Version[1]==12 && !r.Version[2] && r.Version[3]==1);
        assert(queries==1 && reads==4 && ackCount==2 && doneCount==2 && flushed==1);
        assert(r.DetachedMask==0x81 && r.PublishedMask==0x81 && get(hda+0x504)==(mode==normal?0x40000000u:0u));
        assert(hda[0x1048]==0x82 && !get(hda+0x640) && !get(hda+0x604));
        assert(p.PositionPublished && live==5 && maps==5);
        assert(!direction[1] && !direction[2] && direction[3] && !direction[4] && direction[5]);
        if(mode==timeoutFlush)
            assert(r.ShutdownStatus==STATUS_IO_TIMEOUT && !r.PipelineFlushed && !p.PositionDetached);
        else {
            assert(status==STATUS_NOT_SUPPORTED && !r.ShutdownStatus && r.PipelineFlushed);
            assert(p.PositionDetached && !get(hda+0x70) && !get(hda+0x74));
        }
    } else assert(r.ExchangeStatus!=STATUS_SUCCESS || r.ShutdownStatus!=STATUS_SUCCESS);
    if(mode==wrongBuild) assert(status==STATUS_REVISION_MISMATCH && r.Version[3]==2);
    if(mode==badReady || mode==staleReady || mode==duplicateReady || mode==noReady)
        assert(!queries);
    if(mode==oversized || mode==badStatus || mode==wrongType) assert(!reads);
    if(mode==lostLow) assert(r.PublishedMask==128 && live==2 && !p.Sink.Pages && !p.Position.Pages);
    if(mode==lostCapture) assert(r.PublishedMask==129 && live==4 && !p.Position.Pages);
    if(mode==lostAck || mode==readFailure) assert(!r.ReadyAcknowledged && !queries);
    if(mode==lostMailbox) assert(!r.VersionAcknowledged && reads==1);
    if(mode==closing) assert(r.ExchangeStatus!=STATUS_SUCCESS && !queries && r.PipelineFlushed);
    if(mode==foreignBdl || mode==stuckRun)
        assert(r.DetachedMask==1 && !flushed && r.ShutdownStatus!=0);
    if(mode==changedGcap) assert(!flushed && r.ShutdownStatus && r.VersionAcknowledged);
    if(mode==extraStream || mode==syncSet || mode==busySibling || mode==badCapability || mode==staleStatus ||
       mode==staleBase || mode==badPosition || mode==irqOwner)
        assert(!live && !p.BootPublished && !streams[0].Reserved && !streams[7].Reserved);
    if(p.BootPublished) {
        assert(r.RetirementStatus==STATUS_NOT_SUPPORTED && streams[0].Reserved && streams[7].Reserved);
        assert(PjOnline(&f)!=0);
        PJ_TOKEN t{};
        assert(PjInterface(&f).Stage(&f,image,sizeof(image),&t)!=0);
    }
    int prior=live, putsBefore=putCount;
    PjRevoke(&f,true);
    if(p.BootPublished || p.PositionPublished)
        assert(PjReleaseHardware(&f)==STATUS_DEVICE_NOT_READY && live==prior && putCount==putsBefore);
    else assert(!PjReleaseHardware(&f) && !live && putCount==putsBefore+1);
    accessHook=nullptr;
    // Dispose ONLY simulated memory, after checking production made no releases.
    for(auto *m : {&p.Firmware,&p.FirmwareBdl,&p.Sink,&p.SinkBdl,&p.Position}) {
        if(m->Pages) {free(m->Pages); *m={}; --live;}
    }
    p.Lost=0; p.PositionPublished=p.PositionDetached=false; p.BootPublished=0; p.Exposed=p.BootFault=false;
    assert(!PjReleaseHardware(&f) && !live);
}
}
int main(int argc,char **argv) {
    if(argc==2) {
        auto file=fopen(argv[1],"rb"); assert(file);
        assert(fread(image,1,sizeof(image),file)==sizeof(image)); fclose(file);
    } else memset(image+offset,0x56,bytes);
    checkChild();
    checkOwnership();
    for(int i=normal;i<last;i++) execute((Mode)i);
    printf("PASS: %d parent cases, %s payload, simulated ROM, FW_READY, FW_CONFIG 2.12.0.1, shutdown and retention\n",
           (int)last,argc==2?"pinned RI":"synthetic");
}
