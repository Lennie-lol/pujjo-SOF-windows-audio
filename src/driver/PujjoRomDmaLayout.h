/* SPDX-License-Identifier: BSD-3-Clause */
#ifndef PUJJO_ROM_DMA_LAYOUT_H
#define PUJJO_ROM_DMA_LAYOUT_H

#ifdef PUJJO_SIMPLIFIED_ROM_BOOT
#define SOF_RETAINED_DMA_RECORDS 2u

/* Keep hardware stream indices in the publication ledger. Only ICCMAX
 * (the first capture descriptor) and the first playback descriptor have
 * backing records in a firmware-only session. */
static inline unsigned pj_rom_dma_record(unsigned captures, unsigned slot)
{
    if (slot == 0u) return 0u;
    if (captures < 30u && slot == captures) return 1u;
    return SOF_RETAINED_DMA_RECORDS;
}

#define SofDmaRecordIndex(Ctx, Slot) pj_rom_dma_record((Ctx)->NumCaptureStreams, (Slot))
#define SofDmaHardwareSlot(Ctx, Index) ((Index) == 0u ? 0u : (Ctx)->NumCaptureStreams)
#else
#define SOF_RETAINED_DMA_RECORDS 30u
#define SofDmaRecordIndex(Ctx, Slot) (Slot)
#define SofDmaHardwareSlot(Ctx, Index) (Index)
#endif

#endif
