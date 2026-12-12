# Pujjo v0.0.19 — persistent boot DMA owners (compile-only)

## Purpose and baseline

Continue PR #29 from v18 (deb70dd). Do not repeat the physical ROM-readiness
test: v17 on Google Pujjo rev3, MrChromebox-2609.0, 8086:54c8, established
cold idle, zero supported reset types, no advertised PCIe/FLR and no device
D3cold support. The last installed diagnostic is disabled oem89.inf (v17).
The v18 review remains applicable: an idle descriptor is not a drain proof.

## Implementation

v18 moved exposed buffers to retained slots during rollback. A rejected
transfer could leave the only mapping and MDL records on the returning
boot stack. v19 instead binds an empty original device-context slot
before allocation. The one-shot coordinator owns these slots throughout
allocation, setup, stop and any retry.

* Resolve the code-loader slot from the verified HDA geometry (SD7 for
  this board). Reject occupied/previously exposed slots, including
  partially present allocation identities. The guarded ROM setup rejects
  a caller attempting to publish a stack-owned pair.
* Allocate the firmware payload and its BDL directly in that slot.
  Allocate the ICCMAX target and BDL in the selected capture slot (SD0).
  ICCMAX local state aliases these records; no late copy or ownership
  transfer is needed on either boot success or failure.
* Claim the loader descriptor before asserting SRST, and set the pair's
  conservative Published flags then. Even a failed first reset is
  handled as outstanding ownership. Check shared controller state before
  reset and again afterward; if it changed, revoke detach authority and
  do not overwrite it or reset the descriptor again.
* Track SPIB writes independently from PP and INT bits. Rollback must
  not clear unacquired controls; an unreadable or uncleared SPIB credit
  remains recorded and blocks successful controller restoration.
* Unpublished partial allocations can be released. The guarded ROM
  variant never frees either exposed pair after descriptor detach;
  even a successful retry leaves the drain obligation. Ordinary
  diagnostic/preflight paths remain non-publishing.

These are improvements in software ownership, not extension of kernel
DMA adapter lifetime. The records are still in a WDF device context.
A late PnP teardown may destroy that context. No query-remove veto, error
return from ReleaseHardware, or software reference is a substitute for
a platform-supported DMA drain. In particular, surprise removal need not
provide an orderly stop first.

## Validation

The existing ICCMAX production-source host fixture now covers occupied
and drain-only slots, partial allocation failure and exactly-once cleanup,
stack-owner rejection, early SD7 SRST failure, dropped BDL write, foreign
PP change, descriptor detach and surprise-loss retry. Existing registry
journal, controller ownership, read-only and interrupt tests remain
enabled. These are mocked MMIO and allocation tests, not physical proof.

## Admission and next test

Keep both the DriverEntry compile-only gate and SofPlatformDmaQualified
hard gate. The source version is v0.0.19; no v19 installable or signed
hardware package is defined. Any ROM-readiness artifact staged by CI
still has v17 diagnostic identity and must not be treated as a new
physical test.

The prerequisite remains a documented, Pujjo-applicable mechanism to
block new DMA, drain outstanding reads and posted writes and retain
logical mappings until that completion across failure, stop, rebalance
and surprise removal. Once implemented and verified, the first physical
test is firmware-only: ROM validation, FW_ENTERED, FW_READY, exact
2.12.0.1 version response, then verified shutdown and DMA release.
No audio endpoint should be activated until that test passes.

References:
- Microsoft [EvtDeviceReleaseHardware](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdfdevice/nc-wdfdevice-evt_wdf_device_release_hardware)
  (called after PrepareHardware even on failure).
- Microsoft [Surprise-removal sequence](https://learn.microsoft.com/en-us/windows-hardware/drivers/wdf/surprise-removal-sequence)
  and [IRP_MN_SURPRISE_REMOVAL](https://learn.microsoft.com/en-us/windows-hardware/drivers/kernel/handling-an-irp-mn-surprise-removal-request).
- Microsoft [MDL-backed common buffer](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nc-wdm-pcreate-common-buffer-from-mdl).
- [v18 platform review](PUJJO_ROM_DMA_V18.md).
