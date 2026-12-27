// Calls Cemu's own code for the comparison. Built only with a copy of Cemu's source at hand; nothing of it is
// in this repository. SPDX-License-Identifier: GPL-3.0-or-later
#include "Common/precompiled.h"
#include "Cafe/OS/libs/gx2/GX2.h"
#include "Cafe/OS/libs/gx2/GX2_Surface.h"
#include "Cafe/OS/libs/gx2/GX2_State.h"
#include "Cafe/OS/libs/gx2/GX2_Texture.h"
#include "reference.h"
using namespace GX2; using namespace Latte;
namespace GX2 {                                          // not in Cemu's headers
using DCtl = LATTE_DB_DEPTH_CONTROL; using S = LATTE_SQ_TEX_SAMPLER_WORD0_0; using F_ = DCtl::E_STENCILFUNC; using A_ = DCtl::E_STENCILACTION;
void GX2InitSampler(GX2Sampler*, S::E_CLAMP, S::E_XY_FILTER); void GX2InitSamplerXYFilter(GX2Sampler*, S::E_XY_FILTER, S::E_XY_FILTER, uint32); void GX2InitSamplerZMFilter(GX2Sampler*, S::E_Z_FILTER, S::E_Z_FILTER);
void GX2InitSamplerLOD(GX2Sampler*, float, float, float); void GX2InitSamplerClamping(GX2Sampler*, S::E_CLAMP, S::E_CLAMP, S::E_CLAMP); void GX2InitSamplerBorderType(GX2Sampler*, S::E_BORDER_COLOR_TYPE);
void GX2InitDepthStencilControlReg(GX2DepthStencilControlReg*, bool, bool, DCtl::E_ZFUNC, bool, bool, F_, A_, A_, A_, F_, A_, A_, A_); void GX2SetDepthStencilControlReg(GX2DepthStencilControlReg*);
void GX2InitStencilMaskReg(GX2StencilMaskReg*, uint8, uint8, uint8, uint8, uint8, uint8); void GX2SetStencilMaskReg(GX2StencilMaskReg*);
void GX2InitScissorReg(GX2ScissorReg*, uint32, uint32, uint32, uint32); void GX2SetScissorReg(GX2ScissorReg*);
void GX2InitViewportReg(GX2ViewportReg*, float, float, float, float, float, float); void GX2SetViewportReg(GX2ViewportReg*);
void GX2SetDepthOnlyControl(bool, bool, DCtl::E_ZFUNC); void GX2SetPixelTexture(GX2Texture*, uint32); void GX2SetPixelSampler(GX2Sampler*, uint32);
uint32 GX2GetSurfaceFormatBits(E_GX2SURFFMT); uint32 GX2SurfaceIsCompressed(E_GX2SURFFMT); uint32 GX2GetSurfaceMipPitch(GX2Surface*, uint32); uint32 GX2GetSurfaceMipSliceSize(GX2Surface*, uint32);
void GX2SetVertexTexture(GX2Texture*, uint32); void GX2SetVertexSampler(GX2Sampler*, uint32); void GX2SetSurfaceSwizzle(GX2Surface*, uint32); void GX2SetRasterizerClipControl(bool, bool);
void GX2SetVertexSamplerBorderColor(uint32, float, float, float, float); void GX2SetPixelSamplerBorderColor(uint32, float, float, float, float); void GX2SetGeometrySamplerBorderColor(uint32, float, float, float, float);
uint32 GX2GetSurfaceSwizzleOffset(GX2Surface*, uint32); uint32 GX2GetSurfaceSwizzle(GX2Surface*); void GX2SetPrimitiveRestartIndex(uint32); void GX2SetRasterizerClipControlEx(bool, bool, bool);
}
static uint32be buffer[4096];
namespace GX2 { GX2PerCoreCBState s_perCoreCBState[Espresso::CORE_COUNT]; void GX2ReserveCmdSpace(uint32) {} }
uint32 PPCInterpreter_getCurrentCoreIndex() { return 0; }
void gx2WriteGather_submitU32AsBE(uint32 v) { gx2WriteGather_submit(v); }
void ref_start() { s_perCoreCBState[0] = {buffer, 4096, buffer, false}; }
std::vector<uint32_t> ref_values() {                     // the register values in the packets, in order
  std::vector<uint32_t> r;
  for (uint32be* p = buffer; p < s_perCoreCBState[0].currentWritePtr;) { const uint32 h = *p, n = (h >> 16 & 0x3FFF) + 1; for (uint32 i = 1; i < n; ++i) r.push_back(p[1 + i]); p += n + 1; }
  return r;
}
void ref_level(const uint32_t* a, uint32_t mip, uint64_t* out) {
  LatteAddrLib::AddrSurfaceInfo_OUT o;
  LatteAddrLib::GX2CalculateSurfaceInfo((E_GX2SURFFMT)a[4], a[1], a[2], a[3], (E_DIM)a[0], (E_GX2TILEMODE)a[6], a[5], mip, &o, a[7], a[8]);
  const uint64_t v[8] = {o.pitch, o.height, o.depth, o.surfSize, (uint64_t)o.hwTileMode, o.baseAlign, o.pitchAlign, o.heightAlign};
  for (int i = 0; i < 8; ++i) out[i] = v[i];
}
uint32_t ref_texel(const Texel& t) {
  const auto mode = (E_HWTILEMODE)t.mode;
  if (t.mode < 2) return LatteAddrLib::ComputeSurfaceAddrFromCoordLinear(t.x, t.y, t.slice, 0, t.bits, t.pitch, t.height, t.slices);
  if (t.mode < 4) return LatteAddrLib::ComputeSurfaceAddrFromCoordMicroTiled(t.x, t.y, t.slice, t.bits, t.pitch, t.height, mode, t.depth);
  return LatteAddrLib::ComputeSurfaceAddrFromCoordMacroTiled(t.x, t.y, t.slice, 0, t.bits, t.pitch, t.height, 1, mode, t.depth, t.swizzle & 1, t.swizzle >> 1);
}
#define T(n, t) (t)(a[n])
#define P(type) ((type*)p)
void ref_call(int which, uint8_t* p, const uint32_t* a, const float* f) {
  using SC = LATTE_PA_SU_SC_MODE_CNTL; using DC = LATTE_DB_DEPTH_CONTROL; using S0 = LATTE_SQ_TEX_SAMPLER_WORD0_0;
  PPCInterpreter_t h; h.gpr[3] = (uint32)(p - ref_memory); h.gpr[4] = a ? a[0] : 0;
  switch (which) {
    case 0: GX2CalcSurfaceSizeAndAlignment(P(GX2Surface)); break;
    case 1: GX2InitTextureRegs(P(GX2Texture)); break;
    case 2: gx2Export_GX2InitColorBufferRegs(&h); break;
    case 3: gx2Export_GX2InitDepthBufferRegs(&h); break;
    case 4: GX2InitSampler(P(GX2Sampler), T(0, S0::E_CLAMP), T(1, S0::E_XY_FILTER)); break;
    case 5: GX2InitSamplerXYFilter(P(GX2Sampler), T(0, S0::E_XY_FILTER), T(1, S0::E_XY_FILTER), a[2]); break;
    case 6: GX2InitSamplerZMFilter(P(GX2Sampler), T(0, S0::E_Z_FILTER), T(1, S0::E_Z_FILTER)); break;
    case 7: GX2InitSamplerLOD(P(GX2Sampler), f[0], f[1], f[2]); break;
    case 8: GX2InitSamplerClamping(P(GX2Sampler), T(0, S0::E_CLAMP), T(1, S0::E_CLAMP), T(2, S0::E_CLAMP)); break;
    case 9: GX2InitSamplerBorderType(P(GX2Sampler), T(0, S0::E_BORDER_COLOR_TYPE)); break;
    case 10: GX2InitAlphaTestReg(P(GX2AlphaTestReg), a[0], T(1, GX2_ALPHAFUNC), f[0]); GX2SetAlphaTestReg(P(GX2AlphaTestReg)); break;
    case 11: GX2InitBlendConstantColorReg(P(GX2BlendConstantColorReg), f[0], f[1], f[2], f[3]); GX2SetBlendConstantColorReg(P(GX2BlendConstantColorReg)); break;
    case 12: GX2InitBlendControlReg(P(GX2BlendControlReg), a[0], T(1, GX2_BLENDFACTOR), T(2, GX2_BLENDFACTOR), T(3, GX2_BLENDFUNC), a[4], T(5, GX2_BLENDFACTOR), T(6, GX2_BLENDFACTOR), T(7, GX2_BLENDFUNC)); break;
    case 13: GX2InitColorControlReg(P(GX2ColorControlReg), T(0, GX2_LOGICOP), a[1], a[2], a[3]); GX2SetColorControlReg(P(GX2ColorControlReg)); break;
    case 14: GX2InitDepthStencilControlReg(P(GX2DepthStencilControlReg), a[0], a[1], T(2, DC::E_ZFUNC), a[3], a[4], T(5, DC::E_STENCILFUNC), T(6, DC::E_STENCILACTION), T(7, DC::E_STENCILACTION), T(8, DC::E_STENCILACTION),
        T(9, DC::E_STENCILFUNC), T(10, DC::E_STENCILACTION), T(11, DC::E_STENCILACTION), T(12, DC::E_STENCILACTION)); GX2SetDepthStencilControlReg(P(GX2DepthStencilControlReg)); break;
    case 15: GX2InitStencilMaskReg(P(GX2StencilMaskReg), a[0], a[1], a[2], a[3], a[4], a[5]); GX2SetStencilMaskReg(P(GX2StencilMaskReg)); break;
    case 16: GX2InitPointSizeReg(P(GX2PointSizeReg), f[0], f[1]); GX2SetPointSizeReg(P(GX2PointSizeReg)); break;
    case 17: GX2InitPointLimitsReg(P(GX2PointLimitsReg), f[0], f[1]); GX2SetPointLimitsReg(P(GX2PointLimitsReg)); break;
    case 18: GX2InitPolygonControlReg(P(GX2PolygonControlReg), T(0, SC::E_FRONTFACE), a[1], a[2], T(3, SC::E_POLYGONMODE), T(4, SC::E_PTYPE), T(5, SC::E_PTYPE), a[6], a[7], a[8]); GX2SetPolygonControlReg(P(GX2PolygonControlReg)); break;
    case 19: GX2InitPolygonOffsetReg(P(GX2PolygonOffsetReg), f[0], f[1], f[2], f[3], f[4]); GX2SetPolygonOffsetReg(P(GX2PolygonOffsetReg)); break;
    case 20: GX2InitScissorReg(P(GX2ScissorReg), a[0], a[1], a[2], a[3]); GX2SetScissorReg(P(GX2ScissorReg)); break;
    case 21: GX2InitViewportReg(P(GX2ViewportReg), f[0], f[1], f[2], f[3], f[4], f[5]); GX2SetViewportReg(P(GX2ViewportReg)); break;
    case 22: GX2SetDepthOnlyControl(a[0], a[1], T(2, DC::E_ZFUNC)); break;
    case 23: GX2SetCullOnlyControl(T(0, SC::E_FRONTFACE), a[1], a[2]); break;
    case 24: GX2SetTargetChannelMasks(a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7]); break;
    case 25: GX2SetRasterizerClipControlEx(a[0], a[1], a[2]); break;
    case 26: GX2SetPrimitiveRestartIndex(a[0]); break;
    case 27: GX2SetPixelTexture(P(GX2Texture), a[0]); break;
    case 28: GX2SetPixelSampler(P(GX2Sampler), a[0]); break;
    case 29: gx2Export_GX2SetColorBuffer(&h); break;
    case 30: gx2Export_GX2SetDepthBuffer(&h); break;
    case 31: GX2SetVertexTexture(P(GX2Texture), a[0]); break;
    case 32: GX2SetVertexSampler(P(GX2Sampler), a[0]); break;
    case 33: GX2SetSurfaceSwizzle(P(GX2Surface), a[0]); break;
    case 34: GX2SetRasterizerClipControl(a[0], a[1]); break;
    case 35: GX2SetVertexSamplerBorderColor(a[0], f[0], f[1], f[2], f[3]); break;
    case 36: GX2SetPixelSamplerBorderColor(a[0], f[0], f[1], f[2], f[3]); break;
    case 37: GX2SetGeometrySamplerBorderColor(a[0], f[0], f[1], f[2], f[3]); break;
  }
}
uint32_t ref_number(int which, uint8_t* p, uint32_t a) {
  switch (which) {
    case 0: return GX2GetSurfaceFormatBits((E_GX2SURFFMT)a); case 1: return GX2SurfaceIsCompressed((E_GX2SURFFMT)a); case 2: return GX2GetSurfaceMipPitch(P(GX2Surface), a);
    case 3: return GX2GetSurfaceMipSliceSize(P(GX2Surface), a); case 4: return GX2GetSurfaceSwizzleOffset(P(GX2Surface), a); default: return GX2GetSurfaceSwizzle(P(GX2Surface));
  }
}
void ref_memory_at(uint8_t* m) { ref_memory = m; }
