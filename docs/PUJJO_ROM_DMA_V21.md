# Pujjo v0.0.21: terminal DMA ownership release

**Source checkpoint only. No physical boot authorization.** The guarded
ROM-only build remains compile-only. The physical Pujjo v17
(`oem89.inf`) remains disabled. The existing read-only artifact keeps
its existing identity; there is no new v21 hardware package.

## Platform investigation

The v15/v17 results establish cold controller idle, not transaction
drain. The actual board reports SD0 and SD7 TP set, zero supported bus
reset types, no advertised PCIe FLR capability, D3cold unsupported for
the device, and upstream bus D3cold support. The v17 static DMAR table
(136 bytes, SHA-256
`C203921398CACC3DB5FF7EA7940767D8361EC2FBFA6D1EAF184F5C1829DCB54A`)
has two DRHDs and one RMRR for PCI 00:02.0 (graphics), reserved range
0x75800000–0x7fffffff. That RMRR cannot be adopted by HDAS (00:1f.3).
Table existence alone does not establish an IOMMU mapping or lifetime.

The Windows IOMMU domain interface can reserve/map logical ranges and
invalidate cached translations. Its documented FlushDomain operation is
not a hardware transaction-drain contract. DetachDevice does not specify
drain of outstanding reads and posted writes. Windows owns the remapper;
the driver must not program Intel VT-d invalidation registers directly.
A KMDF surprise-removal notification can occur before orderly shutdown,
including a logical removal with physically present hardware.
PutDmaAdapter requires completed DMA before releasing the adapter; it
does not create that completion.

No public documented 8086:54c8 provider was identified that both
prevents new DMA and guarantees drain and retention of the original
logical mappings and adapter until release, including failed start,
rebalance and surprise removal. Do not substitute a long timeout,
cached mapping invalidation, an idle snapshot, an ACPI resource, a
registry override, or indefinitely retaining software pages for that
contract. Do not bypass the boot admission.

## Implemented release flow

The v20 orderly cold audit and HDA pipeline flush remain prerequisites.
After the gate closes, descriptors detach, IPC drains, cores park and
owned controller bits are restored, v21:

1. Checks the outstanding stream ledger and independent position
   obligation. The exact original owner vector is at most five distinct
   allocations: two stream pairs (SD0 and the first playback slot SD7
   on Pujjo) plus the position buffer. Reject unexpected owners, invalid
   geometry, aliases/overlapping logical ranges, missing buffer metadata,
   unreadable original device state or already attempted release.
2. Makes one synchronous request for a platform drain lease. The
   provider must stop new DMA, drain reads and posted writes, and
   protect the original adapter and mappings through the last free,
   even if MMIO becomes unavailable concurrently. The production
   provider returns STATUS_NOT_SUPPORTED. No injectable production
   callback or test-only success flag exists.
3. Only after a successful lease, checks all retained DMA adapter
   operation tables. Mapping release precedes MDL backing release via
   the existing owned-buffer primitive. Retire each slot's obligation
   only when both its BDL and data record are empty; retire the position
   obligation separately. Release the lease last. Do not access MMIO in
   this region. A failed validation or unexpected partial cleanup cannot
   be retried as if a fresh device generation had adopted old addresses.
4. Integrates this coordinator in successful ROM shutdown, orderly
   D0 exit and boot rollback. Protocol failure remains a failure even
   after complete cleanup; concurrent removal is not boot success.
   Both existing boot admission gates remain unmodified.

This completes the consumer side of a drain contract, not the provider.
The hardware-loss path currently still retains/quarantines records;
a production provider must qualify that path and prepublication
admission before a physical boot. Software-held records alone are not
proof of protection once PnP can revoke an adapter.

## Verification

The new portable test extracts the actual coordinator from Loader.c.
One build exercises the unmodified unsupported provider, including an
unusable borrowed adapter pointer that must not be dereferenced.
A second test translation unit replaces only that provider with a host
mock; it verifies five-owner release, partial owner sets, removal
during acquisition, exact-success semantics, invalid provider
callbacks/adapter tables, aliased mappings, invalid geometry, closed
admission and flush prerequisites, and incomplete cleanup. The mock
does not execute hardware or establish a platform contract.
The test participates in both the offline suite and compiler matrix.

## Acceptance for a future firmware-only physical run

Obtain an authoritative platform/bus lifetime and drain mechanism or
redesign ownership around a documented Windows-managed abstraction
with equivalent guarantees. Review its failure paths and PnP lifetime
before enabling admission. Then require ROM image validation where
observed, firmware entry, IPC4 FW_READY, exact pinned 2.12.0.1 version,
orderly shutdown and verified platform DMA release. Keep all audio
endpoints inactive. A green compiler or mock test is not a substitute
for that physical result. Do not issue repeated readiness-only builds
as if they were advancing physical boot.

## References

- [Microsoft IOMMU_DMA_INTERFACE_V3](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/ns-wdm-iommu_dma_interface_v3).
- [Microsoft FlushDomain](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nc-wdm-iommu_flush_domain).
- [Microsoft IOMMU DetachDevice](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nc-wdm-iommu_detach_device).
- [Microsoft PutDmaAdapter](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nc-wdm-pput_dma_adapter).
- [Microsoft handling IRP_MN_SURPRISE_REMOVAL](https://learn.microsoft.com/en-us/windows-hardware/drivers/kernel/handling-an-irp-mn-surprise-removal-request).
- [Intel HDA specification](https://www.intel.com/content/dam/www/public/us/en/documents/product-specifications/high-definition-audio-specification.pdf).
- [v20 controller flush](PUJJO_ROM_DMA_V20.md), [v19 ownership lifecycle](PUJJO_ROM_DMA_V19.md).
