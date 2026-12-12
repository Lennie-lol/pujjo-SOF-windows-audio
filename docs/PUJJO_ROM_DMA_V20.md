# Pujjo v0.0.20 — checked orderly HDA pipeline flush (compile-only)

## Scope

Continue PR #29 after v19. The v17 physical evidence remains the baseline:
Google Pujjo rev3, MrChromebox-2609.0, Intel 8086:54c8, cold idle passed,
zero supported bus reset types, no PCIe/FLR advertisement, no device D3cold.
No new read-only hardware run is needed. Keep oem89.inf disabled.

Intel HD Audio Specification rev. 1.0a, sections 3.3.7 (GCTL), 3.3.10
(GSTS) and the DMA position base registers, define a controller pipeline
flush for orderly power-state transitions. It requires a valid DMA
position buffer address and stopped streams; periodic position reporting
need not be enabled. The FSTS bit reports completion (write-one-to-clear).
FCNTRL is expected to clear on Intel's completion acknowledgement.
This is useful controller-local evidence; it is not a Pujjo-specific
contract for draining all cAVS DMA and maintaining Windows IOMMU
mappings through device loss.

## Code changes

* The guarded ROM candidate allocates a separate, page-aligned noncached
  MDL-backed position buffer using the Windows DMA adapter. Its address
  is programmed with DPBE disabled before either stream is configured,
  after a cold ownership audit and only while publication admission is
  open. The driver records the position mapping's independent outstanding
  obligation before either address-half write. An incomplete setup
  retains the potentially exposed backing rather than guessing.
* Before requesting FCNTRL, the coordinator closes publication, confirms
  both descriptors detached, masks/drains IPC, parks DSP cores and restores
  owned controller controls. The existing cold audit now accepts only the
  exact expected position base pair for this narrow shutdown operation.
  Stopped foreign descriptors, processing routes and ring bases are not
  cleared to acquire ownership. Stale FSTS is rejected rather than erased.
* Poll at PASSIVE_LEVEL, at most 1000 iterations and one second elapsed.
  Require newly observed FSTS and FCNTRL clear, still-matching GCTL and
  position base, readable MMIO and the original live lease. A new audit
  precedes acknowledging only the owned FSTS bit and clearing the expected
  position base; a final cold audit follows the clears. Failed initial
  audit, timeout, replacement or loss cannot trigger a second flush.
* The orderly success path and boot rollback invoke the same routine;
  D0 exit may observe a previously completed flush but cannot repeat a
  failed one. Failed setup before publication releases its unpublished
  allocation. All potentially exposed position/stream owners remain pinned
  by software, including after verified FSTS and zero bases. ReleaseHardware
  and D0Exit still report incomplete when any obligation remains.

## Validation and limitations

The production-source MMIO test covers completion, no acknowledgement,
FSTS without FCNTRL clear, FCNTRL clear without FSTS, stale FSTS, dropped
base write, replaced base, foreign running stream, loss/invalidation,
dropped W1C acknowledgement and no retry. The position buffer fixture
uses a nonzero upper address. The one-shot shutdown coordinator tests
check failure propagation and that an independent position obligation
prevents success. Host mocks do not exercise real HDA/ICCMAX/DSP DMA.

Windows FlushAdapterBuffersEx is a cache-coherence operation after transfer
completion, not a substitute for hardware drain; calling it before the
DMA has completed is undefined. The HDA flush does not establish that
posted writes and outstanding reads on all cAVS paths have drained, nor
does it guarantee that Windows will retain the adapter and its device-visible
addresses through surprise removal or rebalance. A software-held MDL
does not reserve an IOMMU logical address. Do not clear the drain ledger
on FSTS, and do not infer support from an idle controller.

Both DriverEntry and SofPlatformDmaQualified admission gates remain
unchanged. v20 is a source checkpoint, not a hardware package.
CI's existing ROM-readiness artifact retains the v17 diagnostic identity.

## Next physical boot

Obtain the missing Pujjo-specific platform lifetime/drain contract,
integrate it with this checked orderly shutdown and the no-MMIO loss path,
and review admission before issuing a firmware-only package. Require
ROM validation, firmware entry, FW_READY, exact pinned 2.12.0.1 version,
controller flush, verified platform drain, and release of all five
published mappings (two stream pairs plus position). Do not activate an
audio child.

References:
- [Intel HD Audio specification rev. 1.0a](https://www.intel.com/content/dam/www/public/us/en/documents/product-specifications/high-definition-audio-specification.pdf).
- [Intel 9 Series PCH datasheet, corroborating FCNTRL/FSTS semantics](https://www.intel.com/content/dam/www/public/us/en/documents/datasheets/9-series-chipset-pch-datasheet.pdf).
  This is not an Alder Lake-N platform drain specification.
- [Microsoft FlushAdapterBuffersEx](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nc-wdm-pflush_adapter_buffers_ex).
- [Microsoft handling IRP_MN_SURPRISE_REMOVAL](https://learn.microsoft.com/en-us/windows-hardware/drivers/kernel/handling-an-irp-mn-surprise-removal-request).
- [v18 platform review](PUJJO_ROM_DMA_V18.md) and [v19 ownership lifecycle](PUJJO_ROM_DMA_V19.md).
