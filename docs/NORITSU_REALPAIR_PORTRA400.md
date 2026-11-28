# Noritsu LS-600 · Portra 400 real-pair LUT (experimental)

This is an **opt-in** second path for **Kodak Portra 400** in the Android native
scanner. It does not change existing Noritsu renders or recipes by default.

## Turn it on

1. Select **Kodak Portra 400** in Film, and **Noritsu LS-600** in Scan.
2. Under **Portra 400 · парная калибровка LS-600**, enable
   **Калибровка по реальному скану**.
3. Disable **Noritsu factory job** first, if enabled. These are two complete
   output paths and must not be stacked.
4. Start with neutral Noritsu gradation, RGB/CMY corrections and operator tone.
   Leave automatic Dmin/Dmax on for a single frame; turn it off for a
   consistently normalized *virtual* film series.
5. Compare against the original path by turning the switch off; saved recipes
   without the new key are unchanged.

Import/recipe flag:

```json
{
  "filmProfile": "kodak_portra_400",
  "spektrafilmLab": {
    "outputModel": {
      "mode": "noritsu-ls600",
      "autoSetup": true,
      "noritsuPortra400Realpair": true
    }
  }
}
```

The example above shows only the relevant fields, **not a complete
importable preset**. Existing presets can add `noritsuPortra400Realpair: true`
to their `spektrafilmLab.outputModel` settings.

## Reference and implementation

- Upstream project: [rohanpandula/noritsu-tool](https://github.com/rohanpandula/noritsu-tool).
- Data: [`noritsu/profiles/portra400_calib.npz`](https://github.com/rohanpandula/noritsu-tool/blob/main/noritsu/profiles/portra400_calib.npz)
  (blob SHA `cca0726c7602b412d4793ecf0bffe8678fe9f043`).
- Mathematical path: upstream `noritsu/invert.py`, `noritsu/calibrate.py`,
  `noritsu/pipeline.py`.
- Source license: **MIT**, copyright © 2026 noritsu-tool contributors.
  Their copyright and MIT reference are preserved in the checked-in header.
- The 3×1024 calibrated per-channel LUT is quantized to unsigned 16-bit code
  values (maximum code quantization error ≤ 1/(2×65535)). Values are linearized
  from **display sRGB** before Spektrafilm's final color-space conversion,
  so output gamma is not mistakenly applied twice.

The new scan branch integrates the virtual negative's spectral transmission,
computes optical density `D = -log10(T)`, normalizes each channel using the
0.5/99.95 percentiles (or an unchanged per-film spectral anchor with auto setup
off), and applies the upstream per-channel calibration LUT. The LUT **replaces**
the existing Noritsu FilmLUT/tone transformation; it is never layered over
`noritsu::response` or a factory job. Optional scanner corrections and optics
still work after the calibration.

## Limitation

The source calibration was derived from *real Noritsu scan pairs*, but our
negative transmission is produced by a **virtual** LED/spectral receiver.
The optical response, scanner timing, orange-mask handling and color matrix
are not calibrated to a physical LS-600. The code is therefore a
**reference-inspired experimental mode**, not a verified or identical
reproduction of a real lab scan. For a scanner-identical result, measured RAW
negative/transmission and its corresponding TIFF/print for the same frame,
plus the actual scanner sensor spectral response, would be needed.

Native integration tests cover default bypass, Portra-only gating, output
change, preview/export agreement and sRGB transfer. No claim of pixel-for-pixel
matching with hardware is made.
