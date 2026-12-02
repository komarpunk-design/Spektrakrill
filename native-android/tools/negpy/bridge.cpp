// Test-only C bridge to the production scanner and public engine API.
#include "gpu/negpy_gpu.h"
#include "model/negpy_scanner.h"
#include "model/output_models.h"
#include "profiles/profile.h"
#include "spektra.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
extern "C" {
void *negpy_cache_create() { return new spk::negpy::Cache(); }
void negpy_cache_destroy(void *cache) {
  delete static_cast<spk::negpy::Cache *>(cache);
}
int negpy_stage(const char *profile, const char *recipe, const float *density,
                int w, int h, int cs, int encoded, int gpu, void *cache,
                float *output, char *diagnostics) {
  int status = 0;
  {
    spk::ScopedRenderTiming timing(spk::RTK_EXACT_RENDER);
    try {
      auto film = spk::load_profile_file(profile);
      auto settings = spk::outputs::read_params(recipe);
      if (!spk::negpy::is_mode(settings.mode))
        throw std::runtime_error("Expected a NegPy scanner");
      spk::outputs::scan(
          film, settings, density, w, h, output, 1, spk_color_space(cs),
          encoded != 0, 0, 0, 0, spk::OutputGamutCompress::kLegacyClip, 0, 1, 6,
          nullptr, gpu != 0, static_cast<spk::negpy::Cache *>(cache));
    } catch (...) {
      status = 1;
    }
    timing.finish(status);
  }
  spk::operator_timings_json_format(diagnostics, 16384);
  return status;
}
// Test the production Vulkan kernel directly at the normalized/tetra boundary,
// independently of the spectral adapter and its runtime device safety gate.
int negpy_gpu_transform(const char *mode, const float *input, int count,
                        int operation, double anchor, double contrast,
                        int encoded, float *output, char *diagnostics) {
  const auto &m = spk::negpy::model(mode);
  static const std::vector<float> tables = [] {
    std::vector<float> t;
    t.reserve(323433);
    for (auto id : {"negpy-frontier", "negpy-nikon-ls5000", "negpy-pakon"}) {
      auto p = spk::negpy::model(id).table;
      t.insert(t.end(), p, p + 107811);
    }
    return t;
  }();
  static const std::vector<float> receiver(2813, 0);
  spk::gpu::NegpyRequest r;
  r.source = input;
  r.output = output;
  r.count = uint32_t(count);
  r.source_normalized = true;
  r.receiver = receiver.data();
  r.receiver_count = receiver.size();
  r.luts = tables.data();
  r.lut_count = tables.size();
  auto &p = r.push;
  p.op = uint32_t(operation);
  p.lut = std::string(mode) == "negpy-frontier"       ? 0
          : std::string(mode) == "negpy-nikon-ls5000" ? 1
                                                      : 2;
  const double grade = std::clamp(115. / contrast, 50., 180.);
  double k =
      contrast == 1 ? m.slope : std::clamp(m.slope * 115. / grade, 2., 10.);
  p.slope = float(k);
  p.pivot = float(anchor - m.v_star / k);
  p.midtone = float(m.midtone);
  p.width = float(m.width);
  p.vstar = float(m.v_star);
  p.dmax = float(m.d_max);
  p.shoulder = float(m.shoulder);
  p.toe = float(m.toe);
  p.black = float(m.black);
  p.emax = float(m.e_max);
  p.flags = 4 | (uint32_t(encoded != 0) << 1) | (1 << 8);
  p.matrix[0] = p.matrix[5] = p.matrix[10] = 1;
  spk::gpu::NegpyDiagnostics d;
  bool ok = spk::gpu::render_negpy(r, &d);
  std::snprintf(diagnostics, 1024,
                "{\"engaged\":%s,\"dispatches\":%u,\"upload_bytes\":%llu,"
                "\"readback_bytes\":%llu,\"static_upload_bytes\":%llu,\"lut_"
                "cache_hit\":%s,\"reason\":\"%s\"}",
                ok ? "true" : "false", d.dispatches,
                static_cast<unsigned long long>(d.upload_bytes),
                static_cast<unsigned long long>(d.readback_bytes),
                static_cast<unsigned long long>(d.static_upload_bytes),
                d.lut_cache_hit ? "true" : "false", d.reason);
  return ok ? 0 : 1;
}
void negpy_curve(const char *mode, const float *input, float *output, int count,
                 double anchor, double contrast) {
  const auto &m = spk::negpy::model(mode);
  for (int i = 0; i < count; i++) {
    auto v = spk::negpy::render_normalized(m, input + 3 * i, anchor, contrast);
    for (int c = 0; c < 3; c++)
      output[3 * i + c] = v[c];
  }
}
void negpy_tetra(const char *mode, const double *input, double *output,
                 int count) {
  for (int i = 0; i < count; i++) {
    auto v =
        spk::negpy::tetra(spk::negpy::model(mode),
                          {input[3 * i], input[3 * i + 1], input[3 * i + 2]});
    for (int c = 0; c < 3; c++)
      output[3 * i + c] = v[c];
  }
}
double negpy_meter(const float *input, int w, int h) {
  return spk::negpy::meter_anchor(input, w, h);
}
int negpy_spectral(const char *profile, const char *mode, const float *density,
                   int count, float *normalized, float *output) {
  try {
    auto film = spk::load_profile_file(profile);
    spk::negpy::normalize_density(film, nullptr, density, count, normalized);
    spk::negpy::Options options;
    options.automatic = false;
    options.encoded = false;
    options.color_space = SPK_CS_ADOBE_RGB;
    spk::negpy::scan(film, nullptr, mode, density, count, 1, output, options);
    return 0;
  } catch (...) {
    return 1;
  }
}
int scanner_render(const char *assets, const float *input, int w, int h,
                   const char *recipe, const char *stock, const char *paper,
                   int preview, int encode, int cs, float *output, int *shape) {
  spk_engine *engine = nullptr;
  int status = spk_engine_create(assets, &engine);
  if (status)
    return status;
  spk_params p;
  spk_default_params(&p);
  p.film_profile = stock;
  p.print_profile = paper;
  p.experimental_json = recipe;
  p.scan_film = 1;
  p.grain_active = 0;
  p.halation_active = 0;
  p.dir_couplers_active = 0;
  p.glare_active = 0;
  p.auto_exposure = 0;
  p.camera_diffusion_active = 0;
  p.enlarger_diffusion_active = 0;
  p.disable_buffer_memos = 1;
  p.output_color_space = spk_color_space(cs);
  p.output_cctf_encoding = encode;
  p.preview_max_size = preview ? preview : 1024;
  p.scanner_lens_blur = 0;
  p.scanner_unsharp[0] = 0;
  p.scanner_unsharp[1] = 0;
  spk_image in{const_cast<float *>(input), w, h, SPK_CS_PROPHOTO}, out{};
  status = preview ? spk_simulate_preview(engine, &in, &p, &out)
                   : spk_simulate(engine, &in, &p, &out);
  if (!status) {
    std::copy(out.data, out.data + size_t(out.width) * out.height * 3, output);
    shape[0] = out.width;
    shape[1] = out.height;
    spk_image_free(&out);
  }
  spk_engine_destroy(engine);
  return status;
}
int scanner_film_density(const char *assets, const float *input, int w, int h,
                         const char *stock, float *output) {
  spk_engine *engine = nullptr;
  int status = spk_engine_create(assets, &engine);
  if (status)
    return status;
  spk_params p;
  spk_default_params(&p);
  p.film_profile = stock;
  p.scan_film = 1;
  p.grain_active = p.halation_active = p.dir_couplers_active = p.glare_active =
      p.auto_exposure = 0;
  p.camera_diffusion_active = p.enlarger_diffusion_active = 0;
  p.disable_buffer_memos = 1;
  spk_image in{const_cast<float *>(input), w, h, SPK_CS_PROPHOTO}, out{};
  status = spk_simulate_tap(engine, &in, &p, "film_density_cmy", &out);
  if (!status) {
    std::copy(out.data, out.data + size_t(w) * h * 3, output);
    spk_image_free(&out);
  }
  spk_engine_destroy(engine);
  return status;
}
}
