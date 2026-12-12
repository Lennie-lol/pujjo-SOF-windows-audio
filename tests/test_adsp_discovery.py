#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""Check the exact child match and compile the production PPCAP bounds check."""
import os
from pathlib import Path
import re
import shlex
import subprocess
import tempfile
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
INF = ROOT / "packaging/diagnostics/pujjo_adsp_discovery.inx"
SOURCE = ROOT / "src/driver/adsp/PujjoAdspDiscovery.c"

inf = INF.read_text()
models = re.search(r"^\[Models\.NTamd64[^\n]*\]\n([^\[]*)", inf, re.MULTILINE)[1]
assert models.strip() == r"%Description%=Discovery,CSAUDIO\ADSP&CTLR_VEN_8086&CTLR_DEV_54C8"
assert not re.search(r"(?im)^\s*(addfilter|upperfilters|lowerfilters|addinterface)\b", inf)
assert '[Discovery.NT.HW]\nAddReg=Discovery.InitialState' in inf
assert 'HKR,,PujjoAdspDiscovery,0x00000000,"schema=1;state=not-run"' in inf
project = ET.parse(ROOT / "pujjo_adsp_discovery.vcxproj")
units = {e.attrib["Include"] for e in project.findall(".//{*}ClCompile[@Include]")}
assert units == {
    r"src\driver\adsp\PujjoAdspDiscovery.c",
    r"src\driver\PujjoBoardGuard.c",
    r"src\driver\PujjoBoardId.c",
}

source = SOURCE.read_text()
assert re.search(r'(?m)^#define PJ_ADSP_VENDOR_DEVICE_ID L"CSAUDIO\\\\ADSP&CTLR_VEN_8086&CTLR_DEV_54C8"$', source)
assert re.findall(r"\bbus\.([\w.]+)\s*\(", source) == ["GetResources", "Header.InterfaceDereference"]
assert "WdfFdoQueryForInterface(" in source and "bootAuthorized=0" in source
assert re.search(r"bus\.GetResources\(bus\.Header\.Context, &hda, &dsp, &pp, NULL, NULL\)", source)
assert not re.search(r"\b(?:READ_REGISTER_\w+|WRITE_REGISTER_\w+|Mm\w+|Wdf\w*(?:Dma|Interrupt|Idle)\w*)\s*\(", source)
query = source.index("WdfFdoQueryForInterface(")
assert source.index("PujjoBoardIdentityMatches()") < query
call = source.index("= bus.GetResources(")
for guard in ("bus.Header.Version == 1", "bus.Header.Size == sizeof(bus)",
              "bus.ControllerDeviceId == PJ_ADSP_CONTROLLER_ID"):
    assert query < source.index(guard) < call

bounds = re.search(r"^static BOOLEAN PujjoAdspContainsPp\(.*?^\}", source, re.MULTILINE | re.DOTALL)[0]
program = """
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
typedef bool BOOLEAN;
typedef uintptr_t ULONG_PTR;
typedef void *PVOID;
typedef struct { PVOID Base; uint32_t Length; } PJ_ADSP_BAR;
""" + bounds + """
int main(void)
{
    PJ_ADSP_BAR bar = { (void *)(uintptr_t)0x1000, 0x100 };
    assert(!PujjoAdspContainsPp(&bar, (void *)(uintptr_t)0xffc));
    assert(!PujjoAdspContainsPp(&bar, (void *)(uintptr_t)0x1001));
    assert(PujjoAdspContainsPp(&bar, (void *)(uintptr_t)0x1000));
    assert(PujjoAdspContainsPp(&bar, (void *)(uintptr_t)0x10f8));
    assert(!PujjoAdspContainsPp(&bar, (void *)(uintptr_t)0x10fc));
    bar.Length = 7;
    assert(!PujjoAdspContainsPp(&bar, bar.Base));
    bar.Base = (void *)(UINTPTR_MAX - 15);
    bar.Length = 16;
    assert(PujjoAdspContainsPp(&bar, (void *)(UINTPTR_MAX - 7)));
    assert(!PujjoAdspContainsPp(&bar, (void *)(uintptr_t)4));
    bar.Base = 0;
    assert(!PujjoAdspContainsPp(&bar, 0));
    return 0;
}
"""
with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp)
    (path / "bounds.c").write_text(program)
    exe = path / ("bounds.exe" if os.name == "nt" else "bounds")
    cc = shlex.split(os.environ.get("CC", "cc"))
    flags = shlex.split(os.environ.get("CFLAGS", ""))
    subprocess.run([*cc, "-std=c11", "-Wall", "-Wextra", "-Werror", *flags,
                    str(path / "bounds.c"), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
print("ADSP child package scope, discovery boundary and PPCAP bounds passed")
