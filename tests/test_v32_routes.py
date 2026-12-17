#!/usr/bin/env python3
"""Production graph encoder and period processing. No firmware emulation."""
from pathlib import Path
import tempfile, os, subprocess, hashlib, sys, re, shlex
root=Path(__file__).resolve().parents[1]
src=root/'src/driver'
sys.path.insert(0,str(root/'scripts'))
from generate_pujjo_ssp_candidate import candidate
with tempfile.TemporaryDirectory() as work:
    tmp=Path(work)
    exe=tmp/'route'
    sources=[src/(f+'.c') for f in ('managed/PujjoRoute','PujjoFirmwareCatalog',
        'PujjoDmaPlan','PujjoDmicProfile','PujjoIpc4Protocol')]
    subprocess.run([os.environ.get('CC','cc'),'-std=c11','-Wall','-Wextra','-Werror',
        *shlex.split(os.environ.get('CFLAGS','')),'-I'+str(src),*sources,
        root/'tests/test_v32_routes.c','-o',exe],check=True)
    args=[exe]
    if os.getenv('PUJJO_FIRMWARE_TEST_FILE'):
        image=Path(os.environ['PUJJO_FIRMWARE_TEST_FILE'])
        assert hashlib.sha256(image.read_bytes()).hexdigest()=='bc83cffa1bb5a4a8da24bbc7bb7040bd744f1e0c63e3d16151d1769ac8ae8214'
        args.append(image)
        srcbytes=(src/'PujjoDmicNhltBytes.h').read_text().split('[] = {')[1]
        dmic=bytes(int(v,16) for v in re.findall('0x([a-f0-9]{2})',srcbytes))[-1848:]
        for name,data in [('ssp0-candidate.bin',candidate(0)),('ssp1-candidate.bin',candidate(1)),('dmic/dmic0-reference.bin',dmic)]:
            if os.getenv('PUJJO_ALSA_DIR'):
                assert (Path(os.environ['PUJJO_ALSA_DIR'])/name).read_bytes()==data
            p=tmp/Path(name).name
            p.write_bytes(data)
            args.append(p)
    else:
        print('SKIP: optional graph catalog requires PUJJO_FIRMWARE_TEST_FILE')
    subprocess.run(args,check=True)
