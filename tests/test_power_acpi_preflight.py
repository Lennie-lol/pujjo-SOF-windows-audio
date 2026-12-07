#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""Run the production D3cold query against host interface/fault fixtures."""
from pathlib import Path
import os
import shlex
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
device = (root / "src/driver/Device.c").read_text()
begin = device.index("static VOID SofLogD3ColdCapability(")
probe = device[begin:device.index("\n}", begin) + 2]
for bad in ("SetD3ColdSupport(", "DeviceReset(", "writel(", "WRITE_REGISTER_",
            "WdfDmaEnablerCreate", "SofStartFirmwareBoot", "SofBeginDmaJournal"):
    assert bad not in probe, bad
branch = device.split("A physical read-only pre-DMA milestone", 1)[1].split("#else", 1)[0]
assert branch.index("SofUnmapPreparedBars(ctx)") < branch.index("SofLogD3ColdCapability(Device)")
assert "SofLogResetCapability(Device)" in branch
assert "SofLogD3ColdCapability(Device)" in branch.split("#ifdef PUJJO_DMIC_ROM_PREFLIGHT")[-1]
collector = (root / "scripts/ReadOnly-PujjoPowerAcpiEvidence.ps1").read_text()
for required in ("EnumSystemFirmwareTables", "GetSystemFirmwareTable", "first-instance-only",
                 "Pujjo rev3", "checksum invalid", "Get-FileHash", "DEVPKEY_Device_LocationPaths"):
    assert required in collector, required
for bad in ("IOCTL_ACPI_EVAL", "SetD3ColdSupport(", "pnputil", "Disable-PnpDevice",
            "Set-ItemProperty", "Invoke-WebRequest", "WriteFile("):
    assert bad not in collector, bad
stage = (root / "scripts/Stage-PujjoDspBootDiagnostic.ps1").read_text()
assert "ReadOnly-PujjoPowerAcpiEvidence.ps1" in stage and "PUJJO_ROM_BOOT_V17.md" in stage
assert "D3cold device and bus capability queries only" in stage

fixture = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef void VOID;
typedef uint32_t ULONG;
typedef uint8_t BOOLEAN;
typedef int NTSTATUS;
typedef void *WDFDEVICE;
#define FALSE 0
#define NT_SUCCESS(s) ((s)>=0)
#define STATUS_SUCCESS 0
#define STATUS_NOT_SUPPORTED (-1)
#define STATUS_DEVICE_CONFIGURATION_ERROR (-2)
#define D3COLD_SUPPORT_INTERFACE_VERSION 1
typedef struct {
    unsigned short Size, Version;
    void *Context;
    void (*InterfaceReference)(void *);
    void (*InterfaceDereference)(void *);
    void (*SetD3ColdSupport)(void);
    void (*GetIdleWakeInfo)(void);
    NTSTATUS (*GetD3ColdCapability)(void *, BOOLEAN *);
    NTSTATUS (*GetBusDriverD3ColdSupport)(void *, BOOLEAN *);
    void (*GetLastTransitionStatus)(void);
} D3COLD_SUPPORT_INTERFACE, *PINTERFACE;
static int GUID_D3COLD_SUPPORT_INTERFACE, ds, bs, dv, bv, qs, mode;
static int queryCalls, deviceCalls, busCalls, derefs;
static char line[256];
static void never(void) { assert(0); }
static void deref(void *ctx) { assert(ctx == &mode); ++derefs; }
static NTSTATUS device_get(void *ctx, BOOLEAN *value) {
    assert(ctx == &mode); ++deviceCalls; *value = dv; return ds;
}
static NTSTATUS bus_get(void *ctx, BOOLEAN *value) {
    assert(ctx == &mode); ++busCalls; *value = bv; return bs;
}
static NTSTATUS WdfFdoQueryForInterface(WDFDEVICE d, int *guid, PINTERFACE p,
                                        unsigned size, unsigned version, void *extra) {
    assert(d == &mode && guid == &GUID_D3COLD_SUPPORT_INTERFACE && extra == NULL);
    assert(size == sizeof(*p) && version == D3COLD_SUPPORT_INTERFACE_VERSION);
    ++queryCalls;
    p->Size = mode == 1 ? 1 : sizeof(*p);
    p->Version = mode == 2 ? 2 : 1;
    p->Context = &mode;
    p->InterfaceDereference = mode == 3 ? NULL : deref;
    p->SetD3ColdSupport = never;
    p->GetIdleWakeInfo = never;
    p->GetLastTransitionStatus = never;
    p->GetD3ColdCapability = mode == 4 ? NULL : device_get;
    p->GetBusDriverD3ColdSupport = mode == 5 ? NULL : bus_get;
    return qs;
}
#define RtlStringCbPrintfA snprintf
static void SofLogBreadcrumb(const char *s) {
    if (strstr(s, "query=")) snprintf(line, sizeof(line), "%s", s);
}
"""
cases = r"""
int main(void) {
    unsigned count = 0;
    for (qs = -1; qs <= 0; qs++)
    for (mode = 0; mode <= 5; mode++)
    for (ds = -1; ds <= 1; ds++)
    for (bs = -1; bs <= 1; bs++)
    for (dv = 0; dv <= 1; dv++)
    for (bv = 0; bv <= 1; bv++) {
        char expected[128];
        int good = (qs == 0 && (mode == 0 || mode == 4 || mode == 5));
        int devCall = good && mode != 4, busCall = good && mode != 5;
        int devStatus = devCall ? ds : (qs == 0 && !good ? -2 : -1);
        int busStatus = busCall ? bs : (qs == 0 && !good ? -2 : -1);
        queryCalls = deviceCalls = busCalls = derefs = 0;
        line[0] = 0;
        SofLogD3ColdCapability(&mode);
        assert(queryCalls == 1 && deviceCalls == devCall && busCalls == busCall);
        assert(derefs == (qs == 0 && mode != 3));
        snprintf(expected,sizeof(expected),
           "device-status=0x%08x device=%u bus-status=0x%08x bus=%u",
           (unsigned)devStatus, (unsigned)(devCall && ds == 0 ? dv : 2),
           (unsigned)busStatus, (unsigned)(busCall && bs == 0 ? bv : 2));
        assert(strstr(line, expected) != NULL);
        assert(strstr(line, "query only.") != NULL);
        ++count;
    }
    printf("PASS: %u D3cold interface/callback combinations; no reset or transition\n", count);
}
"""
with tempfile.TemporaryDirectory() as d:
    p = Path(d) / "probe.c"
    p.write_text(fixture + probe + cases)
    exe = p.with_suffix("")
    subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
                    *shlex.split(os.environ.get("CFLAGS", "")), str(p), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True, timeout=10)
