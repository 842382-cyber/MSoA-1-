#pragma once

#include <nori/bitmap.h>

#include <cstddef>
#include <vector>

NORI_NAMESPACE_BEGIN

class Transient {
public:
    const int width, height;
    const int num_frames;
    const double t_start, t_end;
    const std::size_t samples_per_pixel;
    const double sigma;
    std::vector<Bitmap> frames;

    Transient(int w, int h, int n, double start, double end,
              std::size_t spp, double sigma);

    void addSample(int x, int y, double time, const Color3f &color);

private:
    double inverse_samples_per_pixel;
    double inverse_gaussian_scale;
    double frame_duration;
};

NORI_NAMESPACE_END
