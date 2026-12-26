// Private, opt-in renderer diagnostics. Emit counts and formats only.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "draw_bridge.h"
#include "latte.h"
#include <cstdio>

namespace gfx {
class DrawProbe {
public:
  DrawBridge bridge;
  explicit DrawProbe(FILE* log = stderr) : bridge(observe, this, true), out_(log) {}
  void submit(const uint32_t* w, size_t n) {
    if (!bridge.submit(w, n) && !broken_) {
      broken_ = true;
      std::fprintf(out_, "GX2 bridge error op=%u size=%zu reason=%s\n",
                   n && w ? (w[0] >> 12) & 4095 : 0, n, bridge.stream_error());
      if (w && n >= 2 && (((w[0] >> 12) & 4095) == SAMPLER || ((w[0] >> 12) & 4095) == TEXTURE))
        std::fprintf(out_, "GX2 rejected stage=%u slot=%u\n", w[1] >> 16, w[1] & 65535);
    }
  }
  void report() const {
    std::fprintf(out_, "GX2 CPU draws=%llu fragments=%llu raster_stop=%s\n",
        (unsigned long long)bridge.rendered(), (unsigned long long)bridge.fragments(),
        bridge.render_error() ? bridge.render_error() : "none");
    std::fprintf(out_, "GX2 inspected=%llu expanded_lists=%llu first_unrendered=%d\n",
        (unsigned long long)bridge.draws(), (unsigned long long)bridge.lists(),
        bridge.first_unrendered() ? int(*bridge.first_unrendered()) : -1);
    for (unsigned i = 0; i < unsigned(DrawIssue::Count); ++i) {
      const auto count = bridge.occurrences(DrawIssue(i));
      if (count) std::fprintf(out_, "GX2 draws=%llu reason=%s\n", (unsigned long long)count, explain(DrawIssue(i)));
    }
  }
private:
  FILE* out_;
  bool broken_ = false;
  // Retain addresses locally for deduplication only. Report a bounded
  // sample of distinct shader pairs, including draws with broken bindings.
  std::array<std::array<uint32_t, 2>, 12> seen_{};
  size_t count_ = 0;
  static void observe(const DrawPacket& p, void* context) {
    static_cast<DrawProbe*>(context)->sample(p);
  }
  template<size_t N> void codes(const char* name, const std::bitset<N>& bits) const {
    if (!bits.any()) return;
    std::fprintf(out_, " %s=", name);
    unsigned count = 0;
    for (unsigned i = 0; i < N; ++i) if (bits[i]) {
      if (++count > 32) { std::fputs("...", out_); break; }
      std::fprintf(out_, "%s%X", count > 1 ? "," : "", i);
    }
  }
  void sample(const DrawPacket& p) {
    if (count_ == seen_.size()) return;
    const auto& d = p.draw;
    const auto& b = p.bindings;
    std::array<uint32_t, 2> pair{d.shaders[0].program.address, d.shaders[1].program.address};
    for (size_t i = 0; i < count_; ++i) if (seen_[i] == pair) return;
    seen_[count_++] = pair;
    const auto& color = b.color[0];
    const unsigned pitch = ((color.size & 1023) + 1) * 8;
    std::fprintf(out_, "GX2 sample=%llu primitive=%u vertices=%u instances=%u mode=%u target=%ux%u format=%X tile=%u "
        "depth=%u blend=%u stage=%u slot=%u reason=%s\n", (unsigned long long)d.serial, d.shape,
        d.count, d.instances, b.mode, pitch, (((color.size >> 10) & 0xFFFFF) + 1) * 64 / pitch,
        (color.info >> 2) & 63, (color.info >> 8) & 15, b.depth_control & 7,
        (b.color_control >> 8) & 1, d.stage, d.slot, explain(d.issue));
    for (unsigned k = 0; k < 2; ++k) {
      const auto& s = d.shaders[k];
      latte::Opcodes ops;
      const bool complete = ops.scan(latte::Program(s.program));
      std::fprintf(out_, "GX2 stage=%u bytes=%u blocks=%u samplers=%u census=%s", k, s.program.bytes,
                   s.block_count, s.sampler_count, complete ? "complete" : "partial");
      codes("CF", ops.cf); codes("ALU", ops.alu); codes("OP2", ops.op2); codes("OP3", ops.op3); codes("TEX", ops.tex);
      std::fputc('\n', out_);
    }
    std::fprintf(out_, "GX2 input formats (hex/endian)");
    for (const auto& input : d.inputs) if (input.bytes)
      std::fprintf(out_, " %X/%u", input.format, input.endian);
    std::fputs(" pixel textures (hex/tile)", out_);
    for (const auto& tex : b.stages[1].textures) if (tex[2])
      std::fprintf(out_, " %X/%u", tex[1] >> 26, (tex[0] >> 3) & 15);
    std::fputc('\n', out_);
    // A vertex can be inspected independently after an unsupported scan
    // operation. Never present this partial result as a rendered frame.
    if (!d.indexed && d.issue == DrawIssue::ShaderExecution) {
      latte::Shader vertex(p, 0);
      latte::Output out;
      if (vertex.vertex(d.first, 0, out)) {
        std::fputs("GX2 first vertex position exported\n", out_);
        if (!d.shaders[1].sampler_count) {
          latte::Raster probe(p);
          if (probe.probe_fragment()) std::fputs("GX2 isolated pixel shader export before depth/blend\n", out_);
          else std::fprintf(out_, "GX2 isolated fragment stop=%s\n", probe.fault);
        }
      } else std::fprintf(out_, "GX2 first vertex stop=%s cf_index=%u\n", vertex.fault, vertex.instruction);
    }
  }
};
}  // namespace gfx
