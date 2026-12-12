"""Exercise production ICCMAX setup and teardown with host-only MMIO."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile
from dma_publication_fixture import ledger

driver = Path(__file__).resolve().parents[1] / "src/driver"
loader = (driver / "Loader.c").read_text()
boot = loader.split("NTSTATUS\nSofStartFirmwareBoot(",1)[1]
assert boot.index("SofBindBootDmaPair(Ctx, streamIndex") < boot.index("SofAllocateOwnedDmaBuffer(Ctx, fwInfo.PayloadSize")
assert "SofRetainDmaPair(" not in boot
assert boot.index("SofAllocateIccmaxDma(Ctx, iccmax)") < boot.index("SofAllocateRomFlushPosition(Ctx)") < boot.index("SofValidateRomStagedMappings(Ctx") < boot.index("SofAcquireBootProcessing(Ctx)")
assert "SofAllocateOwnedDmaBuffer" not in loader.split("static NTSTATUS SofStartIccmaxDma(",1)[1].split("static NTSTATUS SofStopIccmaxDma(",1)[0]
assert "SofAllocateOwnedDmaBuffer" not in loader.split("static NTSTATUS SofPrepareRomFlushPosition(",1)[1].split("\n}",1)[0]
failure=boot.split("stage_failed:",1)[1].split("boot_failed:",1)[0]
assert "SofStopIccmaxDma" in failure and "SofCloseDmaPublicationGate" in failure
assert "if (positionStaged)" in failure
functions = loader[loader.index("static NTSTATUS SofLoaderDmaAddressesMatch("):
                   loader.index("static NTSTATUS SofQueryBootedFirmwareVersion(")]
owner_type = (driver / "Loader.h").read_text().split("typedef struct _SOF_ICCMAX_DMA",1)[1].split("} SOF_ICCMAX_DMA;",1)[0]
owner_type = "typedef struct _SOF_ICCMAX_DMA" + owner_type + "} SOF_ICCMAX_DMA;\n"
setup_start = loader.index("NTSTATUS\nSofConfigureCodeLoaderDma(")
loader_setup = loader[setup_start:loader.index("\n}", setup_start) + 2]
pre_run_start = loader.index("static BOOLEAN SofCodeLoaderPreRunMatches(")
pre_run = loader[pre_run_start:loader.index("\n}", pre_run_start) + 2]
assert boot.count("SofCodeLoaderPreRunMatches(") == 2
assert boot.index("SofCodeLoaderPreRunMatches(ctlReadback") < boot.index("SofCodeLoaderPreRunMatches(ctlVal") < boot.index("ctlVal |= SOF_HDA_SD_CTL_DMA_START;")
assert loader_setup.index("SofClaimDmaPublication") < loader_setup.index("SofCodeLoaderWriteControl")

shim = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "PujjoDmaPlan.h"
#include "PujjoRomDmaLayout.h"
typedef uint8_t UCHAR, BOOLEAN, *PUCHAR;
typedef uint32_t ULONG, *PULONG;
typedef uint16_t *PUSHORT;
typedef int NTSTATUS;
typedef unsigned long long ULONGLONG;
typedef struct { long long QuadPart; } LARGE_INTEGER;
#define MAXULONG UINT32_MAX
#define VOID void
#define PUJJO_ENABLE_EXPERIMENTAL_DSP_BOOT
#define NT_ASSERT assert
#define RtlZeroMemory(p,n) memset(p,0,n)
#define TRUE 1
#define FALSE 0
#define STATUS_SUCCESS 0
#define STATUS_DEVICE_NOT_READY -1
#define STATUS_DEVICE_BUSY -2
#define STATUS_DEVICE_CONFIGURATION_ERROR -3
#define STATUS_INVALID_BUFFER_SIZE -4
#define STATUS_IO_TIMEOUT -5
#define STATUS_IO_DEVICE_ERROR -6
#define STATUS_NOT_SUPPORTED -7
#define STATUS_INVALID_PARAMETER -8
#define NT_SUCCESS(s) ((s) >= 0)
#define _In_
#define _Inout_
#define _Out_opt_
#define RTL_NUMBER_OF(a) (sizeof(a)/sizeof((a)[0]))
#define SOF_HDA_GCAP 0u
#define SOF_HDA_GCTL 8u
#define SOF_HDA_GCTL_RESET 1u
#define SOF_HDA_GCTL_FLUSH 2u
#define SOF_HDA_GSTS 0x10u
#define SOF_HDA_GSTS_FLUSHED 2u
#define SOF_HDA_DPLBASE 0x70u
#define SOF_HDA_DPUBASE 0x74u
#define SOF_HDA_INTCTL 32u
#define SOF_HDA_PPCTL_GPROCEN (1u<<30)
#define SOF_HDA_PPCTL_PIE (1u<<31)
#define SOF_HDA_INT_GLOBAL_EN (1u<<31)
#define SOF_HDA_INT_CTRL_EN (1u<<30)
#define SOF_HDA_CL_STREAM_FORMAT 0x40u
#define DbgPrintEx(...) ((void)0)
#define HDA_DSP_REG_ADSPCS 4u
#define HDA_DSP_ADSPCS_SPA_MASK(c) ((c)<<16)
#define HDA_DSP_ADSPCS_CPA_MASK(c) ((c)<<24)
#define HDA_DSP_ADSPCS_CRST_MASK(c) (c)
static char last_breadcrumb[256];
static void SofLogBreadcrumb(const char *s) { snprintf(last_breadcrumb, sizeof(last_breadcrumb), "%s", s); }
#define RtlStringCbPrintfA snprintf
#define KeMemoryBarrier() ((void)0)
#define PAGE_SIZE 4096u
#define SOF_HDA_ADSP_LOADER_BASE 0x80u
#define SOF_HDA_ADSP_SD_ENTRY_SIZE 32u
#define SOF_HDA_REG_PP_PPCTL 4u
#define SOF_HDA_ADSP_REG_SD_STS 3u
#define SOF_HDA_ADSP_REG_SD_CBL 8u
#define SOF_HDA_ADSP_REG_SD_LVI 12u
#define SOF_HDA_ADSP_REG_SD_FORMAT 18u
#define SOF_HDA_REG_CL_SPBFIFO_SPBFCCTL 4u
#define SOF_HDA_SPIB_BASE 8u
#define SOF_HDA_SPIB_INTERVAL 8u
#define SOF_HDA_SPIB_SPIB 0u
#define SOF_HDA_ADSP_REG_SD_BDLPL 24u
#define SOF_HDA_ADSP_REG_SD_BDLPU 28u
#define SOF_HDA_SD_CTL_DMA_START 2u
#define SOF_HDA_SD_CTL_DMA_RESET 1u
#define SOF_HDA_SD_CTL_TRAFFIC_PRIORITY 0x040000u
#define SOF_HDA_SD_STS_DMA_ERRORS 0x18u
#define SOF_HDA_CL_DMA_SD_INT_MASK 0x1cu
#define HDA_DSP_ADSPCS_CSTALL_MASK(c) ((c)<<8)
typedef struct { ULONG AddrLow, AddrHigh, Size, Ioc; } SOF_INTEL_DSP_BDL, *PSOF_INTEL_DSP_BDL;
typedef struct {
    void *VirtualAddress, *CommonBuffer, *Mdl, *OwnedAdapter;
    union { struct { ULONG LowPart, HighPart; }; unsigned long long QuadPart; } PhysicalAddress;
    BOOLEAN Published;
    ULONG Size, OwnedMappedBytes;
} SOF_DMA_BUFFER, *PSOF_DMA_BUFFER;
typedef struct { PUCHAR Bar0VirtualAddress; ULONG Bar0Length, NumCaptureStreams,
    NumPlaybackStreams, PpCapOffset, SpbCapOffset, BootPpBitsAdded, BootIntBitsAdded, BootSpibBitsAdded;
    BOOLEAN Removed, DspNeedsPowerDown, BootDmaStopUnconfirmed, IrqMaskNeeded, AudioDmaFaulted;
    BOOLEAN HardwarePrepared, IrqArmed, HdaDma64Bit;
    BOOLEAN RomFlushPositionAwaitingDrain, RomFlushPositionProgrammed, RomFlushAttempted, RomFlushCompleted;
    SOF_DMA_BUFFER RomFlushPosition;
    void *RomOwnedDmaAdapter; ULONG RomOwnedDmaCount;
    volatile int32_t DmaPublicationState, RomDmaAwaitingDrain;
    struct { SOF_DMA_BUFFER Data,Bdl; } RetainedDma[SOF_RETAINED_DMA_RECORDS];
    PUCHAR Bar4VirtualAddress; ULONG Bar4Length;
} CTX, *PSOF_DEVICE_CONTEXT;
static int SofDeviceRemoved(CTX *c) { return c->Removed; }
void SofRetainDmaPair(CTX *, ULONG, PSOF_DMA_BUFFER, PSOF_DMA_BUFFER);
static int pj_ipc4_mmio_span_valid(ULONG length, ULONG offset, ULONG bytes) {
    return offset<=length && bytes<=length-offset;
}
static UCHAR bar[8192];
static SOF_INTEL_DSP_BDL storage[5][PAGE_SIZE/sizeof(SOF_INTEL_DSP_BDL)];
static unsigned allocs, frees, starts, ctl_reads, poison_ctl_read, fail_allocation;
static ULONG replacement_bdl;
static int foreign_after_reset;
static UCHAR status_after_ack, status_after_reset;
static PUCHAR drop;
static ULONG readl(PUCHAR p) { ULONG v; memcpy(&v,p,4); return v; }
#define SofDspRead32(base,off) readl((base)+(off))
static unsigned flush_mode, flush_requests;
static CTX *flush_context;
static void writel(ULONG v, PUCHAR p) {
    if (p == drop) return;
    if (p == bar+SOF_HDA_GCTL && flush_mode == 13 &&
        (*p & SOF_HDA_GCTL_FLUSH) && !(v & SOF_HDA_GCTL_FLUSH)) return;
    memcpy(p,&v,4);
    if (p == bar+SOF_HDA_GCTL && (v & SOF_HDA_GCTL_FLUSH)) {
        ++flush_requests;
        if (flush_mode == 0) { *p &= (UCHAR)~SOF_HDA_GCTL_FLUSH; bar[SOF_HDA_GSTS] |= 2u; }
        if (flush_mode == 2) { *p = 0xff; }
        if (flush_mode == 3) { ULONG foreign=0x12340000; memcpy(bar+SOF_HDA_DPLBASE,&foreign,4); }
        if (flush_mode == 4) { assert(flush_context); flush_context->Removed=TRUE; }
        if (flush_mode == 5 || flush_mode == 13) { bar[SOF_HDA_GSTS] |= 2u; } /* FCNTRL stays set */
        if (flush_mode == 6) { *p &= (UCHAR)~SOF_HDA_GCTL_FLUSH; } /* no FSTS */
    }
}
static unsigned readw(PUCHAR p) { uint16_t v; memcpy(&v,p,2); return v; }
static void writew(uint16_t v, PUCHAR p) {
    if (p == drop) return;
    if (p==bar+SOF_HDA_GSTS) { assert(v==2u); *p &= (UCHAR)~v; } else memcpy(p,&v,2);
}
#ifdef PUJJO_DMIC_ROM_BOOT_CANDIDATE
#define KernelMode 0
static ULONGLONG mock_time;
static ULONGLONG KeQueryInterruptTime(void) { return mock_time; }
static void KeDelayExecutionThread(int mode,int alert,LARGE_INTEGER *delay) {
    assert(!mode && !alert && delay->QuadPart==-10000LL);
    mock_time+=10000;
}
#endif
#define READ_REGISTER_ULONG(p) readl((PUCHAR)(p))
#define READ_REGISTER_USHORT(p) readw((PUCHAR)(p))
#define WRITE_REGISTER_ULONG(p,v) writel(v,(PUCHAR)(p))
#define WRITE_REGISTER_USHORT(p,v) writew(v,(PUCHAR)(p))
static UCHAR READ_REGISTER_UCHAR(PUCHAR p) { return *p; }
static void WRITE_REGISTER_UCHAR(PUCHAR p, UCHAR v) {
    if (p == drop) return;
    if (p == bar+0x83) *p = (*p & (UCHAR)~v) | status_after_ack;
    else if (p == bar+0x163) *p &= (UCHAR)~v;
    else *p=v;
}
static ULONG SofCodeLoaderReadControl(PUCHAR p) {
    ++ctl_reads;
    return ctl_reads==poison_ctl_read ? MAXULONG : readl(p) & 0xffffffu;
}
static void SofCodeLoaderWriteControl(PUCHAR p, ULONG v) {
    if (v & SOF_HDA_SD_CTL_DMA_START) ++starts;
    if (p == drop) return;
    if ((p[0] & SOF_HDA_SD_CTL_DMA_RESET) && v == 0 && replacement_bdl)
        writel(replacement_bdl,p+SOF_HDA_ADSP_REG_SD_BDLPL);
    if (p==bar+0x80 && (p[0]&SOF_HDA_SD_CTL_DMA_RESET) &&
        !(v&SOF_HDA_SD_CTL_DMA_RESET))
        p[3] |= status_after_reset;
    if (p==bar+0x160 && (p[0]&SOF_HDA_SD_CTL_DMA_RESET) &&
        !(v&SOF_HDA_SD_CTL_DMA_RESET) && foreign_after_reset)
        writel(SOF_HDA_PPCTL_GPROCEN | (1u<<7),bar+0x204);
    p[0]=(UCHAR)v;
    p[1]=(UCHAR)(v>>8);
    p[2]=(UCHAR)(v>>16);
}
static void KeStallExecutionProcessor(unsigned us) { assert(us == 10); }
#define WdfDmaDirectionReadFromDevice 1
#define WdfDmaDirectionWriteToDevice 2
static NTSTATUS SofAllocateOwnedDmaBuffer(CTX *c, ULONG n, int direction, SOF_DMA_BUFFER *b) {
    assert(c && b && allocs<5 && n==PAGE_SIZE &&
           (direction==WdfDmaDirectionReadFromDevice || direction==WdfDmaDirectionWriteToDevice));
    if (fail_allocation == allocs+1) return STATUS_DEVICE_NOT_READY;
    b->Mdl=b->VirtualAddress=storage[allocs++]; b->OwnedAdapter=c;
    b->Size=b->OwnedMappedBytes=n; b->PhysicalAddress.LowPart=allocs*PAGE_SIZE;
    if (b==&c->RomFlushPosition) b->PhysicalAddress.HighPart=1;
    return 0;
}
static void SofFreeDmaBuffer(CTX *c, SOF_DMA_BUFFER *b) {
    assert(c);
    if (b->VirtualAddress) {
        assert(!b->Published && !(bar[0x80]&2) && !readl(bar+0x98) && !readl(bar+0x9c));
        ++frees; memset(b,0,sizeof(*b));
    }
}
"""
cases = r"""
/* The old end-to-end cases still test both phases, now explicitly staged. */
static NTSTATUS StageAndStartIccmax(CTX *c, SOF_ICCMAX_DMA *d)
{
    UCHAR before[sizeof(bar)];
    memcpy(before,bar,sizeof(bar));
    NTSTATUS status=SofAllocateIccmaxDma(c,d);
    assert(!memcmp(before,bar,sizeof(bar))); /* allocation never mutates MMIO */
    assert(!d->Published && !SofDmaPublishedSlots(c));
    return status==STATUS_SUCCESS ? SofStartIccmaxDma(c,d) : status;
}
#ifdef PUJJO_DMIC_ROM_BOOT_CANDIDATE
static void TestHdaFlush(void) {
    CTX c={0};
    /* Last allocation failure must leave DPBASE untouched and permit
       reclaim of the already-staged ICCMAX pair without MMIO. */
    memset(bar,0,sizeof(bar));
    c.HardwarePrepared=TRUE; c.Bar0VirtualAddress=bar;
    c.Bar0Length=sizeof(bar); c.NumCaptureStreams=7; c.NumPlaybackStreams=9;
    assert(SofOpenDmaPublicationGate(&c));
    SOF_ICCMAX_DMA early={0};
    allocs=frees=starts=0; fail_allocation=3;
    assert(SofAllocateIccmaxDma(&c,&early)==STATUS_SUCCESS);
    assert(SofAllocateRomFlushPosition(&c)==STATUS_DEVICE_NOT_READY);
    assert(!c.RomFlushPosition.VirtualAddress && !early.Published && !starts);
    assert(SofStopIccmaxDma(&c,&early)==STATUS_SUCCESS && frees==2);
    assert(!readl(bar+SOF_HDA_DPLBASE) && !readl(bar+SOF_HDA_DPUBASE));
    fail_allocation=0;
    /* All five distinct original MDL owners, with no writes, and aliases
       or invalid address spans rejected while all mappings are unpublished. */
    allocs=frees=0;
    assert(SofAllocateIccmaxDma(&c,&early)==STATUS_SUCCESS);
    assert(SofAllocateRomFlushPosition(&c)==STATUS_SUCCESS);
    c.HdaDma64Bit=TRUE;
    SOF_DMA_BUFFER fw={0}, bdl={0};
    assert(SofAllocateOwnedDmaBuffer(&c,PAGE_SIZE,2,&fw)==0);
    assert(SofAllocateOwnedDmaBuffer(&c,PAGE_SIZE,2,&bdl)==0);
    c.RomOwnedDmaAdapter=&c; c.RomOwnedDmaCount=5;
    assert(SofValidateRomStagedMappings(&c,&fw,&bdl,&early)==STATUS_SUCCESS);
    c.RomOwnedDmaCount=4;
    assert(SofValidateRomStagedMappings(&c,&fw,&bdl,&early)==STATUS_DEVICE_CONFIGURATION_ERROR);
    c.RomOwnedDmaCount=5; bdl.OwnedAdapter=&early;
    assert(SofValidateRomStagedMappings(&c,&fw,&bdl,&early)==STATUS_DEVICE_CONFIGURATION_ERROR);
    bdl.OwnedAdapter=&c;
    ULONGLONG original=bdl.PhysicalAddress.QuadPart;
    bdl.PhysicalAddress.QuadPart=fw.PhysicalAddress.QuadPart;
    assert(SofValidateRomStagedMappings(&c,&fw,&bdl,&early)==STATUS_DEVICE_CONFIGURATION_ERROR);
    bdl.PhysicalAddress.QuadPart=original;
    void *mdl=bdl.Mdl; bdl.Mdl=fw.Mdl;
    assert(SofValidateRomStagedMappings(&c,&fw,&bdl,&early)==STATUS_DEVICE_CONFIGURATION_ERROR);
    bdl.Mdl=mdl;
    bdl.OwnedMappedBytes=17;
    assert(SofValidateRomStagedMappings(&c,&fw,&bdl,&early)==STATUS_DEVICE_CONFIGURATION_ERROR);
    bdl.OwnedMappedBytes=PAGE_SIZE;
    assert(SofValidateRomStagedMappings(&c,&fw,&bdl,&early)==STATUS_SUCCESS);
    assert(SofStopIccmaxDma(&c,&early)==0);
    SofFreeDmaBuffer(&c,&fw); SofFreeDmaBuffer(&c,&bdl);
    SofFreeDmaBuffer(&c,&c.RomFlushPosition);
    assert(allocs==5 && frees==5 && !starts);
    c.RomFlushPosition.Mdl=storage[4]; /* occupied record is not ours */
    assert(SofAllocateRomFlushPosition(&c)==STATUS_DEVICE_NOT_READY);
    assert(c.RomFlushPosition.Mdl==storage[4] && allocs==5 && frees==5);

    for (unsigned mode=0; mode<14; ++mode) {
        memset(&c,0,sizeof(c)); memset(bar,0,sizeof(bar));
        c.HardwarePrepared=TRUE; c.Bar0VirtualAddress=bar;
        c.Bar0Length=sizeof(bar); c.Bar4VirtualAddress=bar+4096; c.Bar4Length=4096;
        c.NumCaptureStreams=7; c.NumPlaybackStreams=9; c.PpCapOffset=0x400;
        writel(1,bar+SOF_HDA_GCTL); writew(0x9701,bar+SOF_HDA_GCAP);
        writel(0x00000f0f,bar+4096+HDA_DSP_REG_ADSPCS);
        flush_requests=allocs=frees=ctl_reads=poison_ctl_read=fail_allocation=0;
        flush_mode=mode; flush_context=&c; mock_time=0; drop=NULL;
        assert(SofOpenDmaPublicationGate(&c));
        assert(SofAllocateRomFlushPosition(&c)==STATUS_SUCCESS);
        assert(!c.RomFlushPosition.Published && !c.RomFlushPositionAwaitingDrain);
        assert(!readl(bar+SOF_HDA_DPLBASE) && !readl(bar+SOF_HDA_DPUBASE));
        if (mode==7) { bar[SOF_HDA_GSTS]=2; }
        if (mode==8) { drop=bar+SOF_HDA_DPLBASE; }
        if (mode==7 || mode==8) {
            assert(SofPrepareRomFlushPosition(&c)!=STATUS_SUCCESS);
            assert(c.RomFlushPositionAwaitingDrain==(mode==8));
            assert(c.RomFlushPosition.Published==(mode==8));
            assert(!flush_requests);
            continue;
        }
        assert(SofPrepareRomFlushPosition(&c)==STATUS_SUCCESS);
        assert(c.RomFlushPosition.Published && c.RomFlushPositionAwaitingDrain);
        assert(readl(bar+SOF_HDA_DPLBASE)==PAGE_SIZE && readl(bar+SOF_HDA_DPUBASE)==1);
        c.RomDmaAwaitingDrain=0x81;
        SofCloseDmaPublicationGate(&c);
        if (mode==9) { bar[0x80]=2; }
        if (mode==10) { writel(0x12340000,bar+SOF_HDA_DPLBASE); }
        if (mode==11) { SofInvalidateDmaPublicationGate(&c); }
        if (mode==12) { flush_mode=0; drop=bar+SOF_HDA_GSTS; }
        NTSTATUS result=SofRomFlushHdaPipelines(&c);
        int completed = mode==0 || mode==5;
        assert((result==STATUS_SUCCESS)==completed);
        assert(c.RomFlushCompleted==completed);
        assert(c.RomFlushPositionAwaitingDrain && c.RomFlushPosition.Published &&
            c.RomDmaAwaitingDrain==0x81 && !frees);
        if (completed) {
            assert(readl(bar+SOF_HDA_GCTL)==SOF_HDA_GCTL_RESET);
            assert(readl(bar+SOF_HDA_DPLBASE)==0 && readl(bar+SOF_HDA_DPUBASE)==0);
            assert(SofVerifyBootControllerIdle(&c)==STATUS_SUCCESS);
            assert(SofRomFlushHdaPipelines(&c)==STATUS_SUCCESS && flush_requests==1);
        } else if (mode>=9 && mode<=11) {
            assert(!flush_requests && c.RomFlushAttempted);
            assert(SofRomFlushHdaPipelines(&c)!=STATUS_SUCCESS && !flush_requests);
        } else {
            assert(flush_requests==1);
            if (mode==13) {
                assert(bar[SOF_HDA_GSTS] & SOF_HDA_GSTS_FLUSHED);
                assert(readl(bar+SOF_HDA_DPLBASE)==PAGE_SIZE);
            }
            assert(SofRomFlushHdaPipelines(&c)!=STATUS_SUCCESS && flush_requests==1);
        }
    }
    memset(bar,0,sizeof(bar)); flush_mode=0; drop=NULL; flush_context=NULL;
    allocs=frees=ctl_reads=poison_ctl_read=fail_allocation=starts=0;
}
#endif

int main(void) {
#ifdef PUJJO_DMIC_ROM_BOOT_CANDIDATE
    TestHdaFlush();
#endif
    struct { int offset, start_status, stop_status; } cases[] = {
        {-1,0,0}, {0x88,-1,0}, {0x8c,-1,0}, /* dropped CBL or LVI */
        {0x204,0,-1}, {0x1048,0,-1}, /* lost restoration */
        {0x83,0,-6}, /* late descriptor error */
        {0x80,0,-5}, {0x98,0,-1} /* stuck RUN or attached BDL */
    };
    UCHAR dsp[8]={0};
    CTX c={.Bar0VirtualAddress=bar,.Bar0Length=sizeof(bar),.Bar4VirtualAddress=dsp,
           .Bar4Length=sizeof(dsp),.NumCaptureStreams=1,
           .NumPlaybackStreams=1,.PpCapOffset=0x200,.HardwarePrepared=1};
    assert(SofOpenDmaPublicationGate(&c));
#ifdef PUJJO_DMIC_ROM_BOOT_CANDIDATE
    /* Neither an occupied pair nor a drain-only slot can be bound again. */
    {
        CTX blocked=c;
        PSOF_DMA_BUFFER data=NULL, bdl=NULL;
        blocked.RetainedDma[0].Data.VirtualAddress=storage[0];
        assert(SofBindBootDmaPair(&blocked,0,&data,&bdl)==STATUS_DEVICE_BUSY && !data && !bdl);
        blocked.RetainedDma[0].Data.VirtualAddress=NULL;
        blocked.RetainedDma[0].Bdl.Mdl=storage[1];
        assert(SofBindBootDmaPair(&blocked,0,&data,&bdl)==STATUS_DEVICE_BUSY && !data && !bdl);
        blocked.RetainedDma[0].Bdl.Mdl=NULL;
        blocked.RomDmaAwaitingDrain=1;
        assert(SofBindBootDmaPair(&blocked,0,&data,&bdl)==STATUS_DEVICE_BUSY);
        assert(SofBindBootDmaPair(&blocked,30,&data,&bdl)==STATUS_DEVICE_NOT_READY);
    }
    /* A failed second unpublished allocation can be released exactly once. */
    {
        CTX session=c;
        SOF_ICCMAX_DMA d={0};
        memset(bar,0,sizeof(bar)); allocs=frees=starts=0; drop=NULL; fail_allocation=2;
        assert(StageAndStartIccmax(&session,&d)==STATUS_DEVICE_NOT_READY);
        assert(allocs==1 && !starts && !session.RomDmaAwaitingDrain);
        assert(d.Data == &session.RetainedDma[0].Data && d.Data->VirtualAddress);
        assert(SofStopIccmaxDma(&session,&d)==0 && frees==1 && !d.Data && !d.Bdl);
        assert(SofStopIccmaxDma(&session,&d)==0 && frees==1);
        fail_allocation=0;
    }
    for (unsigned failure=0; failure<3; ++failure) {
        CTX session=c;
        SOF_ICCMAX_DMA d={0};
        memset(bar,0,sizeof(bar)); allocs=frees=starts=0; drop=NULL;
        assert(StageAndStartIccmax(&session,&d)==0);
        assert(session.RomDmaAwaitingDrain==1);
        assert(d.Data == &session.RetainedDma[0].Data &&
               d.Bdl == &session.RetainedDma[0].Bdl);
        if (failure) drop=bar+0x80;
        if (!failure) {
            assert(SofStopIccmaxDma(&session,&d)==0);
        } else {
            assert(SofStopIccmaxDma(&session,&d)==STATUS_IO_TIMEOUT);
            drop=NULL;
            if (failure==2) SofInvalidateDmaPublicationGate(&session);
        }
#ifdef PUJJO_SIMPLIFIED_ROM_BOOT
        /* The generic descriptor retry cannot take over ICCMAX, which
           still needs the original PPCTL/LTRP restore snapshots. */
        SofRetryRetainedDma(&session);
        assert(SofDmaPublishedSlots(&session)==(failure!=0));
        if (failure==1) assert(SofStopIccmaxDma(&session,&d)==STATUS_SUCCESS);
#else
        SofRetryRetainedDma(&session);
#endif
        assert(SofDmaPublishedSlots(&session)==(failure==2));
        assert(d.Data == &session.RetainedDma[0].Data &&
               d.Bdl == &session.RetainedDma[0].Bdl && !frees);
        assert(d.Data->Published && d.Bdl->Published);
        assert(session.RetainedDma[0].Data.VirtualAddress==storage[0]);
        assert(session.RetainedDma[0].Bdl.VirtualAddress==storage[1]);
        assert(!SofClaimDmaPublication(&session,0));
        assert(session.RomDmaAwaitingDrain==1);
        unsigned reads=ctl_reads;
        SofRetryRetainedDma(&session);
        assert(!frees && ctl_reads==reads);
    }
    /* SD7 setup never touches a register with stack-owned records. The
       retained pair survives a partial start even before a BDL write. */
    for (unsigned failure=0; failure<4; ++failure) {
        CTX session=c;
        session.NumCaptureStreams=7; session.NumPlaybackStreams=9;
        PSOF_DMA_BUFFER data, bdl;
        ULONG slot=99;
        memset(bar,0,sizeof(bar)); allocs=frees=starts=0; drop=NULL;
        writel(1,bar+SOF_HDA_GCTL); writel(SOF_HDA_PPCTL_GPROCEN,bar+0x204);
        assert(SofBindBootDmaPair(&session,7,&data,&bdl)==0);
        *data=(SOF_DMA_BUFFER){.VirtualAddress=storage[0],.Mdl=storage[0],
            .OwnedAdapter=&session,.PhysicalAddress.QuadPart=0x1234000,.Size=PAGE_SIZE};
        *bdl=(SOF_DMA_BUFFER){.VirtualAddress=storage[1],.Mdl=storage[1],
            .OwnedAdapter=&session,.PhysicalAddress.QuadPart=0x1235000,.Size=PAGE_SIZE};
        SOF_DMA_BUFFER stack=*data;
        assert(SofConfigureCodeLoaderDma(&session,&stack,bdl,1,&slot,NULL)==STATUS_INVALID_PARAMETER);
        assert(!SofDmaPublishedSlots(&session));
        if (failure==1) drop=bar+0x160; /* SRST ignores write */
        if (failure==2) drop=bar+0x178; /* BDL lower ignores write */
        foreign_after_reset=(failure==3);
        NTSTATUS status=SofConfigureCodeLoaderDma(&session,data,bdl,1,&slot,NULL);
        foreign_after_reset=0;
        assert(slot==7 && data->Published && bdl->Published);
        assert(SofDmaPublishedSlots(&session)==(1u<<7) && session.RomDmaAwaitingDrain==(1u<<7));
        if (failure==1) assert(status==STATUS_IO_TIMEOUT && !readl(bar+0x178));
        if (failure==2) assert(!readl(bar+0x178));
        if (!failure) {
            assert(status==STATUS_SUCCESS && readl(bar+0x178)==0x1235000);
            assert(SofCodeLoaderPreRunMatches(readl(bar+0x160),1u<<20,readl(bar+SOF_HDA_INTCTL),7));
        }
        if (failure==3) assert(status==STATUS_DEVICE_BUSY && !readl(bar+0x178) &&
                               readl(bar+0x204)==(SOF_HDA_PPCTL_GPROCEN | (1u<<7)) &&
                               !session.BootPpBitsAdded && !session.BootSpibBitsAdded &&
                               session.BootDmaStopUnconfirmed &&
                               !SofDmaDetachLeaseOwned(&session,7));
        drop=NULL;
        SofInvalidateDmaPublicationGate(&session);
        unsigned reads=ctl_reads;
        SofRetryRetainedDma(&session);
        assert(!frees && ctl_reads==reads && data->VirtualAddress && bdl->VirtualAddress);
    }
    return 0;
#endif
    assert(SofAcquireBootProcessing(&c)==STATUS_DEVICE_NOT_READY); /* controller held in reset */
    writel(1,bar+SOF_HDA_GCTL);
    writew(0x1101,bar+SOF_HDA_GCAP);
    bar[0x80]=2;
    const char *stage;
    ULONG index;
    assert(SofAuditColdBootOwnership(&c,&stage,&index)==STATUS_DEVICE_BUSY);
    assert(!strcmp(stage,"stream descriptor") && index==0);
    assert(SofAcquireBootProcessing(&c)==STATUS_DEVICE_BUSY && !c.BootPpBitsAdded);
    bar[0x80]=0; writel(0x1000,bar+0xb8);
    assert(SofAcquireBootProcessing(&c)==STATUS_DEVICE_BUSY && !c.BootPpBitsAdded);
    writel(0,bar+0xb8); writel(0x01010000,dsp+4);
    assert(SofAcquireBootProcessing(&c)==STATUS_DEVICE_BUSY && !c.BootPpBitsAdded);
    writel(0x01010001,dsp+4); /* Reset asserted on a pre-powered primary core. */
    assert(SofAcquireBootProcessing(&c)==STATUS_DEVICE_BUSY && !c.BootPpBitsAdded);
    assert(readl(bar+0x204)==0);
    writel(0,dsp+4);
    /* Each engine/foreign address and an extra bidirectional stream
       must prevent any global PP write. */
    unsigned offsets[]={0x40,0x44,0x50,0x54,0x70,0x74};
    for(unsigned i=0;i<sizeof(offsets)/sizeof(offsets[0]);++i) {
        writel(0x1000,bar+offsets[i]);
        assert(SofAcquireBootProcessing(&c)==STATUS_DEVICE_BUSY && !readl(bar+0x204));
        writel(0,bar+offsets[i]);
        writel(MAXULONG,bar+offsets[i]);
        assert(SofAcquireBootProcessing(&c)==STATUS_DEVICE_NOT_READY && !readl(bar+0x204));
        writel(0,bar+offsets[i]);
    }
    bar[0x4c]=2; assert(SofAcquireBootProcessing(&c)==STATUS_DEVICE_BUSY); bar[0x4c]=0;
    bar[0x5c]=2; assert(SofAcquireBootProcessing(&c)==STATUS_DEVICE_BUSY); bar[0x5c]=0;
    writew(0x1109,bar+SOF_HDA_GCAP); bar[0xc0]=2;
    assert(SofAcquireBootProcessing(&c)==STATUS_DEVICE_BUSY && !readl(bar+0x204));
    bar[0xc0]=0; writew(0x1101,bar+SOF_HDA_GCAP);
    writel(0x02000000,dsp+4);
    assert(SofAcquireBootProcessing(&c)==STATUS_DEVICE_BUSY && !readl(bar+0x204));
    writel(0,dsp+4);
    writel(8,bar+0x204);
    assert(SofAcquireBootProcessing(&c)==STATUS_DEVICE_BUSY && !c.BootPpBitsAdded);
    writel(0,bar+0x204);
    assert(SofAuditColdBootOwnership(&c,&stage,&index)==STATUS_DEVICE_BUSY);
    assert(!strcmp(stage,"DSP core power"));
    writel(0x00000f0f,dsp+4);
    /* Pujjo rev3 v15 read-only snapshot, including both TP-set descriptors. */
    CTX physical = c;
    physical.NumCaptureStreams=7; physical.NumPlaybackStreams=9;
    physical.PpCapOffset=0x800; physical.SpbCapOffset=0x700;
    writew(0x9701,bar+SOF_HDA_GCAP);
    writel(0x40000000u,bar+0x804);
    writel(0x040000u,bar+0x80);
    writel(0x040000u,bar+0x160);
    UCHAR before[sizeof(bar)]; memcpy(before,bar,sizeof(bar));
    assert(SofAuditColdBootOwnership(&physical,&stage,&index)==STATUS_SUCCESS);
    assert(!strcmp(stage,"complete") && index==MAXULONG);
    assert(strstr(last_breadcrumb,"Boot SD7 CTL=0x040000 (masked=0x000000) STS=0x00 (W1C=0x00) CBL=0x00000000 LVI=0x0000 FMT=0x0000 BDLPL=0x00000000 BDLPU=0x00000000"));
    assert(!memcmp(before,bar,sizeof(bar)) && readl(dsp+4)==0x00000f0f);
    CTX loaderCtx = physical;
    SOF_DMA_BUFFER fw = {.VirtualAddress=storage[0], .Mdl=storage[0],
        .OwnedAdapter=&loaderCtx, .PhysicalAddress.QuadPart=0x1234000, .Size=PAGE_SIZE};
    SOF_DMA_BUFFER list = {.VirtualAddress=storage[1], .Mdl=storage[1],
        .OwnedAdapter=&loaderCtx, .PhysicalAddress.QuadPart=0x1235000, .Size=PAGE_SIZE};
    ULONG loaderSlot, expectedControl;
    assert(SofConfigureCodeLoaderDma(&loaderCtx,&fw,&list,1,&loaderSlot,&expectedControl)==STATUS_SUCCESS);
    assert(loaderSlot==7 && SofDmaPublishedSlots(&loaderCtx)==(1u<<7));
    assert(readl(bar+0x160)==(1u<<20 | SOF_HDA_SD_CTL_TRAFFIC_PRIORITY));
    /* Exercise the very same pre-RUN predicate on the configured TP-set
       SD7, not just the cold idle and setup routines. */
    ULONG route=readl(bar+SOF_HDA_INTCTL);
    assert(expectedControl==(1u<<20 | SOF_HDA_SD_CTL_TRAFFIC_PRIORITY));
    assert(route==(SOF_HDA_INT_GLOBAL_EN|SOF_HDA_INT_CTRL_EN));
    assert(SofCodeLoaderPreRunMatches(readl(bar+0x160),expectedControl,route,7));
    assert(!SofCodeLoaderPreRunMatches(expectedControl^SOF_HDA_SD_CTL_TRAFFIC_PRIORITY,expectedControl,route,7));
    assert(!SofCodeLoaderPreRunMatches(expectedControl|2u,expectedControl,route,7));
    assert(!SofCodeLoaderPreRunMatches(expectedControl|1u,expectedControl,route,7));
    assert(!SofCodeLoaderPreRunMatches(expectedControl^(1u<<20),expectedControl,route,7));
    assert(!SofCodeLoaderPreRunMatches(expectedControl,expectedControl,route|(1u<<7),7));
    assert(!SofCodeLoaderPreRunMatches(expectedControl,expectedControl,route&~SOF_HDA_INT_GLOBAL_EN,7));
    assert(!SofCodeLoaderPreRunMatches(expectedControl,expectedControl,route&~SOF_HDA_INT_CTRL_EN,7));
    assert(!SofCodeLoaderPreRunMatches(MAXULONG,expectedControl,route,7));
    assert(!SofCodeLoaderPreRunMatches(expectedControl,expectedControl,MAXULONG,7));
    assert(!SofCodeLoaderPreRunMatches(expectedControl,expectedControl,route,32));
    assert(SofCodeLoaderPreRunMatches(1u<<20,1u<<20,route,7));
    assert(readl(bar+0x178)==list.PhysicalAddress.LowPart);
    assert(storage[1][0].AddrLow==fw.PhysicalAddress.LowPart);
    assert(storage[1][1].AddrLow==fw.PhysicalAddress.LowPart+PAGE_SIZE/2u);
    /* Reset the mock registers before exercising the independent SD0 path. */
    memcpy(bar,before,sizeof(bar));
    SOF_ICCMAX_DMA tpDma={0};
    assert(StageAndStartIccmax(&physical,&tpDma)==STATUS_SUCCESS);
    assert(allocs==2 && tpDma.Published && SofDmaPublishedSlots(&physical)==1);
    assert(readl(bar+0x80)==(SOF_HDA_SD_CTL_TRAFFIC_PRIORITY|SOF_HDA_SD_CTL_DMA_START));
    assert(SofStopIccmaxDma(&physical,&tpDma)==STATUS_SUCCESS);
    assert(frees==2 && !tpDma.Published && !SofDmaPublishedSlots(&physical));
    assert(readl(bar+0x80)==SOF_HDA_SD_CTL_TRAFFIC_PRIORITY);
    /* The fixture does not emulate SRST clearing LVI or CBL. */
    memcpy(bar,before,sizeof(bar));
    /* TP cannot hide an owned BDL, reset or running descriptor. */
    writel(0x1000,bar+0x98);
    assert(SofAuditColdBootOwnership(&physical,&stage,&index)==STATUS_DEVICE_BUSY);
    writel(0,bar+0x98);
    writel(1,bar+0x9c);
    assert(SofAuditColdBootOwnership(&physical,&stage,&index)==STATUS_DEVICE_BUSY);
    writel(0,bar+0x9c);
    bar[0x80]=1;
    assert(SofAuditColdBootOwnership(&physical,&stage,&index)==STATUS_DEVICE_BUSY);
    bar[0x80]=2;
    assert(SofAuditColdBootOwnership(&physical,&stage,&index)==STATUS_DEVICE_BUSY);
    bar[0x80]=0;
    writel(0,bar+0x160);
    writel(0,bar+0x804);
    writew(0x1101,bar+SOF_HDA_GCAP);
    c.SpbCapOffset=0x300;
    writel(128,bar+0x310);
    assert(SofAuditColdBootOwnership(&c,&stage,&index)==STATUS_DEVICE_BUSY);
    assert(!strcmp(stage,"code-loader SPIB") && index==1 && readl(bar+0x310)==128);
    writel(0,bar+0x310);
    writew(0x40,bar+0xa0+SOF_HDA_ADSP_REG_SD_FORMAT);
    assert(SofAuditColdBootOwnership(&c,&stage,&index)==STATUS_DEVICE_BUSY);
    assert(!strcmp(stage,"boot descriptor configuration") && index==1);
    writew(0,bar+0xa0+SOF_HDA_ADSP_REG_SD_FORMAT);
    const struct { unsigned offset, value; const char *description; } configuration[] = {
        {0x82,0x14,"CTL=0x140000 (masked=0x100000)"},
        {0x82,0x05,"CTL=0x050000 (masked=0x010000)"},
        {0x80,0x04,"CTL=0x040004 (masked=0x000004)"},
        {0x83,0x10,"STS=0x10 (W1C=0x10)"},
        {0x88,0x80,"CBL=0x00000080"},
        {0x8c,0x01,"LVI=0x0001"},
        {0x92,0x40,"FMT=0x0040"},
    };
    for (unsigned i=0;i<sizeof(configuration)/sizeof(configuration[0]);++i) {
        unsigned offset=configuration[i].offset;
        bar[0x82]=0x04;
        bar[offset]=(UCHAR)configuration[i].value;
        assert(SofAuditColdBootOwnership(&c,&stage,&index)==STATUS_DEVICE_BUSY);
        assert(!strcmp(stage,"boot descriptor configuration") && index==0);
        assert(strstr(last_breadcrumb,"Boot SD0 ") && strstr(last_breadcrumb,configuration[i].description));
        assert(bar[offset]==configuration[i].value);
        bar[offset]=0;
    }
    bar[0x82]=0;
    bar[0x83]=0xff;
    assert(SofAuditColdBootOwnership(&c,&stage,&index)==STATUS_DEVICE_NOT_READY);
    assert(strstr(last_breadcrumb,"STS=0xff"));
    bar[0x82]=0x08; bar[0x83]=0x20; /* DIR and read-only FIFO Ready */
    assert(SofAuditColdBootOwnership(&c,&stage,&index)==STATUS_SUCCESS);
    assert(!strcmp(stage,"complete") && index==MAXULONG);
    bar[0x82]=0; bar[0x83]=0;
    writel(SOF_HDA_PPCTL_GPROCEN|8u,bar+0x204);
    assert(SofAuditColdBootOwnership(&c,&stage,&index)==STATUS_DEVICE_BUSY);
    assert(!strcmp(stage,"processing routes") && readl(bar+0x204)==(SOF_HDA_PPCTL_GPROCEN|8u));
    writel(0,bar+0x204);
    assert(SofAcquireBootProcessing(&c)==0 && c.BootPpBitsAdded==SOF_HDA_PPCTL_GPROCEN);
    assert(readl(bar+0x204)==SOF_HDA_PPCTL_GPROCEN);
    c.BootIntBitsAdded=1u<<31; writel(c.BootIntBitsAdded|2,bar+SOF_HDA_INTCTL);
    c.BootDmaStopUnconfirmed=1;
    assert(SofRestoreBootController(&c)==STATUS_DEVICE_NOT_READY && c.BootIntBitsAdded);
    c.BootDmaStopUnconfirmed=0; drop=bar+0x204;
    assert(SofRestoreBootController(&c)==STATUS_DEVICE_NOT_READY && c.BootPpBitsAdded);
    assert(!c.BootIntBitsAdded && readl(bar+SOF_HDA_INTCTL)==2);
    drop=NULL;
    assert(SofRestoreBootController(&c)==0 && readl(bar+0x204)==0);
    writel(SOF_HDA_PPCTL_GPROCEN,bar+0x204);
    assert(SofAcquireBootProcessing(&c)==0 && !c.BootPpBitsAdded);
    assert(SofRestoreBootController(&c)==0 && readl(bar+0x204)==SOF_HDA_PPCTL_GPROCEN);
    c.BootSpibBitsAdded=1u<<7;
    assert(SofRestoreBootController(&c)==STATUS_DEVICE_NOT_READY &&
           c.BootSpibBitsAdded==(1u<<7));
    assert(SofAcquireBootProcessing(&c)==STATUS_DEVICE_NOT_READY);
    c.BootSpibBitsAdded=0;
    for (unsigned i=0;i<sizeof(cases)/sizeof(cases[0]);++i) {
        SOF_ICCMAX_DMA d={0};
        memset(bar,0,sizeof(bar)); drop=NULL; allocs=frees=starts=0;
        bar[0x1048]=0x43; writel(0x40000000u,bar+0x204);
        int offset=cases[i].offset;
        if (cases[i].start_status) drop=bar+offset;
        assert(StageAndStartIccmax(&c,&d)==cases[i].start_status);
        assert(starts==(unsigned)!cases[i].start_status);
        drop=offset<0 ? NULL : bar+offset;
        if (offset==0x83) bar[offset]=0x10;
        assert(SofStopIccmaxDma(&c,&d)==cases[i].stop_status);
        if (offset==0x80 || offset==0x98) {
            assert(d.Published && frees==0);
            drop=NULL; assert(SofStopIccmaxDma(&c,&d)==0);
        }
        assert(!d.Published && frees==2 && !SofDmaPublishedSlots(&c));
        if(offset==0x204 || offset==0x1048) {
            assert(d.RestorePending);
            drop=NULL; assert(SofStopIccmaxDma(&c,&d)==0 && !d.RestorePending && frees==2);
        }
        if (offset!=0x204) assert(readl(bar+0x204)==0x40000000u);
        if (offset!=0x1048) assert(bar[0x1048]==0x43);
    }
    /* Lost access on the final control read, even after BDL zero,
       must retain buffers; zero BDL alone is not a stop proof. */
    {
        SOF_ICCMAX_DMA d={0};
        memset(bar,0,sizeof(bar)); drop=NULL; allocs=frees=starts=0;
        assert(StageAndStartIccmax(&c,&d)==0);
        ctl_reads=0; poison_ctl_read=5;
        assert(SofStopIccmaxDma(&c,&d)==STATUS_DEVICE_NOT_READY);
        assert(d.Published && frees==0);
        poison_ctl_read=0;
        assert(SofStopIccmaxDma(&c,&d)==0 && frees==2);
    }
    /* A replacement during reset is never cleared, and an unreadable
       final status retains the pair even after zero BDL readback. */
    {
        SOF_ICCMAX_DMA d={0};
        memset(bar,0,sizeof(bar)); drop=NULL; allocs=frees=starts=0;
        assert(StageAndStartIccmax(&c,&d)==0);
        replacement_bdl=0xa000;
        assert(SofStopIccmaxDma(&c,&d)==STATUS_DEVICE_NOT_READY);
        assert(d.Published && !frees && readl(bar+0x98)==replacement_bdl);
        replacement_bdl=0; writel(8192,bar+0x98);
        status_after_ack=0xff;
        assert(SofStopIccmaxDma(&c,&d)==STATUS_DEVICE_NOT_READY);
        assert(d.Published && !frees && readl(bar+0x98)==0);
        bar[0x83]=0; status_after_ack=0; status_after_reset=0x10;
        assert(SofStopIccmaxDma(&c,&d)==STATUS_IO_DEVICE_ERROR);
        assert(!d.Published && frees==2 && !bar[0x83]);
        status_after_reset=0;
    }
    {
        SOF_ICCMAX_DMA d={0};
        memset(bar,0,sizeof(bar)); drop=NULL; allocs=frees=starts=0;
        assert(StageAndStartIccmax(&c,&d)==0);
        bar[0x83]=0xff;
        assert(SofStopIccmaxDma(&c,&d)==STATUS_DEVICE_NOT_READY);
        assert(d.Published && frees==0);
        bar[0x83]=0;
        assert(SofStopIccmaxDma(&c,&d)==0 && frees==2);
    }
    /* A foreign BDL cannot be reset by this owner's teardown. */
    {
        SOF_ICCMAX_DMA d={0};
        memset(bar,0,sizeof(bar)); drop=NULL; allocs=frees=starts=0;
        assert(StageAndStartIccmax(&c,&d)==0);
        writel(0xa000,bar+0x98);
        assert(SofStopIccmaxDma(&c,&d)==STATUS_DEVICE_NOT_READY);
        assert(d.Published && d.Data->Published && d.Bdl->Published && !frees);
        assert(bar[0x80]==2 && readl(bar+0x98)==0xa000);
        writel(8192,bar+0x98);
        /* With RUN already clear, an ignored RESET assertion still blocks free. */
        bar[0x80]=0; drop=bar+0x80;
        assert(SofStopIccmaxDma(&c,&d)==STATUS_IO_TIMEOUT && !frees);
        assert(d.Published && d.Data->Published && d.Bdl->Published);
        drop=NULL;
        assert(SofStopIccmaxDma(&c,&d)==0 && frees==2);
    }
    for (unsigned i=0;i<2;++i) {
        SOF_ICCMAX_DMA d={0};
        memset(bar,0,sizeof(bar)); allocs=frees=starts=0; bar[0x83]=i ? 0xff : 0x10;
        assert(StageAndStartIccmax(&c,&d)==(i ? STATUS_DEVICE_NOT_READY : STATUS_IO_DEVICE_ERROR));
        assert(allocs==2 && !starts && !d.Published);
        assert(SofStopIccmaxDma(&c,&d)==0 && frees==2);
    }
    {
        SOF_ICCMAX_DMA d={0};
        memset(bar,0,sizeof(bar)); drop=NULL; allocs=frees=starts=0;
        assert(StageAndStartIccmax(&c,&d)==0);
        drop=bar+0x80;
        assert(SofStopIccmaxDma(&c,&d)==STATUS_IO_TIMEOUT && !frees);
        assert(d.Data == &c.RetainedDma[0].Data && d.Bdl == &c.RetainedDma[0].Bdl);
        assert(d.Data->Mdl && d.Bdl->Mdl);
        SofRetryRetainedDma(&c); assert(!frees);
        drop=NULL; c.Removed=1;
        unsigned previous=ctl_reads;
        SofRetryRetainedDma(&c); assert(!frees && ctl_reads==previous);
        c.Removed=0;
        writel(0xa000,bar+0x98);
        SofRetryRetainedDma(&c); assert(!frees && readl(bar+0x98)==0xa000 && bar[0x80]==2);
        writel(8192,bar+0x98);
        SofRetryRetainedDma(&c); assert(frees==2 && !c.RetainedDma[0].Bdl.Mdl);
        SofRetryRetainedDma(&c); assert(frees==2);
    }
    return 0;
}
"""
with tempfile.TemporaryDirectory() as temp:
    src = Path(temp) / "iccmax.c"
    exe = Path(temp) / ("iccmax.exe" if os.name == "nt" else "iccmax")
    restore_start = loader.index("NTSTATUS SofRestoreBootController(")
    restore = loader[restore_start:loader.index("\n}", restore_start)+2] + "\n"
    acquire = loader[loader.index("#define SOF_BOOT_SD_CTL_AUDIT_MASK"):
                     loader.index("/* Confirm both halves of the descriptor address")]
    # The drain coordinator has its own original-source fixture.
    begin = acquire.index("/* A platform lease is NOT")
    end = acquire.index("#endif", begin)
    acquire = acquire[:begin] + acquire[end:]
    retained = loader[loader.index("#ifndef PUJJO_SIMPLIFIED_ROM_BOOT\nVOID SofRetainDmaPair("):loader.index("#if defined(PUJJO_ENABLE_EXPERIMENTAL_DSP_BOOT) && !defined(PUJJO_DSP_BOOT_DIAGNOSTIC)", loader.index("VOID SofRetryRetainedDma("))]
    src.write_text(shim + ledger + restore + acquire + pre_run + "\n" + loader_setup + "\n" + owner_type + functions + retained + cases)
    for defines in ([], ["-DPUJJO_DMIC_ROM_BOOT_CANDIDATE"],
                    ["-DPUJJO_DMIC_ROM_BOOT_CANDIDATE", "-DPUJJO_SIMPLIFIED_ROM_BOOT"]):
        subprocess.run([os.environ.get("CC", "cc"), *defines, "-std=c11", "-Wall", "-Wextra",
                    "-Werror", *shlex.split(os.environ.get("CFLAGS", "")),
                    "-I", str(driver), str(src), str(driver / "PujjoDmaPlan.c"),
                    "-o", str(exe)], check=True, timeout=60)
        subprocess.run([str(exe)], check=True, timeout=10)
print("PASS: ICCMAX descriptor geometry, restoration, error and buffer retention (host MMIO)")
