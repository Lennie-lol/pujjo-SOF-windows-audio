# Pujjo V27: DMA drain and mapping-lifetime disposition

V27 continues from V26 commit `49d2cfee9e1f54395c76bfa288f0c14f720afb1f`.
It is a contract audit, not a physical-boot authorization. The ROM-only
candidate remains compile-only and both hardware-admission gates remain
closed.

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
