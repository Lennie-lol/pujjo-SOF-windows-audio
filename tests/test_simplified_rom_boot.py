#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""Compile the production ROM shutdown coordinator against fault-injected I/O."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile
import xml.etree.ElementTree as ET

root = Path(__file__).resolve().parents[1]
driver = root / "src/driver"
project = ET.parse(root / "pujjo_rom_boot.vcxproj")
units = {n.get("Include").rsplit("\\", 1)[-1] for n in project.findall(".//{*}ClCompile")
         if n.get("Include")}
assert units == {"Driver.c", "Device.c", "Loader.c", "Hw.c", "Ipc.c",
                 "PujjoIpc4Protocol.c", "PujjoDmaPlan.c", "PujjoBoardId.c", "PujjoBoardGuard.c"}
assert not project.findall(".//{*}None")
for definitions in project.findall(".//{*}PreprocessorDefinitions"):
    assert {"PUJJO_SIMPLIFIED_ROM_BOOT", "PUJJO_DMIC_ROM_BOOT_CANDIDATE",
            "PUJJO_DMIC_ENUMERATION_CANDIDATE"} <= set(definitions.text.split(";"))

loader = (driver / "Loader.c").read_text()
coordinator = "NTSTATUS SofFinishRomBoot(" + loader.split("NTSTATUS SofFinishRomBoot(", 1)[1].split("\n}", 1)[0] + "\n}\n"
assert "return FALSE;" in loader.split("static BOOLEAN SofPlatformDmaQualified(", 1)[1].split("\n}", 1)[0]
assert "return STATUS_NOT_SUPPORTED;" in loader.split("static NTSTATUS SofAcquirePlatformRomDrainLease(", 1)[1].split("\n}", 1)[0]
boot = loader.split("NTSTATUS\nSofStartFirmwareBoot(", 1)[1]
assert (boot.index("if (!SofPlatformDmaQualified(Ctx))")
        < boot.index("SofBeginDmaJournal(Ctx)")
        < boot.index("SofPrepareRomDmaAdapter(Ctx)")
        < boot.index("SofAllocateOwnedDmaBuffer(Ctx"))
stage_failure = boot.split("stage_failed:", 1)[1].split("boot_failed:", 1)[0]
assert (stage_failure.index("SofFreeDmaBuffer")
        < stage_failure.index("SofCloseDmaPublicationGate")
        < stage_failure.index("SofReleaseRomDmaAdapter"))
entry = (driver / "Driver.c").read_text().split("\nDriverEntry(", 1)[1].split("#else", 1)[0]
assert "return STATUS_NOT_SUPPORTED;" in entry

shim = r"""
#include <assert.h>
#include <string.h>
#define PUJJO_SIMPLIFIED_ROM_BOOT
#include "PujjoRomDmaLayout.h"
typedef int NTSTATUS, BOOLEAN, KIRQL, LONG;
#define TRUE 1
#define FALSE 0
#define STATUS_SUCCESS 0
#define STATUS_DEVICE_REMOVED -1
#define STATUS_DEVICE_NOT_READY -2
#define STATUS_DEVICE_PROTOCOL_ERROR -3
#define STATUS_IO_DEVICE_ERROR -4
#define SOF_FW_BOOT_COMPLETE 1
#define SOF_DMA_JOURNAL_OPEN 8
typedef struct { BOOLEAN Published, RestorePending, Data; } ICCMAX;
typedef struct {
    BOOLEAN RomBootShutdownComplete, IrqMaskNeeded, IrqArmed, IpcFaulted, IpcTxBusy;
    BOOLEAN BootDmaStopUnconfirmed, AudioDmaFaulted, DspNeedsPowerDown;
    BOOLEAN RomFlushPositionAwaitingDrain, RomDmaAwaitingDrain, removed;
    int FwState, IpcLock, DmaPublicationState, slots;
    ICCMAX RomIccmax;
} CTX, *PSOF_DEVICE_CONTEXT;
static char calls[24];
static unsigned used;
static int fail_at;
static int step(char event) {
    calls[used++] = event;
    calls[used] = 0;
    return fail_at == event ? STATUS_IO_DEVICE_ERROR : STATUS_SUCCESS;
}
static void SofCloseDmaPublicationGate(CTX *c) { (void)c; step('C'); }
static int SofIpcDisableInterrupts(CTX *c) { (void)c; return step('I') == STATUS_SUCCESS; }
static void SofIpcQuiesce(CTX *c) { step('Q'); c->FwState = 0; }
static void KeAcquireSpinLock(int *lock, int *irql) { (void)lock; *irql = 0; }
static void KeReleaseSpinLock(int *lock, int irql) { (void)lock; (void)irql; }
static int InterlockedCompareExchange(int *p, int value, int expected) {
    assert(value == 0 && expected == 0); return *p;
}
static int SofDeviceRemoved(CTX *c) { return c->removed; }
static int SofStopIccmaxDma(CTX *c, ICCMAX *d) {
    assert(d == &c->RomIccmax);
    int status = step('S');
    if (!status) d->Published = d->RestorePending = 0;
    return status;
}
static int SofPowerDownDsp(CTX *c) {
    int status = step('P');
    if (!status) c->DspNeedsPowerDown = 0;
    return status;
}
static int SofDmaPublishedSlots(CTX *c) { return c->slots; }
static void SofRetryRetainedDma(CTX *c) { step('T'); c->slots = 0; }
static int SofRestoreBootController(CTX *c) { (void)c; return step('R'); }
static int SofRomFlushHdaPipelines(CTX *c) { (void)c; return step('F'); }
static int SofVerifyBootControllerIdle(CTX *c) { (void)c; return step('A'); }
static int SofRomDrainAndRelease(CTX *c) {
    int status = step('D');
    if (!status) c->RomDmaAwaitingDrain = c->RomFlushPositionAwaitingDrain = 0;
    return status;
}
static int SofReleaseRomDmaAdapter(CTX *c) {
    assert(!c->RomDmaAwaitingDrain && !c->RomFlushPositionAwaitingDrain && !c->slots);
    return step('U');
}
static void SofLogBreadcrumb(const char *msg) { (void)msg; step('L'); }
"""
cases = r"""
static CTX session(void) {
    CTX c = {0};
    c.IrqArmed = c.DspNeedsPowerDown = c.RomFlushPositionAwaitingDrain = c.RomDmaAwaitingDrain = 1;
    c.RomIccmax.Data = 1;
    c.DmaPublicationState = SOF_DMA_JOURNAL_OPEN;
    c.FwState = SOF_FW_BOOT_COMPLETE;
    used = 0;
    fail_at = 0;
    return c;
}
int main(void) {
    assert(SOF_RETAINED_DMA_RECORDS == 2);
    assert(pj_rom_dma_record(7, 0) == 0 && pj_rom_dma_record(7, 7) == 1);
    assert(pj_rom_dma_record(7, 3) == 2 && pj_rom_dma_record(30, 30) == 2);
    CTX c = session();
    assert(SofFinishRomBoot(&c, TRUE) == 0 && c.RomBootShutdownComplete);
    assert(!strcmp(calls, "CIQSPRFADUL"));
    used = 0;
    assert(SofFinishRomBoot(&c, FALSE) == 0 && !strcmp(calls, "C"));
    c = session(); c.removed = 1;
    assert(SofFinishRomBoot(&c, FALSE) == STATUS_DEVICE_REMOVED && !strcmp(calls,"CIQ"));
    c = session(); c.DmaPublicationState = 0;
    assert(SofFinishRomBoot(&c, FALSE) == STATUS_DEVICE_NOT_READY && !strcmp(calls,"CIQ"));
    c = session(); fail_at = 'I';
    assert(SofFinishRomBoot(&c, FALSE) == STATUS_DEVICE_NOT_READY && !strcmp(calls,"CIQ"));
    c = session(); c.slots = 1u << 7;
    assert(SofFinishRomBoot(&c, FALSE) == STATUS_DEVICE_NOT_READY && !strcmp(calls,"CIQSTP"));
    c = session(); fail_at = 'F';
    assert(SofFinishRomBoot(&c, TRUE) == STATUS_IO_DEVICE_ERROR && !strcmp(calls,"CIQSPRF"));
    c = session(); fail_at = 'D';
    assert(SofFinishRomBoot(&c, TRUE) == STATUS_IO_DEVICE_ERROR && !strcmp(calls,"CIQSPRFAD"));
    assert(c.RomDmaAwaitingDrain && !c.RomBootShutdownComplete);
    c = session(); fail_at = 'U';
    assert(SofFinishRomBoot(&c, TRUE) == STATUS_IO_DEVICE_ERROR && !strcmp(calls,"CIQSPRFADU"));
    assert(!c.RomBootShutdownComplete);
    c = session(); c.RomDmaAwaitingDrain = c.RomFlushPositionAwaitingDrain = 0;
    assert(SofFinishRomBoot(&c, FALSE) == 0 && !strcmp(calls,"CIQSPRU"));
    c = session(); c.IpcFaulted = 1;
    assert(SofFinishRomBoot(&c, TRUE) == STATUS_DEVICE_PROTOCOL_ERROR && !strcmp(calls,"CIQSPRFADU"));
    assert(!c.RomBootShutdownComplete);
    return 0;
}
"""

with tempfile.TemporaryDirectory(prefix="pujjo_rom_shutdown_") as tmp:
    source = Path(tmp) / "shutdown.c"
    exe = Path(tmp) / ("shutdown.exe" if os.name == "nt" else "shutdown")
    source.write_text(shim + coordinator + cases)
    subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
                    *shlex.split(os.environ.get("CFLAGS", "")), "-I", str(driver),
                    str(source), "-o", str(exe)], check=True, timeout=60)
    subprocess.run([str(exe)], check=True, timeout=10)
print("PASS: compile-only ROM project, fixed ownership, shutdown ordering and fault injection")
