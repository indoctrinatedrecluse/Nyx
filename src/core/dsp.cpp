#include "dsp.h"

#include <cmath>
#include <utility>

namespace nyx {

bool bandsMatch(const std::array<float, kEqBandCount>& a, const std::array<float, kEqBandCount>& b)
{
    for (int i = 0; i < kEqBandCount; ++i)
        if (std::fabs(a[i] - b[i]) > 0.05f) return false;
    return true;
}

void fftRadix2(std::array<float, kFftSize>& re, std::array<float, kFftSize>& im)
{
    constexpr int n = kFftSize;
    for (int i = 1, j = 0; i < n; ++i) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            std::swap(re[i], re[j]);
            std::swap(im[i], im[j]);
        }
    }
    for (int len = 2; len <= n; len <<= 1) {
        const float angle = -2.0f * kPi / static_cast<float>(len);
        const float wRe = std::cos(angle);
        const float wIm = std::sin(angle);
        const int half = len >> 1;
        for (int i = 0; i < n; i += len) {
            float curRe = 1.0f;
            float curIm = 0.0f;
            for (int j = 0; j < half; ++j) {
                const int a = i + j;
                const int b = a + half;
                const float tRe = re[b] * curRe - im[b] * curIm;
                const float tIm = re[b] * curIm + im[b] * curRe;
                re[b] = re[a] - tRe;
                im[b] = im[a] - tIm;
                re[a] += tRe;
                im[a] += tIm;
                const float nextRe = curRe * wRe - curIm * wIm;
                curIm = curRe * wIm + curIm * wRe;
                curRe = nextRe;
            }
        }
    }
}

}  // namespace nyx
