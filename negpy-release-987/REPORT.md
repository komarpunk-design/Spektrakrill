# Spektrafilm 9.87 — коррекция объектива Lensfun

Готовая интеграция оригинального Lensfun 0.3.4 с официальной базой:
1059 камер, 1578 объективов, 56 XML-файлов.

**Где:** Камера → Объектив → «Коррекция объектива · Lensfun».
Новые настройки включают автоматический подбор для сенсорного RAW.
Старые рецепты сохраняют прежний результат: в них коррекцию нужно включить.
Есть независимые переключатели дисторсии/виньетки и поиск ручного профиля.

Коррекция выполняется в линейном float32 до плёнки и сканеров, в предпросмотре
и полном экспорте. Цветовые кривые, Noritsu, NegPy и движок плёнки не изменены.
Источник выбирается однозначно по EXIF; отсутствующие профили не выдумываются.
Для готовых JPEG/TIFF и линейных/уменьшенных RAW требуется явное включение,
чтобы не исправлять их повторно. Настройки сохраняются в рецептах и истории.

Lint: 0 ошибок; предупреждения существующего проекта сохраняются.

**Android-проверки:** 1675 тестов, 0 ошибок, 0 пропусков. По модулям: app: 1604, engine/spektra-core: 27, lib/tiffwriter: 6, lib/libraw: 32, lib/pngwriter: 6.

Оригинальная библиотека заново собрана из сохранённых исходников, без сетевой
загрузки зависимостей. Пройдены численные проверки Lensfun, реальные JNI-вызовы
на JVM, проверки ASan/UBSan, проверки метаданных RAW и тест полного кадра 26.04 МП.
Серверное время коррекции 26 МП около 1 секунды; это не замер телефона.

**Непройденная общая проверка:** 13 из 14 native RAW-наборов прошли; один старый
тест точного хеша X-Trans расходится с CI-эталоном. Он так же падает при независимой
сборке неизменённых исходников 9.86 без Lensfun. Эталон не подменён, причина
расхождения пока не установлена. Доказательства и полные логи приложены.

На физическом Android-устройстве эта версия ещё не проверена. Реальная точность
зависит от калибровки и EXIF; поддерживаются не все объективы. Полная техническая
схема, происхождение и ограничения приведены ниже.

---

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
