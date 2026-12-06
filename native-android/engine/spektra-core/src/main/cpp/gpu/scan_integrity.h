// GPL-3.0-only. Validate real spectral scan slices before publishing GPU pixels.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace spk::gpu::scan_integrity {
// Cover both ends of every small block, including short final slices. A start-up
// lattice alone cannot detect stale buffers, incomplete dispatch or shifted rows
// in the much larger export. This checks samples, not every spectral integral.
template<class Visit> inline void samples(uint32_t count, Visit visit) {
    constexpr uint32_t block = 4096;
    for (uint32_t start = 0; start < count; start += block) {
        const uint32_t end = std::min(count, start + block) - 1;
        visit(start);
        if (end != start) visit(end);
        if (end > start + 1) visit(start + (end - start) / 2);
    }
}
inline void poison(float* output, uint32_t count) {
    samples(count, [&](uint32_t pixel) {
        for (int c = 0; c < 3; ++c)
            output[size_t(pixel) * 3 + c] = std::numeric_limits<float>::quiet_NaN();
    });
}
inline void reference(const float* density, const float* dye, const float* icmf,
                      const float* matrix, bool encoded, double out[3]) {
    double xyz[3] = {};
    double d[3];
    for (int c = 0; c < 3; ++c)
        d[c] = std::isfinite(density[c]) ? double(density[c]) : 1e4;
    for (int b = 0; b < 81; ++b) {
        const double trans = std::pow(10., -(d[0] * dye[b*3] +
            d[1] * dye[b*3+1] + d[2] * dye[b*3+2]));
        for (int c = 0; c < 3; ++c) xyz[c] += trans * icmf[b*3+c];
    }
    for (int c = 0; c < 3; ++c) {
        double v = matrix[c*3] * xyz[0] + matrix[c*3+1] * xyz[1] + matrix[c*3+2] * xyz[2];
        if (encoded) {
            v = v <= .0031308 ? 12.92 * v : 1.055 * std::pow(v, 1./2.4) - .055;
            v = std::clamp(v, 0., 1.);
        }
        out[c] = v;
    }
}
inline bool matches(const float* density, const float* output, uint32_t count,
                    const float* dye, const float* icmf, const float* matrix, bool encoded) {
    if (!density || !output || !count || !dye || !icmf || !matrix) return false;
    bool ok = true;
    samples(count, [&](uint32_t pixel) {
        if (!ok) return;
        double expected[3];
        reference(density + size_t(pixel)*3, dye, icmf, matrix, encoded, expected);
        for (int c = 0; c < 3; ++c) {
            const double actual = output[size_t(pixel)*3+c];
            // Same numerical class as the existing start-up check. Linear
            // highlights retain relative headroom; nothing is clipped to pass.
            const double tolerance = 1e-4 * std::max(1., std::abs(expected[c]));
            if (!std::isfinite(actual) || !std::isfinite(expected[c]) ||
                std::abs(actual - expected[c]) > tolerance) ok = false;
        }
    });
    return ok;
}
} // namespace spk::gpu::scan_integrity
