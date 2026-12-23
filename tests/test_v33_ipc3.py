#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""Pass resolved SOF v2.2 community RI and sof-adl-rt1019-rt5682.tplg."""
import ctypes as c
import hashlib
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
src = root / 'src/driver'
ri, tplg = (Path(arg).read_bytes() for arg in sys.argv[1:])
pins = (src / 'Loader.c').read_text().split('pins[2][32]=', 1)[1].split(';', 1)[0]
assert bytes.fromhex(''.join(re.findall('0x([0-9a-f]{2})', pins))) == (
    hashlib.sha256(ri).digest() + hashlib.sha256(tplg).digest())
assert len(ri) == 525056 and len(tplg) == 49907

# Linux include/uapi/sound/asoc.h packed ABI 5. Only parse the pinned file.
def unpack(fmt, data, pos=0):
    return struct.unpack_from('<' + fmt, data, pos)

def string(data):
    return data.split(b'\0', 1)[0].decode('ascii')

i = 0
routes, links, pcms = {}, {}, {}
while i < len(tplg):
    magic, abi, _, kind, h, _, length, idx, count = unpack('9I', tplg, i)
    assert (magic, abi, h) == (0x41536f43, 5, 36)
    data = tplg[i+h:i+h+length]
    assert len(data) == length
    i += h + length
    if kind not in (4, 7, 10):
        continue
    for _ in range(count):
        if kind == 4:
            routes.setdefault(idx, []).append((string(data[88:132]), string(data[:44])))
            data = data[132:]
            continue
        size, = unpack('I', data)
        private, = unpack('I', data, size - 4)
        assert size + private <= len(data)
        if kind == 7:
            assert size == 912
            name = string(data[4:48])
            pcms[name] = unpack('I', data, 92)[0]
            if name == 'Headset':
                assert unpack('II', data, 100) == (1, 1)
                assert unpack('Q', data, 740)[0] & (1 << 6)  # S24_LE
                assert unpack('10I', data, 752) == (48000, 48000, 2, 2, 2, 16,
                                                    192, 16384, 65536, 65536)
        else:
            assert size == 1656
            name = string(data[8:52])
            if name.startswith('SSP'):
                hw = unpack('III6BH7I', data, 676)
                assert unpack('II', data, 1636) == (1, hw[1])
                assert hw[2:10] == (1, 0, 0, 0, 1, 1, 1, 0)
                links[name] = hw[10:]
                if name == 'SSP0-Codec':
                    # Intel SSP tokens in asoc.h vendor arrays.
                    tokens = {}
                    tail = data[size:size+private]
                    while tail:
                        length, typ, num = unpack('III', tail)
                        assert 12 <= length <= len(tail)
                        if typ in (2, 4, 5):
                            assert length == 12 + 8*num
                            tokens.update(struct.iter_unpack('<II', tail[12:length]))
                        tail = tail[length:]
                    assert [tokens[i] for i in range(500, 507)] == [128, 0, 24, 0, 0, 0, 0]
        data = data[size+private:]
    assert not data
assert pcms == dict(Speakers=0, Headset=1, HDMI1=2, HDMI2=3, HDMI3=4, HDMI4=5,
                    EchoRef=6, DMIC=99, DMIC16kHz=100)
assert links == {'SSP0-Codec': (19200000, 2400000, 48000, 2, 25, 3, 3),
                 'SSP1-Codec': (19200000, 3072000, 48000, 2, 32, 3, 3)}
chain = ['PCM1P', 'BUF2.0', 'PGA2.0', 'BUF2.1', 'SSP0.OUT']
assert routes[2] == list(zip(chain, chain[1:]))
print('PASS pinned artifacts, topology PCM IDs, headset caps, path and SSP clocks')

with tempfile.TemporaryDirectory() as tmp:
    so = Path(tmp) / 'ipc3.so'
    subprocess.run([os.environ.get('CC', 'cc'), '-std=c11', '-O2', '-Wall', '-Wextra',
                    '-Werror', '-fPIC', '-shared', src / 'managed/PujjoIpc3.c', '-o', so],
                   check=True)
    lib = c.CDLL(str(so))
    # Extract the actual linked .fw_ready record, not a runtime observation.
    ready = ri[524616:524616+108]
    for check, blob, offsets in [
        (lib.pj3_image, ri, [0, 4, 20, 36, 68, 80, 104, 0x200, 768]),
        (lib.pj3_ready, ready, [0, 4, 24, 28, 58, 64, 68, 84])
    ]:
        assert check(blob, len(blob))
        assert not check(blob, len(blob)-1)
        for pos in offsets:
            corrupt = bytearray(blob)
            corrupt[pos] ^= 1
            assert not check(bytes(corrupt), len(blob))
    print('PASS XMan windows, embedded ready record and negative mutations')

    dai = c.create_string_buffer(216)
    lib.pj3_ssp0(dai)
    mclk, bclk, fs, slots, width, tx, rx = links['SSP0-Codec']
    expected = struct.pack('<4IHBB32x', 216, 0x80010000, 1, 0, 0x4001, 0, 0)
    expected += struct.pack('<IHH7IHHIHHIII', 0, 0, tokens[501], mclk, fs, bclk,
                            slots, rx, tx, tokens[502], width, 0, 1, tokens[503],
                            tokens[505], tokens[500], tokens[504], tokens[506])
    assert dai.raw == expected.ljust(216, b'\0')
    print('PASS initial SSP0 DAI_CONFIG against topology HW config and vendor tokens')

    # Synthetic replies only. Compare full request against independently
    # packed sof_ipc_pcm_params from Linux include/sound/sof/stream.h.
    q = c.create_string_buffer(108)
    params = 0x60010000
    for tag in [0, 16]:
        assert not lib.pj3_encode(q, params, 42, tag)
    assert lib.pj3_encode(q, params, 42, 3)
    expected = struct.pack('<7I', 108, params, 42, 0, 0, 0, 84)
    expected += struct.pack('<7I', 0, 0, 16, 65536, 0, 0, 0)
    expected += struct.pack('<4I4HIH', 0, 1, 0, 48000, 3, 2, 3, 4, 4096, 1)
    assert q.raw == expected.ljust(108, b'\0')
    for error, comp, offset in [(0, 42, 76), (-5, 42, 0), (0, 0, 0),
                                (0, 42, 1), (0, 42, 4104), (0, 42, 4028)]:
        reply = struct.pack('<IIiII', 20, params, error, comp, offset)
        assert lib.pj3_reply(q, reply, 20) == (error == 0 and comp == 42 and offset == 76)
        assert not lib.pj3_reply(q, reply, 19)
    for cmd in (0x60040000, 0x60050000, 0x60030000):
        assert lib.pj3_encode(q, cmd, 42, 1)
        assert q.raw[:12] == struct.pack('<III', 12, cmd, 42)
        assert lib.pj3_reply(q, struct.pack('<III', 12, 0x10000000, 0), 12)
        assert not lib.pj3_reply(q, struct.pack('<III', 12, 0x70000000, 0), 12)
    print('PASS PCM_PARAMS, START, STOP and FREE bytes and synthetic reply validation')
