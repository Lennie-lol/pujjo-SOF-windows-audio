# Pujjo N100 and Intel SST 10.29.0.12571

**Physical Pujjo1e update** — [HDAS trace, firmware build and live query](PUJJO_2609_NHLT.md). The PCI model matches. The reviewed build leaves NHLT unadvertised. Hold Windows binding tests.

**Keep the current HDMI stack.** The Intel package has a credible ADL-N boot path. There is no demonstrated safe installation on this board. Investigate PDM capture first. Nothing here installs a driver, exercises DMA, changes firmware or enables a speaker. No Windows target was available for this investigation.

## First hardware check

With HDMI connected and playing on the existing installation, record the selected output and confirm audible sound. From a repository checkout on Pujjo run the following in Windows PowerShell under the existing execution policy.

```powershell
.\scripts\ReadOnly-PujjoSst.ps1
```

The [collector](../scripts/ReadOnly-PujjoSst.ps1) creates a fresh dated directory with inventory.json and, when available, NHLT.bin via [Export-PujjoNhlt](../scripts/Export-PujjoNhlt.ps1). Delete that directory to remove the results. Review device identifiers and paths before sharing. A policy or API error means unknown. Keep policy intact. Both scripts parsed under PowerShell 7.4.22 on Linux. Windows acquisition remains untested.

1. Require one present 54C8 controller. Inspect HardwareIds, CompatibleIds and MatchingBusIds12571. If neither Intel ID appears in complete lists, stop. Even a match leaves PnP ranking, firmware and HDMI unqualified. Record the current parent, display audio service, monitor and endpoints for comparison.
2. Inspect NativeNhlt and CachedAmlOnly. If a table is available, decode its endpoint lengths, direction, device type, virtual bus, PCM formats, valid/container widths and vendor configuration. Confirm physical microphone count, PDM lane selection, clock and channel order. A checksum alone cannot validate any of these. Keep the raw bytes.
3. Obtain the exact installed firmware's DSDT and **all** SSDTs from the firmware build or a trusted ACPI dump. Disassemble together with ACPICA iasl. Resolve HDAS at PCI 1f.3, its power resources, _STA, _CRS and _DSM including external methods and the GUID below. Inspect RTL5682 and RTL1019 resources and dependencies. The collector only searches cached table bytes for the literal GUID. Missing cache entries, a computed UUID or a GUID belonging to another device can mislead. It performs no method evaluation or physical memory access.
4. If no usable description exists, request an Intel/OEM-supported ADL-N firmware integration for HDAS with a validated PDM0 capture endpoint, clock configuration and display path. Confirm how this release retrieves it and whether it supports an independent DMIC configuration. No AML injection, registry topology overrides or fabricated children. Obtain a supported HDMI coexistence and recovery plan before changing owners.

## What the machines establish

Pujjo-v29.json reports Google Pujjo1e, MrChromebox-2609.0, Windows 11 build 26300, PCI 8086:54C8 subsystem zero revision 00, SklHDAudBus 1.0.6.0 (oem53.inf). Its CSAUDIO ADSP child reports OK with no service or INF. The instance path omits class-compatible IDs. No inference about those IDs, DSP readiness, HDMI absence or remapping follows from that filtered inventory. DMA policy is null and HAL event 16 records fault reporting initialization. [Prior hardware evidence](PUJJO_V29_ADSP_DMA_CONTRACT.md) confirms HDMI after rollback.

Dell-v29.json shows 3198, IntcDAud and cbsof. Dell-Active-cbsof.zip contains a 3198 CSAUDIO model, sof-glk.ri and three .cbtp files. The SYS SHA-256 matches the Dell inventory (6083a2cbfb44a57275f6d8bfae7e68a5e9edefdb264d89c485d2eea72e2634e2). Its catalog is self-signed by Chromebook SOF Audio Test and failed default trust verification. The Dell log also contains an earlier bus load failure 0xC0000428. Neither this snapshot nor copying that package establishes a production 54C8 route.

## Signed package and reproducibility

The uploaded CAB exceeded the 32 MiB transfer limit. Retrieved the [same filename from Microsoft](https://catalog.s.download.windowsupdate.com/d/msdownload/update/driver/drvs/2026/01/5246b11d-d7d4-458d-b657-55dd55191414_d4cf984500fdd2c2e9465ec3e9902e36438604db.cab) through [Catalog entry f257781d](https://www.catalog.update.microsoft.com/ScopedViewInline.aspx?updateid=f257781d-cf10-46fd-9cbe-0d6d6416342f). SHA-1 d4cf984500fdd2c2e9465ec3e9902e36438604db matches the supplied name. SHA-256 8c1d214447cdc20b52c94e54528692000fa6c21a7b281c1c955728e509bb9684 matches Microsoft's download metadata. The local upload itself could not be independently hashed.

* osslsigncode 2.16 verified the CAB and all 12 CAT signatures and timestamps to [Microsoft Root Certificate Authority 2010](https://www.microsoft.com/pki/certs/MicRooCerAut_2010-06-23.crt). Microsoft Windows Hardware Compatibility Publisher signed through Microsoft Windows Third Party Component CA 2012. CAB timestamp 2025-12-17 09:45:50 UTC. Leaf certificates have since expired on the analysis host's clock. Timestamp validation passed. Explicit Microsoft [publisher](https://www.microsoft.com/pkiops/crl/Microsoft%20Windows%20Third%20Party%20Component%20CA%202012.crl) and [timestamp](https://www.microsoft.com/pkiops/crl/Microsoft%20Time-Stamp%20PCA%202010(1).crl) CRLs passed for all 13 signed objects. The tool warns about expired leaves during CRL checks.
* Of 256 extracted files, 12 are catalogs. All 26 PE files passed catalog verification with -catalog, including each SYS against its named CAT. For the remaining 218 files including INFs, firmware and topology, each raw SHA-256 occurred in at least one verified catalog. That byte search does not check member names or DSP ROM authentication.
* Recheck on target with [SignTool](https://learn.microsoft.com/en-us/windows-hardware/drivers/devtest/signtool), for example from the unmodified extracted tree. Also compare Get-FileHash on the original CAB to the SHA-256 above. Windows policy, HVCI acceptance and actual firmware authentication remain untested.

```powershell
signtool verify /kp /v /c intcaudiobus.cat IntcAudioBus.sys
signtool verify /kp /v /c intcoed.cat IntcOED.sys
signtool verify /kp /v /c intcoed.cat Fw\dsp_fw_adl-n_release.bin
signtool verify /kp /v /c intcdmic.cat IntcDMic.sys
signtool verify /kp /v /c intcsst.cat IntcSST.sys
```

## Binding and firmware chain

| Package evidence | Consequence |
|---|---|
| IntcAudioBus.inf lines 43–44, 75–76, AMD64 build 17763+, PCI\VEN_8086&DEV_54C8&CC_0401 or &CC_040380 | No bare 54C8 model. CC_040300 alone would fail. Replacing the current PCI owner changes the enumeration path for HDMI too. |
| IntcOED.inf lines 300, 317, 333, 374–402 | INTELAUDIO DSP_CTLR_DEV_54C8, including DIF_000A/UIF_0000 VEN_8086 DEV_0222 and shorter/EXT models, selects IntcOED_ADL. No CSAUDIO match. Installs IntcOED and IntelAudioService. |
| IntcOED.inf lines 439–461, 494–499 | Copies multiple firmware families, ADL-N ASRC, HPF, WoV and WHM libraries and topology. BaseFwPath Fw, BaseLibPath Libs, TopologyPath Topology\IntcOEDTopology.oec. XML companion version 2.1 includes DMIC speech and VAD paths. |
| IntcDMic.inf | INTELAUDIO 54C8 link 02, type 00 or 01, detailed model AE20 plus shorter/EXT variants. Separate KS capture Wave and topology interfaces. |
| IntcSST.inf | INTELAUDIO 54C8 link 03, type 04, detailed model AE34 plus shorter/EXT variants. I²S render and capture filters. No Realtek ACPI binding. |
| Remaining eight INFs | IntcBTAu, IntcBtLE, IntcUSB, IntcSDW, IntcSdwBus and DetectionVerificationDrv have 54C8 references. DetectionVerificationDrv is 01.00.4125.00. IntcStreaming and LT6911Au have no 54C8 model. LT6911Au targets INTC10B0 HDMI **capture**, unrelated to display playback. |

Fw/dsp_fw_adl-n_release.bin is 673,924 bytes, SHA-256 f95d759973f1293f7496a84cd048c89deb909e8be9b9fc0381272f2d3a539c6a. It contains $CPD, ADSP.man, cavs0015.met and $MN2 markers. IntcOED.sys contains ADL-N and a platform-formatted dsp_fw filename. These support the Intel boot hypothesis. Only a successful OED start with firmware telemetry and an operating stream can establish what actually loaded. No interchangeability with SOF RI, IPC or topology is established.

## ACPI and board integration

[Earlier Pujjo runs](PUJJO_DMIC_DMA_PREFLIGHT_V9.md) reported native NHLT absent (0xc0000225). V32's embedded bytes are private to that code. The Intel NHLT GUID A69F886E-6CEB-4594-A41F-7B5DCE24C553 occurs in little-endian form at file offsets 0x2f220 in IntcAudioBus.sys and 0x83ea0 in IntcOED.sys. Both contain _DSM. [Intel's historical Linux implementation](https://github.com/torvalds/linux/blob/v4.14/sound/soc/intel/skylake/skl-nhlt.c) queried revision 1 function 1 for an NHLT resource. This is evidence for checking a second delivery path. The Windows binaries' exact lookup order, fallback and hard boot prerequisites remain undocumented here. A missing endpoint can prevent capture even if the DSP boots.

[Coreboot's Pujjo variant](https://github.com/coreboot/coreboot/blob/955e63af2197e333a467974ef6ec2fb4d3509cd8/src/mainboard/google/brya/variants/pujjo/overridetree.cb#L580-L646) selects RTL5682 at I²C address 0x1a with A23 jack interrupt and JD1, RTL1019 with active-high A11 SDB, and _2ch_pdm0 for the Realtek pair. Check against the installed build. [Windows observations and recovery topology](PUJJO_REV3_WINDOWS_OBSERVATIONS.md) identify I2C3 and an important discrepancy. Recovery DMIC configuration enables both PDM controllers. Do not infer four physical microphones or copy the blob blindly.

* PDM can bypass both Realtek devices electrically. Seek a matching capture descriptor, valid PDM coefficients and clocks, powered microphones, an Intel-created AE20-compatible child and working KS capture. Test with a known acoustic signal, inspect samples for silence, clipping and channel order, and repeat after sleep while checking HDMI. Keep SDB inactive. No proof that this Intel build enumerates DMIC on Pujjo without other board components.
* Board-side control is feasible in principle via ACPI resources, [SPB](https://learn.microsoft.com/en-us/windows-hardware/drivers/spb/) and GPIO. It needs RT5682S cold start, bias, PLL, jack and mute sequencing, plus verified RT1019P shutdown polarity, settling, fault mute and calibrated gain. Candidate 48 kHz SSP0 uses two 25-bit slots at 2.4 MHz and proposed 19.2 MHz MCLK. SSP1 uses two 32-bit slots at 3.072 MHz. Measure clocks and confirm framing before enabling analog paths.
* No supplied INF binds RTL5682 or RTL1019. The OED IntelApp2AudioDSPIface GUID D562B888-CF36-4c54-841D-10FF7BFF4F60 registers paths. No supported codec callback, clock arbitration or stream/power synchronization ABI was identified. [PortCls](https://learn.microsoft.com/en-us/windows-hardware/drivers/audio/introduction-to-port-class) and KS expose audio plumbing. An [extension INF](https://learn.microsoft.com/en-us/windows-hardware/drivers/install/using-an-extension-inf-file) requires a compatible base. Obtain the Intel/OEM I²S codec integration contract or matching signed companion drivers before implementing that boundary. Independent GPIO writes cannot guarantee safe stream transitions.

## Decision against V32

[Baseline c74c750](PUJJO_V32_FUNCTIONAL_AUDIO.md) uses pinned SOF IPC4, explicit graphs and a proposed PJ_OWNER service for firmware transfer, DMA lifetime, IRQs and HDMI. The owner is missing, admission returns STATUS_NOT_SUPPORTED and physical FW_READY is unproven. Intel would take responsibility for its own controller, firmware and topology, potentially avoiding that custom loader. It supplies no documented PJ_OWNER service. A second owner, forced child match or use of the Intel binary in the V32 loader would invalidate the safety assumptions.

Only revisit a binding test after the above gates and independent display support are established. Use a recoverable spare installation with a verified system image, offline recovery access and original signed bus/display packages available. Require normal Windows selection and unchanged Secure Boot, code integrity and DMA protections. Verify HDMI before and after cold boot, simultaneous microphone capture and resume. Stop on any display loss, Code Integrity, IOMMU or start error and restore the known image offline. No active test installer is provided because the current evidence cannot ensure HDMI continuity or a compatible driver chain.
