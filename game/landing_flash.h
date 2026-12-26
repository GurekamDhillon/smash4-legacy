// SPDX-License-Identifier: GPL-3.0-or-later
// Local software presentation only. Inputs are the original visible pixels
// and a matching resolved model-coverage plane. See RUNTIME.md.
#pragma once
#include "runtime_adapter.h"
#include "../runtime/gfx/scanout.h"
#include <span>

namespace gameplay {
struct FighterPixel {
    uint8_t owner = 255;    // 0 or 1 for a visible fighter model, 255 elsewhere
    uint8_t coverage = 0;  // 0..255, after occlusion
};

class LandingFlash {
    using Image = gfx::Scanout::Image;
    Image tinted;

    static uint32_t shade(uint32_t pixel, const LCancelFlash& tint, uint8_t coverage) {
        const float amount = tint.amount * (float(coverage) / 255.f);
        auto channel = [&](unsigned shift, float color) {
            const float base = float((pixel >> shift) & 255) / 255.f;
            const float lit = base * color + color * .35f;
            const float mixed = base + amount * (lit - base);
            return uint32_t(std::clamp(mixed,0.f,1.f) * 255.f + .5f) << shift;
        };
        return channel(24,tint.r) | channel(16,tint.g) | channel(8,tint.b) | (pixel & 255);
    }
public:
    // Feed an original image, never a previous result. A stale prediction or
    // unconfirmed picture yields nullptr. Missing coverage means no tint.
    // Use the returned image before the next call or before releasing source.
    const Image* present(const RuntimeAdapter& match, RuntimeAdapter::Picture picture,
                         uint64_t confirmed, const Image& source, std::span<const FighterPixel> mask) {
        RuntimeAdapter::Tints tints;
        if (picture.frame > confirmed || !match.tints(picture,tints) || &source == &tinted ||
            !source.width || !source.height || source.width > 1920 || source.height > 1080 ||
            uint64_t(source.width) * source.height != source.rgba.size()) return nullptr;
        if (mask.empty() || (!tints[0].amount && !tints[1].amount)) return &source;
        if (mask.size() != source.rgba.size()) return nullptr;
        bool changed = false;
        for (size_t i = 0; i < mask.size(); ++i) {
            const auto m = mask[i];
            if (m.owner >= tints.size() || !m.coverage || !tints[m.owner].amount || !(source.rgba[i] & 255))
                continue;
            if (!changed) {
                tinted = source;
                changed = true;
            }
            tinted.rgba[i] = shade(source.rgba[i],tints[m.owner],m.coverage);
        }
        return changed ? &tinted : &source;
    }
};
} // namespace gameplay
