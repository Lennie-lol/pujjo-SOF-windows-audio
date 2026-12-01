# Pujjo v0.0.17.0 — read-only power and ACPI evidence

The v15 physical snapshot established a cold-idle controller with zero reset
types advertised. v16 implemented noncached MDL-backed candidate DMA, but the
independent platform-admission gate still refuses boot. v17 does not change
that gate or enable a DSP, stream, microphone, speaker or codec.

## New kernel evidence

The same one-shot ROM readiness build now queries
`GUID_D3COLD_SUPPORT_INTERFACE` after both BARs have been unmapped. Only
`GetD3ColdCapability` and `GetBusDriverD3ColdSupport` are invoked; the acquired
interface reference is released immediately. The existing reset query remains
an observation only. The diagnostic does not enable D3cold or request reset,
register IRQs, allocate DMA, publish a descriptor, or load firmware.

Record the entire `[D3cold]` line with its interface status, size/version and
each individual callback's NTSTATUS and value. Values 0 and 1 mean unsupported
and supported, respectively, only on STATUS_SUCCESS; 2 means unknown. Neither
an affirmative capability nor the earlier idle register snapshot proves that
posted writes or reads have drained or that the HAL mapping survives removal.

## Separate user-mode ACPI evidence (no driver installation needed)

On the physical Google Pujjo rev3, run the accompanying script from PowerShell:

```powershell
.\ReadOnly-PujjoPowerAcpiEvidence.ps1 -OutputDirectory "$HOME\Downloads\Pujjo-v17-PowerACPI"
```

This uses Windows' ACPI firmware-table provider, checks table header lengths
and checksums, lists all advertised table signatures, and records the first
retrievable DSDT, SSDT, FACP and DMAR table for offline review. It does not
evaluate ACPI methods or read raw physical memory. The script creates a new
local directory; review the output before sharing it. Only the target
controller's PnP identity/location and firmware version are collected.

Windows returns only the **first** instance of a repeated ACPI signature.
A missing table or AML name is not proof of absence. If the inventory contains
multiple SSDTs, use a separately reviewed, read-only complete ACPI dump for
offline disassembly. With ACPICA iASL, resolve the DSP's PCI 00:1f.3 / ACPI
namespace to its actual device (via `_ADR` and the parent path), then inspect
the scoped `_RST`, `_PRR`, `_PR3`, `_PR0`, `_PS3`, `_PS0`, and associated
power resources. Do not call the methods or infer their presence from an AML
byte-string search. A definition in another device is not a DSP reset method.

## Admission and recovery

The package is unsigned, uses the same forced-safe INF defaults and existing
durable canary disarm, and requires exact package/revision verification, local
signing and recovery review before any hardware diagnostic run. Preserve the
last known signed fallback. For this read-only run, retain reset, D3cold,
cold-idle, persistent disarm and unload logs. No new DMA ownership admission
is granted on any query outcome.

A supported reset/power capability is a lead only. A documented mechanism
must still prevent new DMA, ensure completion of prior transactions, and
preserve mapping/backing ownership through failed start, rebalance and
surprise removal before ROM execution can be admitted.

References:
- [D3cold support interface](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/ns-wdm-_d3cold_support_interface)
- [Capability callback contract](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nc-wdm-get_d3cold_capability)
- [ACPI table enumeration and duplicate limitations](https://learn.microsoft.com/en-us/windows/win32/api/sysinfoapi/nf-sysinfoapi-enumsystemfirmwaretables)
- [GetSystemFirmwareTable](https://learn.microsoft.com/en-us/windows/win32/api/sysinfoapi/nf-sysinfoapi-getsystemfirmwaretable)
- [v16 DMA safety blocker](PUJJO_ROM_BOOT_V16.md)
