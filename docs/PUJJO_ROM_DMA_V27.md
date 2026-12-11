# Pujjo V27: DMA drain and mapping-lifetime disposition

V27 continues from V26 commit `49d2cfee9e1f54395c76bfa288f0c14f720afb1f`.
The ROM-only candidate remains compile-only. Both hardware-admission gates
remain closed.

## What the GRABBITER run establishes

The four supplied files were read in full as UTF-16. SetupAPI records the
successful `cbsof.inf` install for the `8086:3198` ADSP child and the
installation of `sof-glk.ri` plus three topology files. The preceding
MAX98357A section ends in success. The later query-remove veto is for a
keyboard HID device. The later Bluetooth entries are unrelated.
`packages.txt` reports the test-signed INF version 0.20.50.126 and
`log.txt` reports runtime version 0.6.4. `hid.txt` shows the DA7219 device
and both collections. The jack read returns `0xc000009d` and reconnects
several seconds later. That event is from the jack path.

The controller was held in D0 before loading. The driver strips a
`0x300`-byte manifest from the 320256-byte image and uses stream tag 1.
The first ROM initialization succeeds at 27.074 s. At 27.105 s, ROM status
`0x00000005` is followed by IPC3 FW_READY with one interrupt, SOF 2.2.0
build 65535, ABI `0x03016001`, and a successful PM_CTX_SIZE round trip.
Firmware accepts 26 playback topology messages and 13 messages each for
headset and built-in mic topology. The DSP powers down at 86.345 s, boots
again at 152.435 s, and opens PCM 0 four times on SD7 with two channels.
The last DSP power-down is at 332.896 s. The physical speaker observation
comes from the operator. The logs show the playback opens and accepted
topology. There is no audio device surprise removal, rebalance,
IOMMU operation or posted-transaction trace in the capture.

## Source trace and applicability

- [Chromebook SOF Audio v0.6.4](https://github.com/ferrellsl/Chromebook-SOF-Audio/blob/5ac7bac40cd1a39718c8be7e46023e9161573f1d/drivers/cbsof/cbsof/dsp.cpp)
  obtains a render descriptor through the CoolStar ADSP interface and
  allocates a contiguous noncached payload below 4 GiB. It obtains the
  BDL from the parent, fills two entries using `MmGetPhysicalAddress`,
  and enables SPIB. It resets and powers the GLK cores, sends PURGE
  with the stream tag minus one, acknowledges ROM, starts DMA and polls
  FW_ENTERED. It requests stop, disables SPIB and invokes CleanupDSP
  before waiting on the IPC3 FW_READY event. It releases the stream and
  payload on exit and calls DspShutdown on failure. The interrupt callback
  consumes the DSP doorbell. The child keeps the parent in D0 until
  SofDeviceStop, and separately powers down and reloads the DSP.
- [CoolStar ADSP bus](https://github.com/coolstar/sklhdaudbus/tree/5477b93/sklhdaudbus)
  manages the stream list and BDL. The stream lease holds a WDF idle
  reference. `ADSPStartStopDSP` is void, `ADSPCleanupDSP` clears the BDL
  base and control registers, and the child does not check the cleanup
  status. The parent stops the HDA controller during D0 exit and frees
  physical DMA backing and unmaps BARs during ReleaseHardware. The
  interface supplies stream ownership, with no adapter or IOVA contract
  for the child's payload and no completion fence for lost register access.
- [missingtools Tiger Lake](https://github.com/missingtools-dev/chromebook-windows-audio-driver/tree/bf32ac8/src)
  selects `CsSstCavs20Ops` for PCI `0xa0c8`. It initializes the HDA
  controller out of reset, builds the physical BDL, powers core 0 stalled,
  writes HIPCIDR PURGE, unstalls, waits for HIPCIDA DONE and ROM init,
  drives RUN and polls firmware entry. It requests RUN clear and frees
  staging before polling IPC3 FW_READY and switching to runtime IRQ
  handling. RUN acknowledgement is logged by a void helper. A FW_READY
  timeout is logged without turning the entire boot into a failure.
  The PortCls power handler powers down for D3 and arranges reinitialization
  on D0. The remove hook destroys the DSP and releases backing before
  unmapping BARs, then chains to PortCls. It keys off final REMOVE_DEVICE
  and supplies no independent stop/rebalance or surprise-removal fence.
- [Linux SOF Tiger Lake and Alder Lake-N](https://github.com/torvalds/linux/tree/03b7d7c0643bfc79f56f3b94ba170b808d483b79/sound/soc/sof/intel)
  selects `tgl_chip_info` and `sof_tgl_ops` via `adln_desc`, with a
  separate IPC4 firmware directory and CNL IPC4 IRQ implementation.
  `hda_dsp_cl_boot_firmware_iccmax` arms a temporary capture descriptor
  and LTRP guardband on the same controller. `hda_cl_copy_fw` starts the
  firmware descriptor, polls FW_ENTERED and attempts stop even on
  error. Cleanup detaches the descriptors, and DMA-API staging buffers
  persist by default until removal. The common remove path masks interrupts,
  powers down the DSP, frees staging, stops controller DMA and releases IRQ
  and stream resources. The Tiger Lake shutdown quirk toggles controller
  reset after suspend if streams appeared active. Linux's IPC4 core handles
  FW_READY separately and reads the running version from FW_CONFIG. The
  Linux driver implements these operations in its PCI and DMA stack.

Pujjo already uses the matching cAVS IPC4 PURGE/ROM sequence, SD7/SPIB,
SD0 ICCMAX and guardband, IPC4 notification handling, and four-field
FW_CONFIG version check. The pinned Intel-signed image is 2.12.0.1.
V27 decouples ROM-only preparation from NHLT, audio settings and module
profile caching. Board identity, the firmware hash and manifest validation,
the one-shot journal and DMA admission are still required.

The stop path now records late W1C stream errors before acknowledgement.
For controller flush, HDA 1.0a §§3.3.7 and 3.3.10 specify a valid position
buffer, stopped streams and fresh FSTS. V27 verifies FSTS and can clear
an asserted FCNTRL, verifies the original GCTL and then acknowledges
FSTS and clears the original DPBASE. Tests exercise both FCNTRL behaviors,
an ignored clear and a late descriptor error. The flush result does not
retire any DMA owner. Intel's [HDA specification](https://www.intel.com/content/dam/www/public/us/en/documents/product-specifications/high-definition-audio-specification.pdf)
describes the controller-to-memory FIFO flush. It does not specify the
Windows adapter or upstream PCI transaction lifetime.

The implementation uses the repository's existing code and the published
register specification. No third-party source is vendored or relicensed.

## Result

No supported Windows or Intel platform contract was found that lets this
driver prove all of the following as one operation:

1. stop every new DMA request from the HDA function;
2. complete or contain every outstanding device read and posted write;
3. keep the original device-visible mappings and their backing valid until
   the last transaction is complete; and
4. preserve those guarantees across failed start, orderly stop, rebalance,
   and asynchronous surprise removal.

The V26 direct WDM adapter ownership fixes only the borrowed-adapter
reference problem during one prepared generation. It does not create that
missing drain lease. `RUN == 0`, a controller reset, an IOMMU detach or
flush, a delay, a software reference, and retained pages are therefore not
accepted as drain proof.

## Authoritative contract review

Microsoft's `PutDmaAdapter` contract says to call it after DMA operations
are complete and map registers/common buffers are freed, and requires the
call on PnP stop. After it returns, the adapter cannot be used. The WDM
version-3 interface similarly describes `FreeAdapterObject` as occurring
after all DMA operations complete. These rules constrain release ordering;
they do not provide a completion fence for an inaccessible device.

The Windows surprise-removal contract requires the driver to stop/disable
the device when possible, release DMA channels and other resources, and
prevent new I/O. KMDF may proceed directly from surprise removal to
`ReleaseHardware` when the device was not in D0. Returning an error from
`ReleaseHardware` cannot extend the PnP lifetime of a removed adapter.

Intel VT-d describes drain-write behavior for requests already processed by
the remapping hardware but queued in the root complex, and invalidation
completion rules for that remapping unit. That is not an API promise that
Windows will retain this adapter's mappings through PnP teardown, nor does
it establish that the HDA function has stopped issuing new transactions.

## DMA ownership options

- **A Windows PCI parent owning the controller and DMA.** A parent can
  lend a stream to a child and retain staging while the child starts
  and stops, as in the CoolStar split. This can make child removal
  independent of allocation lifetime. The parent still needs a
  complete lifecycle for removal or rebalance of the 54c8 PCI function.
  CoolStar's interface carries physical BDL addresses and provides no
  Windows bus/IOMMU teardown contract. Moving these same mappings into a
  parent, a WDF common buffer, or an object reference would leave that
  parent with the unresolved ordering at PCI stop.
- **Linux-style persistent staging with an OS DMA owner.** Retaining
  staging through FW_READY, version exchange and core shutdown avoids
  early address reuse. V27 already retains exposed staging until final
  shutdown. Persistence through D0 does not imply persistence across
  Windows PnP resource release. A root or child driver reference does
  not extend the PDO's remapping lifetime on its own.
- **Containment instead of a monolithic drain primitive.** The proof
  can be composed. The firmware and both BDLs are device-read-only.
  The ICCMAX sink and the HDA position target are device-write-only.
  A qualified owner could prevent new requests and complete reads or
  contain their effects, and independently drain posted writes or keep
  their original isolated targets reserved until the writes are
  contained. It must also prevent late requests from binding to a reused
  IOVA. An OS-provided revocation with those guarantees would satisfy
  the underlying requirement. Directional mapping, ordinary detach/TLB
  invalidation and a framework D0 reference do not document that
  combination. PCI reset assistance and D3cold were already probed on
  Pujjo without a usable supported reset.
- **Boot from IMR.** Linux exposes a restore boot on eligible later power
  cycles after a successful cold load. It supplies no trusted cold-boot
  state for this Windows driver and does not qualify first boot.

The requirement applies from the first possible hardware exposure of an
address. An unpublished buffer can be reclaimed through its original
adapter on failed startup. Once exposed, a supported containment or
completion result is needed before recycling the mapping/backing.
Orderly D0 exit and rebalance give the driver time to stop publication,
mask and drain software work, detach owned descriptors and verify
shutdown. Surprise removal can revoke BAR access before those steps,
including on an unsuccessful D0 entry. Keeping the original owner
records in Pujjo prevents a wrong-generation free in software. It
does not extend the OS mapping lifetime.

References:

- https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nc-wdm-pput_dma_adapter
- https://learn.microsoft.com/en-us/windows-hardware/drivers/kernel/getting-an-adapter-object
- https://learn.microsoft.com/en-us/windows-hardware/drivers/kernel/version-3-of-the-dma-operations-interface
- https://learn.microsoft.com/en-us/windows-hardware/drivers/wdf/surprise-removal-sequence
- https://learn.microsoft.com/en-us/windows-hardware/drivers/kernel/handling-an-irp-mn-surprise-removal-request
- https://cdrdv2-public.intel.com/831418/vt-directed-io-spec.pdf

## Smallest discriminating evidence still needed

Before any physical ROM boot candidate could be considered, obtain a
written, platform-specific contract from the Windows PCI/DMA owner or Intel
platform owner that identifies the exact supported interface and callback
ordering for this PCI BDF. It must explicitly demonstrate, including failed
start and surprise removal:

- admission closure before the last descriptor can issue DMA;
- completion of reads and posted writes, not just HDA status or IOTLB
  invalidation;
- retention of the original adapter, IOVA mappings and backing through that
  completion; and
- the precise point at which `PutDmaAdapter` and unmap/free are legal.

If that contract cannot be produced, the smallest useful hardware evidence
is a vendor-supported trace or instrumented platform result that correlates
the HDA stop, remapping-unit completion, root-complex write drain and final
mapping release for the same transaction epoch during orderly stop and
surprise removal. A successful boot, a clean log, or an idle snapshot alone
would not discriminate the missing lifetime guarantee.

No unsigned ROM-only package was prepared and no user hardware should be
activated. The existing V25 diagnostic remains unpublished/disabled.
