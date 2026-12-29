#include "Oversampler.h"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>
#if defined(__SSE2__) || defined(_M_X64) || defined(_M_AMD64)
#include <emmintrin.h>
#endif

namespace openedm::core {

namespace {

constexpr double kKaiserBeta = 8.0;
// The centre tap reaches the odd phase as a plain delay of this many base-rate samples.
constexpr int kCentreDelay = Oversampler::kBranchTaps / 2 - 1;

double besselI0(double x) noexcept {
    double sum = 1.0;
    double term = 1.0;
    for (int k = 1; k < 32; ++k) {
        term *= (x / (2.0 * k)) * (x / (2.0 * k));
        sum += term;
    }
    return sum;
}

} // namespace

Oversampler::Oversampler() noexcept {
    // Branch tap i sits at offset 2i + 1 - kBranchTaps from the centre of a (2 * kBranchTaps - 1)-tap halfband.
    const double halfLength = kBranchTaps - 1.0;
    for (int i = 0; i < kBranchTaps; ++i) {
        const double offset = 2.0 * i + 1.0 - kBranchTaps;
        const double sinc = std::sin(std::numbers::pi * offset / 2.0) / (std::numbers::pi * offset);
        const double ratio = offset / halfLength;
        const double window = besselI0(kKaiserBeta * std::sqrt(1.0 - ratio * ratio)) / besselI0(kKaiserBeta);
        taps_[static_cast<size_t>(i)] = static_cast<float>(sinc * window);
    }
    // The odd-offset taps must sum to 0.5 so that, with the 0.5 centre tap, DC gain is exactly 1.
    const float sum = std::accumulate(taps_.begin(), taps_.end(), 0.0f);
    std::ranges::transform(taps_, taps_.begin(), [sum](float tap) { return tap * 0.5f / sum; });
}

void Oversampler::reset() noexcept {
    upHistory_ = {};
    downHistory_ = {};
    downCentre_ = {};
}

void Oversampler::History::push(float sample) noexcept {
    head = (head + kBranchTaps - 1) % kBranchTaps;
    samples[static_cast<size_t>(head)] = sample;
    samples[static_cast<size_t>(head + kBranchTaps)] = sample;
}

float Oversampler::History::at(int age) const noexcept {
    return samples[static_cast<size_t>(head + age)];
}

float Oversampler::convolve(const History& history) const noexcept {
#if defined(__SSE2__) || defined(_M_X64) || defined(_M_AMD64)
    static_assert(kBranchTaps == 48);
    const float* t = taps_.data();
    const float* h = history.samples.data() + history.head;
    __m128 acc0 = _mm_mul_ps(_mm_loadu_ps(t + 0), _mm_loadu_ps(h + 0));
    __m128 acc1 = _mm_mul_ps(_mm_loadu_ps(t + 4), _mm_loadu_ps(h + 4));
    __m128 acc2 = _mm_mul_ps(_mm_loadu_ps(t + 8), _mm_loadu_ps(h + 8));
    __m128 acc3 = _mm_mul_ps(_mm_loadu_ps(t + 12), _mm_loadu_ps(h + 12));
    acc0 = _mm_add_ps(acc0, _mm_mul_ps(_mm_loadu_ps(t + 16), _mm_loadu_ps(h + 16)));
    acc1 = _mm_add_ps(acc1, _mm_mul_ps(_mm_loadu_ps(t + 20), _mm_loadu_ps(h + 20)));
    acc2 = _mm_add_ps(acc2, _mm_mul_ps(_mm_loadu_ps(t + 24), _mm_loadu_ps(h + 24)));
    acc3 = _mm_add_ps(acc3, _mm_mul_ps(_mm_loadu_ps(t + 28), _mm_loadu_ps(h + 28)));
    acc0 = _mm_add_ps(acc0, _mm_mul_ps(_mm_loadu_ps(t + 32), _mm_loadu_ps(h + 32)));
    acc1 = _mm_add_ps(acc1, _mm_mul_ps(_mm_loadu_ps(t + 36), _mm_loadu_ps(h + 36)));
    acc2 = _mm_add_ps(acc2, _mm_mul_ps(_mm_loadu_ps(t + 40), _mm_loadu_ps(h + 40)));
    acc3 = _mm_add_ps(acc3, _mm_mul_ps(_mm_loadu_ps(t + 44), _mm_loadu_ps(h + 44)));
    const __m128 sum01 = _mm_add_ps(acc0, acc1);
    const __m128 sum23 = _mm_add_ps(acc2, acc3);
    const __m128 sum = _mm_add_ps(sum01, sum23);
    const __m128 shuf = _mm_shuffle_ps(sum, sum, _MM_SHUFFLE(2, 3, 0, 1));
    const __m128 sums = _mm_add_ps(sum, shuf);
    const __m128 hi = _mm_movehl_ps(shuf, sums);
    return _mm_cvtss_f32(_mm_add_ss(sums, hi));
#endif
#if !defined(__SSE2__) && !defined(_M_X64) && !defined(_M_AMD64)
    const auto newestFirst = history.samples.begin() + history.head;
    return std::inner_product(taps_.begin(), taps_.end(), newestFirst, 0.0f);
#endif
}

Oversampler::Frame Oversampler::upsample(int channel, float input) noexcept {
    History& history = upHistory_[static_cast<size_t>(channel)];
    history.push(input);
    // Zero stuffing halves the level, so both phases carry a gain of 2.
    return { 2.0f * convolve(history), history.at(kCentreDelay) };
}

float Oversampler::downsample(int channel, const Frame& input) noexcept {
    History& history = downHistory_[static_cast<size_t>(channel)];
    History& centre = downCentre_[static_cast<size_t>(channel)];
    history.push(input[0]);
    centre.push(input[1]);
    return convolve(history) + 0.5f * centre.at(kCentreDelay + 1);
}

} // namespace openedm::core
