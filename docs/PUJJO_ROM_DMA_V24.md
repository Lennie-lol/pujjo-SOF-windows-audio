# Pujjo V24: stage every ROM DMA owner before publication

Based on V23 (deeea1b). This is a source-only guarded firmware candidate;
it is not a hardware test package.

## Change

Previously the loader mapped firmware and its BDL, acquired controller
processing, powered the DSP down, published the position buffer and
firmware BDL, and only then tried allocating two ICCMAX buffers.
An ordinary allocation failure at that late point therefore faced
live publication obligations and hardware rollback.

V24 separates ICCMAX mapping allocation from descriptor programming,
and position buffer allocation from DPBASE programming. The guarded
ROM candidate stages the firmware payload, its BDL, ICCMAX target and
its BDL, and the independent position buffer before acquiring processing
or making any mutable MMIO access. The non-ROM experimental boot
also stages its two ICCMAX owners before controller writes.

The ROM candidate checks all five original owners for nonzero
page-aligned logical addresses, valid span and mapped lengths,
distinct MDLs and CPU mapping addresses, and nonoverlapping IOVA
ranges before publishing anything. Malformed or aliased bookkeeping
is quarantined rather than double-unmapped. Allocation failure before
publication runs only unpublished-owner cleanup and closes publication;
a pre-existing position record is never adopted or freed. The durable
one-shot journal remains dirty (no automatic retry).

After staging, the existing descriptor, SPIB, TP, IRQ, power,
ROM-status and FW_READY checks still govern setup/execution.
The reviewed drain requirement and all production hard gates remain.

## Regression coverage

The original-source host transport fixture separates the two phases,
checks MMIO unchanged during ICCMAX allocation, tests failure of
the final position allocation and release of the original unpublished
pair, rejection of an occupied position record, and five distinct
owners vs aliased IOVAs/MDLs and invalid mapped lengths.
Existing TP and rollback regressions run against the same source.

## Platform review

Windows documents DMA remapping opt-in and domain attach/detach APIs,
but these do not establish device-silence and full outstanding DMA
drain through failed start and surprise removal. Do not equate opt-in,
available domain types or TLB flush with a qualified drain lease.
Keep the V17 diagnostic disabled and do not install this candidate.

- https://learn.microsoft.com/en-us/windows-hardware/drivers/pci/enabling-dma-remapping-for-device-drivers
- https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nc-wdm-iommu_domain_detach_device_ex
- https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nc-wdm-iommu_domain_attach_device_ex
- https://learn.microsoft.com/en-us/windows-hardware/drivers/kernel/handling-an-irp-mn-surprise-removal-request
