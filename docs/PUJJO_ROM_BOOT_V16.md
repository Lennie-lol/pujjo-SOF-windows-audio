# Pujjo v0.0.16.0 ROM boot development

The physical v0.0.15.0 read-only run on Google Pujjo rev3 passed. SD0 and
SD7 each reported SDnCTL `0x040000` with masked control, W1C status, cyclic
length, last valid index, format and both BDL halves all zero. The audit
completed with PPCTL `0x40000000`, no foreign stream bits and ADSPCS
`0x00000f0f`. The Windows reset interface returned a handler with supported
types `0x00000000`. The bench run also confirmed persistent disarm and
unload. This establishes the initial idle register state.

## Non-snooped DMA

The compile-only path requests noncached backing with
`MmAllocatePagesForMdlEx` and creates one noncached, non-executable kernel
mapping with `MmMapLockedPagesSpecifyCache`. `CreateCommonBufferFromMdl`
provides the device address. On release, `FreeCommonBuffer` receives the
original byte count, logical address and noncached system VA, then the
driver frees its pages and MDL. The path fails if the DMA adapter cannot
map that backing. The boot payload and BDL on SD7, the ICCMAX target and
BDL on SD0, and the DMIC hardware ring and BDL use this allocator.
The PortCls voice buffer contains CPU-converted samples and retains its
cached mapping. The ordinary WDF common buffer path still rejects TP.

Boot and capture preserve the observed TP bit when writing stream control.
CPU barriers order descriptor stores before publication and the capture
position observation before reads from the noncached ring. Device
completion and the before/after capture cursor checks still govern when
the CPU consumes a period. Host tests exercise explicit cache arguments,
mapping failures, TP-set setup on both boot descriptors, and the capture
requirement for both buffers to come from the noncached path.
[Windows MDL allocation](https://learn.microsoft.com/windows-hardware/drivers/ddi/wdm/nf-wdm-mmallocatepagesformdlex)
· [Kernel cache mapping](https://learn.microsoft.com/windows-hardware/drivers/ddi/wdm/nf-wdm-mmmaplockedpagesspecifycache)
· [DMA common buffer from MDL](https://learn.microsoft.com/windows-hardware/drivers/ddi/wdm/nc-wdm-pcreate-common-buffer-from-mdl)
· [Common buffer release](https://learn.microsoft.com/windows-hardware/drivers/ddi/wdm/nc-wdm-pfree_common_buffer)

## Physical admission blocker

| Transition | Current evidence and missing guarantee |
| --- | --- |
| Failed start before publication | The driver can release private backing and its mapping. After the first BDL write, eviction requires the same hardware guarantee as orderly stop. |
| Failed start after publication or orderly stop | The descriptor path checks RUN clear, waits the HDA interval, resets, and verifies BDL detach. A Windows or platform contract must also cover outstanding reads and posted writes from the PCI function before recycling the affected mappings. |
| Rebalance | ReleaseHardware revokes the old BAR mapping's detach authority. A later PrepareHardware instance cannot clear or certify ownership from that mapping. The mapping and its backing need an owner that survives the transition through drainage. |
| Surprise removal | The callback closes DMA publication and quiesces software IRQ/IPC access. The function may already be inaccessible. Retained pages and a persistent dirty journal cannot pin the HAL translation after PnP tears down the adapter. |

Windows can expose ACPI function reset through `_RST` and platform reset
through `_PRR` or `_PR3`, via the same reset interface that advertises no
types on this DUT. `GUID_D3COLD_SUPPORT_INTERFACE` offers a read-only
`GetD3ColdCapability` query that can establish whether Windows and ACPI
support the power-state transition. A positive result alone gives neither
a synchronous DMA completion point nor an adapter-lifetime guarantee.
A Windows IOMMU remapping domain can restrict reachable addresses if the
PDO is eligible. Domain attachment is non-atomic on the documented Windows
GPU path, which requires hardware silence during a switch. No documented
audio function contract was found that preserves mappings and drains the
transactions that have already passed translation before PnP teardown.
[Windows reset and ACPI methods](https://learn.microsoft.com/windows-hardware/drivers/kernel/working-with-guid-device-reset-interface-standard)
· [D3cold capability](https://learn.microsoft.com/windows-hardware/drivers/kernel/using-guid-d3cold-support-interface)
· [IOMMU domain eligibility](https://learn.microsoft.com/windows-hardware/drivers/ddi/wdm/nc-wdm-iommu_device_query_domain_types)
· [Windows domain-switch ordering](https://learn.microsoft.com/windows-hardware/drivers/display/iommu-based-gpu-isolation)
· [KMDF surprise removal](https://learn.microsoft.com/windows-hardware/drivers/wdf/surprise-removal-sequence)

Physical admission needs a documented bus or platform mechanism that
blocks new DMA from every initiator, guarantees completion of previously
issued reads and posted writes, and holds the mappings and backing through
that point even if the device disappears or start fails. Until that
contract is established for this function, DriverEntry and the independent
platform admission gate keep boot disabled. The guarded ROM build targets
ROM-authenticated firmware entry, FW_READY, a four-field FW_CONFIG version
match and checked DSP shutdown. It excludes audio activation and remains
compile-only.
