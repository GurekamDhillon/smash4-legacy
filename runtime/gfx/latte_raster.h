// Single-sample, single-target CPU drawing. No inferred shader outputs.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "latte_shader.h"
#include <vector>

namespace gfx::latte {
class Raster {
public:
  const char* fault = nullptr;
  uint64_t fragments = 0;
  explicit Raster(const DrawPacket& packet)
      : packet_(packet), vertex_(packet, 0), pixel_(packet, 1) {}

  // Inspect at most one pre-depth, pre-blend pixel shader export. This
  // cannot yield a screen image or read an unresolved texture dependency.
  bool probe_fragment() {
    const auto& target = packet_.bindings.color[0];
    const unsigned pitch = ((target.size & 1023) + 1) * 8;
    const unsigned rows = (((target.size >> 10) & 0xFFFFF) + 1) * 64 / pitch;
    std::vector<uint32_t> none;
    probe_ = true;
    pixel_.allow_sampling = false;
    if (!submit(none, pitch, rows, {})) return false;
    return fragments || fail("no covered pixel in probe");
  }

  // The caller must discard the destination on failure. All writes are
  // private renderer state, never written back to the emulated CPU.
  bool submit(std::vector<uint32_t>& pixels, unsigned width, unsigned height, const Sampler::Targets& targets) {
    pixel_.render_targets = targets;
    const auto& b = packet_.bindings;
    const auto& draw = packet_.draw;
    if (draw.issue != DrawIssue::ShaderExecution) return fail(explain(draw.issue));
    if (width == 0 || height == 0 || width > 1920 || height > (probe_ ? 1088u : 1080u) ||
        (!probe_ && pixels.size() != size_t(width) * height))
      return fail("invalid target dimensions");
    if (b.mode > 1 || (!probe_ && ((b.depth_control & 7) || (b.alpha_test & 8) || b.alpha_to_mask)) || b.special ||
        (b.polygon & ~4u) || b.stream_out || (b.clip & (1u << 22))) return fail("unsupported raster state");
    if (!probe_ && ((b.color_control >> 16 & 255) != 0xCC || (b.color_control & 0x12) || (b.channel_masks & 15) != 15))
      return fail("unsupported logic op or write mask");
    if (!probe_ && (b.color_control >> 8 & 1) && b.blend[0] != 1) return fail("unsupported blend equation");
    if (draw.shape != 4 && draw.shape != 5 && draw.shape != 6 && draw.shape != 19)
      return fail("unsupported primitive type");
    if (draw.count < 3 || (draw.shape == 4 && draw.count % 3) || (draw.shape == 19 && draw.count % 4) ||
        uint64_t(draw.count) * draw.instances > (probe_ ? 256 : 65536)) return fail("invalid or oversized primitive batch");
    if (!link()) return false;
    width_ = width;
    left_ = std::min(width, b.scissor[0] & 32767);
    top_ = std::min(height, (b.scissor[0] >> 16) & 32767);
    right_ = std::min(width, b.scissor[1] & 32767);
    bottom_ = std::min(height, (b.scissor[1] >> 16) & 32767);
    if (!(b.scissor[0] >> 31)) return fail("missing scissor");
    for (unsigned i = 0; i < 4; ++i) {
      viewport_[i] = std::bit_cast<float>(b.viewport[i]);
      if (!std::isfinite(viewport_[i])) return fail("invalid viewport");
    }
    if (!viewport_[0] || !viewport_[2]) return fail("empty viewport");
    for (unsigned instance = 0; instance < draw.instances; ++instance) {
      Vertex v[4];
      unsigned used = 0;
      for (unsigned i = 0; i < draw.count; ++i) {
        unsigned id = draw.first + i;
        if (draw.indexed) {
          const unsigned stride = draw.index_format & 1 ? 4 : 2;
          const auto* p = ppc::span(draw.indices + i * stride, stride, false);
          if (!p) return fail("unmapped index");
          unsigned index = 0;
          for (unsigned j = 0; j < stride; ++j)
            index = (index << 8) | p[draw.index_format < 2 ? stride - 1 - j : j];
          if (b.restart_set && index == b.restart) {
            if (draw.shape == 4 || draw.shape == 19) return fail("restart inside primitive list");
            used = 0;
            continue;
          }
          id = index + draw.first;
        }
        if (!project(id, instance, v[used++])) return false;
        if (used < (draw.shape == 19 ? 4u : 3u)) continue;
        if (!triangle(v[0], v[1], v[2], pixels)) return false;
        if (probe_ && fragments) return true;
        if (draw.shape == 19 && !triangle(v[0], v[2], v[3], pixels)) return false;
        if (probe_ && fragments) return true;
        if (draw.shape == 4 || draw.shape == 19) used = 0;
        else {
          if (draw.shape == 6) v[0] = v[1];
          v[1] = v[2];
          used = 2;
        }
      }
    }
    return true;
  }

private:
  struct Vertex {
    Output out;
    double x, y, inv_w;
  };
  const DrawPacket& packet_;
  Shader vertex_, pixel_;
  unsigned width_ = 0, left_ = 0, top_ = 0, right_ = 0, bottom_ = 0;
  unsigned inputs_ = 0;
  std::array<unsigned, 8> semantic_{};
  std::array<float, 4> viewport_{};
  uint64_t budget_ = 8388608;
  unsigned probe_budget_ = 4096;
  bool probe_ = false;
  bool fail(const char* reason) { fault = reason; return false; }

  bool link() {
    const auto& s = packet_.draw.shaders;
    const auto* v = ppc::span(s[0].descriptor, 0x134, false);
    const auto* p = ppc::span(s[1].descriptor, 0xE8, false);
    if (!v || !p) return fail("invalid shader descriptor");
    inputs_ = guest(p + 0x10);
    const unsigned outputs = guest(v + 0x0C);
    if (inputs_ > 8 || outputs > 10 || (guest(p + 0x08) & 0x78100) || (guest(p + 0x0C) & 0x1000101))
      return fail("unsupported pixel input configuration");
    for (unsigned i = 0; i < inputs_; ++i) {
      const uint32_t input = guest(p + 0x14 + i * 4);
      if (input & ~0x3FFu) return fail("unsupported interpolation mode");
      bool matched = false;
      for (unsigned j = 0; j < std::min(8u, outputs * 4); ++j) {
        const uint32_t sem = (guest(v + 0x10 + (j / 4) * 4) >> ((j & 3) * 8)) & 255;
        if ((input & 255) == sem) { semantic_[i] = j; matched = true; break; }
      }
      if (!matched) return fail("unmatched pixel semantic");
    }
    return true;
  }
  bool project(uint32_t id, uint32_t instance, Vertex& v) {
    if (!vertex_.vertex(id, instance, v.out)) return fail(vertex_.fault);
    const auto& c = v.out.position;
    const bool half = (packet_.bindings.clip & (1u << 19)) != 0;
    if (c[3] <= 0 || c[2] > c[3] || c[2] < (half ? 0 : -c[3]))
      return fail("requires homogeneous depth clipping");
    v.inv_w = 1.0 / c[3];
    v.x = c[0] * v.inv_w * viewport_[0] + viewport_[1];
    v.y = c[1] * v.inv_w * viewport_[2] + viewport_[3];
    if (std::abs(v.x) > 32768 || std::abs(v.y) > 32768) return fail("outside raster guard band");
    return true;
  }
  static double edge(const Vertex& a, const Vertex& b, double x, double y) {
    return (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x);
  }
  static bool inside(double e, const Vertex& a, const Vertex& b) {
    return e > 0 || (e == 0 && (b.y < a.y || (b.y == a.y && b.x > a.x)));
  }
  bool triangle(const Vertex& a, const Vertex& b, const Vertex& c, std::vector<uint32_t>& pixels) {
    const double area = edge(a, b, c.x, c.y);
    if (area < 0) return triangle(a, c, b, pixels);
    if (area == 0) return true;
    const int x0 = std::max(int(left_), int(std::floor(std::min({a.x, b.x, c.x}))));
    const int y0 = std::max(int(top_), int(std::floor(std::min({a.y, b.y, c.y}))));
    const int x1 = std::min(int(right_), int(std::ceil(std::max({a.x, b.x, c.x}))));
    const int y1 = std::min(int(bottom_), int(std::ceil(std::max({a.y, b.y, c.y}))));
    if (x0 >= x1 || y0 >= y1) return true;
    const unsigned candidates = (x1 - x0) * (y1 - y0);
    if (candidates > budget_) return fail("draw exceeded fragment budget");
    budget_ -= candidates;
    std::array<Vec, 8> inputs;
    inputs.fill(unbound);
    for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) {
      if (probe_ && !probe_budget_--) return fail("fragment search limit");
      const double ea = edge(b, c, x + .5, y + .5);
      const double eb = edge(c, a, x + .5, y + .5);
      const double ec = edge(a, b, x + .5, y + .5);
      if (!inside(ea, b, c) || !inside(eb, c, a) || !inside(ec, a, b)) continue;
      const double wa = ea * a.inv_w, wb = eb * b.inv_w, wc = ec * c.inv_w;
      for (unsigned i = 0; i < inputs_; ++i) {
        const unsigned j = semantic_[i];
        for (unsigned k = 0; k < 4; ++k) {
          inputs[i][k] = (float)((wa * a.out.parameters[j][k] + wb * b.out.parameters[j][k] +
                                  wc * c.out.parameters[j][k]) / (wa + wb + wc));
        }
      }
      Vec color;
      if (!pixel_.pixel(inputs, color)) return fail(pixel_.fault);
      if (probe_) { ++fragments; return true; }
      uint32_t packed = 0;
      for (float f : color) packed = (packed << 8) | uint32_t(std::clamp(f, 0.f, 1.f) * 255.f + .5f);
      pixels[y * width_ + x] = packed;
      ++fragments;
    }
    return true;
  }
};
}  // namespace gfx::latte
