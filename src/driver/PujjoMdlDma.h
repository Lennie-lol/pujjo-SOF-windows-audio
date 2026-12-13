/* SPDX-License-Identifier: BSD-3-Clause */
#pragma once
/* Driver-owned page backing, separate from HAL mapping ownership.
 * Detach alone is insufficient to release a previously published mapping. */
typedef struct _SOF_MDL_DMA_BUFFER {
    PMDL Pages;
    PVOID SystemAddress;
    PHYSICAL_ADDRESS LogicalAddress;
    ULONG MappedBytes;
    BOOLEAN MappingCreated;
} SOF_MDL_DMA_BUFFER;
