# Third-party notices

This project includes GPLv3 Spektrafilm Android code and data. See [LICENSE](LICENSE)
and the preserved [upstream notices](docs/upstream/SPEKTRAFILM_ANDROID_NOTICE.md).

**Spektrafilm for Android** by **Akshay Sharma** —
https://github.com/thetechgeekko/Spektrafilm-android

**Film modeling powered by spektrafilm** by **Andrea Volpato** —
https://github.com/andreavolpato/spektrafilm

The improvements in version 9.41 were reviewed against the fork:
https://github.com/hwx959/Spektrafilm-android
at revision `15fb120996f03fc1e58a9a9d819e335f65d7a092`.

- Stock metadata is adapted from `engine/spektra-core/src/main/assets/spektra/catalog.json`.
  Descriptions were translated/reworded in Russian. These are selection guidance,
  not additional measurements or new simulation profiles.
- Edited-group indicators adapt the category-change presentation used by the native editor.
  The implementation uses our existing parameter/reset registry.
- Pixel-for-pixel viewing adapts the coordinate contract in `app/.../Viewer.kt`
  to browser CSS pixels and display pixel density.
- Verified export publication adapts the write/close/reopen/SHA-256 contract in
  `app/.../VerifiedDocumentWriter.kt` for our MediaStore and legacy file routes.

No upstream Chinese localization resources, app identity, signing keys or prebuilt
binaries were imported. Native simulation kernels and profile measurements were
not replaced. Existing LibRaw and other third-party notices remain applicable.

## Original film-edge implementation (version 9.43)

`android/app/src/main/java/app/spektrafilm/lab/FilmEdge.kt` is adapted from
[FilmEdge.kt in hwx959's spektra-zh branch](https://github.com/hwx959/Spektrafilm-android/blob/80e420ece960c8d7b742ba7d7c15ee033d051b88/app/src/main/java/com/spectrafilm/app/FilmEdge.kt),
GPLv3. Package/imports/comments are adapted and the Compose sheet is excluded;
the native compositor drawing commands are preserved. `src/lib/film/photo-frame.ts`
ports that compositor to browser Canvas. Russian controls are our integration.

The fork identifies this compositor as its own GPLv3 implementation, with a palette
matched to SpektraLab-CN. No Chinese translation resources, prebuilt native libraries
or signing keys are used. Upstream Android and spectral-engine attributions above
remain required and are displayed by our About page.

## Experimental spectral / emulsion integration (version 9.48)

New model code, controls and converted assets are adapted from Andrea Volpato's
[Spektrafilm experimental branch, commit 28bf883e1672e884307edc75852549376e13644e](https://github.com/andreavolpato/spektrafilm/tree/28bf883e1672e884307edc75852549376e13644e).
Code is GPLv3; the reference profile data are CC BY-SA 4.0. Profile conversion
retains attribution/metadata and source hashes. Original license and citation
are in `docs/upstream/experimental/`. Spectral-basis source hashes are recorded
in `docs/upstream/experimental/spectral-assets.json`; basis algorithms retain
their reference names. Named illuminant spectra/CIE observer data derive from
the reference's colour-science library.

The port includes chemistry, spectral base tuning, camera filters, RMS sizing,
Langmuir DIR, spectral reconstruction, negative scan inversion and calibration
objectives. Android calibration uses its own bounded LM optimizer. Exact scope,
numerical checks and remaining differences are documented in
`docs/EXPERIMENTAL_PARITY.md`. No upstream Chinese localization or binaries are
included. Original upstream photo-frame attribution above remains applicable.

## Negs / Fotufilm integration (version 9.49)

Film data, stock defaults and Prep algorithms are adapted from
[Negs by Noah Haasis, commit 26c903be9064b4fbfd46a8396620ba7e1e9bc1df](https://github.com/noahhaasis/negs/tree/26c903be9064b4fbfd46a8396620ba7e1e9bc1df).
Negs code is GPLv3. Prep originated in yosoyelchris's `prep-raw-scopes` fork,
commit d2a144d, as credited by Negs; its guide-base and recovered control math
are ported to C++/TypeScript here. This is not a complete Resolve RAW pipeline.

The 29 Fotufilm film profiles were converted for Negs from MUAStudio Inc.'s
[Fotufilm engine, commit 96623ba0831a52dbddcda35727a206d4123a8b5f](https://github.com/DhaliwalX/fotufilm-engine/tree/96623ba0831a52dbddcda35727a206d4123a8b5f).
They and Negs' additional datasheet-derived BW film/paper data are CC BY-SA 4.0.
Original per-profile attribution, licence, datasource and approximate flags
are retained. Full upstream notices, change log, BW sources and input hashes
are in `docs/upstream/negs/`.

Our changes: namespaces, evaluation of existing fitted curves, development-time
selection, three-channel BW working representation with one physical dye OD,
BB3200 adaptation, dynamic four-layer grain support, browser RGB approximations,
Russian controls/descriptions and application-state integration. No new stock
measurements or fitted profiles were invented. Film/brand names remain their
owners' trademarks and imply no endorsement. Integration scope and validation
are recorded in `docs/NEGS_INTEGRATION.md`.

## Fotufilm UI adaptation selected by Zalupa (version 9.54)

The phone workspace is adapted from MUAStudio Inc.'s Fotufilm Flutter UI,
commit `8aa050b63e0fbba61ac5b95330008e9f1dd489f9`, as referenced by
`komarpunk-design/Zalupa` at `186a467980647f50c5d2da037ac61c3c6a02135c`.
This is a React/CSS adaptation of the workspace, deck/page navigation, palettes,
film strip and adjustment presentation, under Apache-2.0. The old host's
Spektrafilm processing, profiles, import and export remain unchanged.
No donor engine, separately licensed glyph artwork or font binaries were copied.
Source manifest, licence and notice: `docs/upstream/zalupa-ui/`.
The APK includes `zalupa-ui-notice.txt` with the licence and adaptation notice.


## Native application base (version 9.57)

The complete Spektrafilm for Android v1.0.0 code is imported under `native-android/`,
commit `bb53c80ab81f6f1d885ff613f4218f83c6c87f65`, with its original GPLv3
licence, notices and credits. This version uses the author's native UI and engine,
with Lab extensions. Historical statements above about the former React UI and
unchanged engine describe versions 9.41–9.56, not the new native base.

The original repository's publicly distributed debug keystore is retained solely
for reproducible debug builds. Release signing uses an external, uncommitted key.
See docs/NATIVE_UPSTREAM_MIGRATION.md and docs/upstream/native-v1/source-manifest.json.

## Partial Noritsu LS-600 reconstruction (version 9.65)

Recovered numeric tables and original Python reference kernels from
https://github.com/rohanpandula/negative-universal/tree/9c9298644c21baa0f086778ff64e0515c9207c63/noritsu-tool,
MIT License, Copyright (c) 2026 noritsu-tool contributors. The copied sources,
license and pinned file hashes are in `docs/upstream/noritsu/`. The APK includes
`assets/licenses/NORITSU_TOOL_MIT.txt` and attribution in its accessible project
notices. Input receiver, normalization and frame adaptation are additions by
Spektrafilm Lab; no complete OEM equivalence or physical scanner validation is
claimed. See `docs/NORITSU_RECONSTRUCTION.md`.

Version 9.66 additionally ports noritsu-tool vendor.make_nega_tone2 /
make_gamma_curve2 with original U/O tables, and render.white_balance /
gamma_curve / adjust_saturation. The identity operator-job bridge is an
explicit Spektrafilm adaptation. See docs/SCAN_CONTROLS_966.md.

## Lensfun optical corrections (9.87)

Lensfun optical corrections — Spektrafilm 9.87

Lensfun 0.3.4: https://github.com/lensfun/lensfun (LGPL-3.0).
Original calibrated database revision bc5615d6278cb5fb75dd53e74015367453d5591d
(1059 camera / 1578 lens profiles, 56 XML files): CC-BY-SA-3.0.
Database contributors and per-profile attribution are retained in the XML assets.
Schema conversion uses Lensfun's original public-domain database updater.
Calibration XML values are not retuned by Spektrafilm.

Original Lensfun math is compiled for Android arm64/API 24. GLib 2.84.2
(LGPL-2.1-or-later), libiconv 1.18/libcharset (LGPL), PCRE2 10.46 (BSD),
and proxy-libintl 33934de (LGPL-2.0-or-later) are linked statically inside
liblensfun.so. libffi 3.5.2 is a build-time GLib configure dependency; it is
not linked to the Lensfun/core GLib library. GLib gettext translations are
disabled, using upstream proxy-libintl's STUB_ONLY configuration.
Lensfun correction routines are original, fully enabled implementations.
Full upstream license texts accompany this notice in the same asset directory.

Spektrafilm additions: original C++/JNI bridge, strict unique EXIF matching,
orientation-aware linear float32 RGB sampling, cancellable row-band processing,
Android UI/metadata integration. Bilinear image resampling and host-state mapping
are adaptations; distortion/vignetting model interpolation is original Lensfun.
No automatic defishing, chromatic-aberration correction, perspective correction,
or fabricated optical profiles are provided. Manual profile selection is allowed.
Already processed/linear RAWs and JPEG/TIFF are opt-in to avoid double correction.

Corresponding source: native-android/lib/lensfun/vendor contains all original
source archives with sources.json SHA-256 pins; native-android/tools/lensfun
contains a rebuild script and CMake configuration. The source archive accompanying
the APK also includes this integration source and the shared-library build inputs.
Lensfun is a separate shared library and can be rebuilt/replaced in an unsigned APK;
re-sign that APK with your own key. No runtime integrity check prevents replacement.
System NDK libc++ remains subject to Android NDK notices.

## Noritsu positive-film controls (9.88)

Original numerical POSI135 FilmLUT and matrix data are extracted from LS-600 /
EZ Controller 6.5 CorrectServ IQGrp000/00000001. Full source-file hashes, installer
hash and precise scope are recorded in `docs/upstream/noritsu/vendor_posi_135.json`.
The deterministic extraction/checker and generated header are provided. No OEM
DLL, executable or installer is distributed in the APK/source archive.

Positive gamma/gradation uses the existing MIT noritsu-tool `make_gamma_curve2`
port; the negative-only U/O operation and NEGA job are not applied. The floating
neutral-axis POSI encoding/decoding, luminance-preserving tone adapter and delayed
RGB clipping are Spektrafilm adaptations. They are not claimed to reproduce a
complete POSI colour job or hardware sensor. Neutral settings are an exact bypass
of the original spectral positive. Existing upstream MIT attribution is retained.
