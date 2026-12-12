# Pujjo ADSP controlled discovery

This test-signed package uses discovery source commit `9dd5b07`. It targets the Pujjo rev3 ADSP child with CoolStar 1.0.6.0. Its test certificate grants trust to this package on the test machine for the duration of the exercise. The certificate expires 30 days after creation.

Use an elevated Windows PowerShell session on a Pujjo test system already running in Windows Test Mode. Confirm HDMI playback first, then extract the entire artifact into a writable directory and run `./Install.ps1`. Installation checks CoolStar and the HDMI codec before staging the exact child INF. Keep the directory and its rollback journal. Run `./Verify.ps1` to read the diagnostic. Query rejection is a valid discovery result. Confirm HDMI playback again. Run `./Rollback.ps1` after the test or after an installation error that leaves a journal, then confirm HDMI playback again.

Windows boot-policy changes and reboots are outside these scripts. The driver reports interface and BAR metadata and leaves firmware admission closed.

V29 review branch: a stopped, unbound Code 0 child after cleanup is recorded as a discrepancy, not restored Code 28. The proposed rollback classifier checks bindings and driver/trust absence first. The installation gate is unchanged; the revised scripts are not approved or packaged for DUT use. See docs/PUJJO_V29_ADSP_DMA_CONTRACT.md.
