#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""Fault inject the actual MDL-backed unpublished DMA implementation."""
from pathlib import Path
import os, shlex, subprocess, tempfile

root = Path(__file__).resolve().parents[1]
loader = (root / "src/driver/Loader.c").read_text()
loader = loader.replace('#include "PujjoMdlDma.h"', (root / "src/driver/PujjoMdlDma.h").read_text())
start = loader.index("typedef struct _SOF_MDL_DMA_BUFFER")
allocator = loader.index("static NTSTATUS SofAllocateUnpublishedMdlDma(", start)
end = loader.index("\n}", allocator) + 2
stage = loader.index("/* Exercise firmware, ICCMAX and capture pairs simultaneously")
stage_end = loader.index("/* Inspect the exact PDO", stage)
body = loader[start:end] + "\n" + loader[stage:stage_end]
guard = loader.index("#ifdef PUJJO_DMIC_DMA_PREFLIGHT", loader.index("static NTSTATUS SofVerifyAdlNIpc4Candidate"))
assert start < end < guard < stage < stage_end
assert "SofStageOwnedDmicBuffers" in loader[loader.index("NTSTATUS SofRunDmicDmaPreflight"):loader.index("/* Remove only bits raised")]
# Keep the actual active call sites aligned with the diagnostic's roles.
import re
def requires_direction(source, target, direction):
    assert re.search(r"SofAllocateOwnedDmaBuffer\(Ctx,\s*[^;]*?WdfDmaDirection" +
                     direction + r",\s*" + re.escape(target) + r"\)", source), target
for target, direction in (("fwDma", "WriteToDevice"), ("bdlDma", "WriteToDevice"),
                          ("Dma->Data", "ReadFromDevice"), ("Dma->Bdl", "WriteToDevice"),
                          ("position", "ReadFromDevice")):
    requires_direction(loader, target, direction)
wave = (root / "src/driver/WaveRt.c").read_text()
requires_direction(wave, "&stream->RingAllocation", "ReadFromDevice")
requires_direction(wave, "&stream->BdlAllocation", "WriteToDevice")
for forbidden in ("WRITE_REGISTER", "writel(", "MmMapIoSpace", "WdfDmaTransaction", "SofStartFirmwareBoot", "MmGetPhysicalAddress"):
    assert forbidden not in body, forbidden
shim = r'''
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "PujjoDmaPlan.h"
#include "PujjoDmicProfile.h"
typedef int NTSTATUS, BOOLEAN;
typedef void VOID, *PVOID;
typedef uint32_t ULONG;
typedef unsigned char UCHAR;
typedef union { uint64_t QuadPart; struct { uint32_t LowPart, HighPart; }; } PHYSICAL_ADDRESS;
typedef enum { CommonBufferHardwareAccessReadOnly, CommonBufferHardwareAccessWriteOnly,
 CommonBufferHardwareAccessReadWrite, CommonBufferHardwareAccessMax } DMA_COMMON_BUFFER_EXTENDED_CONFIGURATION_ACCESS_TYPE;
typedef struct { int ConfigType; DMA_COMMON_BUFFER_EXTENDED_CONFIGURATION_ACCESS_TYPE HardwareAccessType; } DMA_COMMON_BUFFER_EXTENDED_CONFIGURATION;
#define CommonBufferConfigTypeHardwareAccessPermissions 2
typedef struct _MDL {
 struct _MDL *Next;
 ULONG bytes, offset, number;
 void *va;
 int mapped, freed;
 void *owner;
} MDL, *PMDL;
typedef struct _DMA_ADAPTER *PDMA_ADAPTER;
typedef struct {
 size_t Size;
 void (*FreeCommonBuffer)(PDMA_ADAPTER,ULONG,PHYSICAL_ADDRESS,PVOID,BOOLEAN);
 NTSTATUS (*CreateCommonBufferFromMdl)(PDMA_ADAPTER,PMDL,void*,ULONG,PHYSICAL_ADDRESS*);
 void (*PutDmaAdapter)(PDMA_ADAPTER);
} DMA_OPERATIONS;
struct _DMA_ADAPTER { DMA_OPERATIONS *DmaOperations; int access; };
#define PAGE_SIZE 4096u
#define MAXULONG UINT32_MAX
#define MAXLONGLONG INT64_MAX
#define MmNonCached 0
#define KernelMode 0
#define MM_ALLOCATE_FULLY_REQUIRED 4
#define MM_ALLOCATE_REQUIRE_CONTIGUOUS_CHUNKS 32
#define NormalPagePriority 16
#define MdlMappingNoExecute 64
#define TRUE 1
#define FALSE 0
#define STATUS_SUCCESS 0
#define STATUS_INVALID_PARAMETER -1
#define STATUS_NOT_SUPPORTED -2
#define STATUS_INSUFFICIENT_RESOURCES -3
#define STATUS_INVALID_BUFFER_SIZE -4
#define STATUS_DEVICE_CONFIGURATION_ERROR -5
#define STATUS_DATA_ERROR -6
#define NT_SUCCESS(s) ((s)>=0)
#define FIELD_OFFSET(t,f) offsetof(t,f)
#define ROUND_TO_PAGES(n) (((n)+PAGE_SIZE-1u)&~(PAGE_SIZE-1u))
#define RTL_NUMBER_OF(a) (sizeof(a)/sizeof((a)[0]))
#define RtlZeroMemory(p,n) memset(p,0,n)
#define RtlCopyMemory memcpy
#define RtlStringCbPrintfA snprintf
#define SofLogBreadcrumb(s) ((void)(s))
static unsigned failAt, fault, attempts, totalPages, totalMapped, released, unmapped;
static unsigned count, compareFault, test64;
static MDL *live[7];
static unsigned mappingCalls, stageMode;
static PMDL MmAllocatePagesForMdlEx(PHYSICAL_ADDRESS lo,PHYSICAL_ADDRESS hi,
 PHYSICAL_ADDRESS skip,ULONG n,int cache,int flags) {
 ++attempts;
 assert(!lo.QuadPart && !skip.QuadPart && hi.QuadPart==(test64?INT64_MAX:UINT32_MAX));
 assert(cache==MmNonCached && flags==(MM_ALLOCATE_FULLY_REQUIRED|MM_ALLOCATE_REQUIRE_CONTIGUOUS_CHUNKS));
 assert(n && n%PAGE_SIZE==0);
 if(attempts==failAt && fault==1) return NULL;
 MDL *m=calloc(1,sizeof(*m)); assert(m && count<7);
 m->bytes=n; m->number=attempts;
 if(attempts==failAt && fault==2) m->bytes-=PAGE_SIZE;
 if(attempts==failAt && fault==3) m->offset=1;
 if(attempts==failAt && fault==4) m->Next=m;
 live[count++]=m; ++totalPages;
 return m;
}
static ULONG MmGetMdlByteCount(MDL *m) {return m->bytes;}
static ULONG MmGetMdlByteOffset(MDL *m) {return m->offset;}
static void *MmMapLockedPagesSpecifyCache(MDL *m,int mode,int cache,void *requested,
 BOOLEAN bugcheck,int flags) {
 assert(mode==KernelMode && cache==MmNonCached && !requested && !bugcheck);
 assert(flags==(NormalPagePriority|MdlMappingNoExecute));
 if(m->number==failAt && fault==5) return NULL;
 m->va=malloc(m->bytes); assert(m->va); return m->va;
}
static uint64_t address(unsigned number) {
 if(number==failAt && fault==7) return 0;
 if(number==failAt && fault==8) return 0x100001;
 if(number==failAt && fault==9) return 0xfffff000;
 if(number==failAt && fault==10) return UINT64_MAX-4095;
 return (test64?0x100000000ULL:0)+number*0x100000ULL;
}
static NTSTATUS create(PDMA_ADAPTER a,MDL *m,void *configs,ULONG n,PHYSICAL_ADDRESS *out) {
 DMA_COMMON_BUFFER_EXTENDED_CONFIGURATION *cfg=configs;
 ++mappingCalls;
 assert(a && m->va && cfg && n==1 && !m->mapped);
 assert(cfg->ConfigType==CommonBufferConfigTypeHardwareAccessPermissions);
 assert((int)cfg->HardwareAccessType==a->access);
 if(stageMode) assert(a->access==(m->number==3 || m->number==5 || m->number==7));
 if(m->number==failAt && fault==11) return STATUS_NOT_SUPPORTED;
 if(m->number==failAt && fault==6) return -77;
 out->QuadPart=address(m->number); m->mapped=1; m->owner=a; ++totalMapped; return 0;
}
static void unmap(PDMA_ADAPTER a,ULONG n,PHYSICAL_ADDRESS logical,void *va,BOOLEAN cache) {
 assert(a && count && cache==FALSE);
 MDL *m=live[count-1];
 assert(m->owner==a && m->mapped && n==m->bytes && va==m->va && logical.QuadPart==address(m->number));
 m->mapped=0; ++unmapped;
}
static void MmFreePagesFromMdl(MDL *m) {
 assert(count && live[count-1]==m && !m->mapped && !m->freed);
 free(m->va); m->freed=1; ++released;
}
static void ExFreePool(MDL *m) {
 assert(m->freed && live[count-1]==m);
 --count; free(m);
}
static size_t RtlCompareMemory(void *a,const void *b,size_t n) {
 return !compareFault && !memcmp(a,b,n)?n:0;
}
'''
# Exercise the actual production wrapper and release guard, not only staging.
wrapper = loader[loader.index("NTSTATUS SofAllocateOwnedDmaBuffer("):loader.index("\n}", loader.index("NTSTATUS SofAllocateOwnedDmaBuffer("))+2]
release_start = loader.index("VOID\nSofFreeDmaBuffer(")
release = loader[release_start:loader.index("\n}", release_start)+2]
adapter_start = loader.index("#ifdef PUJJO_DMIC_ROM_BOOT_CANDIDATE\n/* One explicit WDM adapter")
adapter_end = loader.index("/* The ROM and DMIC paths", adapter_start)
adapter_lifetime = loader[adapter_start:adapter_end]
device = (root / "src/driver/Device.c").read_text()
assert device.index("SofDiscoverHdaCaps(ctx)") < device.index("SofPrepareRomDmaAdapter(ctx)") < device.index("ctx->HardwarePrepared = TRUE;")
assert device.index("SofCloseDmaPublicationGate(ctx)") < device.index("SofReleaseRomDmaAdapter(ctx)") < device.index("SofInvalidateDmaPublicationGate(ctx)")
assert "IoGetDmaAdapter" not in loader[stage:stage_end]
body += r"""
#define _In_
#define _Inout_
#define STATUS_INVALID_DEVICE_STATE -7
#define STATUS_DEVICE_BUSY -8
#define STATUS_DEVICE_NOT_READY -9
typedef enum { WdfDmaDirectionWriteToDevice, WdfDmaDirectionReadFromDevice } WDF_DMA_DIRECTION;
typedef struct {
 PMDL Mdl; PDMA_ADAPTER OwnedAdapter; ULONG OwnedMappedBytes, Size;
 PVOID VirtualAddress, CommonBuffer; PHYSICAL_ADDRESS PhysicalAddress;
 BOOLEAN Published;
} SOF_DMA_BUFFER, *PSOF_DMA_BUFFER;
typedef struct {
 PDMA_ADAPTER DmaEnabler;
 BOOLEAN HdaDma64Bit, BootDmaStopUnconfirmed, AudioDmaFaulted, Removed;
#ifdef PUJJO_DMIC_ROM_BOOT_CANDIDATE
 PVOID WdfDevice;
 PDMA_ADAPTER RomOwnedDmaAdapter;
 ULONG RomOwnedDmaCount, RomDmaAwaitingDrain, RomCleanupActive, slots;
 BOOLEAN HardwarePrepared, RomFlushPositionAwaitingDrain, gate;
 SOF_DMA_BUFFER RomFlushPosition;
 struct { SOF_DMA_BUFFER Data, Bdl; } RetainedDma[30];
#endif
} CTX, *PSOF_DEVICE_CONTEXT;
static int SofDeviceRemoved(CTX *c) {return c->Removed;}
#ifndef PUJJO_DMIC_ROM_BOOT_CANDIDATE
static PDMA_ADAPTER WdfDmaEnablerWdmGetDmaAdapter(PDMA_ADAPTER a, int direction) {
 assert(direction==a->access); return a;
}
#else
#define PASSIVE_LEVEL 0
#define DEVICE_DESCRIPTION_VERSION3 3
#define PCIBus 5
typedef void *PDEVICE_OBJECT;
typedef struct { ULONG Version, InterfaceType, DmaAddressWidth, MaximumLength; BOOLEAN Master, ScatterGather; } DEVICE_DESCRIPTION;
static unsigned irql, adapter_gets, puts_adapter, get_fail, pdo_fail;
static int KeGetCurrentIrql(void) { return irql; }
static BOOLEAN SofDmaPublicationGateOpen(CTX *c) {return c->gate;}
static ULONG SofDmaPublishedSlots(CTX *c) {return c->slots;}
static PDEVICE_OBJECT WdfDeviceWdmGetPhysicalDevice(PVOID d) {return pdo_fail?NULL:d;}
static PDMA_ADAPTER IoGetDmaAdapter(PDEVICE_OBJECT pdo, DEVICE_DESCRIPTION *d, ULONG *regs) {
 assert(pdo && d->Version==3 && d->Master && d->ScatterGather);
 assert(d->InterfaceType==PCIBus && d->DmaAddressWidth==(test64?64u:32u));
 assert(d->MaximumLength==PJ_DMA_MAX_BYTES);
 if(get_fail) return NULL;
 ++adapter_gets; *regs=16;
 return pdo;
}
static void put_adapter(PDMA_ADAPTER adapter) {
 assert(adapter && !count && totalPages==released && totalMapped==unmapped);
 assert(adapter_gets==puts_adapter+1); ++puts_adapter;
}
#endif
static void WdfObjectDelete(PVOID p) { (void)p; assert(0); }
""" + adapter_lifetime + wrapper + release
cases = r'''
static void reset(void) {
 assert(!count);
 attempts=totalPages=totalMapped=released=unmapped=failAt=fault=compareFault=mappingCalls=0;
}
static void check(void) {
 assert(!count && totalPages==released && totalMapped==unmapped);
}
int main(void) {
 DMA_OPERATIONS ops={sizeof(ops),unmap,create,NULL};
 struct _DMA_ADAPTER adapter={&ops,CommonBufferHardwareAccessReadOnly};
 struct _DMA_ADAPTER writeAdapter={&ops,CommonBufferHardwareAccessWriteOnly};
 UCHAR *payload=malloc(700000); assert(payload); memset(payload,0xab,700000);
 stageMode=1;
 for(test64=0;test64<2;++test64) {
  reset();
  assert(SofStageOwnedDmicBuffers(&adapter,&writeAdapter,test64,payload,700000)==0);
  assert(attempts==7 && totalMapped==7 && mappingCalls==7); check();
  for(unsigned k=1;k<=7;++k) {
   for(unsigned f=1;f<=10;++f) {
    /* One-page span at the address-width boundary is legal. */
    if((f==9 && (test64||k==2||k==3||k==4||k==6||k==7)) ||
       (f==10 && (k==2||k==3||k==4||k==6||k==7) && test64)) continue;
    reset(); failAt=k; fault=f;
    assert(SofStageOwnedDmicBuffers(&adapter,&writeAdapter,test64,payload,700000)<0);
    assert(attempts==k); check();
   }
  }
  for(unsigned k=1;k<=7;++k) {
   reset(); failAt=k; fault=11;
   assert(SofStageOwnedDmicBuffers(&adapter,&writeAdapter,test64,payload,700000)==STATUS_NOT_SUPPORTED);
   assert(attempts==k && mappingCalls==k); check();
  }
  reset();
  SOF_MDL_DMA_BUFFER invalid={0};
  assert(SofAllocateUnpublishedMdlDma(&adapter,PAGE_SIZE,test64,CommonBufferHardwareAccessReadWrite,&invalid)==STATUS_INVALID_PARAMETER);
  assert(!attempts && !mappingCalls); check();
  reset();
  assert(SofStageOwnedDmicBuffers(&adapter,NULL,test64,payload,700000)==STATUS_NOT_SUPPORTED);
  assert(attempts==2 && mappingCalls==2); check();
  reset(); compareFault=1;
  assert(SofStageOwnedDmicBuffers(&adapter,&writeAdapter,test64,payload,700000)==STATUS_DATA_ERROR); check();
  reset();
  assert(SofStageOwnedDmicBuffers(NULL,&writeAdapter,test64,payload,700000)==STATUS_NOT_SUPPORTED); check();
  ops.Size=offsetof(DMA_OPERATIONS,CreateCommonBufferFromMdl);
  assert(SofStageOwnedDmicBuffers(&adapter,&writeAdapter,test64,payload,700000)==STATUS_NOT_SUPPORTED); check();
  ops.Size=sizeof(ops); ops.CreateCommonBufferFromMdl=NULL;
  assert(SofStageOwnedDmicBuffers(&adapter,&writeAdapter,test64,payload,700000)==STATUS_NOT_SUPPORTED); check();
  ops.CreateCommonBufferFromMdl=create;
  ops.FreeCommonBuffer=NULL;
  assert(SofStageOwnedDmicBuffers(&adapter,&writeAdapter,test64,payload,700000)==STATUS_NOT_SUPPORTED); check();
  ops.FreeCommonBuffer=unmap;
  assert(!attempts);
 }
 reset(); stageMode=0;
#ifndef PUJJO_DMIC_ROM_BOOT_CANDIDATE
 CTX c={.DmaEnabler=&adapter,.HdaDma64Bit=1};
 SOF_DMA_BUFFER b={0};
 test64=1;
 assert(SofAllocateOwnedDmaBuffer(&c,7001,0,&b)==0);
 assert(b.Mdl && b.VirtualAddress && b.OwnedMappedBytes==8192 && !b.CommonBuffer);
 assert(b.Size==7001 && b.OwnedAdapter==&adapter);
 PMDL original=b.Mdl;
 assert(SofAllocateOwnedDmaBuffer(&c,4096,1,&b)==STATUS_DEVICE_BUSY);
 assert(b.Mdl==original && b.Size==7001 && attempts==1 && !unmapped);
 b.Published=1;
 SofFreeDmaBuffer(&c,&b);
 assert(!released && !unmapped && b.Published && b.Mdl);
 assert(c.BootDmaStopUnconfirmed && c.AudioDmaFaulted);
 SOF_DMA_BUFFER other={0};
 assert(SofAllocateOwnedDmaBuffer(&c,4096,1,&other)==STATUS_INVALID_DEVICE_STATE);
 b.Published=0; /* Only after the descriptor proof, modeled here. */
 SofFreeDmaBuffer(&c,&b); check();
 assert(!b.Mdl && !b.VirtualAddress);
 SofFreeDmaBuffer(&c,&b); check();
 c.BootDmaStopUnconfirmed=c.AudioDmaFaulted=0;
 assert(SofAllocateOwnedDmaBuffer(&c,4096,(WDF_DMA_DIRECTION)2,&other)==STATUS_INVALID_PARAMETER);
 c.DmaEnabler=&writeAdapter;
 assert(SofAllocateOwnedDmaBuffer(&c,4096,WdfDmaDirectionReadFromDevice,&other)==0);
 assert(other.OwnedAdapter==&writeAdapter);
 SofFreeDmaBuffer(&c,&other); check();
 c.Removed=1;
 assert(SofAllocateOwnedDmaBuffer(&c,4096,1,&other)==STATUS_INVALID_DEVICE_STATE);
#else
 for(test64=0;test64<2;++test64) {
  reset();
  CTX c={.WdfDevice=&adapter,.HdaDma64Bit=test64,.HardwarePrepared=1};
  SOF_DMA_BUFFER *b=&c.RetainedDma[0].Data;
  ops.PutDmaAdapter=put_adapter;
  adapter_gets=puts_adapter=0;
  irql=2;
  assert(SofPrepareRomDmaAdapter(&c)==STATUS_INVALID_DEVICE_STATE);
  irql=0; pdo_fail=1;
  assert(SofPrepareRomDmaAdapter(&c)==STATUS_INVALID_DEVICE_STATE);
  pdo_fail=0; get_fail=1;
  assert(SofPrepareRomDmaAdapter(&c)==STATUS_NOT_SUPPORTED);
  get_fail=0;
  assert(!adapter_gets && !puts_adapter && !c.RomOwnedDmaAdapter);
  ops.CreateCommonBufferFromMdl=NULL;
  assert(SofPrepareRomDmaAdapter(&c)==STATUS_NOT_SUPPORTED);
  assert(adapter_gets==1 && puts_adapter==1 && !c.RomOwnedDmaAdapter);
  ops.CreateCommonBufferFromMdl=create;
  assert(SofAllocateOwnedDmaBuffer(&c,PAGE_SIZE,0,b)==STATUS_INVALID_DEVICE_STATE);
  assert(SofPrepareRomDmaAdapter(&c)==0 && adapter_gets==2 && puts_adapter==1);
  assert(SofPrepareRomDmaAdapter(&c)==STATUS_INVALID_DEVICE_STATE);
  assert(c.RomOwnedDmaAdapter==&adapter && !c.DmaEnabler);
  failAt=1; fault=6;
  assert(SofAllocateOwnedDmaBuffer(&c,PAGE_SIZE,0,b)<0);
  assert(!c.RomOwnedDmaCount && !b->Mdl && puts_adapter==1);
  check(); reset();
  assert(SofAllocateOwnedDmaBuffer(&c,7001,0,b)==0);
  assert(b->OwnedAdapter==&adapter && c.RomOwnedDmaCount==1);
  assert(SofAllocateOwnedDmaBuffer(&c,PAGE_SIZE,0,b)==STATUS_DEVICE_BUSY);
  assert(SofReleaseRomDmaAdapter(&c)==STATUS_DEVICE_NOT_READY && puts_adapter==1);
  c.RomOwnedDmaCount=0; /* A corrupt count cannot hide a retained owner. */
  assert(SofReleaseRomDmaAdapter(&c)==STATUS_DEVICE_NOT_READY);
  c.RomOwnedDmaCount=1;
  b->Published=1;
  SofFreeDmaBuffer(&c,b);
  assert(b->Published && c.RomOwnedDmaCount==1 && !released);
  c.BootDmaStopUnconfirmed=c.AudioDmaFaulted=0;
  b->Published=0; /* Model the platform grant; production gate is unchanged. */
  b->OwnedAdapter=&writeAdapter;
  SofFreeDmaBuffer(&c,b);
  assert(c.RomOwnedDmaCount==1 && !released);
  b->OwnedAdapter=&adapter;
  c.BootDmaStopUnconfirmed=c.AudioDmaFaulted=0;
  SofFreeDmaBuffer(&c,b);
  check(); assert(!c.RomOwnedDmaCount && puts_adapter==1);
  reset();
  SOF_DMA_BUFFER *owners[]={&c.RetainedDma[0].Data,&c.RetainedDma[0].Bdl,
    &c.RetainedDma[7].Data,&c.RetainedDma[7].Bdl,&c.RomFlushPosition};
  for(unsigned i=0;i<5;++i){
   adapter.access=(i%2==0);
   assert(SofAllocateOwnedDmaBuffer(&c,PAGE_SIZE,(WDF_DMA_DIRECTION)adapter.access,owners[i])==0);
   assert(owners[i]->OwnedAdapter==&adapter && c.RomOwnedDmaCount==i+1);
  }
  SOF_DMA_BUFFER extra={0};
  assert(SofAllocateOwnedDmaBuffer(&c,PAGE_SIZE,0,&extra)==STATUS_INVALID_DEVICE_STATE);
  assert(SofReleaseRomDmaAdapter(&c)==STATUS_DEVICE_NOT_READY);
  c.Removed=1; /* The direct adapter reference is still held in the model. */
  assert(SofAllocateOwnedDmaBuffer(&c,PAGE_SIZE,0,&extra)==STATUS_INVALID_DEVICE_STATE);
  for(unsigned i=5;i>0;--i) SofFreeDmaBuffer(&c,owners[i-1]);
  check();
  assert(!c.RomOwnedDmaCount && puts_adapter==1);
  c.RomDmaAwaitingDrain=1;
  assert(SofReleaseRomDmaAdapter(&c)==STATUS_DEVICE_NOT_READY);
  c.RomDmaAwaitingDrain=0; c.RomFlushPositionAwaitingDrain=1;
  assert(SofReleaseRomDmaAdapter(&c)==STATUS_DEVICE_NOT_READY);
  c.RomFlushPositionAwaitingDrain=0; c.RomCleanupActive=1;
  assert(SofReleaseRomDmaAdapter(&c)==STATUS_DEVICE_NOT_READY);
  c.RomCleanupActive=0; c.slots=1;
  assert(SofReleaseRomDmaAdapter(&c)==STATUS_DEVICE_NOT_READY);
  c.slots=0; c.gate=1;
  assert(SofReleaseRomDmaAdapter(&c)==STATUS_DEVICE_NOT_READY);
  c.gate=0; irql=2;
  assert(SofReleaseRomDmaAdapter(&c)==STATUS_INVALID_DEVICE_STATE);
  irql=0;
  assert(SofReleaseRomDmaAdapter(&c)==0 && adapter_gets==puts_adapter && !c.RomOwnedDmaAdapter);
  assert(SofReleaseRomDmaAdapter(&c)==0 && adapter_gets==puts_adapter);
  adapter.access=0;
 }
 puts("PASS: explicit WDM adapter reference and original-owner ledger; balanced get/put; failed map, foreign adapter, outstanding owner and drain blockade");
#endif
 free(payload);
 puts("PASS: directional MDL-backed common buffers; no unrestricted retry; both address widths; missing APIs; injected partial allocation, mapping failure, invalid logical spans; reverse unmap-before-page-free");
}
'''
with tempfile.TemporaryDirectory(prefix="pj_mdl_dma_") as d:
    c=Path(d)/"test.c"; exe=Path(d)/("test.exe" if os.name=="nt" else "test")
    c.write_text(shim+body+cases)
    for defines in ([],["-DPUJJO_DMIC_ROM_BOOT_CANDIDATE"]):
        subprocess.run([os.environ.get("CC","cc"),"-std=c11","-Wall","-Wextra","-Werror", *defines,
                    *shlex.split(os.environ.get("CFLAGS","")),"-I"+str(root/"src/driver"),
                    str(c),str(root/"src/driver/PujjoDmaPlan.c"),"-o",str(exe)],check=True,timeout=60)
        subprocess.run([str(exe)],check=True,timeout=20)
