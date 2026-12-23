#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-3-Clause
# Read-only artifact check. Use a disposable Linux host with UAPI headers.
set -euo pipefail
cd "$(dirname "$0")/.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
base=https://raw.githubusercontent.com
bin=$base/thesofproject/sof-bin/fcd5ae85ead7ecd67ff199335b61fac825843ca0/v2.2.x
get() { curl --fail --silent --show-error --location --retry 2 --max-time 120 "$1" -o "$2"; }
get "$bin/sof-v2.2/community/sof-adl-n.ri" "$work/target"
test "$(cat "$work/target")" = sof-tgl.ri
get "$bin/sof-v2.2/community/sof-tgl.ri" "$work/fw"
get "$bin/sof-tplg-v2.2/sof-adl-rt1019-rt5682.tplg" "$work/topology"
python3 tests/test_v33_ipc3.py "$work/fw" "$work/topology"
mkdir -p "$work/sound/sof" "$work/uapi/sound/sof"
for file in sound/sof/{dai,dai-amd,dai-imx,dai-intel,dai-mediatek,header,stream}.h uapi/sound/sof/abi.h; do
    get "$base/torvalds/linux/v6.12/include/$file" "$work/$file"
done
"${CC:-cc}" -std=c11 -Wall -Werror -I"$work" tests/v33_linux_abi.c \
    src/driver/managed/PujjoIpc3.c -o "$work/compare"
"$work/compare"
echo "PASS IPC3 DAI_CONFIG and PCM_PARAMS byte comparison with Linux v6.12 headers"
