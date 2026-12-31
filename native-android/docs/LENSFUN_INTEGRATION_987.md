# Lensfun integration 9.87

## Delivered behaviour

- Camera → Lens now offers measured Lensfun distortion and vignetting correction,
  separate from existing virtual film-camera optics.
- Fresh editor state enables automatic sensor-RAW correction. A compatible camera
  and lens must resolve uniquely; unsupported/ambiguous data is explained, with a
  searchable manual profile choice. No invented optical coefficients are used.
- Existing recipes without this feature restore it off to preserve their pixels.
- Focal length/aperture come from EXIF/metadata-only LibRaw, with precise manual
  overrides. Missing aperture skips vignetting; unknown distance means infinity.
- Original projection is preserved, including fisheye. Optional original auto scale
  fills empty borders while retaining output pixel dimensions.
- Linear/reduced RAW and JPEG/TIFF require explicit opt-in because they might have
  already been corrected. Platform RAW-preview fallbacks are never corrected.

## Pipeline and ownership

Original Lensfun 0.3.4 interpolation runs in linear float32 capture RGB before
user rotation/straightening, creative white balance, film and scanner processing.
Original vignetting gains precede original distortion-coordinate interpolation;
our bilinear RGB sampler runs in cancellable row bands. Decoder orientation is
mapped without full-image rotations. No full-size coordinate map, 8-bit conversion,
gamma correction, negative inversion or tone curve is added.

The full output is coordinator-admitted native memory at large sizes and replaces
its input before film processing. Preview operates on the existing bounded decode;
export and batch export use their full-resolution source request. Profile tables
are installed once from SHA-256-verified bundled assets and the parsed DB is cached.

All affected decode/preview/grade/proxy/export identities carry optical options.
Uncertain metadata is not persisted in disk proxies, speculative render payloads
or completed-export caches. Full recipes, session restoration and undo/redo retain
every option. Shared film looks retain the destination photo's capture calibration.
Session test fixtures explicitly cover all ten new serialized fields.

Existing film/scanner engine source and calibration profiles are unchanged from
9.86 (`fe1a165cf8281271dceac90dd98bf1cb0da9a58e`), including Noritsu and NegPy.

## Provenance and reproducibility

See `tools/lensfun/README.md` and `lib/lensfun/vendor/sources.json`. Original source
archives, all build inputs, compiler/library provenance, database origin, full
licenses and contributor attribution are included. A separate clean offline build
of the bundled originals succeeded before packaging. The original shared Lensfun
library is separate from the JNI bridge and uses NDK shared libc++/16 KiB ELF pages.
Legal notices and license texts are reachable from About.

## Validation and practical limits

- Original known POLY3 point and centre, original vignetting, achromatic gains,
  unclipped HDR, row bands, automatic edge fill, bounds and aliases.
- All eight EXIF orientations on square and non-square images.
- Official database: 1059 cameras, 1578 lenses, 56 XML files; Fuji X-T3/XF18–55
  matching and manufacturer-normalized Nikon D750/Canon EOS R10 body matching.
- Real host JVM calls through the same JNI source: active models, logical direct
  buffer ranges, read-only source/destination rules, truncated/unaligned/overlapping
  windows, invalid rows, retired handles and idempotent close.
- ASan/UBSan original-library adapter tests; RAW metadata reader tests for all
  orientations, sensor/processed classification, malformed/non-seekable/oversized
  inputs and preservation of the caller's file position.
- Synthetic 4200×6200 (26.04 MP) stress test: finite, complete image, no empty edges
  with auto scale, float peak 1.82839. Server measurements: vignetting 387.675 ms,
  distortion 620.722 ms. These are not Android phone performance measurements.
- Compose/Robolectric small-screen controls and state/preset/cache contracts.
  Final Android build/test/lint counts and complete logs accompany the release.

**Known pre-existing host regression:** the broader RAW precision suite reports one
X-Trans exact-digest mismatch: observed 2747290939387606358 vs the pinned OpenMP
reference 2892219489530756344. It repeats in a fresh official-archive release build
and in independently compiled unchanged 9.86 production wrapper/test sources,
without linking Lensfun. Baseline/current source SHA-256 values and the baseline
failure log are included in the release checks. The pin was not weakened or
replaced, and the RAW algorithm was not altered to hide the failure. Other RAW
suite cases pass. The precise cause of that existing host/reference discrepancy
remains unresolved; this release does not claim that every regression test passes.

No physical Android device/emulator testing or camera/lens accuracy certification
was possible here. Unsupported lenses remain unsupported; profile calibration and
EXIF accuracy determine the correction. Already applied camera correction cannot
always be detected. The bounded metadata-only native path accepts regular seekable
files up to 64 MiB; EXIF/manual selection can still work outside it. TCA,
perspective correction and automatic defishing are outside this integration.

## Fujifilm X-S10 with Sigma 23mm F1.4 DC DN Contemporary (X mount)

The camera-specific manual picker also exposes a RAF entry. The automatic
path recognizes `SIGMA 23mm F1.4 DC DN | Contemporary 023` at 23 mm.
The name is present in [Sigma's X-S10 sample JPEG](https://www.sigma-global.com/en/download/zine/c-gallery/c023_23_14_gallery/23_14_dcdn_c023_Xmt_sample%20image_Meg%20Loeks_17.jpg).
That image confirms the EXIF spelling only. See also
[Sigma's X-mount announcement](https://www.sigma-global.com/en/news/2023/09/01/21551/).

There is no static Lensfun calibration in this change. The existing source
correction stage reads the original RAF's little-endian raw IFD, bounded to
the first 4096 bytes of the raw segment. It handles the nine-knot X-Trans IV
layout. Tag 0xf00b supplies radial magnification in percent, 0xf00f the red
and blue offsets relative to green, and 0xf010 the percent light falloff.
The geometry switch includes lateral CA. Gains use the source radius.
Only valid, nontrivial curves are applied. No values are borrowed from other
lenses or saved in recipes. A missing table, inaccessible file, rendered photo
or embedded preview cannot activate this path. Existing Lensfun processing is
mutually exclusive with it. The manual entry also requires compatible metadata.

Format references: [ExifTool Fujifilm RAF tags](https://exiftool.org/TagNames/FujiFilm.html),
darktable contributors' [EXIF reader](https://github.com/darktable-org/darktable/blob/master/src/common/exif.cc)
and [lens module](https://github.com/darktable-org/darktable/blob/master/src/iop/lens.cc).
The Kotlin implementation is GPL-3.0-only. Tests use synthetic arithmetic
fixtures. The actual per-shot correction tables on a Sigma X-S10 RAF still
need on-camera validation. Distribution requires a new native Android build.
