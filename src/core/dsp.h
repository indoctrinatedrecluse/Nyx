#pragma once

#include "player.h"

#include <array>

namespace nyx {

inline constexpr float kPi = 3.14159265358979323846f;
inline constexpr int kOutputRate = 48000;
inline constexpr int kFftSize = 1024;

inline constexpr std::array<float, kEqBandCount> kBandFrequencies = {
    31.0f, 62.0f, 125.0f, 250.0f, 500.0f, 1000.0f, 2000.0f, 4000.0f, 8000.0f, 16000.0f};

struct EqPreset {
    const char* name;
    std::array<float, kEqBandCount> gains;
};

inline constexpr std::array<EqPreset, 10> kEqPresets = {{
    {"Flat", {0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
    {"Rock", {5, 4, 3, 1, -1, -2, -1, 1, 3, 4}},
    {"Pop", {-1, 1, 3, 4, 3, 1, -1, -1, 1, 2}},
    {"Jazz", {3, 2, 1, 2, -1, -1, 0, 1, 2, 3}},
    {"Classical", {4, 3, 2, 0, 0, 0, -1, -1, 1, 2}},
    {"Electronic", {5, 4, 1, 0, -2, 1, 0, 2, 4, 5}},
    {"Bass Boost", {7, 6, 5, 3, 1, 0, 0, 0, 0, 0}},
    {"Treble Boost", {0, 0, 0, 0, 0, 1, 2, 4, 6, 7}},
    {"Vocal", {-2, -1, 0, 2, 4, 4, 3, 1, 0, -1}},
    {"Loudness", {6, 4, 1, 0, -1, 0, 1, 3, 5, 6}},
}};
inline constexpr int kEqPresetCount = static_cast<int>(kEqPresets.size());

// Transposed direct-form-II biquad coefficients (a0 normalised to 1).
struct BiquadCoeffs {
    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
};

struct BiquadState {
    float z1 = 0.0f, z2 = 0.0f;
};

bool bandsMatch(const std::array<float, kEqBandCount>& a, const std::array<float, kEqBandCount>& b);

// In-place iterative radix-2 FFT.
void fftRadix2(std::array<float, kFftSize>& re, std::array<float, kFftSize>& im);

}  // namespace nyx
