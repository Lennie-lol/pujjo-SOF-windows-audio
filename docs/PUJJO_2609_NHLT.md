# Pujjo1e on MrChromebox-2609.0

**Hold the Windows SST trial.** The PCI hardware ID matches Intel 10.29.0.12571. The physical SSDT identifies a two-channel PDM0 design. The tagged build has no identified producer for the Intel NHLT descriptor. Expect revision 1 function 0 to return **01** on cold boot. This prediction is testable below. There is no live method result, Intel firmware-ready event or microphone recording in the supplied data.

## What Windows actually saw

Google Pujjo1e, x64 build 26300, BIOS MrChromebox-2609.0. The single 8086:54C8 controller has `PCI\VEN_8086&DEV_54C8&CC_0401` in HardwareIds and MatchingBusIds12571. The current SklHDAudBus 1.0.6.0 (oem53.inf) already matches that same ID. A tie on ID does not predict driver ranking. The CSAUDIO ADSP has problem code zero but no reported service. The display path includes 281C AcxHdAudio 32.0.101.7095 (oem32.inf). Preserve this owner and verify audible HDMI separately. NativeNhlt returned Win32 1168 (element not found) for the standalone table. That API does not evaluate HDAS.

## Physical AML trace

Both ACPI checksums sum to zero modulo 256. SHA-256 for the supplied inputs, kept out of Git with the machine-specific inventory and disassemblies:

```text
27836b8d9a46cf821084acabca86a3553bdb0ad47302ba6c64db4055e1f92ae3  DSDT-0.aml
a384146594b52d29792ddfdd453cce0ad7f093a9b889c509a297aca898b06918  SSDT-1.aml
4e37048773747071f709ededbbd2b62912ca6de29ccd970d4067d7e3e2b32dcb  inventory.json
```

Stock ACPICA 20250404 `iasl -da DSDT-0.aml SSDT-1.aml` stops at duplicate CNMT. For joint resolution use a disposable [20250404 source tree](https://deb.debian.org/debian/pool/main/a/acpica-unix/acpica-unix_20250404.orig.tar.gz) with [this review-only parser change](../tools/pujjo-nhlt/iasl-review.patch). It permits repeated CNMT, SBTE, GBTE, BTRK and GBTR names in the disassembler. Never use this build to validate firmware. Run each direction in a fresh process to avoid stale namespace entries. No table edits or recompilation.

```sh
# Start in the ACPICA source directory with bison, flex, m4 and a C toolchain.
patch -p1 < "$REPO/tools/pujjo-nhlt/iasl-review.patch"
make iasl
review="$PWD/generate/unix/bin/iasl"
cd "$INPUTS"
iasl -p stock -d DSDT-0.aml
"$review" -e SSDT-1.aml -d DSDT-0.aml
"$review" -e DSDT-0.aml -d SSDT-1.aml
cmp stock.dsl DSDT-0.dsl
sha256sum DSDT-0.aml SSDT-1.aml inventory.json
```

The DSDT comparison passed. SSDT external argument counts remain guessed for MDSX, CFLR, CNVC, EDSX and S0IX. None is invoked by the traced HDAS method. The pair cannot establish the complete live namespace or how Windows handled duplicates.

* DSDT lines 43, 134–148 declare SystemMemory GNVS at 0x6fffe6e0, length 0x3a for this boot. ByteAcc fields NHLA (+0x1d, 64 bits) and NHLL (+0x25, 32 bits) reference runtime memory. The AML contains no values for them and neither table assigns them. Never reuse the physical address.
* Lines 1235–1290 put HDAS under `\_SB.PCI0`, _ADR 0x001f0003 (00:1f.3), _S0W 3. No local _STA, _CRS, _DEP or _PR0/_PR3 in the pair. SSDT line 2042 references HDAS in the PEPD power constraints. PCI enumeration and power readiness are separate questions.
* _DSM compares Arg0 with A69F886E-6CEB-4594-A41F-7B5DCE24C553. Function 0 returns a one-byte buffer 03 only for revision 1 with **both** fields nonzero, otherwise 01 for this UUID. Unknown UUID or function returns 00. Arg3 is unused.
* Function 1 does not repeat the guard. It writes NHLA into both minimum and maximum and NHLL into length of the read-only QWordMemory resource in NBUF. It returns the resource template, not NHLT bytes. Calling it despite 01 can yield a zero descriptor. Even 03 proves neither a valid range nor a valid endpoint.
* SSDT lines 3027–3120 show I2C3.RT58 (RTL5682, 0x1a at 400 kHz, both-edge GPIO 0x57, JD source 1) and I2C3.ALCP (RTL1019, SDB output GPIO 0x4b, no I²C resource). Both _STA methods return 0x0f. HDAS._DSD at lines 3681–3707 names speaker-tplg rt1019, hp-tplg rt5682 and **mic-tplg 2ch-pdm0**. These strings cannot supply Intel endpoint formats or coefficients.

## Why the address and length should stay zero

[MrChromebox-2609.0 source at 31d03637](https://github.com/MrChromebox/coreboot/tree/31d03637e656d6e8b22b34f07108b4b0fdf6b9c8). Reproduce in a fresh source checkout using the configuration step of build-uefi.sh only.

```sh
cp configs/adl_n/config.pujjo.uefi .config
make olddefconfig
grep -E '^CONFIG_(BOARD_GOOGLE_PUJJO|MAINBOARD_DIR|BASEBOARD_DIR|VARIANT_DIR|SOC_INTEL_ALDERLAKE_PCH_N|ACPI_SOC_NVS|DRIVERS_AUDIO_SOF|ACPI_NHLT|SOC_INTEL_COMMON_NHLT)=' .config
```

1. Under src/mainboard/google/brya, Kconfig selects Nissa and variant pujjo. variants/pujjo/variant.c includes the Pujjo1e panel VBT choice. variants/baseboard/nissa/devicetree.cb enables HDA DSP and iDisplay. Its gpio.c configures R4/R5 and R6/R7 for DMIC. Pin mux alone cannot establish microphone population.
2. [Pujjo override](https://github.com/MrChromebox/coreboot/blob/31d03637e656d6e8b22b34f07108b4b0fdf6b9c8/src/mainboard/google/brya/variants/pujjo/overridetree.cb#L580-L647) matches AUDIO option 0 ALC1019_ALC5682IVS, A23 jack and A11 SDB. DRIVERS_AUDIO_SOF is enabled. src/drivers/sof/sof.c translates _2ch_pdm0 into the observed _DSD string. It generates no NHLT.
3. src/acpi/gnvs.c acpi_create_gnvs zeroes newly allocated CBMEM GNVS. Existing allocations can be reused. acpi_fill_gnvs calls the SoC and board hooks. Alder Lake acpi.c fills DPTE and USB wake maps. No Brya writer for NHLA/NHLL was found. The Intel common block nvs.h and globalnvs.asl offsets match the dump.
4. [Intel serializer](https://github.com/MrChromebox/coreboot/blob/31d03637e656d6e8b22b34f07108b4b0fdf6b9c8/src/soc/intel/common/nhlt.c#L12-L29) would set nhla to acpi_addr and nhll to nhlt_current_size before serialization. Neither CONFIG_SOC_INTEL_COMMON_NHLT nor CONFIG_ACPI_NHLT is enabled. Their Makefile.mk gates exclude src/soc/intel/common/nhlt.c and src/lib/nhlt.c respectively. No Brya or Alder Lake endpoint builder or serialization call was found. [pch_hda.asl](https://github.com/MrChromebox/coreboot/blob/31d03637e656d6e8b22b34f07108b4b0fdf6b9c8/src/soc/intel/alderlake/acpi/pch_hda.asl) still supplies the generic consumer.

Thus the reviewed cold-boot path neither generates the table nor publishes it through GNVS. The BIOS string and matching AML do not authenticate every installed binary, payload or live CBMEM value.

## Physical verification in order of usefulness

**First try an existing trusted Linux live environment with current SOF support** if already permitted by the machine's boot policy. Cold boot without installing to disk or changing boot security. Keep the internal speakers muted. Let the OS choose its normal driver. Record these observations before any diagnostic module loads.

```sh
lspci -nnk -s 00:1f.3
sudo dmesg | grep -Ei '00:1f.3|sof-audio|firmware boot|tplg|nhlt|dmic|iommu|dmar'
arecord -l
```

Look for completed DSP boot with running firmware version and successful topology load on this controller. Record firmware and topology filenames, including whether the [Pujjo recovery name](PUJJO_REV3_WINDOWS_OBSERVATIONS.md) sof-adl-rt1019-rt5682.tplg appears. A requested filename or PCI driver alone proves little. If boot fails, retain the first error and stop stream tests. If a clearly identified internal DMIC PCM is available, disconnect external mics and use the live system's normal microphone controls. With consent, try the following in temporary live storage, substituting the actual card and device numbers and a supported format. Do not use a default or loopback source.

```sh
arecord -D hw:CARD,DEVICE --dump-hw-params -f S32_LE -r 48000 -c 2 -d 8 -V stereo /tmp/pujjo-mic.wav
```

Compare quiet, speech near the display and quiet again. Check both channels for corresponding changes, clipping, constant data and dropouts. Review privately on another device and discard the recording. A working SOF stream establishes a hardware baseline only. A missing Linux topology can block that baseline independently of Windows SST.

**To settle the live GNVS question**, use the [one-shot module](../tools/pujjo-nhlt/pujjo_nhlt.c) on the same reviewed firmware. It uses Linux's exported [acpi_evaluate_dsm](https://github.com/torvalds/linux/blob/v6.1/drivers/acpi/utils.c) with revision 1, function 0 and an empty package. It verifies DMI, BDF, PCI IDs and ACPI companion. No driver registration, rebinding, function 1, physical memory mapping, PCI writes or DMA. Loading an external module requires privilege and taints the running kernel until reboot. Use only if existing policy permits it, with matching headers and any required trusted signature. Skip if unavailable. Never disable lockdown, Secure Boot, code integrity or IOMMU. This is a Linux observation on a separate boot. Windows firmware-table APIs cannot issue this call. A Windows-specific result would require cooperation from the device stack via [IOCTL_ACPI_EVAL_METHOD](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/acpiioct/ni-acpiioct-ioctl_acpi_eval_method).

```sh
cd tools/pujjo-nhlt
make -C "/lib/modules/$(uname -r)/build" M="$PWD" W=1 modules
# After satisfying the system's existing module trust policy
sudo insmod ./pujjo_nhlt.ko && sudo rmmod pujjo_nhlt
sudo dmesg | grep 'pujjo_nhlt:' | tail -1
```

Use only a fresh log from this attempt. Build and MODPOST passed against Debian 6.1.0-50-amd64 with GCC and W=1. BTF was skipped without vmlinux. No module was loaded here.

| Fresh result | Decision |
|---|---|
| 01 | At least one field is zero. No advertised NHLT on this boot. Seek documented Intel/OEM support for a descriptor-independent configuration or a validated board integration. |
| 03 | Both fields are nonzero. Revisit the build assumptions. Obtain a supported OEM/driver export of the referenced table. Check signature, size, checksum, endpoint boundaries, DMIC capture link, formats, PDM0 clocks, channel map and coefficients before considering Windows. |
| Error, missing log or other mask | Unknown. Check model, kernel policy and ACPI enumeration. Do not interpret as absence. |

## Windows decision

[Package evidence](PUJJO_INTEL_SST.md) supports an ADL-N boot candidate. No proof that 12571 requires NHLT merely to boot, or that it can create a working link-02 DMIC child from SOF properties. The recovery configuration enables two PDM controllers despite the SSDT selection. Avoid importing its coefficients. Digital capture can bypass the analog codecs, but **SST microphone compatibility remains unestablished**.

No installation procedure is authorized by these findings. Reopen only with a validated Intel capture configuration or documented fallback and a supported display path. Use an isolated spare Windows disk with an offline restorable image, recovery keys and original signed display and bus packages. Preserve the original disk and all protections. Require normal PnP selection. Record the baseline HDMI test and inventory. Require an Intel-created INTELAUDIO controller, successful OED start and authenticated firmware-ready telemetry before counting DSP boot. Require an Intel DMIC endpoint and repeatable acoustic capture alongside HDMI through cold boot and resume. Stop on start, integrity, DMA or display faults and restore the spare image offline. Never force a binding or combine controller owners.
