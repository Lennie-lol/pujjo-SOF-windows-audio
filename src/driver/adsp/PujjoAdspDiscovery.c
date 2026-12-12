/* SPDX-License-Identifier: BSD-3-Clause */
#include <ntddk.h>
#include <wdf.h>
#include <ntstrsafe.h>
#include "PujjoBoardGuard.h"
#include "PujjoCoolStarAdsp.h"

#define PJ_ADSP_VENDOR_DEVICE_ID L"CSAUDIO\\ADSP&CTLR_VEN_8086&CTLR_DEV_54C8"
#define PJ_ADSP_CONTROLLER_ID 0x54C8u

DRIVER_INITIALIZE DriverEntry;
static EVT_WDF_DRIVER_DEVICE_ADD PujjoAdspAdd;
static EVT_WDF_DEVICE_PREPARE_HARDWARE PujjoAdspDiscover;

/* Match the exact multi-string element supplied by the bus PDO. */
static BOOLEAN PujjoAdspMatchesChild(PWDFDEVICE_INIT DeviceInit)
{
    WDFMEMORY memory;
    static const UNICODE_STRING expected = RTL_CONSTANT_STRING(PJ_ADSP_VENDOR_DEVICE_ID);
    NTSTATUS status = WdfFdoInitAllocAndQueryProperty(DeviceInit, DevicePropertyHardwareID,
        PagedPool, WDF_NO_OBJECT_ATTRIBUTES, &memory);
    if (!NT_SUCCESS(status)) return FALSE;

    SIZE_T bytes;
    const WCHAR *ids = WdfMemoryGetBuffer(memory, &bytes);
    SIZE_T count = bytes / sizeof(*ids);
    BOOLEAN match = FALSE;
    if (ids && !(bytes % sizeof(*ids)) && count >= 2 && !ids[count - 1] && !ids[count - 2]) {
        for (SIZE_T start = 0; start < count && ids[start]; ) {
            SIZE_T end = start;
            while (end < count && ids[end]) ++end;
            if (end == count) break;
            if ((end - start) * sizeof(*ids) == expected.Length) {
                UNICODE_STRING item = { expected.Length, expected.Length, (PWSTR)(ids + start) };
                if (RtlEqualUnicodeString(&expected, &item, TRUE)) {
                    match = TRUE;
                    break;
                }
            }
            start = end + 1;
        }
    }
    WdfObjectDelete(memory);
    return match;
}

/* Subtract before checking the span. These are numeric address checks.
 * No returned address is read, written, retained or reported. */
static BOOLEAN PujjoAdspContainsPp(const PJ_ADSP_BAR *Bar, PVOID Processing)
{
    ULONG_PTR base = (ULONG_PTR)Bar->Base;
    ULONG_PTR pp = (ULONG_PTR)Processing;
    return base && pp >= base && Bar->Length >= 8u &&
        pp - base <= Bar->Length - 8u && !(pp & 3u);
}

static NTSTATUS PujjoAdspDiscover(WDFDEVICE Device, WDFCMRESLIST Raw, WDFCMRESLIST Translated)
{
    PJ_ADSP_INTERFACE_V1 bus = {0};
    PJ_ADSP_BAR hda = {0}, dsp = {0};
    PVOID pp = NULL;
    WDFKEY key;
    DECLARE_CONST_UNICODE_STRING(name, L"PujjoAdspDiscovery");
    DECLARE_CONST_UNICODE_STRING(pending, L"schema=1;state=incomplete");
    WCHAR report[384];
    UNICODE_STRING value;
    ULONG methods = 0;
    BOOLEAN resourcesQueried = FALSE;
    BOOLEAN ppContained = FALSE, dspSpan = FALSE;
    NTSTATUS resources = STATUS_NOT_SUPPORTED;
    UNREFERENCED_PARAMETER(Raw);
    UNREFERENCED_PARAMETER(Translated);

    if (!PujjoBoardIdentityMatches()) return STATUS_NOT_SUPPORTED;
    NTSTATUS status = WdfDeviceOpenRegistryKey(Device, PLUGPLAY_REGKEY_DEVICE,
        KEY_SET_VALUE, WDF_NO_OBJECT_ATTRIBUTES, &key);
    if (!NT_SUCCESS(status)) return status;

    /* Avoid presenting a previous run as current if the query is interrupted. */
    status = WdfRegistryAssignUnicodeString(key, &name, &pending);
    if (!NT_SUCCESS(status)) {
        WdfRegistryClose(key);
        return status;
    }

    NTSTATUS query = WdfFdoQueryForInterface(Device, &PujjoAdspInterfaceGuid, &bus.Header,
        (USHORT)sizeof(bus), 1, NULL);
    if (query == STATUS_SUCCESS) {
        if (bus.Header.Version == 1 && bus.Header.Size == sizeof(bus) &&
            bus.Header.Context && bus.Header.InterfaceReference && bus.Header.InterfaceDereference &&
            bus.ControllerDeviceId == PJ_ADSP_CONTROLLER_ID) {
            methods = (bus.GetResources ? 1u : 0u) |
                (bus.SetPowerState ? 2u : 0u) |
                (bus.RegisterInterrupt && bus.UnregisterInterrupt ? 4u : 0u) |
                (bus.GetRenderStream && bus.GetCaptureStream && bus.FreeStream ? 8u : 0u) |
                (bus.PrepareDsp && bus.CleanupDsp && bus.TriggerDsp && bus.StreamPosition ? 16u : 0u) |
                (bus.EnableSpib && bus.DisableSpib ? 32u : 0u);
            if (bus.GetResources) {
                resourcesQueried = TRUE;
                /* In the audited implementation this copies metadata only.
                 * Do not request the borrowed PCI interface or NHLT pointer. */
                resources = bus.GetResources(bus.Header.Context, &hda, &dsp, &pp, NULL, NULL);
                if (resources == STATUS_SUCCESS) {
                    ppContained = PujjoAdspContainsPp(&hda, pp);
                    dspSpan = dsp.Base != NULL && dsp.Length >= 0xa1000u;
                } else {
                    hda.Length = dsp.Length = 0;
                }
            }
        }
        if (bus.Header.Size >= sizeof(INTERFACE) && bus.Header.InterfaceDereference)
            bus.Header.InterfaceDereference(bus.Header.Context);
    }

    status = RtlStringCchPrintfW(report, RTL_NUMBER_OF(report),
        L"schema=1;state=complete;query=0x%08lX;version=%u;size=%u;controller=0x%04X;"
        L"methods=0x%02lX;resourcesQueried=%u;resources=0x%08lX;"
        L"hdaBytes=%lu;dspBytes=%lu;ppContained=%u;ipc4DspSpan=%u;bootAuthorized=0",
        (ULONG)query, (unsigned int)bus.Header.Version, (unsigned int)bus.Header.Size, (unsigned int)bus.ControllerDeviceId,
        methods, (unsigned int)resourcesQueried, (ULONG)resources, hda.Length, dsp.Length,
        (unsigned int)ppContained, (unsigned int)dspSpan);
    if (NT_SUCCESS(status)) {
        RtlInitUnicodeString(&value, report);
        status = WdfRegistryAssignUnicodeString(key, &name, &value);
    }
    WdfRegistryClose(key);
    return status;
}

static NTSTATUS PujjoAdspAdd(WDFDRIVER Driver, PWDFDEVICE_INIT DeviceInit)
{
    WDF_PNPPOWER_EVENT_CALLBACKS callbacks;
    WDFDEVICE device;
    UNREFERENCED_PARAMETER(Driver);

    if (!PujjoAdspMatchesChild(DeviceInit)) return STATUS_NOT_SUPPORTED;
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&callbacks);
    callbacks.EvtDevicePrepareHardware = PujjoAdspDiscover;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &callbacks);
    return WdfDeviceCreate(&DeviceInit, WDF_NO_OBJECT_ATTRIBUTES, &device);
}

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG config;
    WDF_DRIVER_CONFIG_INIT(&config, PujjoAdspAdd);
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES,
        &config, WDF_NO_HANDLE);
}
