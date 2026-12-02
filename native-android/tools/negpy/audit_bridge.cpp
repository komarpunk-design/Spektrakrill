// GPL-3.0-only. Persistent-session benchmark bridge; no processing
// implementation.
#include "spektra.h"
#include <algorithm>
#ifdef SPK_AUDIT_OPS
#include "runtime/stage_timer.h"
#include <cstring>
#include <string>
#endif
extern "C" {
void *audit_create(const char *assets) {
  spk_engine *e = nullptr;
  return spk_engine_create(assets, &e) == SPK_OK ? e : nullptr;
}
void audit_destroy(void *engine) {
  spk_engine_destroy(static_cast<spk_engine *>(engine));
}
int audit_render(void *engine, const float *input, int width, int height,
                 const char *recipe, const char *stock, int preview, int flags,
                 float *output, int *shape, char *timings) {
  spk_params p{};
  spk_default_params(&p);
  p.film_profile = stock;
  p.print_profile = "kodak_portra_endura";
  p.experimental_json = recipe;
  p.scan_film = 1;
  p.grain_active = (flags & 1) != 0;
  p.halation_active = (flags & 2) != 0;
  p.dir_couplers_active = (flags & 4) != 0;
  p.glare_active = 0;
  p.auto_exposure = 0;
  p.camera_diffusion_active = p.enlarger_diffusion_active = 0;
  p.scanner_lens_blur = 0;
  p.scanner_unsharp[0] = p.scanner_unsharp[1] = 0;
  p.output_color_space = (flags & 64) ? SPK_CS_SRGB : SPK_CS_ADOBE_RGB;
  p.output_cctf_encoding = (flags & 32) != 0;
  p.disable_buffer_memos = (flags & 8) != 0;
  p.allow_gpu_scan = (flags & 16) != 0;
  p.preview_max_size = preview ? preview : 1024;
  spk_image in{const_cast<float *>(input), width, height, SPK_CS_PROPHOTO},
      out{};
  auto e = static_cast<spk_engine *>(engine);
  int status = preview ? spk_simulate_preview(e, &in, &p, &out)
                       : spk_simulate(e, &in, &p, &out);
  if (!status) {
    std::copy(out.data, out.data + size_t(out.width) * out.height * 3, output);
    shape[0] = out.width;
    shape[1] = out.height;
    spk_image_free(&out);
  }
  spk_stage_timings_json(timings, 65536);
#ifdef SPK_AUDIT_OPS
  char operators[16384];
  spk::operator_timings_json_format(operators, sizeof(operators));
  std::string text(timings);
  text.pop_back();
  text += ",\"operator_report\":";
  text += operators;
  text += '}';
  if (text.size() < 65536)
    std::memcpy(timings, text.c_str(), text.size() + 1);
#endif
  return status;
}
}
