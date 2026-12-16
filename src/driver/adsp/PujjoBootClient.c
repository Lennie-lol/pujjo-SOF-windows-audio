/* SPDX-License-Identifier: BSD-3-Clause */
/* Standalone KMDF ADSP child for the review parent. No PCI ownership,
 * DMA, ISR, user control surface, v1 fallback or automatic retry. */
#include <ntddk.h>
#include <wdf.h>
#include <initguid.h>
#include "PujjoStageInterface.h"
#include "PujjoBoardGuard.h"

typedef struct _PJ_BOOT_CHILD {
    PJ_BOOT_INTERFACE Bus;
    PJ_BOOT_RESULT Result;
    volatile LONG Attempted; /* 0 unused, 1 entered, 2 surprise removal */
    BOOLEAN Referenced;
} PJ_BOOT_CHILD;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(PJ_BOOT_CHILD, PjChild)

DRIVER_INITIALIZE DriverEntry;
static EVT_WDF_DRIVER_DEVICE_ADD PjAdd;
static EVT_WDF_DEVICE_PREPARE_HARDWARE PjPrepareChild;
static EVT_WDF_DEVICE_D0_ENTRY PjEnterChild;
static EVT_WDF_DEVICE_RELEASE_HARDWARE PjReleaseChild;
static EVT_WDF_DEVICE_SURPRISE_REMOVAL PjLostChild;

static NTSTATUS PjPrepareChild(WDFDEVICE device, WDFCMRESLIST raw, WDFCMRESLIST translated)
{
    PJ_BOOT_CHILD *child = PjChild(device);
    PJ_BOOT_INTERFACE *bus = &child->Bus;
    NTSTATUS status;
    UNREFERENCED_PARAMETER(raw);
    UNREFERENCED_PARAMETER(translated);
    if (child->Referenced || child->Attempted || !PujjoBoardIdentityMatches())
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    status = WdfFdoQueryForInterface(device, &GUID_PUJJO_PRIVATE_BOOT,
        &bus->Header, (USHORT)sizeof(*bus), 3, NULL);
    if (status == STATUS_NOT_SUPPORTED) return STATUS_DEVICE_CONFIGURATION_ERROR;
    if (status != STATUS_SUCCESS) return status;
    // KMDF calls ReleaseHardware even after a failed PrepareHardware.
    child->Referenced = bus->Header.Size >= sizeof(INTERFACE) &&
        bus->Header.InterfaceDereference != NULL;
    if (!child->Referenced || bus->Header.Version != 3 || bus->Header.Size != sizeof(*bus) ||
        !bus->Header.Context || !bus->Header.InterfaceReference || !bus->LoadFirmware)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    return STATUS_SUCCESS;
}

static NTSTATUS PjEnterChild(WDFDEVICE device, WDF_POWER_DEVICE_STATE previous)
{
    PJ_BOOT_CHILD *child = PjChild(device);
    PJ_BOOT_RESULT *r = &child->Result;
    NTSTATUS status;
    if (previous != WdfPowerDeviceD3Final || !child->Referenced ||
        InterlockedCompareExchange(&child->Attempted, 1, 0) != 0)
        return STATUS_DEVICE_NOT_READY;
    status = child->Bus.LoadFirmware(child->Bus.Header.Context, r);
    DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL,
        "[Pujjo] IPC4 status=%08x exchange=%08x ready=%lu version_ack=%lu "
        "version=%u.%u.%u.%u shutdown=%08x flush=%lu retirement=%08x\n",
        status, r->ExchangeStatus, r->ReadyAcknowledged, r->VersionAcknowledged,
        (unsigned)r->Version[0], (unsigned)r->Version[1],
        (unsigned)r->Version[2], (unsigned)r->Version[3], r->ShutdownStatus,
        r->PipelineFlushed, r->RetirementStatus);
    /* Child removal can race this synchronous call. The PCI parent
     * independently cancels on its own loss and owns all cleanup. */
    if (InterlockedCompareExchange(&child->Attempted, 0, 0) == 2)
        return STATUS_NO_SUCH_DEVICE;
    if (status != STATUS_SUCCESS) return status;
    return r->ReadyAcknowledged && r->VersionAcknowledged && r->PipelineFlushed &&
        r->ExchangeStatus == STATUS_SUCCESS && r->ShutdownStatus == STATUS_SUCCESS &&
        r->RetirementStatus == STATUS_SUCCESS ? STATUS_SUCCESS : STATUS_DEVICE_PROTOCOL_ERROR;
}

static VOID PjLostChild(WDFDEVICE device)
{
    InterlockedExchange(&PjChild(device)->Attempted, 2);
}

static NTSTATUS PjReleaseChild(WDFDEVICE device, WDFCMRESLIST translated)
{
    PJ_BOOT_CHILD *child = PjChild(device);
    UNREFERENCED_PARAMETER(translated);
    if (child->Referenced) {
        child->Referenced = FALSE;
        child->Bus.Header.InterfaceDereference(child->Bus.Header.Context);
    }
    RtlZeroMemory(&child->Bus, sizeof(child->Bus));
    return STATUS_SUCCESS;
}

static NTSTATUS PjAdd(WDFDRIVER driver, PWDFDEVICE_INIT init)
{
    WDF_PNPPOWER_EVENT_CALLBACKS callbacks;
    WDF_OBJECT_ATTRIBUTES attributes;
    WDFDEVICE device;
    UNREFERENCED_PARAMETER(driver);
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&callbacks);
    callbacks.EvtDevicePrepareHardware = PjPrepareChild;
    callbacks.EvtDeviceD0Entry = PjEnterChild;
    callbacks.EvtDeviceSurpriseRemoval = PjLostChild;
    callbacks.EvtDeviceReleaseHardware = PjReleaseChild;
    WdfDeviceInitSetPnpPowerEventCallbacks(init, &callbacks);
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attributes, PJ_BOOT_CHILD);
    attributes.ExecutionLevel = WdfExecutionLevelPassive;
    return WdfDeviceCreate(&init, &attributes, &device);
}

NTSTATUS DriverEntry(PDRIVER_OBJECT driver, PUNICODE_STRING registry)
{
    WDF_DRIVER_CONFIG config;
    WDF_DRIVER_CONFIG_INIT(&config, PjAdd);
    return WdfDriverCreate(driver, registry, WDF_NO_OBJECT_ATTRIBUTES, &config, WDF_NO_HANDLE);
}
