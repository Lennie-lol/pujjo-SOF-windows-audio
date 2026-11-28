# Pujjo v0.0.13.0 ROM boot readiness

The Google Pujjo rev3 v12 bench run with the v3 development certificate
completed the read-only audit, consumed its canary, persisted disarm and
unloaded. It reported PCI Command 0x0006, PPCTL 0x40000000, no foreign
decoupled streams and ADSPCS 0x00000F0F. It found no PCIe capability or
advertised FLR. The Windows bus reset interface returned a handler and a
zero supported reset mask.

## DMA ownership and the admission gate

- The PDO's KMDF DMA enabler supplies a borrowed DMA adapter. The driver
  owns the MDL and backing pages. The HAL supplies the device-visible
  logical range, which may be remapped. On supported orderly release,
  FreeCommonBuffer removes that mapping before the driver releases the
  system VA, pages and MDL. The driver's descriptor ledger distinguishes
  unpublished addresses, published addresses and checked descriptor
  detach within the same D0 interval. See [Microsoft's MDL-backed common buffer contract](https://learn.microsoft.com/windows-hardware/drivers/ddi/wdm/nc-wdm-pcreate-common-buffer-from-mdl).
- Intel HDA's RUN-clear acknowledgement establishes stream engine idle.
  The revised minimum 10 ms wait precedes reset and BDL detach. The
  check establishes descriptor-level stop only while the device is still
  responsive. HDA FCTL concerns the controller's buffered writes and
  requires an enabled DMA position buffer and stopped streams. See the
  [Intel HDA specification §3.3.7](https://www.intel.com/content/dam/www/public/us/en/documents/product-specifications/high-definition-audio-specification.pdf)
  and the [RUN-clear timing update](https://www.intel.com/content/dam/www/public/us/en/documents/specification-updates/high-definition-audio-clear-time.pdf).
- Intel VT-d defines remapping-unit read/write drains for transactions
  already processed by that remapping unit. Windows' common buffer and
  PnP contracts do not expose a completion fence for this integrated
  audio function or pledge that its IOVA remains reserved after PnP
  tears down the adapter. Device-domain availability and a driver's
  remapping-policy property do not establish either guarantee.
  See [Intel VT-d §6.5.4](https://cdrdv2-public.intel.com/831418/vt-directed-io-spec.pdf)
  and [KMDF surprise removal](https://learn.microsoft.com/windows-hardware/drivers/wdf/surprise-removal-sequence).

Physical admission requires a documented stop or containment mechanism
covering every initiator of this PCI function, a completion guarantee for
outstanding reads and posted writes, and a guarantee that both backing
and translations survive until that completion, including on surprise
loss. The v12 observations provide no supported reset to use for that
purpose. A retained MDL and a persistent dirty journal cannot extend the
adapter's lifetime. DriverEntry and the independent platform gate both
continue to reject active ROM boot.

## Candidate and diagnostic

The cold audit checks the two boot descriptors for pre-existing
configuration and pending status, the loader's SPIB credit, and a
parked primary core. The loader records PPCTL bits it acquires before a
descriptor address is published. It leaves pre-existing GPROCEN set and
checks the starting IPC interrupt route before claiming it.

The compile-only candidate closes DMA publication before using IPC4
FW_CONFIG to compare all four version fields with the pinned image
manifest. After IRQ masking and DPC drain it checks the boot epoch again,
drains IPC users, verifies descriptor detachment and resets and powers
down core 0 before checking controller restoration. The dirty journal
continues to prevent replay. Before reporting success, the candidate
repeats the cold-idle audit, including the powered state of every core.
Boot failure also quiesces IPC before attempting power-down.

CI stages a separate unsigned **Pujjo-v0.0.13.0-ROM-READINESS-UNSIGNED**
diagnostic for acquiring the additional read-only descriptor, SPIB and
core audit result. A resulting audit failure identifies the first stage
and stream index. A pass only qualifies the starting snapshot. The
diagnostic creates no DMA enabler or IRQ, invokes no reset, and starts
neither firmware nor audio. Keep the v12 and earlier recovery packages
and the existing settings for recovery. v13 hardware execution and a
physical diagnostic run remain unverified.
