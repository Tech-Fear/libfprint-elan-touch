# Experimental ELAN touch driver for 04f3:0c4f

This opt-in libfprint driver targets the 80 × 80 USB ELAN touch reader with ID `04f3:0c4f`. It does not claim support for other ELAN product IDs. It ports the matching and calibration math from the [ELAN touch reference implementation](https://github.com/Tech-Fear/elan-touch-linux) into C and C++ and integrates capture, enrollment, verification and identification with libfprint. No real fingerprint image or template is in this repository.

## Build

The driver is excluded from the default build. Enable it with `-Ddrivers=elan_touch` in Meson. This build requires OpenCV 5 development libraries and libsodium in addition to libfprint's normal dependencies. The existing `elan` driver also advertises `04f3:0c4f`; use `FP_DRIVERS_ALLOWLIST=elan_touch` in a test service to select this implementation. The driver should be evaluated in an isolated build and service environment; it has not been validated across distributions.

`device.c` handles the libfprint actions. `sensor.c` speaks the USB touch protocol and enforces the 80 × 80 geometry. `condition.cpp` averages a settled capture. `bands.cpp`, `integer_match.cpp`, and `multi_match.cpp` extract detail and search rotation, translation and enrolled views. `print-codec.c` encrypts templates with XChaCha20-Poly1305. `map-store.c` derives a separate key for correction maps.

The current implementation requires a 32-byte `elan-key` systemd credential and an encrypted correction-map file at `/var/lib/elan-touch-native/sensor.maps`. These are not created by a stock libfprint installation. Enrollment and verification require the maps; a missing or unauthentic map prevents those operations. A portable native calibration and provisioning flow is still needed before this can be a general installation option. The driver does not replace other ELAN drivers.

Identification searches up to ten enrolled finger slots. It accepts two distinct strong touches that agree on the same print and exceed the second-best score by a margin. A weak touch between them does not erase the first strong result. Failed attempts are rate limited. Thresholds were tested on one `04f3:0c4f` reader; their false acceptance and false rejection rates have not been established across people or devices.

## Tests and current status

The Meson codec and map-store unit tests use synthetic data. The standalone `tests/test-elan-touch-*.py` checks compare native filtering, calibration and matching against the reference on synthetic data. Set `ELAN_TOUCH_REFERENCE_DIR` to a local checkout of the reference for the parity tests; the other standalone tests do not need it. These tests contain no biometric samples.

On one laptop, local hardware checks passed settled capture, reference-versus-native score comparison, 25-stage in-memory enrollment with a fresh match, recognition of both enrolled index fingers through stock fprintd and Noctalia, and rejection of an unenrolled middle finger in an isolated identification test. Password authentication remained available. Login after reboot, suspend/resume and cross-device behavior remain unverified. This is an experimental driver offered for upstream review, not a security certification.
