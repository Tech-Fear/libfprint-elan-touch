"""Numerical parity with the reference matcher on synthetic texture only."""
from pathlib import Path
import subprocess, tempfile
import numpy as np
import cv2
from elan_touch_reference import use_reference

source = Path(__file__).resolve().parents[1] / 'libfprint/drivers/elan-touch/integer_match.cpp'
use_reference()
from elantouch import match

with tempfile.TemporaryDirectory() as temporary:
    binary = Path(temporary) / 'matcher'
    flags = subprocess.check_output(['pkg-config', '--cflags', '--libs', 'opencv5'], text=True).split()
    subprocess.run(['c++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O2',
                    '-DELAN_TOUCH_NO_STANDALONE', str(source),
                    str(source.with_name('bands.cpp')), *flags, '-o', str(binary)], check=True)
    rng = np.random.default_rng(97)
    base = rng.normal(5000, 250, (80, 80)).astype('f')
    for index, probe in enumerate((
        base.copy(),
        np.roll(base, 3, axis=1),
        np.roll(base, -5, axis=0),
        cv2.warpAffine(base, cv2.getRotationMatrix2D((40, 40), 12, 1), (80, 80), borderValue=5000),
        rng.normal(5000, 250, (80, 80)).astype('f'),
    )):
        probe = probe.astype('f')
        expected = match.match([match.View(base)], match.Probe(probe), subpixel=0)
        fine = match.match([match.View(base)], match.Probe(probe))
        actual = [float(x) for x in subprocess.check_output([str(binary)], input=base.tobytes()+probe.tobytes()).decode().split()]
        if not np.isclose(actual[0], expected[0], atol=.02) or not np.isclose(actual[1], expected[1], atol=.01):
            raise AssertionError((index,expected,actual))
        if not np.isclose(actual[6], fine[0], atol=.03) or not np.isclose(actual[7], fine[1], atol=.01):
            raise AssertionError(('subpixel',index,fine,actual))
        print(index,round(actual[0],3),round(expected[0],3),'fine',round(actual[6],3),round(fine[0],3))
    pattern_r = rng.normal(0, .3, (80,80)).astype('f')
    pattern_d = rng.normal(0, .3, (80,80)).astype('f')
    match.set_fixed_pattern(pattern_r,pattern_d)
    probe = np.roll(base, 2, axis=1)
    expected = match.match([match.View(base)], match.Probe(probe))
    actual = [float(x) for x in subprocess.check_output([str(binary)], input=base.tobytes()+probe.tobytes()+pattern_r.tobytes()+pattern_d.tobytes()).decode().split()]
    assert np.isclose(actual[6],expected[0],atol=.03), (expected,actual)
    match.set_fixed_pattern(None,None)
print('Six synthetic integer and subpixel matcher comparisons passed')
