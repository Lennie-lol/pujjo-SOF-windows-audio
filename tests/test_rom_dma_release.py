#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""Exercise the actual terminal ROM DMA release coordinator; no hardware."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

driver = Path(__file__).resolve().parents[1] / "src/driver"
loader = (driver / "Loader.c").read_text()
start = loader.index("/* A platform lease is NOT")
source = loader[start:loader.index("#endif", start)]
provider_start = source.index("static NTSTATUS SofAcquirePlatformRomDrainLease(")
provider_end = source.index("\n}", provider_start) + 2
assert "return STATUS_NOT_SUPPORTED;" in source[provider_start:provider_end]
assert "SofFreeDmaBuffer" not in source[provider_start:provider_end]
assert "return FALSE;" in loader.split("static BOOLEAN SofPlatformDmaQualified(", 1)[1].split("\n}", 1)[0]

shim = r"""
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "PujjoDmaPlan.h"
#include "PujjoRomDmaLayout.h"
typedef uint32_t ULONG;
typedef int32_t LONG;
typedef uint64_t ULONGLONG;
typedef int NTSTATUS, BOOLEAN;
typedef void *PVOID;
#define VOID void
#define TRUE 1
#define FALSE 0
#define MAXULONG UINT32_MAX
#define PAGE_SIZE 4096u
#define PASSIVE_LEVEL 0
#define STATUS_SUCCESS 0
#define STATUS_NOT_SUPPORTED -1
#define STATUS_DEVICE_NOT_READY -2
#define STATUS_DEVICE_CONFIGURATION_ERROR -3
#define FIELD_OFFSET(t,f) offsetof(t,f)
#define RTL_NUMBER_OF(a) (sizeof(a)/sizeof((a)[0]))
#define RtlZeroMemory(p,n) memset(p,0,n)
#define UNREFERENCED_PARAMETER(p) ((void)(p))
typedef struct { ULONG Size; void (*FreeCommonBuffer)(void); } DMA_OPERATIONS;
typedef struct { DMA_OPERATIONS *DmaOperations; } DMA_ADAPTER, *PDMA_ADAPTER;
typedef union {
    struct { ULONG LowPart; int32_t HighPart; };
    int64_t QuadPart;
} PHYSICAL_ADDRESS;
typedef struct {
    PVOID Mdl, VirtualAddress, CommonBuffer;
    PDMA_ADAPTER OwnedAdapter;
    ULONG Size, OwnedMappedBytes;
    PHYSICAL_ADDRESS PhysicalAddress;
    BOOLEAN Published;
} SOF_DMA_BUFFER, *PSOF_DMA_BUFFER;
typedef struct { SOF_DMA_BUFFER Data, Bdl; } PAIR;
typedef struct {
    volatile LONG RomDmaAwaitingDrain, RomDrainReleaseStarted, RomCleanupActive;
    BOOLEAN RomFlushPositionAwaitingDrain, RomFlushCompleted;
    BOOLEAN DspNeedsPowerDown, IrqMaskNeeded, IrqArmed;
    ULONG BootIntBitsAdded, BootPpBitsAdded, BootSpibBitsAdded;
    ULONG NumCaptureStreams;
    BOOLEAN HdaDma64Bit, removed, valid, open;
    ULONG active, RomOwnedDmaCount;
    PDMA_ADAPTER RomOwnedDmaAdapter;
    PAIR RetainedDma[SOF_RETAINED_DMA_RECORDS];
    SOF_DMA_BUFFER RomFlushPosition;
} SOF_DEVICE_CONTEXT, *PSOF_DEVICE_CONTEXT;
static int irql, held, calls, freed, unmapped, releases, fail_free;
static LONG InterlockedCompareExchange(volatile LONG *p,LONG v,LONG expected) {
    __atomic_compare_exchange_n(p,&expected,v,0,__ATOMIC_SEQ_CST,__ATOMIC_SEQ_CST);
    return expected;
}
#define InterlockedExchange(p,v) __atomic_exchange_n(p,v,__ATOMIC_SEQ_CST)
static LONG InterlockedAnd(volatile LONG *p,LONG v) {return __atomic_fetch_and(p,v,__ATOMIC_SEQ_CST);}
static int KeGetCurrentIrql(void) {return irql;}
static int SofRomFlushLeaseValid(PSOF_DEVICE_CONTEXT c) {return c->valid && !c->removed;}
static int SofDmaPublicationGateOpen(PSOF_DEVICE_CONTEXT c) {return c->open;}
static ULONG SofDmaPublishedSlots(PSOF_DEVICE_CONTEXT c) {return c->active;}
static void SofLogBreadcrumb(const char *s) {(void)s;}
static void free_common(void) {}
static DMA_OPERATIONS ops={sizeof(DMA_OPERATIONS),free_common};
static DMA_ADAPTER adapter={&ops};
static void SofFreeDmaBuffer(PSOF_DEVICE_CONTEXT c, PSOF_DMA_BUFFER b) {
    assert(c->RomOwnedDmaCount && held && !b->Published && b->Mdl && b->OwnedAdapter);
    if (fail_free==freed+1) return;
    ++unmapped; /* The production primitive unmaps before freeing backing. */
    assert(unmapped==freed+1);
    ++freed;
    --c->RomOwnedDmaCount;
    memset(b,0,sizeof(*b));
}
static void init_owner(PSOF_DMA_BUFFER b,unsigned i) {
    memset(b,0,sizeof(*b));
    b->Mdl=(void *)(uintptr_t)(0x1000u*i);
    b->VirtualAddress=(void *)(uintptr_t)(0x100000u*i);
    b->PhysicalAddress.QuadPart=0x10000u*i;
    b->OwnedAdapter=&adapter;
    b->Published=TRUE;
    b->Size=128;
    b->OwnedMappedBytes=PAGE_SIZE;
}
static void reset(PSOF_DEVICE_CONTEXT c) {
    memset(c,0,sizeof(*c));
    ops.Size=sizeof(ops);
    ops.FreeCommonBuffer=free_common;
    c->valid=TRUE;
    c->RomOwnedDmaAdapter=&adapter;
    c->RomOwnedDmaCount=5;
    c->RomFlushCompleted=TRUE;
    c->RomFlushPositionAwaitingDrain=TRUE;
    c->RomDmaAwaitingDrain=1u|(1u<<7);
    c->NumCaptureStreams=7;
    c->HdaDma64Bit=TRUE;
    init_owner(&c->RetainedDma[0].Bdl,1);
    init_owner(&c->RetainedDma[0].Data,2);
    init_owner(&c->RetainedDma[SofDmaRecordIndex(c, 7)].Bdl,3);
    init_owner(&c->RetainedDma[SofDmaRecordIndex(c, 7)].Data,4);
    init_owner(&c->RomFlushPosition,5);
    irql=held=calls=freed=unmapped=releases=fail_free=0;
}
"""
provider = r"""
static int mode;
NTSTATUS SofRomDrainAndRelease(PSOF_DEVICE_CONTEXT);
static void release_lease(PVOID c) {
    assert(c && held);
    held=0; ++releases;
}
static NTSTATUS SofAcquirePlatformRomDrainLease(PSOF_DEVICE_CONTEXT c,
    PSOF_DMA_BUFFER const *owners, ULONG count, SOF_ROM_DRAIN_LEASE *lease)
{
    ++calls;
    assert(!held && !freed && !c->open && !c->active && c->RomFlushCompleted);
    assert(count==1 || count==3 || count==5);
    assert(owners[count-1]==&c->RomFlushPosition);
    for (ULONG i=0;i<count;++i) assert(owners[i]->Published);
    assert(SofRomDrainAndRelease(c)==STATUS_DEVICE_NOT_READY);
    if (mode==5) return 258; /* STATUS_TIMEOUT */
    if (mode==6) { c->removed=TRUE; return -4; }
    if (mode==1) return STATUS_NOT_SUPPORTED;
    if (mode==2) return 1; /* Informational status is not a grant. */
    if (mode==3) return STATUS_SUCCESS; /* Missing release callback. */
    lease->Context=c;
    lease->Release=release_lease;
    held=1;
    if (mode==4) c->removed=TRUE; /* Lease still protects mappings. */
    return STATUS_SUCCESS;
}
"""
cases = r"""
static void unchanged(PSOF_DEVICE_CONTEXT c) {
    assert(!freed && !unmapped && !held);
    assert(c->RomDmaAwaitingDrain==(1u|(1u<<7)));
    assert(c->RomFlushPositionAwaitingDrain);
}
int main(void) {
    SOF_DEVICE_CONTEXT c;
    reset(&c);
#ifndef TEST_PROVIDER
    /* Poisoned borrowed adapter must not be dereferenced on unsupported platform. */
    c.RetainedDma[0].Bdl.OwnedAdapter=(PDMA_ADAPTER)(uintptr_t)1;
    assert(SofRomDrainAndRelease(&c)==STATUS_DEVICE_NOT_READY);
    unchanged(&c);
    assert(SofRomDrainAndRelease(&c)==STATUS_DEVICE_NOT_READY);
#else
    mode=0;
    assert(SofRomDrainAndRelease(&c)==STATUS_SUCCESS);
    assert(freed==5 && unmapped==5 && calls==1 && releases==1 && !held);
    assert(!c.RomDmaAwaitingDrain && !c.RomFlushPositionAwaitingDrain);
    assert(SofRomDrainAndRelease(&c)==STATUS_SUCCESS && calls==1);
    for(int m=1;m<=3;++m) {
        reset(&c); mode=m;
        assert(SofRomDrainAndRelease(&c)==STATUS_DEVICE_NOT_READY);
        unchanged(&c);
        assert(calls==1 && releases==0);
        assert(SofRomDrainAndRelease(&c)==STATUS_DEVICE_NOT_READY && calls==1);
    }
    for (int m=5;m<=6;++m) {
        reset(&c); mode=m;
        assert(SofRomDrainAndRelease(&c)==STATUS_DEVICE_NOT_READY);
        unchanged(&c);
        assert(calls==1 && !releases && !c.RomCleanupActive);
    }
    reset(&c); mode=4;
    assert(SofRomDrainAndRelease(&c)==STATUS_SUCCESS && c.removed && freed==5 && releases==1);
    reset(&c); mode=0; ops.Size=0;
    assert(SofRomDrainAndRelease(&c)==STATUS_DEVICE_CONFIGURATION_ERROR);
    unchanged(&c); assert(calls==1 && releases==1);
    reset(&c); ops.FreeCommonBuffer=NULL;
    assert(SofRomDrainAndRelease(&c)==STATUS_DEVICE_CONFIGURATION_ERROR);
    unchanged(&c); assert(calls==1 && releases==1);
    reset(&c); c.RomOwnedDmaCount=6;
    assert(SofRomDrainAndRelease(&c)==STATUS_DEVICE_CONFIGURATION_ERROR);
    unchanged(&c); assert(!calls);
    reset(&c); c.RetainedDma[SofDmaRecordIndex(&c, 7)].Data.OwnedAdapter=(PDMA_ADAPTER)(uintptr_t)1;
    assert(SofRomDrainAndRelease(&c)==STATUS_DEVICE_CONFIGURATION_ERROR);
    unchanged(&c); assert(calls==1 && releases==1);
    reset(&c); c.RetainedDma[SofDmaRecordIndex(&c, 7)].Data.Mdl=NULL;
    assert(SofRomDrainAndRelease(&c)==STATUS_DEVICE_CONFIGURATION_ERROR);
    unchanged(&c); assert(!calls);
    reset(&c); c.RetainedDma[SofDmaRecordIndex(&c, 7)].Data.PhysicalAddress=c.RetainedDma[0].Data.PhysicalAddress;
    assert(SofRomDrainAndRelease(&c)==STATUS_DEVICE_CONFIGURATION_ERROR);
    unchanged(&c); assert(!calls);
    reset(&c); c.RetainedDma[SofDmaRecordIndex(&c, 7)].Data.Mdl=c.RetainedDma[0].Data.Mdl;
    assert(SofRomDrainAndRelease(&c)==STATUS_DEVICE_CONFIGURATION_ERROR);
    unchanged(&c); assert(!calls);
    reset(&c); c.RetainedDma[SofDmaRecordIndex(&c, 7)].Data.VirtualAddress=c.RetainedDma[0].Data.VirtualAddress;
    assert(SofRomDrainAndRelease(&c)==STATUS_DEVICE_CONFIGURATION_ERROR);
    unchanged(&c); assert(!calls);
    reset(&c); c.RetainedDma[SofDmaRecordIndex(&c, 7)].Data.OwnedMappedBytes=128;
    assert(SofRomDrainAndRelease(&c)==STATUS_DEVICE_CONFIGURATION_ERROR);
    unchanged(&c); assert(!calls);
    reset(&c); c.RomDmaAwaitingDrain|=2;
    assert(SofRomDrainAndRelease(&c)==STATUS_DEVICE_CONFIGURATION_ERROR && !calls);
#ifndef PUJJO_SIMPLIFIED_ROM_BOOT
    reset(&c); c.RetainedDma[1].Bdl.Published=1;
    assert(SofRomDrainAndRelease(&c)==STATUS_DEVICE_CONFIGURATION_ERROR && !calls);
#endif
    reset(&c); c.NumCaptureStreams=30;
    assert(SofRomDrainAndRelease(&c)==STATUS_DEVICE_NOT_READY && !calls);
    reset(&c); c.RomFlushPositionAwaitingDrain=FALSE;
    assert(SofRomDrainAndRelease(&c)==STATUS_DEVICE_NOT_READY && !calls);
    reset(&c); c.open=TRUE;
    assert(SofRomDrainAndRelease(&c)==STATUS_DEVICE_NOT_READY && !calls);
    reset(&c); c.active=1;
    assert(SofRomDrainAndRelease(&c)==STATUS_DEVICE_NOT_READY && !calls);
    reset(&c); c.valid=FALSE;
    assert(SofRomDrainAndRelease(&c)==STATUS_DEVICE_NOT_READY && !calls);
    reset(&c); c.RomFlushCompleted=FALSE;
    assert(SofRomDrainAndRelease(&c)==STATUS_DEVICE_NOT_READY && !calls);
    reset(&c); irql=2;
    assert(SofRomDrainAndRelease(&c)==STATUS_DEVICE_NOT_READY && !calls);
    reset(&c); c.DspNeedsPowerDown=TRUE;
    assert(SofRomDrainAndRelease(&c)==STATUS_DEVICE_NOT_READY && !calls);
    reset(&c); fail_free=4;
    assert(SofRomDrainAndRelease(&c)==STATUS_DEVICE_NOT_READY);
    assert(freed==3 && calls==1 && releases==1 && c.RomDmaAwaitingDrain==(1u<<7));
    assert(c.RetainedDma[SofDmaRecordIndex(&c, 7)].Data.Published && c.RomFlushPositionAwaitingDrain);
    assert(SofRomDrainAndRelease(&c)==STATUS_DEVICE_NOT_READY && calls==1);
    reset(&c); memset(&c.RetainedDma[SofDmaRecordIndex(&c, 7)],0,sizeof(PAIR)); c.RomDmaAwaitingDrain=1; c.RomOwnedDmaCount=3;
    assert(SofRomDrainAndRelease(&c)==STATUS_SUCCESS && freed==3 && releases==1);
    reset(&c); memset(c.RetainedDma,0,sizeof(c.RetainedDma)); c.RomDmaAwaitingDrain=0; c.RomOwnedDmaCount=1;
    assert(SofRomDrainAndRelease(&c)==STATUS_SUCCESS && freed==1 && releases==1);
    reset(&c); c.RomDmaAwaitingDrain=0; c.RomFlushPositionAwaitingDrain=FALSE;
    assert(SofRomDrainAndRelease(&c)==STATUS_DEVICE_CONFIGURATION_ERROR && !calls);
#endif
    puts("ROM drain/release coordinator passed.");
    return 0;
}
"""
# The mock only exists in this generated host translation unit.
for compact in (False, True):
    for mock in (False, True):
        with tempfile.TemporaryDirectory(prefix="pujjo_rom_release_") as tmp:
            path = Path(tmp)
            test = path / "test.c"
            test.write_text(shim + (source[:provider_start] + provider + source[provider_end:] if mock else source) + cases)
            exe = path / ("test.exe" if os.name == "nt" else "test")
            cmd = shlex.split(os.environ.get("CC", "cc")) + [
                "-std=c11", "-Wall", "-Wextra", "-Werror", "-pedantic",
                *shlex.split(os.environ.get("CFLAGS", "")),
                *(["-DTEST_PROVIDER"] if mock else []),
                *(["-DPUJJO_SIMPLIFIED_ROM_BOOT"] if compact else []),
                "-I"+str(driver), str(test), str(driver/"PujjoDmaPlan.c"), "-o", str(exe)]
            subprocess.run(cmd, check=True)
            subprocess.run([str(exe)], check=True)
