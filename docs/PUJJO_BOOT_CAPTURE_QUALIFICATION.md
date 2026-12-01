# Pujjo ROM and microphone qualification

## Physical v14 evidence

On Google Pujjo rev3 (8086:54c8), the one-shot canary was consumed, both persistent disarm values read back as zero, and the driver unloaded successfully. SD0 CTL was `0x040000`, with STS, CBL, LVI, FMT, BDLPL and BDLPU all zero. The cold audit stopped at SD0 with `0x80000011` because the v14 mask included Traffic Priority (TP). PPCTL was `0x40000000` with no foreign stream routes, ADSPCS was `0x00000f0f`, and the bus reset interface reported a handler with a supported type mask of zero.

The earlier v9.2 probe recorded PCI command `0x0006`, seven capture and nine playback descriptors, IOMMU domain availability mask 3 with no domain attached, and six unpublished buffers created and destroyed. Native NHLT was absent. The embedded 1848-byte DMIC route validated at a 2.4 MHz PDM clock. These results cover the idle controller and unpublished allocation paths.

## Next physical observation

Use the v0.0.15.0 ROM-readiness submission after verifying its ZIP digest, internal manifest and source revision. Follow the existing [local review and signing procedure](PUJJO_LOCAL_TEST_SIGNING.md) and preserve the disabled driver and recovery exports. Save a single cold, read-only PrepareHardware transcript through driver unload, together with the device instance, installed INF and package digest.

- Confirm the v0.0.15.0 ROM readiness breadcrumb, one consumed canary, one permit, verified persistent disarm, successful unload, both DWORDs at zero, and an absent canary.
- For a repeat of the v14 snapshot, expect SD0 `CTL=0x040000 (masked=0x000000)` with zero W1C status, CBL, LVI, FMT and both BDL halves. Expect `audit stage=complete index=0xffffffff status=0x00000000` and `cold-idle-audit=0x00000000`, with PPCTL `0x40000000`, zero foreign-stream mask and ADSPCS `0x00000f0f`. Record any differing register or audit stage.
- Record BAR sizes, PCI capability and PCIe/FLR/pending/PM snapshots, bus reset type mask, native NHLT status, and embedded route validation. Record missing fields explicitly. The v14 reset mask of zero remains an open platform finding.
- Require read-only scope throughout. End the observation on a missing disarm confirmation, unexpected device write, DMA/IRQ/firmware activity, audio child publication or a package/device mismatch.

## Conditions for a later boot experiment

The read-only ownership audit excludes TP because its reset value is implementation-dependent. It still checks RUN, SRST and BDL ownership on every slot, and checks configuration and W1C status on both boot slots. In the audit breadcrumb, `stream descriptor` identifies the zero-based slot, `controller DMA base offset` identifies the BAR0 offset, and `0xffffffff` means the stage has no index.

### Cache coherency

Intel HDA 1.0a §3.3.35 permits read-only TP and warns that a set TP can generate non-snooped traffic. The loader, ICCMAX and WaveRT DMA paths use cached mappings. A memory barrier orders CPU operations and supplies no cache writeback or invalidation. The candidate paths refuse TP-set transfer setup or start. If the platform requires TP, qualify a supported non-snooped buffer and synchronization contract for CPU-written BDLs and firmware bytes as well as device-written ICCMAX and capture data. Confirm visibility in both directions, including when a hardware capture ring wraps. Keep PortCls pages CPU-only.

### Drainage and mapping lifetime

Keep the admission gate closed until the following are independently demonstrated for this PCI function.

1. Establish exclusive ownership and a Windows-supported way to prevent new DMA requests and drain outstanding reads and posted writes for both boot descriptors and capture. Identify the component responsible for enforcing that guarantee even when BAR access is lost. Obtain the platform contract for any alternative to the unsupported reset interface.
2. On orderly stop and rebalance, close publication and drain software work first. Complete device isolation and drainage with the original adapter and mappings valid. Release the HAL mapping before releasing its MDL pages, return the old adapter with the framework lifecycle, and reacquire resources on restart.
3. On surprise loss and failed start, demonstrate when the bus or platform has fenced the requester and when the HAL may retire or reuse the logical addresses. Keeping the MDL pages resident leaves adapter and IOVA lifetime unresolved. A descriptor readback, IOMMU availability, or a persistent dirty journal supplies no bus-level guarantee.
4. Exercise these sequences on a test platform with a documented containment mechanism before the first physical firmware transfer. Record the device fence and drain completion, the ordering of mapping and backing release, and the result of attempts to rebind or reuse the address in each failure path.

Only after qualification, a separate ROM-only experiment must show ICCMAX preparation, PURGE acknowledgement, INIT_DONE, authenticated execution of the pinned image, FW_ENTERED after both loaders stop, IPC4 FW_READY and a matching four-field FW_CONFIG version. Record elapsed times, exact failure stage, final ownership ledger, controller restoration, DSP power-down and persistent disarm. A timeout, inaccessible register or uncertain detach ends that attempt. No automatic re-arm.

## Physical capture acceptance

After successful ROM and shutdown qualification, exercise only the embedded DMIC graph. Record module replies, stream tag, buffer geometry and packet positions. Test STOP → ACQUIRE → PAUSE → RUN, pause/resume, stop/reopen, orderly removal and later the qualified loss path. Confirm a fresh packet epoch after STOP, no advancement while paused, and correct error delivery after an interrupted stream.

Record 48 kHz mono PCM through WASAPI and Sound Recorder. Save a recording containing quiet, a newly chosen spoken phrase and quiet again. Verify the phrase by listening, check duration, clipping, gaps and timestamps, and confirm the selected endpoint by its device instance with alternate capture inputs disabled. Repeat through Discord with a remote listener identifying the phrase. Retain the evidence for each client independently.

## Implementation references

- [Linux SOF HDA ROM loader and acknowledgement order](https://github.com/torvalds/linux/blob/master/sound/soc/sof/intel/hda-loader.c)
- [Microsoft WaveRT input packet numbering and timestamps](https://learn.microsoft.com/windows-hardware/drivers/ddi/portcls/nf-portcls-iminiportwavertinputstream-getreadpacket)
- [Microsoft device reset interface](https://learn.microsoft.com/windows-hardware/drivers/kernel/working-with-guid-device-reset-interface-standard)
- [Intel HDA 1.0a specification](https://www.intel.com/content/dam/www/public/us/en/documents/product-specifications/high-definition-audio-specification.pdf)
- [Microsoft MDL-backed common buffer contract](https://learn.microsoft.com/windows-hardware/drivers/ddi/wdm/nc-wdm-pcreate-common-buffer-from-mdl)
- [Microsoft DMA adapter release contract](https://learn.microsoft.com/windows-hardware/drivers/ddi/wdm/nc-wdm-pput_dma_adapter)
