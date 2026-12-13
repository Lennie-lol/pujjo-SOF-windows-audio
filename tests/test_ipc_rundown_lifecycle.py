#!/usr/bin/env python3
"""Static regression checks for IPC rundown initialization and closure ordering."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
IPC = (ROOT / "src/driver/Ipc.c").read_text(encoding="utf-8")


def function_body(source, name):
    start = source.index(name + "(")
    opening = source.index("{", start)
    depth = 1
    for end in range(opening + 1, len(source)):
        if source[end] == "{":
            depth += 1
        elif source[end] == "}":
            depth -= 1
            if depth == 0:
                return source[opening + 1:end]
    raise AssertionError(f"unterminated function: {name}")


initialize = function_body(IPC, "SofIpcInitialize")
resources_ready = initialize.index("RtlZeroMemory(Ctx->ReplyBuffer")
open_rundown = min(
    initialize.index("ExInitializeRundownProtection("),
    initialize.index("ExReInitializeRundownProtection("),
)
assert resources_ready < open_rundown
assert initialize.index("InterlockedExchange(&Ctx->IpcRundownReady, FALSE)") < initialize.index("ExAllocatePool2(")
assert initialize.index("if (!Ctx->ReplyBuffer)") < resources_ready
assert initialize.index("return STATUS_INSUFFICIENT_RESOURCES;") < open_rundown
assert "Ctx->ReplyBuffer || (Ctx->IpcRundownInitialized && !Ctx->IpcRundownClosed)" in initialize
assert initialize.index("ExReInitializeRundownProtection(") < initialize.index("Ctx->IpcRundownClosed = FALSE;")
assert initialize.index("ExInitializeRundownProtection(") < initialize.index("Ctx->IpcRundownInitialized = TRUE;")
assert initialize.index("ExReInitializeRundownProtection(") < initialize.index("InterlockedExchange(&Ctx->IpcRundownReady, TRUE)")
assert initialize.index("ExInitializeRundownProtection(") < initialize.index("InterlockedExchange(&Ctx->IpcRundownReady, TRUE)")

acquire = function_body(IPC, "SofIpcAcquireRundown")
assert acquire.index("IpcRundownReady") < acquire.index("ExAcquireRundownProtection(")
assert IPC.count("ExAcquireRundownProtection(") == 1

quiesce = function_body(IPC, "SofIpcQuiesce")
assert "!Ctx->IpcRundownInitialized || !Ctx->ReplyBuffer" in quiesce
assert quiesce.index("InterlockedExchange(&Ctx->IpcRundownReady, FALSE)") < quiesce.index("ExWaitForRundownProtectionRelease(")
assert "if (!Ctx->IpcRundownClosed)" in quiesce
assert quiesce.index("ExWaitForRundownProtectionRelease(") < quiesce.index("Ctx->IpcRundownClosed = TRUE;")

cleanup = function_body(IPC, "SofIpcCleanup")
assert cleanup.index("SofIpcQuiesce(Ctx)") < cleanup.index("ExFreePoolWithTag(Ctx->ReplyBuffer")

DEVICE = (ROOT / "src/driver/Device.c").read_text(encoding="utf-8")
prepare = function_body(DEVICE, "SofEvtDevicePrepareHardware")
release = function_body(DEVICE, "SofEvtDeviceReleaseHardware")
d0_entry = function_body(DEVICE, "SofEvtDeviceD0Entry")
d0_exit = function_body(DEVICE, "SofEvtDeviceD0Exit")
assert "SofIpcInitialize(ctx)" in prepare
assert release.index("SofIpcCleanup(ctx)") < release.index("SofUnmapPreparedBars(ctx)")
assert "SofIpcQuiesce(ctx)" in d0_exit
assert "initialFwState != SOF_FW_BOOT_NOT_STARTED" in d0_entry
assert "SofIpcInitialize(" not in d0_entry

send = function_body(IPC, "SofIpcSendMessage")
assert "SofIpcAcquireRundown(Ctx)" in send
assert "SofIpcAcquireRundown(Ctx)" in function_body(IPC, "SofIpcGetBootFirmwareVersion")

print("PASS: IPC rundown opens only after initialization and closes/reopens in lifecycle order")
