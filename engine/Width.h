// SPDX-License-Identifier: MIT
// Width.h - gives a sound stored in mono its width back, for the small (LE) libraries: an instrument asks for it with x_width and
// x_dimension in its <control>. Dimension is a two-voice chorus moved in opposite directions on the two sides (7.5 +-2.5 ms at
// 0.25 Hz), blended by x_dimension; the widener then adds an all-passed copy of the middle, above 200 Hz, to the left and takes it
// from the right (x_width), so the mono sum is that of the sound before it. The amounts were chosen by ear (2026-12-30).
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace ts
{
class Width
{
public:
    void set (float width, float dimension) { width_ = width, dimension_ = std::clamp (dimension, 0.0f, 1.0f); }
    bool on() const { return width_ > 0 || dimension_ > 0; }

    /** Allocates. */
    void prepare (double rate)
    {
        rate_ = rate;
        size_t size = 1;
        while (size < size_t (0.02 * rate))
            size <<= 1;
        for (auto& l : line_)
            l.assign (on() ? size : 0, 0.0f);
        const double ms[] { 4.7, 7.9, 12.3 };
        for (int k = 0; k < 3; ++k)
            through_[size_t (k)].assign (on() ? size_t (ms[k] * 0.001 * rate) : 0, 0.0f);
        // second-order (Butterworth) high pass at 200 Hz for what the widener copies
        const double t = std::tan (kPi * 200 / rate), n = 1 / (1 + std::sqrt (2.0) * t + t * t);
        hp_ = { n, -2 * n, n, 2 * (t * t - 1) * n, (1 - std::sqrt (2.0) * t + t * t) * n };
        clear();
    }
    void clear()
    {
        for (auto& l : line_)
            std::fill (l.begin(), l.end(), 0.0f);
        for (auto& l : through_)
            std::fill (l.begin(), l.end(), 0.0f);
        pos_ = {};
        at_ = 0, phase_ = 0, z1_ = z2_ = 0;
        high_ = {}, low1_ = {}, low2_ = {};
    }

    void process (float* l, float* r, int n)
    {
        if (!on() || line_[0].empty())
            return;
        const double cut = std::tan (kPi * std::min (9000.0, 0.45 * rate_) / rate_), hpA = std::exp (-2 * kPi * 80 / rate_);
        const size_t mask = line_[0].size() - 1;
        const double gains[] { 0.6, 0.55, 0.5 };
        for (int i = 0; i < n; ++i)
        {
            double x[2] { l[i], r[i] };
            if (dimension_ > 0)
            {
                phase_ += 0.25 / rate_;
                phase_ -= std::floor (phase_);
                const double tri = 1 - 2 * std::abs (2 * phase_ - 1);
                for (int c = 0; c < 2; ++c)
                {
                    auto& line = line_[size_t (c)];
                    double& h = high_[size_t (c)];
                    h = hpA * h + (1 - hpA) * x[c];
                    line[at_ & mask] = float (x[c] - h);
                    const double d = (5 + 5 * (0.5 + 0.5 * (c == 0 ? tri : -tri))) * 0.001 * rate_;
                    const double q = double (at_ + line.size()) - d;
                    const size_t j = size_t (q);
                    const double f = q - double (j), w = line[j & mask] * (1 - f) + line[(j + 1) & mask] * f;
                    double &s1 = low1_[size_t (c)], &s2 = low2_[size_t (c)];
                    const double hh = (w - (1.4142 + cut) * s1 - s2) / (1 + cut * (cut + 1.4142)), b = cut * hh + s1, lp = cut * b + s2;
                    s1 = cut * hh + b;
                    s2 = cut * b + lp;
                    x[c] += dimension_ * ((lp + 2 * x[c]) / 3 * 1.19 - x[c]);
                }
                ++at_;
            }
            const double mid = (x[0] + x[1]) / 2;
            double side = (x[0] - x[1]) / 2;
            if (width_ > 0)
            {
                double y = hp_[0] * mid + z1_;
                z1_ = hp_[1] * mid - hp_[3] * y + z2_;
                z2_ = hp_[2] * mid - hp_[4] * y;
                for (int k = 0; k < 3; ++k) // Schroeder all-passes: the same spectrum, its phases spread
                {
                    auto& line = through_[size_t (k)];
                    auto& p = pos_[size_t (k)];
                    const double old = line[p], v = y + gains[k] * old;
                    line[p] = float (v);
                    y = old - gains[k] * v;
                    p = p + 1 < line.size() ? p + 1 : 0;
                }
                side += width_ * y;
            }
            l[i] = float (mid + side);
            r[i] = float (mid - side);
        }
    }

private:
    static constexpr double kPi = 3.14159265358979323846;
    float width_ = 0, dimension_ = 0;
    double rate_ = 48000, phase_ = 0, z1_ = 0, z2_ = 0;
    std::array<double, 5> hp_ {};
    std::array<double, 2> high_ {}, low1_ {}, low2_ {};
    std::array<std::vector<float>, 2> line_;
    std::array<std::vector<float>, 3> through_;
    std::array<size_t, 3> pos_ {};
    size_t at_ = 0;
};
} // namespace ts
