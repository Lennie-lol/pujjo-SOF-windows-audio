# Pujjo v0.0.14.0 ROM readiness

The reported Google Pujjo rev3 v13 result was `STATUS_DEVICE_BUSY`
(`0x80000011`) at boot descriptor configuration, index 0. Reaching that
stage means the sampled capture descriptor had RUN and SRST clear and
both BDL base halves zero. PPCTL `0x40000000` shows global processing
enabled with no decoupled stream bits. ADSPCS `0x00000f0f` is consistent
with parked cores and no power request or acknowledgement. The audit
returned before completing the remaining engine checks. The zero Windows
supported reset mask leaves this path without an advertised bus reset.

| Register | Exact configuration rejection | Interpretation |
| --- | --- | --- |
| SDnCTL | `CTL & 0x00f7001f` | Stream tag, traffic priority, stripe, IRQ enables, RUN or SRST. RUN and SRST are already checked separately. DIR is ignored. Traffic priority (bit 18) may be read-only or writable and its reset value is implementation-dependent. A TP-only failure can be an overly strict cold check. |
| SDnSTS | `STS & 0x1c` | W1C completion, FIFO error or descriptor error. FIFO Ready is read-only and already ignored. A W1C flag can be historical evidence and would be lost on reset. |
| SDnCBL | Any nonzero value | Cyclic length resets to zero. A nonzero value indicates configuration, even with RUN clear and BDL zero. |
| SDnLVI | Any nonzero 16-bit value | The low eight bits are writable and reset to zero. The v13 predicate also rejects upper reserved bits. |
| SDnFMT | Any nonzero 16-bit value | The defined format fields reset to zero. The v13 predicate includes reserved bits 15 and 7. |

The generic HDA specification describes these fields in §§3.3.35–3.3.43.
The reported failure grouped them together, so foreign configuration,
old status, and a board reset default remain possible. The v14
diagnostic retains the checks and logs a `[HDA] Boot SD0` line with raw
CTL, STS, CBL, LVI, FMT and both BDL halves, plus the masked CTL and W1C
status. All-ones register readbacks still fail as inaccessible. Correlate
the line with the existing stage, PPCTL, ADSPCS and reset mask before
considering any board-specific admission change.
[Intel HDA Specification](https://www.intel.com/content/dam/www/public/us/en/documents/product-specifications/high-definition-audio-specification.pdf)

## DMA lifetime and shutdown

For the compile-only candidate, both boot descriptors must confirm RUN
clear and reset assertion/deassertion. A BDL that survives reset is
cleared only if it still matches the driver's address. A replacement BDL
is preserved. After zero-base readback, unreadable status or control
retains the pair. Readable late transfer errors fail the boot even when
the descriptor can be retired. The final idle audit also rejects foreign
PPCTL stream routes. ReleaseHardware revokes the original mapping's
detach authority before BAR unmap and preserves unconfirmed ownership
for the failure result.
[Intel RUN-clear timing update](https://www.intel.com/content/dam/www/public/us/en/documents/specification-updates/high-definition-audio-clear-time.pdf)

An orderly descriptor detach and a surprise-removal DMA fence have
different requirements. KMDF's borrowed adapter pointer is scoped to the
DMA enabler. The MDL owns the pages, while the HAL owns the device-visible
mapping. The first actual firmware boot still requires a supported
platform mechanism that blocks new DMA, drains outstanding reads and
posted writes, and preserves backing and translations until that
completion even on failed start or surprise loss. The reported snapshot
does not establish that guarantee. The independent platform gate and
compile-only DriverEntry block remain in place.
[KMDF adapter lifetime](https://learn.microsoft.com/windows-hardware/drivers/ddi/wdfdmaenabler/nf-wdfdmaenabler-wdfdmaenablerwdmgetdmaadapter)
[MDL-backed common buffer contract](https://learn.microsoft.com/windows-hardware/drivers/ddi/wdm/nc-wdm-pcreate-common-buffer-from-mdl)
[KMDF surprise removal](https://learn.microsoft.com/windows-hardware/drivers/wdf/surprise-removal-sequence)

The v14 ROM readiness package is a separate unsigned read-only diagnostic.
It does not invoke a reset, publish a DMA address, register an interrupt,
or start firmware or audio.
