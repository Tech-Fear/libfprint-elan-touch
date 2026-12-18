"""Compare several enrolled synthetic views with the Python reference."""
from pathlib import Path
import struct,subprocess,tempfile
import numpy as np
from elan_touch_reference import use_reference

source=Path(__file__).resolve().parents[1]/'libfprint/drivers/elan-touch/multi_match.cpp'
use_reference()
from elantouch import match

with tempfile.TemporaryDirectory() as temporary:
    binary=Path(temporary)/'multi'
    flags=subprocess.check_output(['pkg-config','--cflags','--libs','opencv5'],text=True).split()
    subprocess.run(['c++','-std=c++17','-Wall','-Wextra','-Werror','-O2',
                    '-DELAN_TOUCH_NO_STANDALONE',str(source),
                    str(source.with_name('bands.cpp')),*flags,'-o',str(binary)],check=True)
    rng=np.random.default_rng(602)
    views=[rng.normal(5000,220,(80,80)).astype('f') for _ in range(5)]
    cases=0
    for count in (1,3,5):
        for index in range(count):
            selected=views[:count]
            probe=np.roll(selected[index],index+1,axis=1)
            py=match.match([match.View(v) for v in selected],match.Probe(probe))
            payload=struct.pack('<I',count)+b''.join(v.tobytes() for v in selected)+probe.tobytes()
            native=[float(v) for v in subprocess.check_output([str(binary)],input=payload).decode().split()]
            assert abs(py[0]-native[0])<.03,(count,index,py,native)
            assert int(native[3])==index,(count,index,py,native)
            cases+=1
            print(count,index,round(py[0],3),round(native[0],3))
print(f'{cases} multi-view comparisons passed')
