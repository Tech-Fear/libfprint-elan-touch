"""Compare native numerical filters with the elan-touch reference on synthetic images."""
from pathlib import Path
import subprocess
import tempfile
import numpy as np
from elan_touch_reference import use_reference

use_reference()
from elantouch import match

SOURCE = Path(__file__).resolve().parents[1] / 'libfprint/drivers/elan-touch/bands.cpp'
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / 'bands'
    flags = subprocess.check_output(['pkg-config', '--cflags', '--libs', 'opencv5'], text=True).split()
    subprocess.run(['c++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O2', str(SOURCE), *flags, '-o', str(exe)], check=True)
    rng = np.random.default_rng(2107)
    for i in range(12):
        image = rng.normal(5000, 300, (80, 80)).astype('f')
        if i == 0:
            image.fill(5000)
        elif i == 1:
            image += np.arange(80, dtype='f')[None, :] * 12
        else:
            image += (np.sin(np.arange(80)[:, None] * (i + 2)) * 125).astype('f')
        result = subprocess.check_output([str(exe)], input=image.tobytes())
        actual = np.frombuffer(result, dtype='f').reshape(2, 80, 80)
        for j, reference in enumerate((match.ridge_band(image), match.detail_band(image))):
            if not np.allclose(actual[j], reference, atol=2e-4, rtol=2e-4):
                raise AssertionError((i, j, float(np.max(np.abs(actual[j] - reference)))))
    ridge_pattern = rng.normal(0, 0.3, (80, 80)).astype('f')
    detail_pattern = rng.normal(0, 0.3, (80, 80)).astype('f')
    match.set_fixed_pattern(ridge_pattern, detail_pattern)
    image = rng.normal(5000, 300, (80, 80)).astype('f')
    result = subprocess.check_output([str(exe)], input=image.tobytes() + ridge_pattern.tobytes() + detail_pattern.tobytes())
    actual = np.frombuffer(result, dtype='f').reshape(2, 80, 80)
    for j, reference in enumerate(match.bands(image)):
        if not np.allclose(actual[j], reference, atol=2e-4, rtol=2e-4):
            raise AssertionError(('fixed', j, float(np.max(np.abs(actual[j] - reference)))))
    match.set_fixed_pattern(None, None)
print('26 native filter and sensor-pattern comparisons passed')
