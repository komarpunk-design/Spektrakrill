/* GPL-3.0-only. Exact NegPy 95003af print/LUT math; virtual spectral input
 * adaptation documented in docs/NEGPY_SCANNERS.md, not an OEM sensor model. */
#include "model/negpy_scanner.h"
#include "gpu/negpy_gpu.h"
#include "gpu/vulkan_compute.h"
#include "kernels/gaussian.h"
#include "kernels/parallel.h"
#include "model/color_output.h"
#include "model/spectral.h"
#include "runtime/memory_budget.h"
#include "runtime/prepared_cache.h"
#include "runtime/stage_timer.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <vector>
namespace spk::negpy {
#include "negpy_tables.inc"
thread_local double frame_anchor = std::numeric_limits<double>::quiet_NaN();
bool is_mode(const std::string &s) {
  return s == "negpy-frontier" || s == "negpy-nikon-ls5000" ||
         s == "negpy-pakon";
}
const Model &model(const std::string &s) {
  if (s == "negpy-frontier")
    return model_frontier;
  if (s == "negpy-nikon-ls5000")
    return model_nikon_scan;
  if (s == "negpy-pakon")
    return model_pakon;
  throw std::invalid_argument("Unknown NegPy scanner");
}
RGB tetra(const Model &m, RGB e) {
  int index[3];
  double t[3];
  for (int c = 0; c < 3; c++) {
    double p = std::clamp(e[c] / m.e_max, 0., 1.) * 32;
    index[c] = std::min(int(p), 31);
    t[c] = p - index[c];
  }
  auto at = [&](int a, int b, int c, int k) {
    return m
        .table[(((index[0] + a) * 33 + index[1] + b) * 33 + index[2] + c) * 3 +
               k];
  };
  int order[3];
  auto set = [&](int a, int b, int c) {
    order[0] = a;
    order[1] = b;
    order[2] = c;
  };
  if (t[0] >= t[1]) {
    if (t[1] >= t[2])
      set(0, 1, 2);
    else if (t[0] >= t[2])
      set(0, 2, 1);
    else
      set(2, 0, 1);
  } else {
    if (t[2] >= t[1])
      set(2, 1, 0);
    else if (t[2] >= t[0])
      set(1, 2, 0);
    else
      set(1, 0, 2);
  }
  RGB result{};
  for (int k = 0; k < 3; k++) {
    int offset[3] = {};
    float previous = at(0, 0, 0, k);
    double value = previous;
    for (int j = 0; j < 3; j++) {
      offset[order[j]] = 1;
      float next = at(offset[0], offset[1], offset[2], k);
      float difference = next - previous;
      value += t[order[j]] * double(difference);
      previous = next;
    }
    result[k] = value;
  }
  return result;
}
static double softplus(double x) {
  return std::max(x, 0.) + std::log1p(std::exp(-std::abs(x)));
}
RGB render_normalized(const Model &m, const float input[3], double anchor,
                      double contrast) {
  const double grade = std::clamp(115. / contrast, 50., 180.);
  const double k =
      contrast == 1 ? m.slope : std::clamp(m.slope * 115. / grade, 2., 10.);
  const float slope = float(k), pivot = float(anchor - m.v_star / k);
  RGB density{};
  for (int c = 0; c < 3; c++) {
    double v = double(slope) * (double(input[c]) - double(pivot));
    v += m.midtone * m.width * std::tanh((v - m.v_star) / m.width);
    const double lower = softplus(m.shoulder * v) / m.shoulder;
    density[c] = m.d_max - softplus(m.toe * (m.d_max - lower)) / m.toe;
  }
  RGB value = m.table
                  ? tetra(m, density)
                  : RGB{std::pow(10., -density[0]), std::pow(10., -density[1]),
                        std::pow(10., -density[2])};
  for (double &c : value)
    c = double(float(std::clamp((c - m.black) / (1 - m.black), 0., 1.)));
  return value;
}
static float pair_sum(const float *a, size_t n) {
  if (n < 8) {
    float sum = -0.f;
    for (size_t i = 0; i < n; i++)
      sum += a[i];
    return sum;
  }
  if (n > 128) {
    size_t half = n / 2;
    half -= half % 8;
    return pair_sum(a, half) + pair_sum(a + half, n - half);
  }
  float r[8];
  std::copy(a, a + 8, r);
  size_t i = 8;
  for (; i < n - n % 8; i += 8)
    for (int j = 0; j < 8; j++)
      r[j] += a[i + j];
  float sum = ((r[0] + r[1]) + (r[2] + r[3])) + ((r[4] + r[5]) + (r[6] + r[7]));
  for (; i < n; i++)
    sum += a[i];
  return sum;
}
static double quantile(const std::vector<float> &sorted, double q) {
  double pos = (sorted.size() - 1) * q;
  size_t lo = size_t(pos), hi = std::min(lo + 1, sorted.size() - 1);
  return double(sorted[lo]) + (double(sorted[hi]) - sorted[lo]) * (pos - lo);
}
static double meter_anchor_impl(const float *input, int width, int height,
                                const RGB *ceiling) {
  std::vector<float> lum(size_t(width) * height);
  for (size_t i = 0; i < lum.size(); i++) {
    float r = input[i * 3], g = input[i * 3 + 1], b = input[i * 3 + 2];
    if (ceiling) {
      r = std::min(r, float((*ceiling)[0]));
      g = std::min(g, float((*ceiling)[1]));
      b = std::min(b, float((*ceiling)[2]));
    }
    lum[i] = (.2974f * r + .6273f * g) + .0753f * b;
  }
  const int block = 8, hs = height / 16 * 16, ws = width / 16 * 16;
  std::vector<float> kept;
  if (hs && ws) {
    const int bh = hs / block, bw = ws / block;
    std::vector<float> means(size_t(bh) * bw);
    for (int by = 0; by < bh; by++)
      for (int bx = 0; bx < bw; bx++) {
        float sum = 0;
        for (int y = by * block; y < (by + 1) * block; y++)
          sum += pair_sum(lum.data() + y * width + bx * block, block);
        means[by * bw + bx] = sum / 64.f;
      }
    const int sh = bh / 2, sw = bw / 2;
    std::vector<bool> active(size_t(sh) * sw);
    int count = 0;
    for (int y = 0; y < sh; y++)
      for (int x = 0; x < sw; x++) {
        float lo = INFINITY, hi = -INFINITY;
        for (int a = 0; a < 2; a++)
          for (int b = 0; b < 2; b++) {
            float v = means[(y * 2 + a) * bw + x * 2 + b];
            lo = std::min(lo, v);
            hi = std::max(hi, v);
          }
        bool yes = hi - lo > .05f;
        active[y * sw + x] = yes;
        count += yes;
      }
    if (double(count) / active.size() >= .05) {
      kept.reserve(size_t(count) * 256);
      for (int y = 0; y < hs; y++)
        for (int x = 0; x < ws; x++)
          if (active[(y / 16) * sw + x / 16])
            kept.push_back(lum[y * width + x]);
    }
  }
  if (kept.empty())
    kept = lum;
  auto sorted = kept;
  std::sort(sorted.begin(), sorted.end());
  double lo = quantile(sorted, .05), hi = quantile(sorted, .95);
  std::vector<float> inner;
  for (float v : kept)
    if (v >= lo && v <= hi)
      inner.push_back(v);
  double measured = inner.empty()
                        ? .46
                        : .5 * (double(pair_sum(inner.data(), inner.size()) /
                                       float(inner.size())) +
                                .5 * (lo + hi));
  return std::clamp(.46 + .2 * (measured - .46), .46 - .12, .46 + .12);
}
double meter_anchor(const float *input, int width, int height) {
  return meter_anchor_impl(input, width, height, nullptr);
}
namespace {
uint64_t fingerprint(const void *data, size_t n,
                     uint64_t key = 1469598103934665603ull) {
  auto p = static_cast<const unsigned char *>(data);
  for (size_t i = 0; i < n; ++i) {
    key ^= p[i];
    key *= 1099511628211ull;
  }
  return key;
}
template <class T> void fold(uint64_t &key, const std::vector<T> &values) {
  key = fingerprint(values.data(), values.size() * sizeof(T), key);
}
struct Receiver {
  std::array<double, 243> dye{}, weights{};
  std::array<double, 9> matrix{};
  explicit Receiver(const Profile &film) {
    if (film.n_samples != 81 || film.channel_density.size() != 243 ||
        film.base_density.size() != 81)
      throw std::runtime_error("NegPy: expected the 380-780nm spectral grid");
    const auto &light = require_viewing_illuminant("D50");
    std::copy(light.xyz_to_rgb[SPK_CS_ADOBE_RGB],
              light.xyz_to_rgb[SPK_CS_ADOBE_RGB] + 9, matrix.begin());
    for (int i = 0; i < 81; ++i) {
      bool finite = std::isfinite(film.base_density[i]);
      for (int c = 0; c < 3; ++c)
        finite = finite && std::isfinite(film.channel_density[i * 3 + c]);
      if (!finite)
        continue;
      const double base = std::pow(10., -double(film.base_density[i])) *
                          light.spectrum[i] / light.normalization;
      for (int c = 0; c < 3; ++c) {
        dye[i * 3 + c] = film.channel_density[i * 3 + c];
        weights[i * 3 + c] = base * kCieCmf1931[i][c];
      }
    }
  }
  RGB log(const RGB &density) const {
    RGB xyz{};
    for (int i = 0; i < 81; ++i) {
      double d = 0;
      for (int c = 0; c < 3; ++c)
        d += density[c] * dye[i * 3 + c];
      const double t = std::pow(10., -d);
      for (int c = 0; c < 3; ++c)
        xyz[c] += t * weights[i * 3 + c];
    }
    RGB rgb{};
    for (int c = 0; c < 3; ++c) {
      double value = 0;
      for (int k = 0; k < 3; ++k)
        value += matrix[c * 3 + k] * xyz[k];
      // NormalizationProcessor uses log_density_open, NOT the clipped
      // to_log_density meter helper. Preserve above-white transmittance.
      const float v = std::fmax(float(value), 1e-6f);
      rgb[c] = float(std::log10(v));
    }
    return rgb;
  }
};
RGB dye_at(const Profile &f, double x) {
  RGB result{};
  auto it = std::upper_bound(f.log_exposure.begin(), f.log_exposure.end(), x);
  size_t hi = std::clamp<size_t>(it - f.log_exposure.begin(), 1,
                                 f.log_exposure.size() - 1),
         lo = hi - 1;
  double t = std::clamp((x - f.log_exposure[lo]) /
                            (f.log_exposure[hi] - f.log_exposure[lo]),
                        0., 1.);
  for (int c = 0; c < 3; ++c)
    result[c] = f.density_curves[lo * 3 + c] * (1 - t) +
                f.density_curves[hi * 3 + c] * t;
  return result;
}
struct Calibration {
  std::vector<double> x[3], y[3];
  // PHYSICAL log10 density units. 9.79 incorrectly multiplied this range by
  // d(log transmission)/d(log exposure), then retained NegPy's fixed slope.
  // That mixed sensitometric exposure units with optical density and silently
  // divided contrast by the stock gamma. No contrast slider/curve is softened.
  double span = model_pakon.range;
  double green_mid = 0;
  explicit Calibration(const Profile &f) {
    if (f.log_exposure.size() < 2)
      throw std::runtime_error("NegPy: missing film sensitometry");
    const Receiver receiver(f);
    const RGB mid = receiver.log(dye_at(f, 0));
    green_mid = mid[1];
    for (int i = 0; i < 257; ++i) {
      double exposure =
          f.log_exposure.back() +
          (f.log_exposure.front() - f.log_exposure.back()) * i / 256.;
      RGB v = receiver.log(dye_at(f, exposure));
      double common = .46 + (v[1] - mid[1]) / span;
      for (int c = 0; c < 3; ++c) {
        if (!x[c].empty() && v[c] <= x[c].back() + 1e-9)
          continue;
        x[c].push_back(v[c]);
        y[c].push_back(common);
      }
    }
    for (int c = 0; c < 3; ++c)
      if (x[c].size() < 2)
        throw std::runtime_error("NegPy: invalid neutral axis");
  }
  RGB normalize(RGB value) const {
    for (int c = 0; c < 3; ++c) {
      // The reference channel is exactly affine in physical optical density.
      // Do not estimate its slope from near-flat endpoint knots: extrapolating
      // those tiny differences amplified float rounding in deep shadows.
      if (c == 1) {
        value[c] = float(.46 + (value[c] - green_mid) / span);
        continue;
      }
      auto it = std::upper_bound(x[c].begin(), x[c].end(), value[c]);
      size_t hi = std::clamp<size_t>(it - x[c].begin(), 1, x[c].size() - 1),
             lo = hi - 1;
      value[c] =
          float(y[c][lo] + (value[c] - x[c][lo]) * (y[c][hi] - y[c][lo]) /
                               (x[c][hi] - x[c][lo]));
    }
    return value;
  }
};
struct Prepared {
  Receiver receiver;
  Calibration calibration;
  uint64_t key;
  std::vector<float> gpu;
  Prepared(const Profile &f, const Profile &nominal, uint64_t identity)
      : receiver(f), calibration(nominal), key(identity) {
    // 0..242 dyes; 243..485 base/illuminant/CMFs; 486..494 XYZ->Adobe;
    // 495..497 knot counts; 498/499 green reference and physical span;
    // 500 onward three 257-entry (x,y,double-derived slope) lists.
    gpu.resize(500 + 3 * 257 * 3, 0);
    gpu[498] = float(calibration.green_mid);
    gpu[499] = float(calibration.span);
    for (int i = 0; i < 243; ++i) {
      gpu[i] = float(receiver.dye[i]);
      gpu[243 + i] = float(receiver.weights[i]);
    }
    for (int i = 0; i < 9; ++i)
      gpu[486 + i] = float(receiver.matrix[i]);
    for (int c = 0; c < 3; ++c) {
      gpu[495 + c] = float(calibration.x[c].size());
      for (size_t k = 0; k < calibration.x[c].size(); ++k) {
        const auto lo=std::min(k,calibration.x[c].size()-2),hi=lo+1;
        const double slope=(calibration.y[c][hi]-calibration.y[c][lo])/(calibration.x[c][hi]-calibration.x[c][lo]);
        gpu[500 + c * 771 + k * 3] = float(calibration.x[c][k]);
        gpu[501 + c * 771 + k * 3] = float(calibration.y[c][k]);
        gpu[502 + c * 771 + k * 3] = float(slope);
      }
    }
  }
  RGB normalize(const float *d) const {
    return calibration.normalize(receiver.log({d[0], d[1], d[2]}));
  }
};
std::shared_ptr<const Prepared> prepare(const Profile &f,
                                        const Profile *nominal) {
  const Profile &n = nominal ? *nominal : f;
  uint64_t key = 1469598103934665603ull;
  fold(key, f.channel_density);
  fold(key, f.base_density);
  fold(key, n.channel_density);
  fold(key, n.base_density);
  fold(key, n.log_exposure);
  fold(key, n.density_curves);
  static PreparedCache<uint64_t, Prepared> cache(16);
  return cache.get(key, [&] { return std::make_shared<Prepared>(f, n, key); });
}
using Plane = std::vector<float>;
struct CachedPlane {
  uint64_t key = 0;
  spk::memory::MemoryReservation reservation;
  Plane pixels;
};
} // namespace
struct Cache::Impl {
  std::mutex mutex;
  std::list<std::shared_ptr<const CachedPlane>> normalized;
  std::list<std::pair<uint64_t, double>> anchors;
};
Cache::Cache() : impl(std::make_unique<Impl>()) {}
Cache::~Cache() = default;
void clear_cache(Cache &cache) {
  std::lock_guard<std::mutex> lock(cache.impl->mutex);
  cache.impl->normalized.clear();cache.impl->anchors.clear();
}
bool lookup_frame_anchor(Cache &cache, uint64_t key, double &anchor) {
  std::lock_guard<std::mutex> lock(cache.impl->mutex);
  auto &entries = cache.impl->anchors;
  for (auto at = entries.begin(); at != entries.end(); ++at)
    if (at->first == key) {
      anchor = at->second;
      entries.splice(entries.begin(), entries, at);
      return true;
    }
  return false;
}
void store_frame_anchor(Cache &cache, uint64_t key, double anchor) {
  if (!std::isfinite(anchor))
    return;
  std::lock_guard<std::mutex> lock(cache.impl->mutex);
  auto &entries = cache.impl->anchors;
  entries.remove_if([&](auto &e) { return e.first == key; });
  entries.emplace_front(key, anchor);
  while (entries.size() > 4)
    entries.pop_back();
}
namespace {
std::shared_ptr<const CachedPlane> cached_plane(Cache *cache, uint64_t key) {
  if (!cache)
    return {};
  std::lock_guard<std::mutex> lock(cache->impl->mutex);
  auto &entries = cache->impl->normalized;
  for (auto at = entries.begin(); at != entries.end(); ++at)
    if ((*at)->key == key) {
      auto value = *at;
      entries.splice(entries.begin(), entries, at);
      return value;
    }
  return {};
}
void remember_plane(Cache *cache, uint64_t key, const float *values,
                    size_t count) {
  if (!cache)
    return;
  const size_t bytes = count * sizeof(float);
  const size_t limit = size_t(std::min<uint64_t>(
      64ull << 20, spk::memory::process_memory_budget().limit_bytes() / 16));
  if (bytes > limit)
    return;
  std::lock_guard<std::mutex> lock(cache->impl->mutex);
  auto &entries = cache->impl->normalized;
  for (const auto &e : entries)
    if (e->key == key)
      return;
  size_t total = bytes;
  for (auto &e : entries)
    total += e->pixels.size() * sizeof(float);
  while (!entries.empty() && (total > limit || entries.size() >= 2)) {
    total -= entries.back()->pixels.size() * sizeof(float);
    entries.pop_back();
  }
  auto reservation = spk::memory::process_memory_budget().try_reserve(
      bytes, spk::memory::MemoryDomain::Cache,
      spk::memory::MemoryStage::Scanning);
  if (!reservation)
    return;
  try {
    auto e = std::make_shared<CachedPlane>();
    e->key = key;
    e->reservation = std::move(reservation);
    e->pixels.assign(values, values + count);
    entries.emplace_front(std::move(e));
  } catch (const std::bad_alloc &) {
  } // An optional cache must never fail a render.
}
std::array<double, 9> output_matrix(spk_color_space color_space) {
  const auto &viewing = require_viewing_illuminant("D50");
  const double *a = viewing.xyz_to_rgb[SPK_CS_ADOBE_RGB];
  const double det = a[0] * (a[4] * a[8] - a[5] * a[7]) -
                     a[1] * (a[3] * a[8] - a[5] * a[6]) +
                     a[2] * (a[3] * a[7] - a[4] * a[6]);
  const double inverse[] = {
      (a[4] * a[8] - a[5] * a[7]) / det, (a[2] * a[7] - a[1] * a[8]) / det,
      (a[1] * a[5] - a[2] * a[4]) / det, (a[5] * a[6] - a[3] * a[8]) / det,
      (a[0] * a[8] - a[2] * a[6]) / det, (a[2] * a[3] - a[0] * a[5]) / det,
      (a[3] * a[7] - a[4] * a[6]) / det, (a[1] * a[6] - a[0] * a[7]) / det,
      (a[0] * a[4] - a[1] * a[3]) / det};
  std::array<double, 9> matrix{};
  // Preserve exact same-space identity, avoiding negative round-off at black.
  if (color_space == SPK_CS_ADOBE_RGB) {
    matrix = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    return matrix;
  }
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c)
      for (int k = 0; k < 3; ++k)
        matrix[r * 3 + c] +=
            viewing.xyz_to_rgb[color_space][r * 3 + k] * inverse[k * 3 + c];
  return matrix;
}
RGB linear_pixel(const Model &m, RGB normalized, double anchor,
                 const Options &options, const std::array<double, 9> &matrix,
                 double span, bool monochrome) {
  float u[3];
  for (int c = 0; c < 3; ++c)
    u[c] = float(normalized[c] + .2 * options.keys[c] / span -
                 options.exposure * std::log10(2.) / m.slope);
  RGB rgb = render_normalized(m, u, anchor, options.contrast);
  if (monochrome) {
    double gray = .2974 * rgb[0] + .6273 * rgb[1] + .0753 * rgb[2];
    rgb = {gray, gray, gray};
  }
  if (options.black != 0 || options.white != 1)
    for (double &v : rgb)
      v = (v - options.black) / (options.white - options.black);
  RGB out{};
  for (int c = 0; c < 3; ++c)
    for (int k = 0; k < 3; ++k)
      out[c] += matrix[c * 3 + k] * rgb[k];
  return out;
}
const std::vector<float> &all_luts() {
  static const std::vector<float> value = [] {
    std::vector<float> tables;
    tables.reserve(323433);
    for (const auto *model : {&model_frontier, &model_nikon_scan, &model_pakon})
      tables.insert(tables.end(), model->table, model->table + 107811);
    return tables;
  }();
  return value;
}
std::mutex validation_mutex;
std::map<uint64_t, bool> validated;
RGB reference_pixel(const Prepared &prepared, const Model &m,
                    const float *density, double anchor, const Options &options,
                    const std::array<double, 9> &matrix, bool bw,
                    bool finalize) {
  auto rgb = linear_pixel(m, prepared.normalize(density), anchor, options,
                          matrix, prepared.calibration.span, bw);
  for (double &v : rgb) {
    v = float(v);
    if (finalize) {
      v = std::clamp(v, 0., 1.);
      if (options.encoded && options.color_space != SPK_CS_LINEAR_SRGB)
        v = output_cctf_encode(options.color_space, v);
      v = float(std::clamp(v, 0., 1.));
    }
  }
  return rgb;
}
bool try_gpu(const Prepared &prepared, const Model &m, const std::string &mode,
             const float *density, int count, float *result, double anchor,
             const Options &options, const std::array<double, 9> &matrix,
             bool bw, bool finalize, uint64_t key,
             const std::shared_ptr<const CachedPlane> &normalized) try {
  auto refuse = [](const char *reason) {
    stage_timing_note_operator(STG_NEGPY_TONE, false, reason);
    return false;
  };
  const char *override = std::getenv("SPK_NEGPY_GPU");
  if (override && override[0] == '0')
    return refuse("disabled");
  if (!options.allow_gpu)
    return refuse("not-requested");
  if (count < 4096)
    return refuse("small-frame");
  if (!gpu::available())
    return refuse("vulkan-unavailable");
  gpu::NegpyRequest request;
  request.count = uint32_t(count);
  request.source = density;
  request.output = result;
  request.receiver = prepared.gpu.data();
  request.receiver_count = prepared.gpu.size();
  const auto &tables = all_luts();
  request.luts = tables.data();
  request.lut_count = tables.size();
  request.frame_key = key;
  request.cacheable = options.cache != nullptr;
  if (normalized) {
    request.source = normalized->pixels.data();
    request.source_normalized = true;
  }
  auto &p = request.push;
  const double grade = std::clamp(115. / options.contrast, 50., 180.);
  const double k = options.contrast == 1
                       ? m.slope
                       : std::clamp(m.slope * 115. / grade, 2., 10.);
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
  p.blackpoint = float(options.black);
  p.inv_range = float(1. / (options.white - options.black));
  p.flags = uint32_t(bw) | (uint32_t(options.encoded) << 1) |
            (uint32_t(finalize) << 2) | (uint32_t(options.color_space) << 8);
  p.lut = mode == "negpy-frontier" ? 0 : mode == "negpy-nikon-ls5000" ? 1 : 2;
  for (int c = 0; c < 3; ++c) {
    p.shift[c] = float(.2 * options.keys[c] / prepared.calibration.span -
                       options.exposure * std::log10(2.) / m.slope);
    for (int j = 0; j < 3; ++j)
      p.matrix[c * 4 + j] = float(matrix[c * 3 + j]);
  }
  // Table bytes/profile and conversion domain identify device qualification.
  // Dynamic controls are verified against actual frame samples on every call.
  uint64_t validation_key = fingerprint(&p.lut, sizeof(p.lut), prepared.key);
  validation_key = fingerprint(&p.flags, sizeof(p.flags), validation_key);
  const double tolerance = finalize && options.encoded ? 3e-4 : 2e-4;
  {
    std::lock_guard<std::mutex> lock(validation_mutex);
    auto at = validated.find(validation_key);
    if (at != validated.end()) {
      if (!at->second)
        return refuse("self-check-failed");
    } else {
      ScopedStageTimingSuppression suppression;
      const float levels[] = {-.25f, 0.f, .4f, 1.f, 2.5f, 4.f, 6.f};
      std::vector<float> input, actual;
      for (float r : levels)
        for (float g : levels)
          for (float b : levels) {
            input.push_back(r);
            input.push_back(g);
            input.push_back(b);
          }
      actual.resize(input.size());
      auto probe = request;
      probe.source = input.data();
      probe.output = actual.data();
      probe.count = uint32_t(input.size() / 3);
      probe.cacheable = false;
      probe.source_normalized = false;
      probe.frame_key = 0;
      Options canonical = options;
      canonical.exposure = 0;
      canonical.keys = {0, 0, 0};
      canonical.contrast = 1;
      canonical.black = 0;
      canonical.white = 1;
      probe.push.slope = float(m.slope);
      probe.push.pivot = float(.46 - m.v_star / m.slope);
      std::fill(std::begin(probe.push.shift), std::end(probe.push.shift), 0.f);
      probe.push.blackpoint = 0;
      probe.push.inv_range = 1;
      gpu::NegpyDiagnostics diagnostics;
      if (!gpu::render_negpy(probe, &diagnostics))
        return refuse(diagnostics.reason);
      bool ok = true;
      for (size_t i = 0; i < input.size() / 3 && ok; ++i) {
        auto expected = reference_pixel(prepared, m, input.data() + i * 3, .46,
                                        canonical, matrix, bw, finalize);
        for (int c = 0; c < 3; ++c)
          if (!std::isfinite(actual[i * 3 + c]) ||
              std::abs(actual[i * 3 + c] - expected[c]) > tolerance) {
            ok = false;
            break;
          }
      }
      if (validated.size() >= 128)
        validated.clear();
      validated[validation_key] = ok;
      if (!ok)
        return refuse("self-check-failed");
    }
  }
  gpu::NegpyDiagnostics diagnostics;
  if (!gpu::render_negpy(request, &diagnostics))
    return refuse(diagnostics.reason);
  // A numeric refusal discards the full GPU pass. CPU overwrites every pixel.
  const int step = std::max(1, count / 64);
  for (int i = 0; i < count; i += step) {
    auto expected = reference_pixel(prepared, m, density + i * 3, anchor,
                                    options, matrix, bw, finalize);
    for (int c = 0; c < 3; ++c)
      if (!std::isfinite(result[i * 3 + c]) ||
          std::abs(result[i * 3 + c] - expected[c]) > tolerance) {
        // This may be a control-specific precision boundary, not a bad
        // device. A later normal setting can still use the qualified GPU.
        return refuse("frame-self-check-failed");
      }
  }
  stage_timing_note_cache(STG_NEGPY_SPECTRAL,
                          diagnostics.normalized_cache_hit || bool(normalized));
  stage_timing_note_operator(STG_NEGPY_TONE, true, "", diagnostics.upload_ms,
                             diagnostics.compute_ms, diagnostics.readback_ms,
                             diagnostics.lut_cache_hit);
  stage_timing_note_operator(STG_SCAN, true, "", diagnostics.upload_ms,
                             diagnostics.compute_ms, diagnostics.readback_ms,
                             diagnostics.lut_cache_hit);
  return true;
} catch (...) {
  stage_timing_note_operator(STG_NEGPY_TONE, false, "gpu-exception");
  return false;
}

} // namespace
void normalize_density(const Profile &f, const Profile *nominal,
                       const float *density, int count, float *result) {
  const auto prepared = prepare(f, nominal);
  parallel_for(0, count, [&](int begin, int end) {
    for (int i = begin; i < end; ++i) {
      const auto value = prepared->normalize(density + i * 3);
      for (int c = 0; c < 3; ++c)
        result[i * 3 + c] = float(value[c]);
    }
  });
}
double scan(const Profile &f, const Profile *nominal, const std::string &mode,
            const float *density, int w, int h, float *result,
            const Options &options) {
  std::shared_ptr<const Prepared> prepared;
  {
    ScopedStage timer(STG_NEGPY_PREPARE);
    prepared = prepare(f, nominal);
  }
  Model m = model(mode);
  if (f.monochrome) {
    m = model_pakon;
    m.table = nullptr;
    m.black = std::pow(10., -m.d_max);
  }
  const int count = w * h;
  const auto matrix = output_matrix(options.color_space);
  uint64_t key = 0;
  if (options.cache) {
    key =
        fingerprint(density, size_t(count) * 3 * sizeof(float), prepared->key);
    key = fingerprint(&w, sizeof(w), key);
    key = fingerprint(&h, sizeof(h), key);
  }
  auto normalized = cached_plane(options.cache, key);
  const bool has_spatial = options.blur > 0 ||
                           (options.usm_sigma > 0 && options.usm_amount > 0) ||
                           (options.gamut != OutputGamutCompress::kLegacyClip &&
                            options.gamut != OutputGamutCompress::kOff);
  bool finalized_on_gpu = false;
  double anchor =
      options.automatic
          ? (std::isfinite(options.anchor) ? options.anchor : frame_anchor)
          : .46;
  bool used_gpu = false;
  if (!options.meter_only && std::isfinite(anchor)) {
    ScopedStage timer(STG_NEGPY_TONE);
    used_gpu =
        try_gpu(*prepared, m, mode, density, count, result, anchor, options,
                matrix, f.monochrome, !has_spatial, key, normalized);
    finalized_on_gpu = used_gpu && !has_spatial;
  }
  if (!used_gpu) {
    {
      ScopedStage timer(STG_NEGPY_SPECTRAL);
      stage_timing_note_cache(STG_NEGPY_SPECTRAL, bool(normalized));
      if (normalized)
        std::copy(normalized->pixels.begin(), normalized->pixels.end(), result);
      else {
        parallel_for(0, count, [&](int begin, int end) {
          for (int i = begin; i < end; ++i) {
            auto u = prepared->normalize(density + i * 3);
            for (int c = 0; c < 3; ++c)
              result[i * 3 + c] = float(u[c]);
          }
        });
        remember_plane(options.cache, key, result, size_t(count) * 3);
      }
    }
    {
      ScopedStage timer(STG_NEGPY_METER);
      // NegPy clips only the analysis grid at sensor white. The IMAGE
      // remains log_density_open and retains above-white headroom.
      const RGB meter_ceiling = prepared->calibration.normalize({0, 0, 0});
      if (options.automatic)
        anchor = std::isfinite(options.anchor) ? options.anchor
                 : std::isfinite(frame_anchor)
                     ? frame_anchor
                     : meter_anchor_impl(result, w, h, &meter_ceiling);
    }
    if (options.meter_only)
      return anchor;
    {
      ScopedStage timer(STG_NEGPY_TONE);
      parallel_for(0, count, [&](int begin, int end) {
        for (int i = begin; i < end; ++i) {
          auto out = linear_pixel(
              m, {result[i * 3], result[i * 3 + 1], result[i * 3 + 2]}, anchor,
              options, matrix, prepared->calibration.span, f.monochrome);
          for (int c = 0; c < 3; ++c)
            result[i * 3 + c] = float(out[c]);
        }
      });
    }
  }
  {
    ScopedStage timer(STG_SCAN_SPATIAL);
    if (options.gamut != OutputGamutCompress::kLegacyClip &&
        options.gamut != OutputGamutCompress::kOff) {
      PreparedOutputGamut mapper(options.gamut, int(options.color_space),
                                 options.knee, options.limit, options.power);
      for (int i = 0; i < count; i += 4096) {
        int n = std::min(4096, count - i);
        std::vector<double> tile(size_t(n) * 3);
        for (size_t k = 0; k < tile.size(); ++k)
          tile[k] = result[i * 3 + k];
        mapper.apply(tile.data(), n);
        for (size_t k = 0; k < tile.size(); ++k)
          result[i * 3 + k] = float(tile[k]);
      }
    }
    if (options.blur > 0)
      gaussian_blur(result, w, h, 3, options.blur);
    if (options.usm_sigma > 0 && options.usm_amount > 0) {
      std::vector<float> blurred(result, result + size_t(count) * 3);
      gaussian_blur(blurred.data(), w, h, 3, options.usm_sigma);
      for (size_t i = 0; i < size_t(count) * 3; ++i)
        result[i] += float(options.usm_amount * (result[i] - blurred[i]));
    }
  }
  if (!finalized_on_gpu) {
    ScopedStage timer(STG_NEGPY_ENCODE);
    parallel_for(0, count, [&](int begin, int end) {
      for (int i = begin * 3; i < end * 3; ++i) {
        double v = std::clamp(double(result[i]), 0., 1.);
        if (options.encoded && options.color_space != SPK_CS_LINEAR_SRGB)
          v = output_cctf_encode(options.color_space, v);
        result[i] = float(std::clamp(v, 0., 1.));
      }
    });
  }
  return anchor;
}
} // namespace spk::negpy
