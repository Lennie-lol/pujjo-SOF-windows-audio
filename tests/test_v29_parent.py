#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""Compile the real parent provider against a synthetic PCI FDO and WDK calls."""
from pathlib import Path
import os, subprocess, tempfile

root = Path(__file__).resolve().parents[1]
patch = (root / "parent/coolstar.patch").read_text()
added = "\n".join(line[1:] for line in patch.splitlines() if line.startswith("+"))
assert added.count("stream->Reserved || stream->PdoContext != NULL") == 4
assert "PjControllerAdmission(fdoCtx)" in added
assert "EvtDeviceSurpriseRemoval = PjSurprise" in added
assert "EvtDeviceD0ExitPreInterruptsDisabled = PjBeforeDisable" in added
assert "PUJJO_PARENT_STAGING_ONLY" in added
with tempfile.TemporaryDirectory() as d:
    tmp = Path(d)
    (tmp / "driver.h").write_text((root / "tests/v29_parent_mock.h").read_text())
    exe = tmp / "parent.exe"
    src = root / "src/driver"
    obj = tmp / "plan.o"
    subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-c",
                    str(src / "PujjoDmaPlan.c"), "-o", str(obj)], check=True)
    protocol = tmp / "protocol.o"
    subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-c",
                    str(src / "PujjoIpc4Protocol.c"), "-o", str(protocol)], check=True)
    subprocess.run([os.environ.get("CXX", "c++"), "-std=c++17", "-Wall", "-Wextra",
                    "-Werror", "-pthread", str(root/"parent/PujjoAdmission.cpp"), "-I"+d, "-I"+str(root/"parent"), "-I"+str(src),
                    str(root/"parent/PujjoParent.cpp"), str(root/"tests/v29_parent.cpp"),
                    str(obj), str(protocol), "-o", str(exe)], check=True, timeout=90)
    subprocess.run([str(exe)], check=True, timeout=25)
print("PASS: PCI requester, directional maps, lease races, ISR drain and loss paths")
