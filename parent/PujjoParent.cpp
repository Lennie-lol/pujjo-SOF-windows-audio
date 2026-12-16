/* SPDX-License-Identifier: BSD-3-Clause */
#include "driver.h"
#include "PujjoDmaPlan.h"
#include "PujjoParentLoader.h"

extern "C" {
NTSTATUS SofLoadFirmwareFile(const wchar_t *, PVOID *, ULONG *);
VOID SofFreeFirmwareBuffer(PVOID);
NTSTATUS PjMapPrivate(PDMA_ADAPTER, ULONG, BOOLEAN, BOOLEAN, SOF_MDL_DMA_BUFFER *);
VOID PjUnmapPrivate(PDMA_ADAPTER, SOF_MDL_DMA_BUFFER *);
}

// Lock order: passive lifecycle mutex, then the parent's interrupt lock.
// ISR callbacks must be DIRQL safe and must not call passive methods.
class Guard {
    KMUTEX *lock;
public:
    explicit Guard(PFDO_CONTEXT f) : lock(&f->Parent.Lifecycle) {
        KeWaitForSingleObject(lock, Executive, KernelMode, FALSE, NULL);
    }
    ~Guard() { KeReleaseMutex(lock, FALSE); }
};

static volatile LONG64 nextEpoch;

static BOOLEAN Lost(PFDO_CONTEXT f)
{
    return InterlockedCompareExchange(&f->Parent.Lost, 0, 0) != 0;
}

static BOOLEAN Closing(PFDO_CONTEXT f)
{
    return InterlockedCompareExchange(&f->Parent.Closing, 0, 0) != 0;
}

static BOOLEAN Overlap(const SOF_MDL_DMA_BUFFER *a, const SOF_MDL_DMA_BUFFER *b)
{
    if (a == b || !b->MappingCreated) return FALSE;
    UINT64 x = a->LogicalAddress.QuadPart, y = b->LogicalAddress.QuadPart;
    return x <= y ? y - x < a->MappedBytes : x - y < b->MappedBytes;
}

static NTSTATUS Map(PFDO_CONTEXT f, SOF_MDL_DMA_BUFFER *m, ULONG bytes, BOOLEAN writes)
{
    PJ_PARENT &p = f->Parent;
    if (Lost(f) || !p.Adapter || m->MappingCreated || m->Pages)
        return STATUS_INVALID_DEVICE_STATE;
    NTSTATUS status = PjMapPrivate(p.Adapter, bytes, f->is64BitOK, writes, m);
    if (status != STATUS_SUCCESS) return status;
    SOF_MDL_DMA_BUFFER *fixed[] = {&p.Corb, &p.Rirb, &p.Position,
        &p.Firmware, &p.FirmwareBdl, &p.Sink, &p.SinkBdl};
    BOOLEAN bad = Lost(f);
    for (auto other : fixed) bad |= Overlap(m, other);
    for (ULONG i = 0; i < f->numStreams; ++i) {
        bad |= Overlap(m, &f->streams[i].Descriptor);
        bad |= Overlap(m, &f->streams[i].Audio);
    }
    if (!bad) return STATUS_SUCCESS;
    PjUnmapPrivate(p.Adapter, m);
    return STATUS_DEVICE_CONFIGURATION_ERROR;
}

static void Unmap(PJ_PARENT &p, SOF_MDL_DMA_BUFFER *m)
{
    if (m->Pages) PjUnmapPrivate(p.Adapter, m);
}

// Failure at any index is unwound by KMDF ReleaseHardware, including
// PrepareHardware failure. All objects are private until D0 admission.
static NTSTATUS Prepare(PFDO_CONTEXT f, BOOLEAN bootOnly)
{
    Guard guard(f);
    PJ_PARENT &p = f->Parent;
    ULONG inSlot, outSlot, lastSlot, regs = 0;
    DEVICE_DESCRIPTION desc = {};
    if (p.Exposed || p.PositionPublished || p.BootPublished || p.BootFault || p.Adapter || Lost(f) || !f->streams || f->venId != 0x8086 || f->devId != 0x54c8 ||
        f->numStreams != f->captureStreams + f->playbackStreams ||
        !pj_hda_stream_slot(f->captureStreams, f->playbackStreams, 1, 0, f->m_BAR0.Len, &inSlot) ||
        !pj_hda_stream_slot(f->captureStreams, f->playbackStreams, 0, 0, f->m_BAR0.Len, &outSlot) ||
        !pj_hda_stream_slot(f->captureStreams, f->playbackStreams, 0,
            f->playbackStreams - 1, f->m_BAR0.Len, &lastSlot) || lastSlot + 1 != f->numStreams ||
        inSlot != 0 || outSlot != 7 || f->captureIndexOff != inSlot ||
        f->playbackIndexOff != outSlot)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    PDEVICE_OBJECT pci = WdfDeviceWdmGetPhysicalDevice(f->WdfDevice);
    if (!pci) return STATUS_NO_SUCH_DEVICE;
    desc.Version = DEVICE_DESCRIPTION_VERSION3;
    desc.Master = TRUE;
    desc.ScatterGather = TRUE;
    desc.InterfaceType = PCIBus;
    desc.DmaAddressWidth = f->is64BitOK ? 64 : 32;
    desc.MaximumLength = PJ_DMA_MAX_BYTES;
    p.Adapter = IoGetDmaAdapter(pci, &desc, &regs);
    if (!p.Adapter) return STATUS_NOT_SUPPORTED;
    p.Capture = inSlot;
    p.Playback = outSlot;
    p.Token.Epoch = InterlockedIncrement64(&nextEpoch);
    if (!p.Token.Epoch) return STATUS_INTEGER_OVERFLOW;
    p.BootOnly = bootOnly;
    // The isolated parent has no shared rings or per-codec descriptors.
    // The adapter exists before the request, but no common buffer does.
    if (bootOnly) return STATUS_SUCCESS;
    NTSTATUS status = Map(f, &p.Corb, PAGE_SIZE, FALSE);
    if (status == STATUS_SUCCESS) status = Map(f, &p.Rirb, PAGE_SIZE, TRUE);
    if (status == STATUS_SUCCESS) status = Map(f, &p.Position, PAGE_SIZE, TRUE);
    if (status != STATUS_SUCCESS) return status;
    f->posbuf = p.Position.SystemAddress;
    for (ULONG i = 0; i < f->numStreams; ++i) {
        HDAC_STREAM &s = f->streams[i];
        status = Map(f, &s.Descriptor, BDL_SIZE, FALSE);
        if (status != STATUS_SUCCESS) return status;
        s.bdl = (PHDAC_BDLENTRY)s.Descriptor.SystemAddress;
    }
    return STATUS_SUCCESS;
}

// Only the boot owner is wired into the review FDO. Retain the old
// preparation entry for the original private staging regression suite.
NTSTATUS PjPrepare(PFDO_CONTEXT f) { return Prepare(f, FALSE); }
NTSTATUS PjPrepareBoot(PFDO_CONTEXT f) { return Prepare(f, TRUE); }

NTSTATUS PjOnline(PFDO_CONTEXT f)
{
    Guard guard(f);
    if (Lost(f) || f->Parent.BootPublished || f->Parent.BootFault ||
        f->Parent.PositionPublished || !f->Parent.Adapter ||
        (f->Parent.BootOnly ? !!f->ControllerEnabled : !f->ControllerEnabled))
        return STATUS_DEVICE_NOT_READY;
    InterlockedExchange(&f->Parent.Closing, 0);
    f->Parent.Online = TRUE;
    return STATUS_SUCCESS;
}

static BOOLEAN Vacant(const HDAC_STREAM &s)
{
    return !s.PdoContext && !s.Reserved && !s.running && !s.mdlBuf &&
           !s.Audio.Pages && !s.irqReceived && !s.isr.IsrCallback && s.streamTag == 1;
}

// The same lock and reservation bit are used by both upstream allocators.
static BOOLEAN Reserve(PFDO_CONTEXT f)
{
    PJ_PARENT &p = f->Parent;
    HDAC_STREAM &input = f->streams[p.Capture], &output = f->streams[p.Playback];
    if (!f->Parent.BootOnly) WdfInterruptAcquireLock(f->Interrupt);
    BOOLEAN ok = !Lost(f) && !f->dspInterruptCallback && Vacant(input) && Vacant(output);
    if (ok) input.Reserved = output.Reserved = TRUE;
    if (!f->Parent.BootOnly) WdfInterruptReleaseLock(f->Interrupt);
    return ok;
}

static NTSTATUS Pair(PFDO_CONTEXT f, SOF_MDL_DMA_BUFFER *data,
    SOF_MDL_DMA_BUFFER *bdl, ULONG bytes, BOOLEAN writes)
{
    NTSTATUS status = Map(f, data, bytes, writes);
    if (status == STATUS_SUCCESS) status = Map(f, bdl, BDL_SIZE, FALSE);
    if (status != STATUS_SUCCESS) return status;
    pj_dma_plan plan;
    if (!pj_dma_plan_pair(data->LogicalAddress.LowPart, (ULONG)data->LogicalAddress.HighPart,
            bytes, (bytes / 2u) & ~127u, &plan))
        return STATUS_INVALID_BUFFER_SIZE;
    auto d = (PHDAC_BDLENTRY)bdl->SystemAddress;
    d[0] = {plan.first.low, plan.first.high, plan.first.length, 0};
    d[1] = {plan.second.low, plan.second.high, plan.second.length, 0};
    return STATUS_SUCCESS;
}

static void DrainCallback(PFDO_CONTEXT f)
{
    if (f->Parent.BootOnly) return; // no ISR, DPC or v2 client in this FDO
    WdfInterruptAcquireLock(f->Interrupt);
    f->dspInterruptCallback = NULL;
    f->dspInterruptContext = NULL;
    WdfInterruptReleaseLock(f->Interrupt);
    KeFlushQueuedDpcs();
}

// Lifecycle held. A BDL write exposes its entire pair, even if RUN fails.
// Detaching a descriptor does not complete outstanding PCI transactions.
static void DropLease(PFDO_CONTEXT f)
{
    PJ_PARENT &p = f->Parent;
    if (!p.IdleHeld) return;
    DrainCallback(f);
    if (p.BootOnly && !p.PositionPublished) Unmap(p, &p.Position);
    if (!(p.BootPublished & (1u << p.Capture))) {
        Unmap(p, &p.SinkBdl);
        Unmap(p, &p.Sink);
    }
    if (!(p.BootPublished & (1u << p.Playback))) {
        Unmap(p, &p.FirmwareBdl);
        Unmap(p, &p.Firmware);
        p.FirmwareBytes = 0;
    }
    if (!p.BootPublished && !p.PositionPublished && !p.BootFault) {
        if (!f->Parent.BootOnly) WdfInterruptAcquireLock(f->Interrupt);
        f->streams[p.Capture].Reserved = f->streams[p.Playback].Reserved = FALSE;
        if (!f->Parent.BootOnly) WdfInterruptReleaseLock(f->Interrupt);
    }
    p.IdleHeld = FALSE;
    WdfDeviceResumeIdle(f->WdfDevice);
}

static NTSTATUS StageLocked(PFDO_CONTEXT f, const UCHAR *image, ULONG bytes, PJ_TOKEN *token)
{
    PJ_PARENT &p = f->Parent;
    if (!image || !token || !bytes || bytes > PJ_DMA_MAX_BYTES) return STATUS_INVALID_PARAMETER;
    if (!p.Online || Closing(f) || Lost(f) || !p.Adapter || p.BootPublished || p.PositionPublished || p.BootFault)
        return STATUS_DEVICE_NOT_READY;
    if (p.IdleHeld) return STATUS_DEVICE_BUSY;
    if (p.Token.Generation == MAXUINT64) return STATUS_INTEGER_OVERFLOW;

    // Never block a parent power transition while holding Lifecycle.
    NTSTATUS status = WdfDeviceStopIdle(f->WdfDevice, FALSE);
    if (status != STATUS_SUCCESS) {
        if (NT_SUCCESS(status)) WdfDeviceResumeIdle(f->WdfDevice);
        return STATUS_DEVICE_NOT_READY;
    }
    if (!Reserve(f)) {
        WdfDeviceResumeIdle(f->WdfDevice);
        return STATUS_DEVICE_BUSY;
    }
    p.IdleHeld = TRUE;
    ++p.Token.Generation;
    ULONG offset = 0, length = 0;
    auto copy = (PUCHAR)ExAllocatePool2(POOL_FLAG_NON_PAGED, bytes, SKLHDAUDBUS_POOL_TAG);
    if (copy) {
        RtlCopyMemory(copy, image, bytes);
        status = PjValidateImage(copy, bytes, &offset, &length, p.ExpectedVersion);
        if (status == STATUS_SUCCESS && (offset >= bytes || length != bytes - offset))
            status = STATUS_INVALID_IMAGE_FORMAT;
        if (status == STATUS_SUCCESS)
            status = Pair(f, &p.Firmware, &p.FirmwareBdl, length, FALSE);
        if (status == STATUS_SUCCESS)
            status = Pair(f, &p.Sink, &p.SinkBdl, PAGE_SIZE, TRUE);
        if (status == STATUS_SUCCESS)
            RtlCopyMemory(p.Firmware.SystemAddress, copy + offset, length);
        if (status == STATUS_SUCCESS && p.BootOnly)
            status = Map(f, &p.Position, PAGE_SIZE, TRUE);
        ExFreePoolWithTag(copy, SKLHDAUDBUS_POOL_TAG);
    } else status = STATUS_INSUFFICIENT_RESOURCES;
    if (Closing(f)) status = STATUS_DEVICE_NOT_READY;
    if (Lost(f)) status = STATUS_NO_SUCH_DEVICE;
    if (status != STATUS_SUCCESS) DropLease(f);
    else {
        p.FirmwareBytes = length;
        *token = p.Token;
    }
    return status;
}

static NTSTATUS Stage(PVOID ctx, const UCHAR *image, ULONG bytes, PJ_TOKEN *token)
{
    if (!ctx || KeGetCurrentIrql() != PASSIVE_LEVEL) return STATUS_INVALID_DEVICE_STATE;
    auto f = (PFDO_CONTEXT)ctx;
    Guard guard(f);
    if (f->Parent.BootOnly) return STATUS_NOT_SUPPORTED;
    return StageLocked(f, image, bytes, token);
}

#include "PujjoBoot.inl"

static BOOLEAN Owns(PFDO_CONTEXT f, PJ_TOKEN token)
{
    PJ_PARENT &p = f->Parent;
    return p.Online && p.IdleHeld && token.Epoch == p.Token.Epoch &&
           token.Generation == p.Token.Generation;
}

static NTSTATUS Release(PVOID ctx, PJ_TOKEN token)
{
    if (!ctx || KeGetCurrentIrql() != PASSIVE_LEVEL) return STATUS_INVALID_DEVICE_STATE;
    auto f = (PFDO_CONTEXT)ctx;
    Guard guard(f);
    if (!Owns(f, token)) return STATUS_INVALID_HANDLE;
    DropLease(f);
    return STATUS_SUCCESS;
}

static NTSTATUS SetCallback(PFDO_CONTEXT f, PADSP_INTERRUPT_CALLBACK cb, PVOID arg)
{
    if (f->Parent.BootOnly || !f->Parent.Online || Closing(f) || Lost(f) || f->Parent.BootPublished || f->Parent.BootFault)
        return STATUS_DEVICE_NOT_READY;
    WdfInterruptAcquireLock(f->Interrupt);
    NTSTATUS status = STATUS_SUCCESS;
    if (Lost(f)) status = STATUS_NO_SUCH_DEVICE;
    else if (cb && f->dspInterruptCallback) status = STATUS_DEVICE_BUSY;
    else {
        f->dspInterruptContext = cb ? arg : NULL;
        f->dspInterruptCallback = cb;
    }
    WdfInterruptReleaseLock(f->Interrupt);
    if (!cb) KeFlushQueuedDpcs();
    return status;
}

static NTSTATUS Subscribe(PVOID ctx, PJ_TOKEN token, PADSP_INTERRUPT_CALLBACK cb, PVOID arg)
{
    if (!ctx || !cb || KeGetCurrentIrql() != PASSIVE_LEVEL) return STATUS_INVALID_PARAMETER;
    auto f = (PFDO_CONTEXT)ctx;
    Guard guard(f);
    if (!Owns(f, token)) return STATUS_INVALID_HANDLE;
    return SetCallback(f, cb, arg);
}

NTSTATUS PjLegacyInterrupt(PFDO_CONTEXT f, PADSP_INTERRUPT_CALLBACK cb, PVOID arg)
{
    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return STATUS_INVALID_DEVICE_STATE;
    Guard guard(f);
    if (f->Parent.IdleHeld) return STATUS_DEVICE_BUSY;
    return SetCallback(f, cb, arg);
}

VOID PjRevoke(PFDO_CONTEXT f, BOOLEAN lost)
{
    if (lost) InterlockedExchange(&f->Parent.Lost, 1);
    InterlockedExchange(&f->Parent.Closing, 1);
    Guard guard(f);
    if (!f->Parent.Online) return;
    f->Parent.Online = FALSE;
    // Invalidate even a pre-stage file read spanning D0 exit/re-entry.
    if (f->Parent.Token.Generation != MAXUINT64) ++f->Parent.Token.Generation;
    if (f->Parent.IdleHeld) DropLease(f);
    else DrainCallback(f);
}

NTSTATUS PjReleaseHardware(PFDO_CONTEXT f)
{
    PjRevoke(f, FALSE);
    Guard guard(f);
    PJ_PARENT &p = f->Parent;
    if (p.Exposed || p.PositionPublished || p.BootPublished) return STATUS_DEVICE_NOT_READY;
    if (!p.Adapter) return STATUS_SUCCESS;
    for (ULONG i = f->numStreams; i; --i) {
        HDAC_STREAM &s = f->streams[i-1];
        Unmap(p, &s.Audio);
        Unmap(p, &s.Descriptor);
        s.bdl = NULL;
        s.mdlBuf = NULL;
    }
    Unmap(p, &p.Position);
    Unmap(p, &p.Rirb);
    Unmap(p, &p.Corb);
    f->posbuf = NULL;
    p.Adapter->DmaOperations->PutDmaAdapter(p.Adapter);
    p.Adapter = NULL;
    p.Token = {};
    return STATUS_SUCCESS;
}

static VOID NTAPI Ref(PVOID ctx) { WdfObjectReference(((PFDO_CONTEXT)ctx)->WdfDevice); }
static VOID NTAPI Deref(PVOID ctx) { WdfObjectDereference(((PFDO_CONTEXT)ctx)->WdfDevice); }

PJ_BOOT_INTERFACE PjBootInterface(PFDO_CONTEXT f)
{
    PJ_BOOT_INTERFACE api = {};
    api.Header.Size = sizeof(api);
    api.Header.Version = 3;
    api.Header.Context = f;
    api.Header.InterfaceReference = Ref;
    api.Header.InterfaceDereference = Deref;
    api.LoadFirmware = LoadFirmware;
    return api;
}

PJ_STAGE_INTERFACE PjInterface(PFDO_CONTEXT f)
{
    PJ_STAGE_INTERFACE api = {};
    api.Header.Size = sizeof(api);
    api.Header.Version = 2;
    api.Header.Context = f;
    api.Header.InterfaceReference = Ref;
    api.Header.InterfaceDereference = Deref;
    api.Stage = Stage;
    api.Subscribe = Subscribe;
    api.Release = Release;
    return api;
}

// Codec MDL path. Keep DMA private until an independent controller and
// stream retirement contract exists. Reject non-representable period sizes.
NTSTATUS PjCodecBuffer(PHDAC_STREAM s, ULONG count, SIZE_T bytes)
{
    if (bytes < 256 || bytes > PJ_DMA_MAX_BYTES || (count != 1 && count != 2) ||
        bytes % (count * 128u)) return STATUS_INVALID_BUFFER_SIZE;
    PFDO_CONTEXT f = s->FdoContext;
    Guard guard(f);
    if (f->Parent.BootOnly || !f->Parent.Online || Lost(f) || s->Reserved || !s->PdoContext ||
        s->running || s->mdlBuf || !s->bdl) return STATUS_INVALID_DEVICE_STATE;
    NTSTATUS status = Map(f, &s->Audio, (ULONG)bytes, s->idx < f->captureStreams);
    if (status != STATUS_SUCCESS) return status;
    pj_dma_plan plan;
    if (!pj_dma_plan_pair(s->Audio.LogicalAddress.LowPart,
            (ULONG)s->Audio.LogicalAddress.HighPart, (ULONG)bytes,
            ((ULONG)bytes / 2u) & ~127u, &plan)) {
        Unmap(f->Parent, &s->Audio);
        return STATUS_INVALID_BUFFER_SIZE;
    }
    s->bdl[0] = {plan.first.low, plan.first.high, plan.first.length, count - 1};
    s->bdl[1] = {plan.second.low, plan.second.high, plan.second.length, 1};
    s->mdlBuf = s->Audio.Pages;
    s->numBlocks = 2;
    s->bufSz = (ULONG)bytes;
    return STATUS_SUCCESS;
}

NTSTATUS PjFreeCodecBuffer(PHDAC_STREAM s, PMDL mdl, SIZE_T bytes)
{
    PFDO_CONTEXT f = s->FdoContext;
    Guard guard(f);
    if (f->Parent.BootOnly || s->running || !mdl || s->mdlBuf != mdl || s->bufSz != bytes ||
        f->Parent.Exposed) return STATUS_DEVICE_NOT_READY;
    Unmap(f->Parent, &s->Audio);
    s->mdlBuf = NULL;
    s->bufSz = s->numBlocks = 0;
    RtlZeroMemory(s->bdl, BDL_SIZE);
    return STATUS_SUCCESS;
}
