// GPL-3.0-only. NegPy scanner DAG, executed by the existing Vulkan context.
#pragma once
#include <cstddef>
#include <cstdint>
namespace spk::gpu {
struct NegpyPush {
  uint32_t count = 0, op = 0, lut = 0, flags = 0;
  float slope = 0, pivot = 0, midtone = 0, width = 0;
  float vstar = 0, dmax = 0, shoulder = 0, toe = 0;
  float black = 0, emax = 0, blackpoint = 0, inv_range = 1;
  float shift[4]{};
  float matrix[12]{};
};
static_assert(sizeof(NegpyPush) == 128,
              "Vulkan guaranteed push-constant limit");
struct NegpyRequest {
  const float *source = nullptr;
  float *output = nullptr;
  uint32_t count = 0;
  const float *receiver = nullptr;
  size_t receiver_count = 0;
  const float *luts = nullptr;
  size_t lut_count = 0;
  uint64_t frame_key = 0;
  bool cacheable = false, source_normalized = false;
  NegpyPush push{};
};
struct NegpyDiagnostics {
  bool engaged = false, normalized_cache_hit = false, lut_cache_hit = false;
  uint32_t dispatches = 0;
  uint64_t upload_bytes = 0, readback_bytes = 0, static_upload_bytes = 0;
  double upload_ms = 0, compute_ms = 0, readback_ms = 0;
  const char *reason = "not-requested";
};
// One upload, device-resident normalization -> tone/LUT/matrix/OETF, one
// readback. A scanner edit reuses the normalized device plane; tables persist
// independently.
bool render_negpy(const NegpyRequest &, NegpyDiagnostics *) noexcept;
} // namespace spk::gpu
