// SPDX-License-Identifier: BSD-3-Clause
// ADL-N cAVS 2.5 only. Included in the FDO translation unit so there is no
// public hardware entry point around admission or the passive lifecycle lock.
namespace {
class ParentBoot {
    static constexpr ULONG busy = 0x80000000u, processing = 1u << 30;
    static constexpr ULONG core = 4, stall = 0x100, reset = 1;
    static constexpr ULONG spa = 1u << 16, cpa = 1u << 24;
    static constexpr ULONG tdr = 0xc0, tda = 0xc4, tdd = 0xc8;
    static constexpr ULONG idr = 0xd0, ida = 0xd4, idd = 0xd8, ctl = 0xe8;
    static constexpr ULONG fsr = 0x80000, uplink = 0x81000;
    static constexpr ULONG run = 2, srst = 1, priority = 1u << 18;
    static constexpr ULONG out = 7, in = 0, pairMask = 0x81;

    PFDO_CONTEXT f;
    PJ_PARENT &p;
    PJ_BOOT_RESULT &result;
    PUCHAR hda, dsp, pp, spb;
    bool cleanup = false, processingAdded = false, coreOwned = false;
    bool creditSet = false, guardSet = false;
    ULONG decoupled = 0, originalGuard = 0, expectedOut = 0, expectedIn = 0;

    // ReleaseHardware waits on Lifecycle before unmapping. Orderly D0 exit
    // cancels forward progress, but still permits bounded local shutdown.
    NTSTATUS State() const {
        if (Lost(f)) return STATUS_NO_SUCH_DEVICE;
        if (!cleanup && Closing(f)) return STATUS_DEVICE_NOT_READY;
        return STATUS_SUCCESS;
    }
    ULONG Read(PUCHAR address) {
        if (State() != STATUS_SUCCESS) return 0;
        ULONG v = READ_REGISTER_ULONG((ULONG *)address);
        if (v == 0xffffffffu) InterlockedExchange(&p.Lost, 1);
        return v;
    }
    USHORT Read16(PUCHAR address) {
        if (State() != STATUS_SUCCESS) return 0;
        USHORT v = READ_REGISTER_USHORT((USHORT *)address);
        if (v == 0xffffu) InterlockedExchange(&p.Lost, 1);
        return v;
    }
    void Write(PUCHAR address, ULONG v) {
        if (State() == STATUS_SUCCESS) WRITE_REGISTER_ULONG((ULONG *)address, v);
    }
    void Write16(PUCHAR address, USHORT v) {
        if (State() == STATUS_SUCCESS) WRITE_REGISTER_USHORT((USHORT *)address, v);
    }
    void Write8(PUCHAR address, UCHAR v) {
        if (State() == STATUS_SUCCESS) WRITE_REGISTER_UCHAR(address, v);
    }
    UCHAR Read8(PUCHAR address) {
        if (State() != STATUS_SUCCESS) return 0;
        UCHAR v = READ_REGISTER_UCHAR(address);
        if (v == 0xff) InterlockedExchange(&p.Lost, 1);
        return v;
    }
    ULONG Guardband() {
        if (State() != STATUS_SUCCESS) return 0;
        UCHAR v = READ_REGISTER_UCHAR(hda + 0x1048);
        if (v == 0xff) InterlockedExchange(&p.Lost, 1);
        return v;
    }
    bool Change(PUCHAR addr, ULONG mask, ULONG bits) {
        ULONG old = Read(addr);
        Write(addr, (old & ~mask) | bits);
        return (Read(addr) & mask) == bits && State() == STATUS_SUCCESS;
    }
    static bool Expired(UINT64 start, ULONG ms) {
        return KeQueryInterruptTime() - start >= (UINT64)ms * 10000;
    }
    static void Pause() {
        LARGE_INTEGER delay;
        delay.QuadPart = -10000; // one millisecond, no interrupt lock held
        KeDelayExecutionThread(KernelMode, FALSE, &delay);
    }
    NTSTATUS Wait(PUCHAR addr, ULONG mask, ULONG expected, ULONG ms) {
        UINT64 start = KeQueryInterruptTime();
        do {
            ULONG value = Read(addr);
            if (State() != STATUS_SUCCESS) return State();
            if ((value & mask) == expected) return STATUS_SUCCESS;
            Pause();
        } while (!Expired(start, ms));
        return STATUS_IO_TIMEOUT;
    }
    NTSTATUS CoreStep(ULONG mask, ULONG bits, ULONG check, ULONG expect) {
        ULONG v = Read(dsp + core);
        if (v & 0xfefe0000u) return STATUS_DEVICE_BUSY;
        Write(dsp + core, (v & ~mask) | bits);
        return Wait(dsp + core, check, expect, 100);
    }
    NTSTATUS PowerDown() {
        NTSTATUS s = CoreStep(stall, stall, stall, stall);
        if (s == STATUS_SUCCESS) s = CoreStep(reset, reset, stall | reset, stall | reset);
        if (s == STATUS_SUCCESS) s = CoreStep(spa, 0, spa | cpa | stall | reset, stall | reset);
        return s;
    }

    PUCHAR Sd(ULONG slot) const { return hda + 0x80 + slot * 0x20; }
    const SOF_MDL_DMA_BUFFER &Bdl(ULONG slot) const {
        return slot == out ? p.FirmwareBdl : p.SinkBdl;
    }
    bool Matches(ULONG slot) {
        PUCHAR sd = Sd(slot);
        const auto &addr = Bdl(slot).LogicalAddress;
        return Read(sd + 0x18) == addr.LowPart &&
               Read(sd + 0x1c) == (ULONG)addr.HighPart && State() == STATUS_SUCCESS;
    }
    bool Idle(ULONG slot) {
        PUCHAR sd = Sd(slot);
        return !(Read(sd) & 0x18f3001fu) && !Read(sd + 0x18) && !Read(sd + 0x1c) &&
               State() == STATUS_SUCCESS;
    }
    NTSTATUS ResetStream(ULONG slot) {
        PUCHAR sd = Sd(slot);
        if (Read(sd) & run) return STATUS_DEVICE_BUSY;
        // Never echo SD_STS into the W1C byte at offset 3.
        Write16(sd, srst);
        NTSTATUS s = Wait(sd, run | srst, srst, 20);
        if (s != STATUS_SUCCESS) return s;
        Write16(sd, 0);
        return Wait(sd, run | srst, 0, 20);
    }
    bool CheckStream(ULONG slot, bool started) {
        PUCHAR sd = Sd(slot);
        ULONG ctlValue = slot == out ? expectedOut : expectedIn;
        return (Read(sd) & 0x18ffffffu) == (ctlValue | (started ? run : 0u)) &&
            Read(sd + 8) == (slot == out ? p.FirmwareBytes : PAGE_SIZE) &&
            (Read(sd + 12) & 0xffffu) == 1 &&
            (slot != out || (Read(sd + 0x10) >> 16) == 0x40) &&
            Matches(slot) && (Read(pp + 4) & (1u << slot)) &&
            !(Read(hda + 0x20) & pairMask) && State() == STATUS_SUCCESS;
    }
    NTSTATUS Program(ULONG slot) {
        PUCHAR sd = Sd(slot);
        if (!Idle(slot)) return STATUS_DEVICE_BUSY;
        NTSTATUS s = ResetStream(slot);
        if (s != STATUS_SUCCESS) return s;
        if (!Idle(slot)) return STATUS_DEVICE_BUSY;
        ULONG bit = 1u << slot;
        ULONG control = (Read(sd) & priority) | (slot == out ? 1u << 20 : 0u);
        if (slot == out) expectedOut = control;
        else expectedIn = control;
        decoupled |= bit;
        if (!Change(pp + 4, bit, bit)) return STATUS_IO_DEVICE_ERROR;
        Write8(sd + 3, 0x1c);
        Write(sd + 8, slot == out ? p.FirmwareBytes : PAGE_SIZE);
        if (slot == out) Write16(sd + 0x12, 0x40);
        Write16(sd + 12, 1);
        Write8(sd + 2, (UCHAR)(control >> 16));
        if (State() != STATUS_SUCCESS) return State();

        // Before even the low DWORD: both mappings and their original MDLs
        // now have to outlive the controller. No reset path clears this bit.
        const auto &addr = Bdl(slot).LogicalAddress;
        p.BootPublished |= bit;
        KeMemoryBarrier();
        Write(sd + 0x18, addr.LowPart);
        Write(sd + 0x1c, (ULONG)addr.HighPart);
        if (!CheckStream(slot, false)) return STATUS_IO_DEVICE_ERROR;
        if (slot == out) {
            creditSet = true;
            if (!Change(spb + 4, bit, bit)) return STATUS_IO_DEVICE_ERROR;
            Write(spb + 0x40, p.FirmwareBytes);
            if (Read(spb + 0x40) != p.FirmwareBytes) return STATUS_IO_DEVICE_ERROR;
        } else {
            guardSet = true;
            Write8(hda + 0x1048, (UCHAR)((originalGuard & ~63u) | 31u));
            if ((Guardband() & 63u) != 31) return STATUS_IO_DEVICE_ERROR;
        }
        return State();
    }
    NTSTATUS Start(ULONG slot) {
        if (!CheckStream(slot, false) || !NoOtherDma())
            return STATUS_IO_DEVICE_ERROR;
        if (slot == out && !Quiet()) return STATUS_DEVICE_PROTOCOL_ERROR;
        Write16(Sd(slot), run);
        NTSTATUS s = Wait(Sd(slot), run | srst, run, 20);
        if (s == STATUS_SUCCESS && !CheckStream(slot, true)) return STATUS_IO_DEVICE_ERROR;
        return s;
    }
    NTSTATUS Stop(ULONG slot) {
        ULONG bit = 1u << slot;
        if (!(p.BootPublished & bit)) return STATUS_SUCCESS;
        PUCHAR sd = Sd(slot);
        if (!Matches(slot)) return STATUS_IO_DEVICE_ERROR; // never unlink a foreign BDL
        Write16(sd, 0);
        NTSTATUS s = Wait(sd, run, 0, 20);
        if (s != STATUS_SUCCESS) return s;
        if (!Matches(slot)) return STATUS_IO_DEVICE_ERROR;
        s = ResetStream(slot);
        if (s != STATUS_SUCCESS) return s;
        if (!Matches(slot) && (Read(sd + 0x18) || Read(sd + 0x1c)))
            return STATUS_IO_DEVICE_ERROR;
        Write(sd + 0x18, 0);
        Write(sd + 0x1c, 0);
        Write8(sd + 2, (UCHAR)((Read(sd) & priority) >> 16));
        if (Read(sd + 0x18) || Read(sd + 0x1c) || (Read(sd) & (run | srst)))
            return STATUS_IO_DEVICE_ERROR;
        if (State() != STATUS_SUCCESS) return State();
        result.DetachedMask |= bit;
        return STATUS_SUCCESS;
    }
    bool Quiet() {
        return !((Read(dsp + idr) | Read(dsp + ida) | Read(dsp + tdr)) & busy) &&
            !(Read(dsp + ctl) & 3) && !(Read(dsp + 8) & 1) && State() == STATUS_SUCCESS;
    }
    NTSTATUS Rom(ULONG target, ULONG ms) {
        UINT64 start = KeQueryInterruptTime();
        do {
            result.RomStatus = Read(dsp + fsr);
            if (State() != STATUS_SUCCESS) return State();
            if ((result.RomStatus & busy) || !CheckStream(in, true) ||
                !CheckStream(out, target == 5)) return STATUS_IO_DEVICE_ERROR;
            if ((result.RomStatus & 0xffffffu) == target) return STATUS_SUCCESS;
            Pause();
        } while (!Expired(start, ms));
        return STATUS_IO_TIMEOUT;
    }
    NTSTATUS AckTx() {
        Write(dsp + ida, busy);
        if (Read(dsp + ida) & busy) return STATUS_IO_DEVICE_ERROR;
        return State();
    }
    NTSTATUS AckRx() {
        // Match the V29 fix: copy payload, clear BUSY, signal DONE and
        // flush posted writes before publishing either completion.
        Write(dsp + tdr, busy);
        Write(dsp + tda, busy);
        if (Read(dsp + ctl) & 3) return STATUS_IO_DEVICE_ERROR;
        return State();
    }
    bool Capability(PUCHAR cap, ULONG id, ULONG span) {
        SIZE_T offset = (SIZE_T)cap - (SIZE_T)hda;
        return cap && offset >= 0x80 + 0x20 * f->numStreams && offset <= 0x4000u - span &&
            !(offset & 3) && ((Read(cap) >> 16) & 0xfffu) == id;
    }
    bool PositionMatches() {
        const auto &pos = p.Position;
        if (!pos.MappingCreated || !pos.Pages || !pos.SystemAddress ||
            pos.MappedBytes != PAGE_SIZE || !pos.LogicalAddress.QuadPart) return false;
        // Position updates remain disabled throughout. This address is
        // needed only by the global HDA flush, after both streams detach.
        bool bound = p.PositionPublished && !p.PositionDetached;
        ULONG low = bound ? pos.LogicalAddress.LowPart : 0;
        ULONG high = bound ? (ULONG)pos.LogicalAddress.HighPart : 0;
        return Read(hda + 0x70) == low && Read(hda + 0x74) == high && State() == STATUS_SUCCESS;
    }
    bool NoOtherDma() {
        // This driver never starts command rings. Reject an inherited DMA
        // or interrupt owner rather than clearing its state.
        return !Read(hda + 0x20) && !Read(hda + 0x38) &&
            !(Read8(hda + 0x4c) & 3) && !(Read8(hda + 0x5c) & 7) &&
            !Read(hda + 0x40) && !Read(hda + 0x44) &&
            !Read(hda + 0x50) && !Read(hda + 0x54) &&
            !(Read8(hda + 0x104a) & 5) && PositionMatches();
    }
    bool Stopped() {
        // GCAP also describes bidirectional streams. This parent manages
        // dedicated descriptors only, so reject any unaccounted engine.
        ULONG caps = Read16(hda);
        if ((caps & 0xf8u) || ((caps >> 8) & 15u) != f->captureStreams ||
            (caps >> 12) != f->playbackStreams || (caps & 1u) != (ULONG)!!f->is64BitOK ||
            f->numStreams != f->captureStreams + f->playbackStreams ||
            !NoOtherDma()) return false;
        for (ULONG i = 0; i < f->numStreams; ++i) {
            if (!f->streams[i].Reserved || !Idle(i)) return false;
        }
        return true;
    }
    // HDA 1.0a §§3.3.7 and 3.3.10. This is a controller pipeline flush.
    // The position page stays mapped even after we clear its address.
    NTSTATUS FlushPipelines() {
        ULONG gctl = Read(hda + 8);
        if ((gctl & 3) != 1 || (Read16(hda + 0x10) & 2) || !Stopped())
            return STATUS_DEVICE_NOT_READY;
        if (p.PositionPublished || !p.BootPublished || result.DetachedMask != p.BootPublished)
            return STATUS_INVALID_DEVICE_STATE;
        p.PositionPublished = TRUE;
        KeMemoryBarrier();
        Write(hda + 0x74, (ULONG)p.Position.LogicalAddress.HighPart);
        Write(hda + 0x70, p.Position.LogicalAddress.LowPart);
        if (!Stopped() || Read(hda + 8) != gctl || (Read16(hda + 0x10) & 2) ||
            State() != STATUS_SUCCESS) return STATUS_IO_DEVICE_ERROR;
        Write(hda + 8, gctl | 2);
        UINT64 start = KeQueryInterruptTime();
        while (!(Read16(hda + 0x10) & 2)) {
            if (State() != STATUS_SUCCESS) return State();
            if (Expired(start, 100)) return STATUS_IO_TIMEOUT;
            Pause();
        }
        ULONG observed = Read(hda + 8);
        if ((observed & ~2u) != gctl || !Stopped()) return STATUS_IO_DEVICE_ERROR;
        if (observed & 2) Write(hda + 8, gctl);
        if (Read(hda + 8) != gctl || !(Read16(hda + 0x10) & 2)) return STATUS_IO_DEVICE_ERROR;
        Write16(hda + 0x10, 2); // W1C only the completion we just requested
        if ((Read16(hda + 0x10) & 2) || Read(hda + 8) != gctl || !Stopped())
            return STATUS_IO_DEVICE_ERROR;
        result.PipelineFlushed = 1;
        Write(hda + 0x70, 0);
        Write(hda + 0x74, 0);
        if (Read(hda + 0x70) || Read(hda + 0x74) || State() != STATUS_SUCCESS)
            return STATUS_IO_DEVICE_ERROR;
        p.PositionDetached = TRUE;
        return Stopped() ? STATUS_SUCCESS : STATUS_IO_DEVICE_ERROR;
    }
    NTSTATUS Transfer() {
        if (!hda || !dsp || f->m_BAR0.Len != 0x4000 || f->m_BAR4.Len != 0x100000 ||
            !Capability(pp, 3, 8) || !Capability(spb, 4, 0x44) ||
            ((SIZE_T)pp < (SIZE_T)spb + 0x44 && (SIZE_T)spb < (SIZE_T)pp + 8))
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        if ((Read(hda + 8) & 3) != 1 || (Read16(hda + 0x10) & 2) ||
            Read(spb + 4) || Read(spb + 0x40) || !Stopped()) return STATUS_DEVICE_BUSY;
        // Prior Pujjo cold audits saw GPROCEN with no stream routes and
        // core 0 held reset/stalled. Preserve that bit if inherited.
        ULONG initialPp = Read(pp + 4);
        if (initialPp & ~processing) return STATUS_DEVICE_BUSY;
        originalGuard = Guardband();
        if (State() != STATUS_SUCCESS) return State();
        if (!initialPp) {
            processingAdded = true;
            if (!Change(pp + 4, processing, processing)) return STATUS_IO_DEVICE_ERROR;
        }
        ULONG initialCore = Read(dsp + core);
        if (!Quiet() || (initialCore & 0xffff0000u) ||
            (initialPp && (initialCore & (stall | reset)) != (stall | reset)) ||
            Read(pp + 4) != processing || !Stopped()) return STATUS_DEVICE_BUSY;
        coreOwned = true;
        NTSTATUS s = PowerDown();
        if (s == STATUS_SUCCESS) s = Program(out);
        if (s == STATUS_SUCCESS) s = Program(in);
        if (s == STATUS_SUCCESS) s = Start(in);
        if (s != STATUS_SUCCESS) return s;
        const ULONG held = stall | reset, powered = spa | cpa;
        s = CoreStep(spa, spa, powered | held, powered | held);
        if (s != STATUS_SUCCESS) return s;
        if (!Quiet()) return STATUS_DEVICE_BUSY;
        Write(dsp + idr, 0x81004000u); // ROM PURGE, playback tag 1 encoded as 0
        s = CoreStep(reset, 0, powered | held, powered | stall);
        if (s == STATUS_SUCCESS) s = CoreStep(stall, 0, powered | held, powered);
        if (s == STATUS_SUCCESS) s = Wait(dsp + ida, busy, busy, 2000);
        if (s == STATUS_SUCCESS) s = AckTx();
        if (s == STATUS_SUCCESS) s = Rom(1, 2000);
        if (s != STATUS_SUCCESS) return s;
        if (!Quiet() || !(Read(spb + 4) & (1u << out)) ||
            Read(spb + 0x40) != p.FirmwareBytes) return STATUS_DEVICE_PROTOCOL_ERROR;
        s = Start(out);
        return s == STATUS_SUCCESS ? Rom(5, 4000) : s;
    }
    NTSTATUS Detach() {
        cleanup = true;
        NTSTATUS play = Stop(out);
        NTSTATUS capture = Stop(in); // attempt independently, even on playback failure
        NTSTATUS s = play != STATUS_SUCCESS ? play : capture;
        if (creditSet && play == STATUS_SUCCESS) {
            Write(spb + 0x40, 0);
            if (Read(spb + 0x40) || !Change(spb + 4, 1u << out, 0))
                s = STATUS_IO_DEVICE_ERROR;
        }
        if (guardSet && capture == STATUS_SUCCESS) {
            Write8(hda + 0x1048, (UCHAR)((Guardband() & ~63u) | (originalGuard & 63u)));
            if ((Guardband() & 63u) != (originalGuard & 63u)) s = STATUS_IO_DEVICE_ERROR;
        }
        ULONG clear = decoupled & ~(p.BootPublished & ~result.DetachedMask);
        if (clear && !Change(pp + 4, clear, 0)) s = STATUS_IO_DEVICE_ERROR;
        cleanup = false;
        return Lost(f) ? STATUS_NO_SUCH_DEVICE : s;
    }
    NTSTATUS Ready() {
        result.RomStatus = Read(dsp + fsr);
        if ((result.RomStatus & 0x80ffffffu) != 5) return STATUS_IO_DEVICE_ERROR;
        NTSTATUS s = Wait(dsp + tdr, busy, busy, 3000);
        if (s != STATUS_SUCCESS) return s;
        ULONG header = Read(dsp + tdr), ext = Read(dsp + tdd);
        if (!(header & busy) || (Read(dsp + ida) & busy)) return STATUS_DEVICE_PROTOCOL_ERROR;
        s = AckRx();
        if (s != STATUS_SUCCESS) return s;
        return pj_ipc4_is_cold_fw_ready(header & ~busy, ext) ?
            STATUS_SUCCESS : STATUS_DEVICE_PROTOCOL_ERROR;
    }
    NTSTATUS Query(const pj_ipc4_packet *request, PUCHAR mailbox, ULONG *bytes) {
        if (!Quiet()) return STATUS_DEVICE_PROTOCOL_ERROR;
        Write(dsp + idd, request->extension);
        Write(dsp + idr, request->primary | busy);
        bool done = false, replied = false;
        UINT64 start = KeQueryInterruptTime();
        do {
            if (State() != STATUS_SUCCESS) return State();
            if (Read(dsp + ida) & busy) {
                if (done) return STATUS_DEVICE_PROTOCOL_ERROR;
                NTSTATUS s = AckTx();
                if (s != STATUS_SUCCESS) return s;
                done = true;
            }
            ULONG header = Read(dsp + tdr);
            if (header & busy) {
                ULONG primary = header & ~busy, ext = Read(dsp + tdd);
                bool valid = !replied && pj_ipc4_reply_matches(request->primary, primary) &&
                    !(primary & 0xffffffu) &&
                    pj_ipc4_large_reply_size(request->extension, ext,
                        PJ_IPC4_MAX_MAILBOX_PAYLOAD, bytes) == PJ_IPC4_VALID &&
                    *bytes && !(*bytes & 3u);
                if (valid) {
                    for (ULONG i = 0; i < *bytes; i += 4) {
                        if (State() != STATUS_SUCCESS) return State();
                        // Payload DWORDs may legitimately be all ones.
                        ULONG word = READ_REGISTER_ULONG((ULONG *)(dsp + uplink + i));
                        RtlCopyMemory(mailbox + i, &word, sizeof(word));
                    }
                }
                NTSTATUS s = AckRx();
                if (s != STATUS_SUCCESS) return s;
                if (!valid) return STATUS_DEVICE_PROTOCOL_ERROR;
                replied = true;
            }
            if (done && replied) return Quiet() ? STATUS_SUCCESS : STATUS_DEVICE_PROTOCOL_ERROR;
            Pause();
        } while (!Expired(start, 500));
        return STATUS_IO_TIMEOUT;
    }
    NTSTATUS Shutdown() {
        cleanup = true;
        NTSTATUS s = coreOwned ? PowerDown() : STATUS_SUCCESS;
        if (s == STATUS_SUCCESS && processingAdded && result.DetachedMask == p.BootPublished &&
            !Change(pp + 4, processing, 0)) s = STATUS_IO_DEVICE_ERROR;
        if (s == STATUS_SUCCESS && p.BootPublished && result.DetachedMask == p.BootPublished) {
            if (Read(pp + 4) != (processingAdded ? 0u : processing) ||
                Read(spb + 4) || Read(spb + 0x40) || Guardband() != originalGuard)
                s = STATUS_IO_DEVICE_ERROR;
            else s = FlushPipelines();
        }
        if (coreOwned && !p.BootPublished) p.BootFault = TRUE;
        return Lost(f) ? STATUS_NO_SUCH_DEVICE : s;
    }

public:
    ParentBoot(PFDO_CONTEXT context, PJ_BOOT_RESULT &r)
        : f(context), p(f->Parent), result(r), hda(f->m_BAR0.Base.baseptr),
          dsp(f->m_BAR4.Base.baseptr), pp(f->ppcap), spb(f->spbcap) {}
    void Run(PUCHAR mailbox) {
        PJ_LOADER_IO io = {
            this,
            [](PVOID c) { return ((ParentBoot *)c)->Transfer(); },
            [](PVOID c) { return ((ParentBoot *)c)->Detach(); },
            [](PVOID c) { return ((ParentBoot *)c)->Ready(); },
            [](PVOID c, const pj_ipc4_packet *req, PUCHAR buf, ULONG *n) {
                return ((ParentBoot *)c)->Query(req, buf, n);
            },
            [](PVOID c) { return ((ParentBoot *)c)->Shutdown(); }
        };
        PjRunParentLoader(&io, p.ExpectedVersion, mailbox, &result);
    }
};
}

// FCNTRL is global. The isolated FDO has no ISR, DPC, codec or other
// allocator. The caller holds Lifecycle throughout ownership and shutdown.
static BOOLEAN FreezeStreams(PFDO_CONTEXT f)
{
    BOOLEAN ok = !Lost(f) && !Closing(f) && !f->dspInterruptCallback;
    for (ULONG i = 0; ok && i < f->numStreams; ++i) {
        HDAC_STREAM &stream = f->streams[i];
        bool leased = i == f->Parent.Capture || i == f->Parent.Playback;
        ok = leased == !!stream.Reserved && !stream.PdoContext && !stream.running &&
            !stream.mdlBuf && !stream.Audio.Pages && !stream.irqReceived && !stream.isr.IsrCallback;
    }
    if (ok) {
        for (ULONG i = 0; i < f->numStreams; ++i) f->streams[i].Reserved = TRUE;
    }
    return ok;
}

// Lifecycle held for the whole call, including transfer, reply and shutdown.
static NTSTATUS BootLocked(PFDO_CONTEXT f, const UCHAR *image, ULONG bytes, PJ_BOOT_RESULT *result)
{
    PJ_PARENT &p = f->Parent;
    if (!p.BootOnly || f->ControllerEnabled || p.Exposed || p.PositionPublished ||
        p.Corb.Pages || p.Rirb.Pages || p.Capture != 0 || p.Playback != 7)
        return result->ExchangeStatus = STATUS_DEVICE_NOT_READY;
    NTSTATUS s = StageLocked(f, image, bytes, &result->Token);
    if (s != STATUS_SUCCESS) return result->ExchangeStatus = s;
    if (!FreezeStreams(f)) {
        DropLease(f);
        return result->ExchangeStatus = STATUS_DEVICE_BUSY;
    }
    auto buf = (PUCHAR)ExAllocatePool2(POOL_FLAG_NON_PAGED, PJ_IPC4_MAX_MAILBOX_PAYLOAD,
                                      SKLHDAUDBUS_POOL_TAG);
    if (buf) {
        ParentBoot boot(f, *result);
        boot.Run(buf);
        ExFreePoolWithTag(buf, SKLHDAUDBUS_POOL_TAG);
    } else result->ExchangeStatus = STATUS_INSUFFICIENT_RESOURCES;
    result->PublishedMask = p.BootPublished;
    if (result->ShutdownStatus != STATUS_SUCCESS) p.BootFault = TRUE;
    if (p.BootPublished || p.PositionPublished) result->RetirementStatus = STATUS_NOT_SUPPORTED;
    if (!p.BootPublished && !p.PositionPublished && !p.BootFault) {
        for (ULONG i = 0; i < f->numStreams; ++i)
            if (i != p.Capture && i != p.Playback) f->streams[i].Reserved = FALSE;
    }
    DropLease(f);
    if (Lost(f)) return STATUS_NO_SUCH_DEVICE;
    if (result->ExchangeStatus != STATUS_SUCCESS) return result->ExchangeStatus;
    if (result->ShutdownStatus != STATUS_SUCCESS) return result->ShutdownStatus;
    return result->RetirementStatus;
}

static NTSTATUS LoadFirmware(PVOID ctx, PJ_BOOT_RESULT *result)
{
    if (!ctx || !result) return STATUS_INVALID_PARAMETER;
    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return STATUS_INVALID_DEVICE_STATE;
    auto f = (PFDO_CONTEXT)ctx;
    *result = {};
    PJ_TOKEN before;
    {
        Guard guard(f);
        NTSTATUS admission = PjControllerAdmission(f);
        if (admission != STATUS_SUCCESS) return result->ExchangeStatus = admission;
        if (!f->Parent.BootOnly || !f->Parent.Online || Lost(f) || Closing(f) || f->Parent.BootPublished ||
            f->Parent.BootFault || f->Parent.IdleHeld)
            return result->ExchangeStatus = STATUS_DEVICE_NOT_READY;
        before = f->Parent.Token;
    }
    // Never hold the parent lifecycle mutex across filesystem I/O. Only
    // the same prepared FDO and unchanged lease generation may proceed.
    PVOID image = NULL;
    ULONG bytes = 0;
    NTSTATUS s = SofLoadFirmwareFile(
        L"\\SystemRoot\\System32\\drivers\\intel\\sof-ipc4\\adl-n\\sof-adl-n.ri", &image, &bytes);
    if (s != STATUS_SUCCESS) return result->ExchangeStatus = s;
    {
        Guard guard(f);
        s = PjControllerAdmission(f);
        if (s == STATUS_SUCCESS && (before.Epoch != f->Parent.Token.Epoch ||
            before.Generation != f->Parent.Token.Generation || Lost(f) || Closing(f)))
            s = STATUS_DEVICE_NOT_READY;
        if (s == STATUS_SUCCESS) s = BootLocked(f, (PUCHAR)image, bytes, result);
        else result->ExchangeStatus = s;
    }
    SofFreeFirmwareBuffer(image);
    return s;
}
