"""Compare native correction maps with the Python reference on synthetic touches."""
from pathlib import Path
import struct
import subprocess
import tempfile

import numpy as np
from elan_touch_reference import use_reference

use_reference()
from elantouch import calibrate

source = Path(__file__).resolve().parents[1] / 'libfprint/drivers/elan-touch/calibration.cpp'
with tempfile.TemporaryDirectory() as directory:
    binary = Path(directory) / 'calibration'
    flags = subprocess.check_output(['pkg-config', '--cflags', '--libs', 'opencv5'], text=True).split()
    subprocess.run(['c++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O2',
                    '-DELAN_TOUCH_NO_STANDALONE', str(source),
                    str(source.with_name('bands.cpp')), *flags, '-o', str(binary)], check=True)
    rng = np.random.default_rng(19)
    for count in (4, 25):
        x, y = np.meshgrid(np.arange(80), np.arange(80))
        fixed = 1 + 0.08 * np.sin(x * 0.7) * np.cos(y * 0.6)
        raws = [np.ascontiguousarray((5000 + rng.normal(0, 300, (80, 80))) * fixed,
                                      dtype=np.float32) for _ in range(count)]
        data = struct.pack('<I', count) + b''.join(image.tobytes() for image in raws)
        result = subprocess.check_output([str(binary)], input=data)
        actual = np.frombuffer(result, dtype='f').reshape(3, 80, 80)
        expected = calibrate.build_maps(raws)
        for index in range(3):
            assert np.allclose(actual[index], expected[index], atol=3e-4, rtol=3e-4), (
                count, index, float(np.max(np.abs(actual[index] - expected[index]))))
        print(count, 'calibration touches agreed')
