# Lensfun Android build and qualification

The module uses **original Lensfun 0.3.4**, not an aesthetic lens preset.
Its official schema-1 calibration data is bundled with its contributor attribution
and CC-BY-SA-3.0 license. `lib/lensfun/vendor/sources.json` pins every build input.
Source archives are included for offline rebuilding and LGPL compliance.

## Rebuild ARM64/API 24 shared library

Use Linux x86_64, Python >=3.12, an Android NDK (qualified: 28.2.13676358),
CMake >=3.22, Meson 1.10.0, Ninja >=1.13, make, pkg-config and a host C/C++ compiler.

```sh
python3 native-android/tools/lensfun/build_android.py \
  --ndk /path/to/ndk/28.2.13676358 \
  --work /absolute/path/to/empty-build-directory \
  --cmake /path/to/cmake --meson /path/to/meson --ninja /path/to/ninja
```

The script verifies archives before extraction, builds original static GLib,
libiconv/libcharset and PCRE2, supplies GLib's pinned proxy-libintl dependency
offline, then links the original Lensfun source into `liblensfun.so`. The output
and generated original header are copied into the module; compiler/source/library
hashes are recorded in `vendor/android/build-provenance.json`. GLib translations
are disabled; optical models are enabled. The prebuilt uses shared NDK libc++ and
16 KiB ELF pages. Do not copy a host/glibc Lensfun binary into the APK.

Gradle builds our separate `libsflensfun.so` JNI adapter and packages the imported
Lensfun library. New ABIs require rebuilding the original dependency for that ABI;
the provided prebuilt and release are ARM64 only.

## Data flow

1. Decode sensor RAW into the existing scene-linear float32 RGB representation.
2. Read camera/lens/focal length/aperture metadata without unpacking a second RAW.
3. Resolve one compatible calibrated profile; ambiguity never selects a random lens.
4. Apply original Lensfun vignetting gains in linear RGB.
5. Apply original Lensfun distortion coordinates, optionally with its auto scale;
   resample RGB bilinearly in cancellable row bands, preserving the lens projection.
6. Existing user rotation/straighten/creative WB/film balance, film and scanner stages.

Vignetting gains are achromatic and commute with the linear RGB conversion used
by the decoder. No gamma, exposure normalization, colour look, negative inversion
or film/scanner contrast curve is added here. HDR values greater than one remain
unclipped. RAW decoder orientation is accounted for; JPEG correction precedes EXIF
rotation. A full-size coordinate map and image-rotation copies are not allocated.

Every decode/grade/preview/export cache identity includes the optics options.
Uncertain metadata results cannot be persisted in proxies, speculative render
payloads or completed-export caches. Full recipes/history save the options;
shared film looks keep each photo's capture profile. Legacy full recipes without
an optics field restore correction **off**, preserving their previous pixels.

## User controls

Camera → Lens → **Коррекция объектива · Lensfun**. Fresh state enables automatic
RAW profile matching; individual distortion/vignetting switches and the status
explain what was actually applied. **Уточнить профиль и данные** opens searchable
camera and compatible-lens catalogs, focal/aperture/distance overrides and edge
filling. Empty/zero numeric fields mean EXIF; unknown distance means infinity.
Without aperture only vignetting is skipped. JPEG/TIFF and processed linear/reduced
RAW are opt-in to reduce the risk of applying correction twice.

Existing virtual film-camera optics remain separately labelled below Lensfun.
Real-negative capture workflows can also correct the capture lens; this does not
turn the scanner into a physical optical lens model.

## Host tests

`CMakeLists.txt` also builds original Lensfun against a host GLib and
`correction_probe` (set `LENSFUN_SOURCE`, `GLIB_SOURCE`, `GLIB_BUILD`,
`HOST_GLIB_LIBRARY`). `ctest` checks known POLY3 coordinates, original vignetting,
float32/HDR/chromaticity, all eight EXIF orientations on square and non-square
images, row bands, bounds, auto scale and profile matching in the full database.
An optional third probe argument runs a 4200×6200 (26.04 MP) full-size stress test.

With `JAVA_HOME` set, the same JNI adapter is built for a real JVM.
Compile the test-only Java declarations and `JniContract.java`, then run with
`-Djava.library.path=<build>` and the probe's fixture directory as its argument.
These are host tests, not Android device benchmarks. Real Android UI checks use
Robolectric/Compose; physical-device qualification remains necessary.

## Limits

Only calibrated distortion and vignetting are integrated. No automatic TCA,
perspective correction or defishing is claimed. Some cameras/lenses do not have a
profile, and EXIF lens names may be absent or ambiguous. Missing calibration is
reported, never replaced with invented coefficients. Existing in-camera/third-party
correction cannot always be detected; disable the relevant switch if the source
was already corrected. An opt-in JPEG is linearized before correction, but clipped
camera pixels cannot be recovered. The metadata-only LibRaw path is intentionally
bounded to regular, seekable files of at most 64 MiB; EXIF/manual selection remains
available if that optional metadata path cannot identify a larger source.
