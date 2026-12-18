// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <juce_graphics/juce_graphics.h>
#include <array>
#include <vector>

namespace sq80_ui {

// 4-pass additive Kawase bloom backed strictly by juce::SoftwareImageType (Direct2D-safe on Windows).
class BloomPass final {
public:
    static constexpr std::array<int, 4> kKawaseOffset = {1, 2, 5, 12};
    static constexpr int kMaxWidthPx = 960;

    juce::Image& prepareEmissive(int targetW, int targetH);
    void compositeAdditive(juce::Image& dstFrame, float gain = 0.82f);

    float scaleX() const noexcept { return sx_; }
    float scaleY() const noexcept { return sy_; }

private:
    static void kawaseStep(const std::vector<float>& src, std::vector<float>& dst, int w, int h, int offset);

    int bw_ = 0;
    int bh_ = 0;
    float sx_ = 1.0f;
    float sy_ = 1.0f;
    juce::Image emissive_;
    std::vector<float> bufA_;
    std::vector<float> bufB_;
};

} // namespace sq80_ui
