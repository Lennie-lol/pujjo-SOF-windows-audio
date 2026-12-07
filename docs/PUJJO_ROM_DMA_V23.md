# Pujjo V23 — code-loader pre-RUN contract
Source-only continuation of V22 (`36054aa`); no physical boot package.

## Defect found in the V22 guarded loader

The V15 and V17 physical Pujjo rev3 snapshots show SD0 and SD7
SD_CTL = 0x040000 (TP set). V16 introduced noncached MDL-backed DMA for
that configuration. Code-loader setup preserves the post-reset TP bit
and sets stream tag 1, so its expected idle SD7 control is 0x140000.
It masks the SD7 interrupt (stream status is polled) while enabling
INTCTL.GIE and CIE for controller/IPC interrupts.

The final pre-RUN validation in V22 contradicted both setup choices:
it required SD_CTL == 0x100000 and required the SD7 interrupt bit set.
Even a correctly programmed descriptor therefore could not pass.
V23 returns the exact configured control from setup, validates it and
the IRQ route after setup and twice before RUN, rejects a changed TP
or tag, rejects RUN/SRST and inaccessible registers, and keeps the
polled stream IRQ masked while requiring both global/controller bits.
All BDL, SPIB, format, length and processing capability checks remain.

The host transport regression exercises the actual production
pre-RUN predicate on the SD7 TP-set setup from the physical snapshot,
the TP-clear case, and changed tag, TP, RUN, reset, stream IRQ, missing
global/controller IRQ enables and all-ones MMIO samples. No hardware
writes are performed by these tests.

## Remaining hardware gate

ADL-N uses the TGL SOF operations with the ICCMAX code-loader workaround
(upstream Linux sound/soc/sof/intel/pci-tgl.c and tgl.c).
Do not omit ICCMAX to avoid the DMA requirement. The HDA pipeline flush
and register-idle audit are still not a Windows platform DMA drain
contract. The pre-publication qualification and terminal drain provider
remain fail-closed; no live ROM boot or microphone capture is authorized.
Keep the installed V17 diagnostic disabled. Do not sign/install the
compile-only candidate.
