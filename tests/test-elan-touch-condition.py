"""Check settled-touch averaging and rejection of unstable frames."""
import ctypes
from pathlib import Path
import subprocess
import tempfile

import numpy as np

directory = Path(__file__).resolve().parents[1] / 'libfprint/drivers/elan-touch'
with tempfile.TemporaryDirectory() as temporary:
    binary = Path(temporary) / 'libcondition.so'
    flags = subprocess.check_output(['pkg-config', '--cflags', '--libs', 'opencv5'], text=True).split()
    subprocess.run(['c++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O2', '-fPIC',
                    '-shared', '-DELAN_TOUCH_NO_STANDALONE', str(directory / 'condition.cpp'),
                    str(directory / 'bands.cpp'), *flags, '-o', str(binary)], check=True)
    library = ctypes.CDLL(str(binary))
    f32 = ctypes.POINTER(ctypes.c_float)
    u16 = ctypes.POINTER(ctypes.c_uint16)
    library.elan_touch_condition_new.argtypes = [f32, f32]
    library.elan_touch_condition_new.restype = ctypes.c_void_p
    library.elan_touch_condition_add.argtypes = [ctypes.c_void_p, u16]
    library.elan_touch_condition_finish.argtypes = [ctypes.c_void_p, f32]
    library.elan_touch_condition_free.argtypes = [ctypes.c_void_p]

    background = np.full((80, 80), 5000, dtype='f')
    gain = np.ones((80, 80), dtype='f')
    invalid_gain = gain.copy()
    invalid_gain[0, 0] = 0
    assert not library.elan_touch_condition_new(background.ctypes.data_as(f32),
                                                invalid_gain.ctypes.data_as(f32))

    rng = np.random.default_rng(18)
    base = rng.normal(1000, 120, (80, 80))
    frames = [np.ascontiguousarray(np.rint(background + base +
                                          rng.normal(0, 0.3, (80, 80))), dtype=np.uint16)
              for _ in range(5)]
    state = library.elan_touch_condition_new(background.ctypes.data_as(f32),
                                              gain.ctypes.data_as(f32))
    for index, frame in enumerate(frames):
        assert library.elan_touch_condition_add(state, frame.ctypes.data_as(u16)) == (index == 4)
    result = np.empty((80, 80), dtype='f')
    assert library.elan_touch_condition_finish(state, result.ctypes.data_as(f32)) == 0
    expected = np.mean([frame.astype('f') - background for frame in frames], axis=0)
    assert np.allclose(result, expected, atol=1e-4)
    library.elan_touch_condition_free(state)

    state = library.elan_touch_condition_new(background.ctypes.data_as(f32),
                                              gain.ctypes.data_as(f32))
    for _ in range(5):
        random_frame = np.ascontiguousarray(rng.integers(5000, 7000, (80, 80)),
                                             dtype=np.uint16)
        assert library.elan_touch_condition_add(state, random_frame.ctypes.data_as(u16)) == 0
    assert library.elan_touch_condition_finish(state, result.ctypes.data_as(f32)) == -1
    library.elan_touch_condition_free(state)
print('Native settled-touch accumulation passed')
