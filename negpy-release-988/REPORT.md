# Spektrafilm 9.88 — финальный аудит сканеров и слайдов

Исправлены найденные ошибки; плёночные профили и их плотности не подгонялись.

- Исправлен NaN на насыщенных цветах при выходе в Adobe RGB. Обработка исправлена
  на последней границе кодирования; спектр, плотности и гамма плёнки не изменены.
- Добавлен рабочий позитивный тракт **Noritsu LS-600 · POSI / слайд**. Нейтральные
  настройки сохраняют исходный спектральный результат слайда побитно. Доступны
  гамма, градация, RGB, насыщенность, EV/CMY и отдельные автоуровни слайда.
- Заводские NEGA-профили и U/O сохраняются для негатива и не применяются к слайду.
  Полный аппаратный заводской POSI-профиль **не подтверждён**; используется
  проверенное позитивное кодирование и операторские регулировки, а не его имитация.
- Исправлен отчёт GPU: реальные спектральные Vulkan-проходы теперь отмечаются
  как GPU-assisted. Само исполнение подтверждено счётчиками и проверками результата.
- Опорная калибровка Noritsu кэшируется, вместо повторного расчёта на каждом edit.
- Старое расхождение хеша X-Trans проверено против исходного LibRaw: все 3 244 800
  выходных байт совпали. Добавлен отдельный квалифицированный эталон для этой
  сборочной системы; исходные CI-эталоны и алгоритм RAW сохранены.

**Где искать:** выберите слайдовую плёнку → Скан → Скан без бумаги. Если отображается
«Включить сканирование слайда», нажмите его, затем выберите
**Noritsu LS-600 · POSI / слайд** в режиме сканирования.

## Проверки

- **1678 Android-тестов:** 0 ошибок/пропусков; сборка release; lint: 0 ошибок.
- **62 native-проверки:** 37 общих, 11 сканерных, 14 RAW с ASan/UBSan — все прошли.
- **2080 сценариев:** 130 плёнок × 8 приёмников × sRGB/Adobe RGB — конечные числа,
  полный размер кадра. Это проверка покрытия, не цветовая сертификация.
- **153 проверки** против оригинального NegPy Python/Rust — прошли.
- **12 сценариев негативного Noritsu:** результат побитно совпадает с 9.87.
- **16 проверок** фото/IT8 против независимой спектральной физической модели:
  максимальная ошибка 4.10e-8.
- POSI проверен в шести пространствах вывода с кодированием и без него, при
  изменении гаммы плёнки, в предпросмотре, при экспорте полосами и с повторным
  использованием кэша. Максимальная ошибка CPU/Vulkan: 2.20e-4.
- Полный кадр **6200×4200, 26.04 МП**, активные регулировки и автоуровни, реальные
  Vulkan-проходы, экспорт полосами и PNG write/readback — прошёл.

GPU здесь проверен на программном Vulkan-драйвере Lavapipe. Спектральные/имеющиеся
вычислительные стадии используют Vulkan при поддержке и успешной численной
проверке; часть операторов остаётся на CPU. Полностью GPU-only обработка не заявлена.
Телефон или эмулятор недоступны; аппаратная проверка Android и точность относительно
физического Noritsu не подтверждены. Нельзя гарантировать все произвольные RAW,
пользовательские профили и комбинации параметров конечным набором тестов.

Ниже — полная техническая схема, происхождение и ограничения.

---

# Scanner/film audit 9.88

## Corrected issues and implemented behaviour

| Finding | Change | Evidence |
| --- | --- | --- |
| Negative Adobe RGB channels reached fractional gamma, producing NaN in saved output. | A bounded-output encoding helper maps the undefined negative Adobe channel to zero at the **last** encoding boundary. Intermediate linear RGB, film density, stock gamma, spectral integration and the pure mathematical CCTF remain unchanged. | Saturated colours, all six output spaces, original finite golden samples, strict zero at the old NaN samples; catalogue sweep. |
| Noritsu was unavailable for reversal film and silently used Digital Reference. | Explicit positive Noritsu control route, auto-selected from the film type; original POSI numbers and generic positive gamma/gradation operators. Neutral settings preserve the original spectral positive byte for byte. | Four representative reversal stocks, all visible controls, recipes/UI, preview/export and bands. |
| Negative factory job, U/O and per-negative auto setup are incompatible with slides. | NEGA data remains saved for negative film; these stages are bypassed and explained for slides. Positive auto levels have a separate, default-off switch. | An enabled full NEGA job and U/O cannot alter the neutral slide; round-trip and UI tests. |
| Operator scan diagnostics said CPU even after Vulkan spectral dispatch. | Successful fused/linear spectral passes are reported as GPU-assisted; integrity recovery is explicitly reported as a CPU fallback. | Actual dispatch counters plus operator-report assertions. |
| Noritsu neutral reference was recomputed on each edit. | Bounded, single-flight immutable per-job reference cache; owning keys avoid reused-pointer collisions. | Existing negative output remains byte-identical across all 12 reference cases. |
| The new slide-auto switch was missing from the Noritsu reset/indicator family. | Added to the shared correction registry, defaults, validation, search/catalog and reset. | Full catalogue/default/reset contract and dedicated positive state tests. |
| A host X-Trans exact hash did not match the previous CI environment. | Added a separately qualified GCC 14.2/glibc 2.41/x86_64/OpenMP reference. Original CI/serial references remain. No RAW pixel algorithm changed. | Every one of 3,244,800 output bytes matches the original official LibRaw X-Trans implementation compiled with defined C++20 shift semantics; ASan/UBSan enabled on both. Reproducible tool and digest fixture included. |

## Positive Noritsu scope

The original POSI LUTs and S1 luminance coefficients are verified against the
original installer; the original selector independently identified POSI135.
`tools/noritsu/positive_tables.py --source-root <PCB_PARA> --check` checks the
numbers and their generated C++ representation. Matrix/channel order is explicit.

Spektrafilm's **original positive spectral scan** remains the source of slide colour.
A floating neutral-axis encoding is built from the original POSI numbers, with
linear interpolation between 12-bit samples. Original generic Noritsu gamma and
gradation operate in that domain; decoding back to linear luminance scales RGB
together, preserving chromaticity. The unrepresentable source toe and HDR headroom
are kept until the normal output stage. RGB gains and saturation are explicit
operator edits; clipping is deferred to final output. No automatic contrast/look
is added to the film by selecting neutral POSI controls.

This is a **positive-film control adapter**, not a fully recovered LS-600 positive
colour job. An experimental original factory POSI job failed the input-domain and
neutral-range checks (raised black / lost range; unsupported local-map domain).
It was not installed or shipped. Its failed qualification is retained in the
research evidence. No offsets, coefficients, kernel weights or contrast values
were tuned to make that job appear valid. NEGA factory processing remains intact.
Film Sharp, Local Auto Contrast, Hue/Saturation S0 and U/O continue to work in their
qualified negative route; no complete calibrated positive job for them is claimed.

Use **Скан → Скан без бумаги → Noritsu LS-600 · POSI / слайд** with a reversal stock.
The positive auto-level switch is independent of the preserved negative setup.
Gamma, shadows/midtones/highlights, RGB, saturation, EV, CMY, general tone, scanner
optics and final gamut/output remain available. Full recipes/history retain the
settings. The selected stock, paper settings and development are not reset.

## GPU and memory

Spectral scan, supported film/development stages and existing NegPy transforms
continue using the existing Vulkan backend when enabled and qualified. The new
positive tone adapter runs on CPU; its prepared curve is cached and its pointwise
work remains compatible with export bands. Full GPU-only processing is not claimed.
Runtime numeric guards/refusal and CPU recovery remain enabled. No fast-math,
reduced film model or hidden preview-only processing setting was introduced.

Source and render cache contracts include optical/recipe state and installed app
version, so old final outputs cannot be reused across the corrected build. Whole
image auto levels are metered once, then pinned across preview, loupe and bands.
Cancellation and injected GPU corruption retain whole-result CPU recovery.

## Qualification

- 130 visible film stocks × 8 receivers × sRGB/Adobe RGB encoded = **2080 cases**:
  finite, bounded, correct dimensions; this is coverage, not colour certification.
- Original unchanged NegPy Python/Rust oracle: **153 checks**.
- Negative Noritsu: **12 cases byte-identical** to 9.87.
- Positive physical D50/transmission/CAT02 oracle: **16 photo/IT8 cases**, worst
  absolute error 4.10e-8. These test physical spectral scan, not scanner hardware.
- Positive Noritsu: all available controls, neutral exactness, gamma/chromaticity,
  toe/HDR preservation, NEGA exclusion, film-gamma preservation, cache reuse,
  band/preview/export parity, all six output spaces with/without encoding.
- Actual Vulkan driver: 48 positive Noritsu dispatches across four stocks;
  maximum CPU/GPU error 2.20e-4 (< the locked 5e-4 bound). The driver here is
  **software Vulkan (Lavapipe)**, not an Android GPU or phone benchmark.
- Full-resolution 6200×4200 / 26.04 MP active-control POSI render: all finite,
  three bands, actual Vulkan scan frames, complete PNG write/reopen, unchanged
  dimensions. Initial host run ~20.2 s, peak host RSS ~1.40 GiB; not phone timing.
- Full native model/golden/cache/cancellation/Vulkan suites, RAW ASan/UBSan suite,
  Android unit/Compose tests, release build and lint: final counts/logs accompany
  the APK. Lensfun integration remains enabled and is included in app regressions.

There is no attached Android device and no installed emulator. Physical-device
GPU quality/performance, an actual scanner capture and real user testing are not
claimed. Arbitrary user profiles, every camera RAW variant and every possible
parameter combination cannot be certified by a finite test suite. No original
hardware electronics, scene judge or per-unit calibration is reproduced.
