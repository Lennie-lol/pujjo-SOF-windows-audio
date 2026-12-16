// SPDX-License-Identifier: BSD-3-Clause
// Cold firmware-only PCI function owner. No codec, graphics, CORB/RIRB,
// stream IRQ, bus-master configuration write or controller reset path.
#include "driver.h"
#include "PujjoBoardId.h"
extern "C" BOOLEAN PujjoBoardIdentityMatches(void);

static EVT_WDF_DEVICE_PREPARE_HARDWARE BootPrepare;
static EVT_WDF_DEVICE_RELEASE_HARDWARE BootRelease;
static EVT_WDF_DEVICE_D0_ENTRY BootD0;
static EVT_WDF_DEVICE_D0_EXIT BootExit;
static EVT_WDF_DEVICE_SURPRISE_REMOVAL BootSurprise;
static EVT_WDF_DEVICE_SELF_MANAGED_IO_INIT BootEnumerate;

NTSTATUS NTAPI Fdo_Create(PWDFDEVICE_INIT init)
{
    WDF_PNPPOWER_EVENT_CALLBACKS callbacks;
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&callbacks);
    callbacks.EvtDevicePrepareHardware = BootPrepare;
    callbacks.EvtDeviceReleaseHardware = BootRelease;
    callbacks.EvtDeviceD0Entry = BootD0;
    callbacks.EvtDeviceD0Exit = BootExit;
    callbacks.EvtDeviceSurpriseRemoval = BootSurprise;
    callbacks.EvtDeviceSelfManagedIoInit = BootEnumerate;
    WdfDeviceInitSetPnpPowerEventCallbacks(init, &callbacks);

    WDF_CHILD_LIST_CONFIG children;
    WDF_CHILD_LIST_CONFIG_INIT(&children, sizeof(PDO_IDENTIFICATION_DESCRIPTION),
                               Bus_EvtDeviceListCreatePdo);
    children.EvtChildListIdentificationDescriptionDuplicate = Bus_EvtChildListIdentificationDescriptionDuplicate;
    children.EvtChildListIdentificationDescriptionCompare = Bus_EvtChildListIdentificationDescriptionCompare;
    children.EvtChildListIdentificationDescriptionCleanup = Bus_EvtChildListIdentificationDescriptionCleanup;
    WdfFdoInitSetDefaultChildListConfig(init, &children, WDF_NO_OBJECT_ATTRIBUTES);

    WDF_OBJECT_ATTRIBUTES attributes;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attributes, FDO_CONTEXT);
    WDFDEVICE device;
    NTSTATUS status = WdfDeviceCreate(&init, &attributes, &device);
    if (status != STATUS_SUCCESS) return status;
    auto f = Fdo_GetContext(device);
    f->WdfDevice = device;
    KeInitializeMutex(&f->Parent.Lifecycle, 0);
    return STATUS_SUCCESS;
}

// Match PCI bus addresses against raw resources and map only their
// corresponding translated resources. Never assume memory descriptor order.
static NTSTATUS MapBar(WDFCMRESLIST raw, WDFCMRESLIST translated,
                       const ULONG *bars, ULONG index, ULONG bytes, PCI_BAR &bar)
{
    ULONG low, high;
    if (bar.Base.Base || !PujjoReadMemoryBar(bars, index, &low, &high))
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR match = NULL;
    for (ULONG i = 0; i < WdfCmResourceListGetCount(raw); ++i) {
        auto r = WdfCmResourceListGetDescriptor(raw, i);
        if (!r || r->Type != CmResourceTypeMemory || r->u.Memory.Start.LowPart != low ||
            (ULONG)r->u.Memory.Start.HighPart != high) continue;
        auto t = WdfCmResourceListGetDescriptor(translated, i);
        if (match || !t || t->Type != CmResourceTypeMemory ||
            r->u.Memory.Length != bytes || t->u.Memory.Length != bytes ||
            !t->u.Memory.Start.QuadPart || (t->u.Memory.Start.LowPart & (bytes - 1)))
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        match = t;
    }
    if (!match) return STATUS_DEVICE_CONFIGURATION_ERROR;
    bar.Len = bytes;
    bar.Base.Base = MmMapIoSpaceEx(match->u.Memory.Start, bytes, PAGE_READWRITE | PAGE_NOCACHE);
    return bar.Base.Base ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
}

static NTSTATUS BootPrepare(WDFDEVICE device, WDFCMRESLIST raw, WDFCMRESLIST translated)
{
    auto f = Fdo_GetContext(device);
    if (!raw || !translated || WdfCmResourceListGetCount(raw) != WdfCmResourceListGetCount(translated) ||
        f->Parent.Lost || f->Parent.BootPublished || f->Parent.PositionPublished ||
        f->Parent.BootFault || !PujjoBoardIdentityMatches()) return STATUS_NOT_SUPPORTED;
    BUS_INTERFACE_STANDARD bus = {};
    NTSTATUS s = WdfFdoQueryForInterface(device, &GUID_BUS_INTERFACE_STANDARD,
        (PINTERFACE)&bus, (USHORT)sizeof(bus), 1, NULL);
    if (s != STATUS_SUCCESS) return s;
    PCI_COMMON_CONFIG pci = {};
    ULONG got = bus.GetBusData ? bus.GetBusData(bus.Context, PCI_WHICHSPACE_CONFIG,
        &pci, 0, PCI_COMMON_HDR_LENGTH) : 0;
    if (bus.InterfaceDereference) bus.InterfaceDereference(bus.Context);
    if (got != PCI_COMMON_HDR_LENGTH || pci.VendorID != 0x8086 || pci.DeviceID != 0x54c8 ||
        (pci.HeaderType & 0x7f) != 0) return STATUS_DEVICE_CONFIGURATION_ERROR;
    f->venId = pci.VendorID;
    f->devId = pci.DeviceID;
    s = MapBar(raw, translated, pci.u.type0.BaseAddresses, 0, 0x4000, f->m_BAR0);
    if (s != STATUS_SUCCESS) return s;
    return MapBar(raw, translated, pci.u.type0.BaseAddresses, 4, 0x100000, f->m_BAR4);
}

static NTSTATUS BootD0(WDFDEVICE device, WDF_POWER_DEVICE_STATE previous)
{
    auto f = Fdo_GetContext(device);
    // Keep the hard denial before even reading the controller's registers.
    NTSTATUS s = PjControllerAdmission(f);
    if (s != STATUS_SUCCESS) return s;
    if (previous != WdfPowerDeviceD3Final || f->streams || f->Parent.Lost ||
        !f->m_BAR0.Base.Base || !f->m_BAR4.Base.Base) return STATUS_DEVICE_NOT_READY;
    PUCHAR hda = f->m_BAR0.Base.baseptr;
    USHORT caps = READ_REGISTER_USHORT((USHORT *)hda);
    if (caps == 0xffff || (caps & 0xf8) || ((caps >> 8) & 15) != 7 ||
        !(caps >> 12) || f->Parent.Lost) return STATUS_DEVICE_CONFIGURATION_ERROR;
    f->captureStreams = f->playbackIndexOff = 7;
    f->playbackStreams = caps >> 12;
    f->numStreams = f->captureStreams + f->playbackStreams;
    f->is64BitOK = (caps & 1) != 0;

    // Reject malformed lists and ambiguous PP/SPIB ownership.
    ULONG offset = READ_REGISTER_USHORT((USHORT *)(hda + 0x14));
    ULONG seen[32] = {};
    ULONG count = 0;
    while (offset) {
        if (count == RTL_NUMBER_OF(seen) || offset < 0x80 + 0x20 * f->numStreams ||
            offset > f->m_BAR0.Len - sizeof(ULONG) || (offset & 3))
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        for (ULONG j = 0; j < count; ++j)
            if (seen[j] == offset) return STATUS_DEVICE_CONFIGURATION_ERROR;
        seen[count++] = offset;
        if (f->Parent.Lost) return STATUS_NO_SUCH_DEVICE;
        ULONG hdr = READ_REGISTER_ULONG((ULONG *)(hda + offset));
        if (hdr == MAXULONG) return STATUS_NO_SUCH_DEVICE;
        switch ((hdr >> 16) & 0xfff) {
        case 3:
            if (f->ppcap || offset > f->m_BAR0.Len - 8) return STATUS_DEVICE_CONFIGURATION_ERROR;
            f->ppcap = hda + offset;
            break;
        case 4:
            if (f->spbcap || offset > f->m_BAR0.Len - 0x44) return STATUS_DEVICE_CONFIGURATION_ERROR;
            f->spbcap = hda + offset;
            break;
        }
        offset = hdr & 0xffff;
    }
    if (!f->ppcap || !f->spbcap || f->Parent.Lost) return STATUS_DEVICE_NOT_READY;
    f->streams = (PHDAC_STREAM)ExAllocatePool2(POOL_FLAG_NON_PAGED,
        sizeof(HDAC_STREAM) * f->numStreams, SKLHDAUDBUS_POOL_TAG);
    if (!f->streams) return STATUS_INSUFFICIENT_RESOURCES;
    for (ULONG i = 0; i < f->numStreams; ++i) {
        f->streams[i].FdoContext = f;
        f->streams[i].idx = (UCHAR)i;
        f->streams[i].streamTag = (UCHAR)(1 + (i < 7 ? i : i - 7));
    }
    s = PjPrepareBoot(f);
    if (s != STATUS_SUCCESS) return s;
    return PjOnline(f);
}

static NTSTATUS BootEnumerate(WDFDEVICE device)
{
    auto f = Fdo_GetContext(device);
    if (!f->Parent.Online || f->Parent.Lost) return STATUS_DEVICE_NOT_READY;
    PDO_IDENTIFICATION_DESCRIPTION child = {};
    WDF_CHILD_IDENTIFICATION_DESCRIPTION_HEADER_INIT(&child.Header, sizeof(child));
    child.FdoContext = f;
    child.CodecIds.CtlrDevId = f->devId;
    child.CodecIds.CtlrVenId = f->venId;
    child.CodecIds.CodecAddress = 0x10000000;
    child.CodecIds.IsDSP = TRUE;
    return WdfChildListAddOrUpdateChildDescriptionAsPresent(
        WdfFdoGetDefaultChildList(device), &child.Header, NULL);
}

static VOID BootSurprise(WDFDEVICE device)
{
    PjRevoke(Fdo_GetContext(device), TRUE);
}

static NTSTATUS BootExit(WDFDEVICE device, WDF_POWER_DEVICE_STATE target)
{
    UNREFERENCED_PARAMETER(target);
    auto f = Fdo_GetContext(device);
    PjRevoke(f, FALSE);
    return f->Parent.BootPublished || f->Parent.PositionPublished || f->Parent.BootFault ?
        STATUS_DEVICE_NOT_READY : STATUS_SUCCESS;
}

static NTSTATUS BootRelease(WDFDEVICE device, WDFCMRESLIST translated)
{
    UNREFERENCED_PARAMETER(translated);
    auto f = Fdo_GetContext(device);
    NTSTATUS s = PjReleaseHardware(f);
    // Release the BAR mappings independently of the DMA lifetime. The
    // synchronous owner has exited. No MMIO or recovery from this callback.
    if (f->m_BAR4.Base.Base) MmUnmapIoSpace(f->m_BAR4.Base.Base, f->m_BAR4.Len);
    if (f->m_BAR0.Base.Base) MmUnmapIoSpace(f->m_BAR0.Base.Base, f->m_BAR0.Len);
    f->m_BAR0 = {};
    f->m_BAR4 = {};
    f->ppcap = f->spbcap = NULL;
    if (s == STATUS_SUCCESS && f->streams) {
        ExFreePoolWithTag(f->streams, SKLHDAUDBUS_POOL_TAG);
        f->streams = NULL;
    }
    return s;
}
