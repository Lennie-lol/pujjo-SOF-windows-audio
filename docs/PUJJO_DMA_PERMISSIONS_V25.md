# Pujjo V25: directional DMA mapping admission

Based on V24 (28cb2d9). The guarded firmware-only candidate remains
compile-only. This diagnostic is not an active DMA or recording driver.

## Mapping policy

The noncached owned-MDL allocator now requests
`CommonBufferConfigTypeHardwareAccessPermissions` via
`CreateCommonBufferFromMdl`. The WDF transfer direction is translated
to hardware permissions, not CPU permissions. A failed request is fatal
to the allocation; there is no unrestricted retry or PFN fallback.

| Owner | Device access |
| --- | --- |
| SD7 firmware payload | Read only |
| SD7 firmware BDL | Read only |
| SD0 ICCMAX target | Write only |
| SD0 ICCMAX BDL | Read only |
| DMIC capture ring | Write only |
| DMIC capture BDL | Read only |
| HDA position buffer | Write only |

The HDA controller consumes descriptors and playback samples and writes
capture samples and position updates. This is the intended access policy;
actual firmware/controller behavior is not established by host testing.

Microsoft documents that read-only and write-only common buffer
configurations require DMA remapping and that unsupported configurations
fail buffer creation. A successful response therefore gives stronger
evidence than an available IOMMU domain mask. It is not proof of device
silence, isolation against every conceivable platform access, or drain.

## New physical diagnostic, 0.0.25.0

The existing isolated DMA preflight now has its own new INF version
and artifact name, preserving the previously signed v9.2 identity.
The INF opts this PDO into DMA remapping. The pinned firmware image,
DMIC profile and module budgets are verified first. After both BARs are
unmapped, the legacy six-buffer WDF admission baseline runs, followed by
seven independently owned directional MDL buffers. All seven coexist;
the firmware payload is copied and checked using the CPU. Each map
is released through the exact adapter that created it, before freeing
the backing pages and deleting the enabler. No DMA address is published.

The package is unsigned CI output. Review its source, revision, digest,
catalog membership, forced-safe defaults and local test signing before
any controlled diagnostic run. Do not install the compile-only ROM
candidate. Keep existing recovery packages, keep oem89.inf disabled
until the verified diagnostic procedure, and preserve the original logs.
Do not enable PortCls, audio endpoints, firmware execution, or DMA.

For a one-shot diagnostic on the exact Pujjo rev3, collect the complete
driver log including seven `[DMA-permissions]` entries with status
0x00000000, the seven-owner stage success, cleanup breadcrumb, WDF
created/destroyed counts, and final disabled/stopped/disarmed state.
The first rejected permission or adapter must stop staging, with reverse
cleanup and no unrestricted fallback. Do not rerun by weakening permissions.
The diagnostic may legitimately report unsupported on a device for which
Windows does not enable DMA remapping.

## What this does not prove

The original V17 physical run found no supported bus reset type, no
PCIe FLR capability and no device D3cold support. V24 stages distinct
owners before MMIO. V25 additionally narrows device access. None
establishes that outstanding DMA transactions have drained or the original
logical mapping remains valid through surprise removal, failed start,
orderly stop or rebalance. Both platform admission gates remain unchanged.
An active ROM-only test still requires the separate qualified lifetime
and drain contract. Do not confuse successful mappings with firmware
entry, FW_READY or microphone capture.

## Tests

Host mocks assert the exact permissions and original adapter for all
seven owners, both controller address widths, unsupported permissions
with no fallback, missing adapter APIs, all injected allocation and
mapping failures, malformed spans, and unmap-before-page-free ordering.
These tests do not exercise physical VT-d, firmware or audio hardware.

References:
- https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/ns-wdm-dma_common_buffer_extended_configuration
- https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/ne-wdm-dma_common_buffer_extended_configuration_access_type
- https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nc-wdm-pcreate-common-buffer-from-mdl
- https://learn.microsoft.com/en-us/windows-hardware/drivers/pci/enabling-dma-remapping-for-device-drivers
- https://www.intel.com/content/dam/www/public/us/en/documents/product-specifications/high-definition-audio-specification.pdf
