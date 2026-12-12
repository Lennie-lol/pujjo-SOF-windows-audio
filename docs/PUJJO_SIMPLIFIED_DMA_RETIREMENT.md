# Pujjo simplified DMA retirement

The necessary guarantee can be composed. The bus or IOMMU owner must
prevent new requests from the PCI function, complete or contain traffic
already in flight, and preserve the original device-visible address and
backing ownership until reuse is safe. The owner must specify whether
the driver frees the original mappings or the platform revokes them.
This contract must cover failed start and device loss as well as an
orderly stream stop. The firmware-only target still refuses to load.

| Candidate | What the interface establishes | Missing for this target |
| --- | --- | --- |
| Windows DMA IOMMU V3 with a translated or empty domain | The opted-in driver can query allowed domains, create a HAL-managed translated domain, attach or detach an IOMMU device, map pages, reserve IOVAs, and receive state/fault notifications. | The published attach/detach contracts specify a domain transition and require detach before reattach. They do not specify an atomic blocking transition for this PCI requester, completion of earlier traffic, or lifetime of an independent WDM adapter's mappings during that transition or PnP loss. An empty map can reject later translations while earlier translated operations still reach memory. |
| HDA stop and flush, then VT-d invalidation | HDA RUN/SRST and FCNTRL/FSTS cover local stream and controller state. VT-d describes drain of relevant already-translated reads and writes queued in the root complex, with completion ordering at the invalidation wait descriptor. | The Windows FlushDomain contract covers TLB entries. It does not expose a requester stop plus VT-d drain-completion fence. HDA acknowledgements require live BARs. |
| Windows PCI reset or power control, then adapter release | The function may ask the bus to reset supported devices. ACPI can provide a function _RST or platform reset through _PRR or _PR3. Windows owns the PCI header and capability controls. | The observed 54C8 device exposed no usable reset type, FLR, or device D3cold. Even a reset provider needs documented completion and mapping-retirement ordering. Reading BME or Transactions Pending supplies no posted-write completion. |
| Directional common buffers and normal KMDF/WDM cleanup | The exact Pujjo V25 run proved directional allocation and cleanup without publishing addresses. The WDM adapter returns device-logical addresses. PutDmaAdapter is called after completion and freeing mappings. KMDF can go directly from surprise removal to ReleaseHardware outside D0. | The release APIs consume a completed DMA lifetime. The reference to the adapter and the permission flags provide no requester fence or post-stop IOVA reservation. Retained pages alone cannot prevent translation or address reuse. |

An empty domain plus checked HDA shutdown would need two additional
guarantees from the platform owner. First, the platform must block all
requester paths without a window in which stale addresses can land in a
different domain. Second, it must resolve earlier translations before
the original IOVA and backing can be released or reused. A blocked
domain, DMA fault, idle snapshot, or elapsed timeout addresses only
part of this sequence. The user-mode capabilities already collected
cannot distinguish these guarantees. A supported bus/HAL contract or
vendor-owned trace covering the **same requester and mapping
generation** is the missing evidence. It must identify completion or
containment of accepted reads and posted writes, including when BARs
are inaccessible, and the legal unmap/free boundary. No repeat of the
V25 directional allocation test is needed.

Linux provides a concrete example of placing such coordination in the
PCI/IOMMU core. Its pci_dev_reset_iommu_prepare helper can stage an
ATS-capable requester in a blocking domain while retaining the original
domain under core synchronization. Its comments explicitly limit use
when IOMMU device release can race. Linux SOF itself uses HDA stream
stop and DMA-API buffers, with persistent loader staging by default.
The Windows PLX9x5x sample shuts down its own hardware on D3Final and
uses framework DMA objects. None establishes a Windows PCI/HAL
handoff for this HDA function. The Dell cbsof and CoolStar sources use
raw physical DMA addresses and a parent D0 hold. The missingtools
Tiger Lake path likewise uses physical addresses and logs RUN
acknowledgement. The Dell's confirmed speaker and microphone operation
establishes normal operation on that installation.

The simplified target now acquires its WDM adapter only after firmware
validation, platform admission, and the durable journal, immediately
before staging. Allocation failure takes a single unpublished cleanup
path. Completed local shutdown returns the adapter as soon as every
mapping and ownership obligation has been retired. ReleaseHardware
remains the fallback for an empty adapter. An unconfirmed drain keeps
all exposed mappings and their adapter out of ordinary release. This
narrows the adapter's lifetime without claiming that software can hold
the HAL mapping through PnP loss.

## References

- [Microsoft DMA IOMMU V3](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/ns-wdm-dma_iommu_interface_v3), [AttachDeviceEx](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nc-wdm-iommu_domain_attach_device_ex), [DetachDeviceEx](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nc-wdm-iommu_domain_detach_device_ex), [FlushDomain](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nc-wdm-iommu_flush_domain)
- [PCI configuration ownership](https://learn.microsoft.com/en-us/windows-hardware/drivers/pci/accessing-pci-device-configuration-space), [Windows bus reset interface and ACPI reset](https://learn.microsoft.com/en-us/windows-hardware/drivers/kernel/working-with-guid-device-reset-interface-standard), [KMDF surprise removal](https://learn.microsoft.com/en-us/windows-hardware/drivers/wdf/surprise-removal-sequence), [PutDmaAdapter](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nc-wdm-pput_dma_adapter)
- [Intel HDA rev. 1.0a](https://www.intel.com/content/dam/www/public/us/en/documents/product-specifications/high-definition-audio-specification.pdf), [Intel VT-d rev. 5 sections 6.5.2 and 6.5.4](https://cdrdv2-public.intel.com/831418/vt-directed-io-spec.pdf)
- [Linux PCI/IOMMU reset preparation](https://github.com/torvalds/linux/blob/03b7d7c0643bfc79f56f3b94ba170b808d483b79/drivers/iommu/iommu.c#L4011-L4098), [Microsoft PLX9x5x sample](https://github.com/microsoft/Windows-driver-samples/blob/bc620750290b6bd463a8168ade5e54255ab9cac7/general/PLX9x5x/sys/Pci9656.c#L494-L566), [V27 SOF reference trace](PUJJO_ROM_DMA_V27.md)
