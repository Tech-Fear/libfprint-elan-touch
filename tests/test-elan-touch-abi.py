"""Exercise the native C boundary using synthetic data only."""
import ctypes
from pathlib import Path
import subprocess
import tempfile

import numpy as np

source = Path(__file__).resolve().parents[1] / 'libfprint/drivers/elan-touch/matcher.cpp'

class Result(ctypes.Structure):
    _fields_ = [(name, ctypes.c_float) for name in
                ('score', 'correlation', 'overlap', 'dx', 'dy')] + [
                    ('angle', ctypes.c_int), ('view', ctypes.c_int)]

with tempfile.TemporaryDirectory() as directory:
    binary = Path(directory) / 'libmatch.so'
    flags = subprocess.check_output(['pkg-config', '--cflags', '--libs', 'opencv5'], text=True).split()
    subprocess.run(['c++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O2', '-fPIC',
                    '-shared', '-DELAN_TOUCH_NO_STANDALONE', str(source),
                    str(source.with_name('bands.cpp')), *flags, '-o', str(binary)], check=True)
    function = ctypes.CDLL(str(binary)).elan_touch_match
    pointer = ctypes.POINTER(ctypes.c_float)
    function.argtypes = [pointer, ctypes.c_size_t, pointer, pointer, pointer,
                         ctypes.POINTER(Result)]
    function.restype = ctypes.c_int
    rng = np.random.default_rng(41)
    views = rng.normal(5000, 220, (2, 80, 80)).astype('f')
    probe = np.roll(views[1], 2, axis=1).copy()
    output = Result()
    assert function(views.ctypes.data_as(pointer), 2, probe.ctypes.data_as(pointer),
                    None, None, ctypes.byref(output)) == 0
    assert output.view == 1 and output.score > 20, output.score
    assert function(None, 2, probe.ctypes.data_as(pointer), None, None,
                    ctypes.byref(output)) == -1
    assert function(views.ctypes.data_as(pointer), 0, probe.ctypes.data_as(pointer),
                    None, None, ctypes.byref(output)) == -1
    probe[0, 0] = np.nan
    assert function(views.ctypes.data_as(pointer), 2, probe.ctypes.data_as(pointer),
                    None, None, ctypes.byref(output)) == -1
print('Native matcher C boundary passed')
