#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""Run the actual private FDO transaction using only host register doubles."""
from pathlib import Path
import hashlib, os, shlex, subprocess, tempfile
root = Path(__file__).resolve().parents[1]
src = root / 'src/driver'
args = []
if os.environ.get('PUJJO_FIRMWARE_TEST_FILE'):
    image = Path(os.environ['PUJJO_FIRMWARE_TEST_FILE']).resolve()
    assert hashlib.sha256(image.read_bytes()).hexdigest() == \
        'bc83cffa1bb5a4a8da24bbc7bb7040bd744f1e0c63e3d16151d1769ac8ae8214'
    args.append(str(image))
with tempfile.TemporaryDirectory() as d:
    tmp = Path(d)
    (tmp / 'driver.h').write_bytes((root / 'tests/v29_parent_mock.h').read_bytes())
    # Compile the real client callbacks against the same blocked provider.
    client = (src / 'adsp/PujjoBootClient.c').read_text()
    (tmp / 'callbacks.inl').write_text(
        client[client.index('typedef struct _PJ_BOOT_CHILD'):client.index('WDF_DECLARE_CONTEXT')] +
        client[client.index('static NTSTATUS PjPrepareChild('):client.index('static NTSTATUS PjAdd(')])
    flags = ['-Wall', '-Wextra', '-Werror', *shlex.split(os.environ.get('PJ_BOOT_FLAGS', ''))]
    objects = []
    for name in ('PujjoDmaPlan', 'PujjoIpc4Protocol'):
        obj = tmp / (name + '.o')
        subprocess.run([os.environ.get('CC', 'cc'), '-std=c11', *flags, '-c',
                        str(src / (name + '.c')), '-o', str(obj)], check=True)
        objects.append(str(obj))
    exe = str(tmp / 'boot.exe')
    subprocess.run([os.environ.get('CXX', 'c++'), '-std=c++17', *flags, '-pthread', str(root/'parent/PujjoAdmission.cpp'),
                    '-I'+d, '-I'+str(root / 'parent'), '-I'+str(src),
                    str(root / 'tests/v30_boot.cpp'), *objects, '-o', exe], check=True)
    subprocess.run([exe, *args], check=True, timeout=60)
