# Pujjo V26: explicit ROM DMA adapter ownership

Source-only candidate, following the physical V25 test. The V25 signed
package (build revision 333c4f91c6f4f3a5748dccf6884a2d9d3f37a9ee,
installed as oem90.inf) successfully mapped all seven directional MDL
buffers without publishing any address. Its preflight reported six WDF
buffers created and destroyed, seven independently owned backing allocations,
reverse unmap-before-page-free cleanup, and admission status 0x00000000.
The device was disabled, the driver stopped and the safety values were zero.
No device DMA, ROM authentication or firmware execution was tested.

## Implementation

KMDF documents that the DMA adapter returned by WdfDmaEnablerWdmGetDmaAdapter
is borrowed and expires at enabler cleanup. Independent MDLs alone do not
solve that issue. For the compile-only ROM candidate, V26 removes the WDF
DMA enabler and acquires one WDM version-3 bus-master adapter from the
original PDO during PrepareHardware, after discovering the HDA address
width. Directional CreateCommonBufferFromMdl maps still use noncached
backing, and read/write permissions remain mandatory. No raw PFN, unrestricted
mapping, or fallback adapter is allowed. The old isolated V25 diagnostic
and other guarded paths are not switched to this untested direct adapter.

The original adapter is shared by the five ROM owners. The count advances
only on successful allocation and decreases only after freeing the logical
map and backing. A nonempty destination or foreign adapter is rejected.
Before a terminal drain request the count must agree with the exact original
owner vector. Under the future platform lease, all owners must belong to
that adapter before any mapping is released. During ReleaseHardware the
adapter is retired only if the publication gate is closed, no cleanup is
active, the count is zero, all buffer records are empty, and there are no
pending slot or position obligations. An unsupported extension rolls back
its acquisition before any buffer is allocated. PutDmaAdapter is called
once on the original adapter after every owner has been released.

## Critical boundary: still not a qualified lifetime or drain provider

Windows requires PutDmaAdapter on PnP stop after all DMA and buffers have
been released. A direct adapter reference avoids the framework borrowing
problem within the prepared generation; it does not reserve IOVAs across
stop/surprise removal, stop new device DMA, or acknowledge every outstanding
read and posted write. Returning an error from ReleaseHardware is not a
mechanism for keeping a removed device's DMA mapping valid. In a hypothetical
unresolved shutdown the code reports a fault rather than freeing a live
mapping, but this is not a supported production PnP lifetime. Both existing
hardware-admission gates stay false; the ROM driver remains compile-only.
No new hardware package is requested. Keep the existing oem90.inf disabled.

Before enabling physical ROM boot, a supported platform provider must
establish full drain and map validity before the PnP stop boundary, including
failed start and asynchronous surprise removal (or a redesigned OS-managed
DMA abstraction with equivalent semantics). The V25 logs do not prove this.

## Regression coverage

The host fixture compiles both the original allocator and the guarded ROM
variant, checking 32-bit and 64-bit adapter descriptions, failed acquisition
and missing extensions, balanced Get/Put, mapping failure rollback, all five
owners, rejected sixth owner, foreign/occupied owner rejection, refusal to
retire with any live mapping, orphaned owner, cleanup or pending drain, and
exact original owner count. The terminal lease fixture rejects mismatched
counts and stale adapter identities. These are host mocks, not a physical
Windows adapter-lifetime or DMA exercise.

References:
- https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdfdmaenabler/nf-wdfdmaenabler-wdfdmaenablerwdmgetdmaadapter
- https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nf-wdm-iogetdmaadapter
- https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/ns-wdm-_device_description
- https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nc-wdm-pput_dma_adapter
