#include <nori/transient.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <stdexcept>

NORI_NAMESPACE_BEGIN

Transient::Transient(int w, int h, int n, double start, double end,
                     std::size_t spp, double sigma)
    : width(w), height(h), num_frames(n), t_start(start), t_end(end),
      samples_per_pixel(spp), sigma(sigma),
      inverse_samples_per_pixel(0.0), inverse_gaussian_scale(0.0) {
    if (w <= 0 || h <= 0 || n <= 0)
        throw std::invalid_argument(
            "Transient dimensions and frame count must be positive");
    if (!std::isfinite(start) || !std::isfinite(end) || end <= start)
        throw std::invalid_argument("Transient end time must be greater than start time");
    const double duration = (end - start) / static_cast<double>(n);
    if (!std::isfinite(duration) || duration <= 0.0)
        throw std::invalid_argument("Transient frame duration must be finite and positive");
    if (spp == 0)
        throw std::invalid_argument("Transient samples per pixel must be positive");
    if (!std::isfinite(sigma) || sigma <= 0.0)
        throw std::invalid_argument("Transient sigma must be finite and positive");

    inverse_samples_per_pixel = 1.0 / static_cast<double>(spp);
    inverse_gaussian_scale = (1.0 / sigma) / std::sqrt(2.0);
    frame_duration = duration;

    frames.reserve(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) {
        frames.emplace_back(Vector2i(w, h));
        frames.back().setConstant(Color3f(0.f));
    }
}

void Transient::addSample(int x, int y, double time, const Color3f &color) {
    if (x < 0 || x >= width || y < 0 || y >= height)
        throw std::out_of_range("Transient pixel coordinates are out of range");
    if (!std::isfinite(time))
        throw std::invalid_argument("Transient sample time must be finite");

    const long double radius = 4.0L * sigma;
    const long double first_frame = std::floor(
        (static_cast<long double>(time) - radius - t_start) / frame_duration);
    const long double last_frame = std::floor(
        (static_cast<long double>(time) + radius - t_start) / frame_duration);
    if (last_frame < 0.0L || first_frame >= num_frames)
        return;

    const int frame_min = static_cast<int>(std::max(0.0L, first_frame));
    const int frame_max = static_cast<int>(
        std::min(static_cast<long double>(num_frames - 1), last_frame));

    for (int frame_idx = frame_min; frame_idx <= frame_max; ++frame_idx) {
        const double frame_start = t_start + frame_idx * frame_duration;
        const double frame_end = frame_start + frame_duration;
        const double weight = 0.5 * (
            std::erf((frame_end - time) * inverse_gaussian_scale) -
            std::erf((frame_start - time) * inverse_gaussian_scale));

        const float normalized_weight =
            static_cast<float>(weight * inverse_samples_per_pixel);
        frames[frame_idx](y, x) += color * normalized_weight;
    }
}

NORI_NAMESPACE_END