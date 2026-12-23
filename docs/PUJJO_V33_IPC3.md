# Pujjo V33 · Alder Lake-N IPC3

Branch `pujjo-v33-ipc3` starts at [V32 c74c750](https://github.com/Lennie-lol/pujjo-SOF-windows-audio/commit/c74c750ae4781b1639f28d104a16d6c22f2e8e63). The driver revision under test is `ae7233f8615e144b3cea722e19ff3ec9185fe9b1`.

**Decision — keep physical admission closed.** This is a Windows IPC3 client implementation with an unimplemented controller service. There is no Windows DSP boot, runtime firmware readback, persistent operation or audible output result. No installation, signing, certificate import, security change, device write or physical test package was performed or authorized by this build.

## Evidence and limits

The operator reports physical Ubuntu boot on Pujjo, PCI 8086:54C8, sof-audio-pci-intel-tgl, intel/sof/community/sof-adl-n.ri, SOF 2.2.0-57864, firmware ABI 3:22:1, kernel ABI 3:23:1 and sof-adl-rt1019-rt5682.tplg despite absent NHLT. Headset, speakers, HDMI and DMIC enumerated. HDMI stream initialization returned -5 (EIO) and DMIC16kHz -22 (EINVAL). Neither error identifies a unique cause. Enumeration alone does not demonstrate analog playback. This materially strengthens the case for IPC3 on this board.

The uploaded ZIP and text file did not appear in the Cloud filesystem. Physical facts here come from the supplied summary. I compared the published Dell release to the V32 evidence and inspected public upstream binaries and source. No claim is made about the exact Ubuntu file hashes, kernel revision, live mailbox bytes, or contents of the missing attachments.

### Resolved upstream reference

[sof-bin snapshot](https://github.com/thesofproject/sof-bin/tree/fcd5ae85ead7ecd67ff199335b61fac825843ca0/v2.2.x) supplies both pins. In the community directory the ADL-N entry is a relative symlink to sof-tgl.ri. A raw download of the link alone returns ten bytes. Resolve it before hashing. The Windows reader expects a regular resolved file.

| Artifact | Bytes | SHA-256 |
| --- | ---: | --- |
| sof-v2.2/community/sof-tgl.ri | 525056 | `e3489dcb277e87eee8bc091ab7d51163a63c85541c22522775122b54263769f3` |
| sof-tplg-v2.2/sof-adl-rt1019-rt5682.tplg | 49907 | `b0c08e8f0ef9067320b2f4251d110c57dfa28498827639b8250ec056d390675e` |

The v2.2.1 topology had the same digest. The [earlier ChromeOS capture](PUJJO_REV3_WINDOWS_OBSERVATIONS.md) has a different 55,903-byte file under the same name. Neither filename nor ABI is sufficient to substitute another artifact. Compare resolved files from the actual Ubuntu installation before any hardware proposal. Digest matching identifies input bytes. ROM authentication remains a separate hardware decision.

## Dell comparison and Intel boot path

The public [cbsof 0.6.4 release](https://github.com/ferrellsl/Chromebook-SOF-Audio/releases/tag/v0.6.4) contains a 76,696-byte cbsof.sys with SHA-256 `6083a2cbfb44a57275f6d8bfae7e68a5e9edefdb264d89c485d2eea72e2634e2`, matching the [V32 record](PUJJO_V32_FUNCTIONAL_AUDIO.md). It ships sof-glk.ri, three CBTP command lists, DA7219 and MAX98357A drivers. No release script was run. [Dell reference DSP code](https://github.com/ferrellsl/Chromebook-SOF-Audio/blob/5ac7bac40cd1a39718c8be7e46023e9161573f1d/drivers/cbsof/cbsof/dsp.cpp#L332) demonstrates stripping XMan, retaining firmware independent of a PCM open, using mailbox replies and reestablishing state after firmware loss. Those concepts transfer. Its contiguous allocation below 4 GiB, physical BDLE addresses, bus-specific cleanup and GLK graph are excluded. V33 faults the session on ambiguous IPC instead of replaying commands after loss.

| Property | Gemini Lake | Alder Lake-N |
| --- | --- | --- |
| Linux dispatch | [GLK](https://github.com/torvalds/linux/blob/v6.12/sound/soc/sof/intel/pci-apl.c#L54) uses [APL](https://github.com/torvalds/linux/blob/v6.12/sound/soc/sof/intel/apl.c) | [ADL-N](https://github.com/torvalds/linux/blob/v6.12/sound/soc/sof/intel/pci-tgl.c#L186) uses [TGL](https://github.com/torvalds/linux/blob/v6.12/sound/soc/sof/intel/tgl.c#L129), supports IPC3 and IPC4, defaults to IPC3 in v6.12 |
| Linux core descriptor | 2 cores, host mask 3, initial mask 1 | 4 cores, host mask 1, initial mask 1 |
| ROM init timeout in descriptor | 150 ms | 300 ms |
| IPC | HIPCI, HIPCIE and HIPCT | CNL HIPCIDR, HIPCIDA, HIPCTDR and HIPCTDA |
| Loader | Dell render stream and GLK image | TGL ICCMAX capture plus code-loader playback and resolved community RI |

### Linux v6.12 cold boot trace

1. [IPC3 loader](https://github.com/torvalds/linux/blob/v6.12/sound/soc/sof/ipc3-loader.c#L112) parses XMan. V33 checks the precise manifest layout and skips 768 bytes, leaving 524,288 bytes starting with `$CPD`. The client passes this immutable CPU span to Cold for the duration of the call.
2. [ICCMAX wrapper](https://github.com/torvalds/linux/blob/v6.12/sound/soc/sof/intel/hda-loader.c#L341) saves the LTRP guardband and prepares a page-sized capture sink. [hda_cl_prepare](https://github.com/torvalds/linux/blob/v6.12/sound/soc/sof/intel/hda-loader.c#L55) obtains a stream and device scatter/gather allocation, programs HDA stream parameters and gives playback SPIB credit for the payload. Linux copies the stripped payload into the loader allocation.
3. [cl_dsp_init](https://github.com/torvalds/linux/blob/v6.12/sound/soc/sof/intel/hda-loader.c#L105) powers the host-managed mask, sets SSP clock roles, sends BUSY plus ROM_CONTROL and PURGE with the zero-based stream field, then releases reset and stall on core 0. Tag 1 encodes as 0x81004000. Wait for HIPCIDA DONE, clear it with write-one-to-clear, enable IPC interrupts and require ROM INIT_DONE (1). Reject invalid MMIO, HALTED, loss or timeout.
4. [hda_cl_copy_fw](https://github.com/torvalds/linux/blob/v6.12/sound/soc/sof/intel/hda-loader.c#L296) starts playback and waits for FW_ENTERED (5). Stop on success or error, disable SPIB, clean up both streams and restore the guardband. Firmware entry precedes the independent ready check. The Linux retry loop cannot be transferred until Windows can safely retire each attempt.
5. [CNL IPC3 IRQ](https://github.com/torvalds/linux/blob/v6.12/sound/soc/sof/intel/cnl.c#L115) handles DONE and BUSY independently. A normal [host request](https://github.com/torvalds/linux/blob/v6.12/sound/soc/sof/intel/cnl.c#L291) writes the command into the host box and rings HIPCIDR BUSY. Mask DONE, copy the host-box reply before clearing HIPCIDA DONE, then unmask. For HIPCTDR BUSY, distinguish panic from DSP events, copy the upbox before clearing BUSY and writing HIPCTDA DONE. Drain both causes when simultaneous. Never satisfy a pending host request with an unsolicited notification. The controller service must enforce serialization, timeouts, IRQ rundown, event freshness and fault mute.
6. [IPC3 ready handling](https://github.com/torvalds/linux/blob/v6.12/sound/soc/sof/ipc3.c#L825) uses the uplink and [window descriptors](https://github.com/torvalds/linux/blob/v6.12/sound/soc/sof/ipc3.c#L651). The [SOF 2.2 platform](https://github.com/thesofproject/sof/blob/v2.2/src/platform/intel/cavs/platform.c#L52) embeds a 108-byte record at RI file offset 524616 in this artifact. Its reproducible counter is 65535, its ASCII tag is 57864 and ABI is 0x03016001. The client checks version, source hash, flags and command 0x70000000. A static embedded record exercises the parser only. The D3 persistence flag does not qualify Windows resume.

| DSP BAR offset | Bytes | XMan region |
| --- | ---: | --- |
| 0x80000 | 4096 | Registers including ROM status |
| 0x81000 | 4096 | Upbox, DSP notifications and FW_READY |
| 0xA0000 | 8192 | Downbox, host commands and replies |
| 0xC0000 / 0xC0800 | 2048 each | Debug / exception |
| 0xC1000 | 4096 | Stream positions |
| 0xE0000 | 8192 | Trace |

These use [SRAM_WINDOW_OFFSET](https://github.com/torvalds/linux/blob/v6.12/sound/soc/sof/intel/hda.h#L162) of 0x80000 plus 0x20000 times the window ID plus the region offset. The IPC3 command limit is 384 bytes. IPC4 large-config queries, copier IDs and its separate notification/reply convention do not apply here.

## Windows implementation boundary

* [Loader.c](../src/driver/Loader.c) shares a file reader with fixed per-call sizes, checks the length before allocating, rejects short reads and hashes both IPC3 inputs with kernel CNG. The IPC4 wrapper still requires its original exact length and retains its separate validator. The regression for this guard now checks both the wrapper and the shared reader.
* [PujjoManaged.c](../src/driver/managed/PujjoManaged.c) checks board identity and the unchanged [controller gate](../parent/PujjoAdmission.cpp) before querying a new private interface. The old interface can be selected only if the new query is unsupported or absent. Failed IPC3 boot never switches protocol. Both files are required before Cold. The client keeps the token across PCM closes, ends it on power exit or loss and allows one attempted cold entry. Resume and automatic recovery remain disabled.
* [PujjoIpc3.c](../src/driver/managed/PujjoIpc3.c) validates the pinned layout, checks ready, emits SSP0 and PCM structures and bounds replies. [PujjoOwner.h](../src/driver/managed/PujjoOwner.h) defines a proposed service. No provider exists. Cold, actual MMIO and ISR/DPC, graph construction, PGA gain translation, DMA cadence conversion and survival through teardown all remain provider work. The managed client has no BAR, MDL or bus address access. A matching interface alone cannot authorize it.
* A provider may return no qualified headphone description and leave only a boot session. Otherwise the existing measured geometry, board qualification, clock, analog, jack and gain checks still apply. The 96-byte SSP geometry check remains a qualification requirement. It is never transmitted as an IPC3 DAI packet. Absent NHLT on Ubuntu gives no authority to fabricate Windows profiles.
* The isolated V31 [parent](../parent/PujjoBoot.inl) already contains comparable core, PURGE, playback and ICCMAX operations. It polls with IRQs masked, uses fixed streams, expects an IPC4 notification and shuts down after its query. It cannot deliver a persistent shared controller service. Its admission, ownership checks and shutdown behavior are unchanged.

## Headphones first

[ADL machine matching](https://github.com/torvalds/linux/blob/v6.12/sound/soc/intel/common/soc-acpi-intel-adl-match.c#L639) can derive the filename from amplifier and codec names. [adl_rt5682_def](https://github.com/torvalds/linux/blob/v6.12/sound/soc/intel/boards/sof_rt5682.c#L820) selects codec SSP0, amplifier SSP1, MCLK and four iDisp links. The topology name alone cannot identify the exact codec silicon.

| PCM | Route and status |
| --- | --- |
| 1 Headset | Playback pipeline 2, PCM1P → BUF2.0 → PGA2.0 → BUF2.1 → SSP0.OUT. Capture pipeline 3 deferred. |
| 0 Speakers | SSP1, 19.2 MHz MCLK, 3.072 MHz BCLK, 48 kHz, two 32-bit slots, 24 valid bits. RT1019P stays disabled pending SDB polarity, calibration, gain and thermal qualification. |
| 2–5 HDMI1–4 | Existing display bus untouched. No IPC3 HDMI graph or Windows coexistence test. Investigate the Linux EIO separately with sink and ELD evidence. |
| 6 EchoRef | No endpoint published by V33 IPC3. |
| 99 DMIC | 48 kHz, 32-bit FIFO, PDM0 and PDM1 A+B, 200 ms unmute ramp. |
| 100 DMIC16kHz | 16 kHz, 32-bit FIFO, PDM0 A+B, 400 ms ramp. Both DMIC links request 2.4–4.8 MHz and 40–60% duty. Confirm wiring and shared-clock constraints before addressing EINVAL. |

[SSP setup](https://github.com/torvalds/linux/blob/v6.12/sound/soc/sof/ipc3-topology.c#L1384) yields I²S 0x4001, normal clocks consumed by the codec, MCLK 19.2 MHz, BCLK 2.4 MHz, frame sync 48 kHz, two 25-bit slots, 24 valid bits, masks 3/3, MCLK ID 0, direction 1, clock control 0x80 (early BCLK), zero delay and quirks. V33 passes the initial 216-byte DAI_CONFIG to Phones. The provider must implement widget and route creation, connection, completion, stage-specific DAI flags and a muted PGA. It must supply the actual PCM1P component ID and reject incompatible MCLK overrides.

[Codec probe](https://github.com/torvalds/linux/blob/v6.12/sound/soc/codecs/rt5682s.c#L3109) enables supplies, handles optional LDO, waits at least 50 ms, checks identity, resets and patches, waits 20–25 ms after the DLDO change and calibrates. [HP calibration](https://github.com/torvalds/linux/blob/v6.12/sound/soc/codecs/rt5682s.c#L2992) polls completion up to 60 times with roughly 10 ms sleeps, then restores state. [Machine hw_params](https://github.com/torvalds/linux/blob/v6.12/sound/soc/intel/boards/sof_rt5682.c#L262) targets 512 × sample rate, or 24.576 MHz. RT5682S uses PLL2 for this 19.2 MHz input. RT5682 uses PLL1. The codec call uses sample width while the SSP frame has 50 BCLK cycles. Verify identity, clock edges, padding and real lock, depop timing, DAC routing, fault mute, JD1 and unplug behavior before accepting the [existing codec control](../src/driver/peripheral/PujjoRt5682sControl.c). No guessed analog recipe was added.

The selected [PCM](https://github.com/torvalds/linux/blob/v6.12/sound/soc/sof/ipc3-pcm.c#L55) format is 48 kHz stereo S24_4LE. Topology permits 2–16 periods of 192–16384 bytes with a 65536-byte buffer. V33 chooses 16 × 4096 for the private HDA ring. This requires an owner bridge to the two CPU halves with the existing bounded lead and completion timestamps. The command carries tag 1–15 and a zero page-table address, requiring independently validated HDA stream-tag operation. The [firmware handler](https://github.com/thesofproject/sof/blob/v2.2/src/ipc/ipc3/handler.c#L316) echoes the PCM command and component. V33 requires a complete aligned 76-byte position slot and successful status. Other commands require a successful 12-byte generic reply.

Run reserves a muted route, requests PCM_PARAMS, checks the codec and jack, starts the HDA side, sends TRIG_START and then applies the qualified ceiling. [Linux trigger ordering](https://github.com/torvalds/linux/blob/v6.12/sound/soc/sof/pcm.c#L340) starts the platform first for IPC3 and stops IPC first. V33 deactivates CPU transfer, requests mute and codec shutdown, stops the DSP and HDA stream, frees PCM and releases the reservation. Fault or loss suppresses further DSP commands. Synchronous callback drain and hardware containment remain owner obligations even after failures.

## DMA and physical release decision

[Windows HDA bus V3](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/hdaudio/ns-hdaudio-_hdaudio_bus_interface_v3) includes stream, buffer and notification services. Its documented members do not expose an ADL-N SOF cold loader, cAVS IPC arbitration or a requester-wide retirement contract. [DMA IOMMU V3](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/ns-wdm-dma_iommu_interface_v3) supplies domains and mapping operations. [UnmapLogicalRange](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nc-wdm-iommu_unmap_logical_range) removes mappings and [FlushDomain](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nc-wdm-iommu_flush_domain) invalidates TLB entries. Neither description guarantees drainage of previously accepted device transactions. [PutDmaAdapter](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nc-wdm-pput_dma_adapter) requires teardown on STOP after DMA completion and resource release. No supported safe retirement solution was established for this requester.

One PCI owner must arbitrate HDMI and DSP, own all HAL mappings and isolate any failing requester even after loss of MMIO. Cover the payload, playback BDL, capture page and BDL, position page, later rings and every partial address exposure. Require a documented stop-and-drain or platform containment guarantee before reuse, including D0 failure, timeout, rebalance, sleep and surprise loss. A leaked device reference, RUN clear, fixed sleep or successful mapping invalidation cannot establish this. The Intel SST candidate discussed in V32 has no demonstrated custom SOF and Pujjo board service. An independent second PCI owner would introduce conflicting control.

Before any reversible package, obtain that guarantee and a reviewed provider, confirm local file identities and board profiles, exercise failure and rollback on a controlled system and preserve a proven display and recovery path. First physical milestones would be boot-only cold ready with timestamped IRQ and transfer evidence, sustained health without spontaneous reset, clean teardown and HDMI continuity. Only then consider muted clock measurements and limited-level headphone playback with independent fault mute. Speaker and microphone work follows separately.

## Validation results

[Machine-readable results and all binary hashes](PUJJO_V33_VALIDATION.json) cover the tested driver revision. [Initial native run](https://github.com/Lennie-lol/pujjo-SOF-windows-audio/actions/runs/51375275566) passed. [Final native run](https://github.com/Lennie-lol/pujjo-SOF-windows-audio/actions/runs/51376350135) includes the revised trigger order and SSP0 packet. The historical workflow title still mentions IPC4. It rebuilt the managed client, isolated parent, IPC4 client, ROM loader, WaveRT, two probes and two control variants on Windows Server 2022 with VS2022 and WDK 10.0.26100.0. The archive SHA-256 and embedded revision were verified. Both managed link maps include admission and the IPC3 image, ready, encoder and reply functions. The workflow checked for forbidden controller and DMA symbols. GitHub emitted an action runtime deprecation notice.

| Managed x64 target | MSBuild | SHA-256 of unsigned output |
| --- | --- | --- |
| Debug | 0 warnings, 0 errors | `7D41F183763DCD796AFB2D5F1D9789995A644C928FC1B03B1B971994EC6ED374` |
| Release | 0 warnings, 0 errors | `B12AF80EE9CC53FA34AD4130941D9E95525F1D7C2B43EBFB1F6C9A7758B1B0CC` |

* Run `bash scripts/check_v33_ipc3.sh` with GCC or Clang on a disposable Linux host. Both passed with GCC 14.2 and Clang 19.1.7. The test fetches the two reference artifacts and Linux v6.12 headers. It checks hashes, topology fields, the embedded ready structure, malformed data, synthetic replies and exact Linux structure bytes. Both C ABI comparisons also passed ASan/UBSan and the IPC3 source passed GCC static analysis.
* The existing `tests/run_offline_suite.py` completed 78 commands with zero failed commands using the V32 pinned IPC4 image and the generated ALSA reference directory. One Panther Lake Zephyr ELF case skipped because the external fixture was absent. The pinned ALSA encoder run passed. These checks cover earlier functionality and mock transports.
* The existing `tests/run_compiler_matrix.py` completed 205 cases. 203 passed on first execution. Two voice page lease cases could not launch clang++. Both passed independently with the same strict and sanitizer flags after exposing the installed versioned Clang++ executable on PATH. The results file retains both outcomes.
* No synthetic result exercises a real interrupt, hardware DMA retirement, ROM acceptance, a live topology, actual power retention or an analog signal. The missing PCI owner remains the principal blocker.

The suite also lists two external-archive checks as skipped and two physical suites as unrun. I ran both archive checks separately using ZIPs assembled from the original Linux v6.12 source subset and the [pinned downstream Chromebook topology](https://github.com/WeirdTreeThing/chromebook-linux-audio/blob/84b700e271145df82ae71d0497af11705a2bb166/blobs/adl/sof-adl-rt1019-rt5682.tplg). Both passed. That 55,343-byte topology is a separate historical reference. Linux [rt1015p.c](https://github.com/torvalds/linux/blob/v6.12/sound/soc/codecs/rt1015p.c#L137) handles RTL1019 with an SDB GPIO. It does not establish Windows polarity or timing. The hardware suites stayed unrun.
