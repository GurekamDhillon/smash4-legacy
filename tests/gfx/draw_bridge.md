# Inspecting GX2 draw requests

Use an x64 Visual Studio developer shell with the existing synthetic driver
fixture described by [aperture.py](aperture.py).

```
python tests/gfx/aperture.py --shader
python tests/gfx/aperture.py --draws
python tests/gfx/aperture.py --output
python tests/gfx/aperture.py
```

The first command exercises the Latte interpreter. The second calls the
registered GX2 functions with synthetic guest data. It verifies 64 individual
pixels from a triangle strip, the indexed path, scissor, uniform updates and
failure handling. The third checks depth, stencil, blending, culling, clipping,
copies and reused targets against colors worked out by hand. The last runs the
original aperture and scanout checks.
None uses a game, display, audio device or controller.

## Private boot diagnostics

Add `--probe-draws` to an existing private `headless --probe-update-only`
invocation. This option defaults to off. The headless observer sees the forward
steps and skips replay steps, just like the existing GX2 counters. It reports
the first unsupported scan opcode, counts per failure and the formats and
instruction types in up to twelve distinct vertex and pixel program address
pairs. The opcode sets are hexadecimal. A complete census means a bounded linear
scan reached an end instruction. Branches are never followed.

This mode skips full-frame drawing and presentation. When a sampled
non-indexed draw has valid bindings, the probe executes the first vertex. For
untextured programs it also searches at most 4,096 candidate pixels and
evaluates at most one covered fragment. An isolated export is a pixel shader
result before depth tests and blending. It cannot establish that a complete
draw or frame was produced. The probe rejects texture reads so a skipped
copy cannot silently substitute stale image data. The diagnostic writes no
shader code, addresses, uniforms or images.

## Using the bridge in another driver

Install after `driver::start` on the guest thread. The observer must run
synchronously and must leave guest memory untouched.

```cpp
gfx::DrawBridge bridge(on_draw, &counts);
if (!bridge.attach()) return false;
// Run forward steps here. Rebuild state from a known start after a rewind.
bridge.detach();
```

The callback signature is `void(const gfx::DrawPacket&, void*)`. The callback
and `last()` borrow storage until the next draw. A copied packet preserves the
binding values, including uniform registers. References to shader programs,
vertex buffers and images are numeric guest addresses. Read their contents
only during the callback. Do not log raw pointers, uniform values or media.

The previous sink receives each original command once. Other instrumentation
that already owns the sink can call `bridge.submit(words, count)` directly,
as headless does. Use one method. The bridge expands nested big-endian display
lists, capped at eight levels and 4 MiB per top-level call. A malformed packet
sets `stream_error()` and invalidates the stream. Changing context discards
bindings instead of inferring a saved state.

`gfx::explain(packet.draw.issue)` identifies the first issue for that draw.
The stage and slot narrow down resource failures. `occurrences(issue)`
provides totals. Target and texture bounds are lower bounds for one image.
Sampling must separately check tile layout, pitch, view, mip, layer and sample
count. The fetch records match the runtime's `GX2InitFetchShaderEx` layout.
Descriptor offsets and index formats follow wut's
[shader structures](https://github.com/devkitPro/wut/blob/master/include/gx2/shaders.h),
[buffer structures](https://github.com/devkitPro/wut/blob/master/include/gx2r/buffer.h)
and [enums](https://github.com/devkitPro/wut/blob/master/include/gx2/enum.h).
The opcode census uses the
[Latte instruction fields](https://github.com/decaf-emu/decaf-emu/blob/master/src/libgpu/latte/latte_instructions.h)
and [opcode definitions](https://github.com/decaf-emu/decaf-emu/blob/master/src/libgpu/latte/latte_instructions_def.inl).

A successful clear, copy to screen and swap can supply `presented(1)` for TV
or `presented(4)` for the GamePad. Pixels are tightly packed 0xRRGGBBAA
integers, top row first. Fighter attribution is unavailable. The first
unsupported scan action sets `first_unrendered()` and suppresses stale
pictures. Draw inspection continues independently.

## CPU rendering limits

Outside the diagnostic mode, a bridge can execute supported draws against a
matching, previously cleared single-sample RGBA8 or R10G10B10A2 color target. The raw
`Scanout::submit` method still rejects draws without binding state. A successful
bridge draw increments `rendered()` and records `DrawIssue::Rendered`.
`fragments()` counts completed pixel writes. An unsupported operation
invalidates the stream. Check `render_error()`, `first_unrendered()` and
`stream_error()` before interpreting results.

The CPU path supports straight-line fetch, arithmetic, position and parameter
exports, single-level point and bilinear sampling for selected UNORM formats,
pixel exports, unculled triangle lists, strips, fans and quads. It uses GPU
byte order for [uniform blocks](https://github.com/aboood40091/rio#uniformblock)
and obeys explicit attribute byte order. There are
[18 hardware sampler slots](https://docs.amd.com/api/khub/documents/_8iTi6Mi8l0HpFCy7MHNEA/content#page=29)
per stage. Varyings follow the
[shader interpolation registers](https://github.com/decaf-emu/decaf-emu/blob/master/src/libgpu/latte/latte_registers_spi.h).
Straight-line arithmetic is a limited CPU implementation. Hardware rounding
and full instruction equivalence remain unverified.

After the shader a pixel goes through kill, alpha test, stencil, depth, blending
and the channel mask. Depth needs a depth buffer that was cleared first: D16,
D24S8, D32F or D32F with stencil. Triangles are cut at the depth limits. A
finished color target can be used as a texture when address, size, pitch,
format and tile layout are the same. `GX2CopySurface` works between whole
pictures of the same size and format, and never writes to guest memory.
`GX2SetDefaultState` sets the values listed in
[decaf-emu](https://github.com/decaf-emu/decaf-emu/blob/master/src/libdecaf/src/cafe/libraries/gx2/gx2_contextstate.cpp).
After a context change, state the game does not set again is unknown and the
draw is refused.

Not supported, and refused by name: multisample resolves, more than one color
target, floating-point color targets, sRGB, mipmaps, sampling a depth buffer,
polygon offset, alpha to mask, dual-source blending, logic operations, geometry
shaders, SIN and COS, integer operations, and jumps and loops in shaders. Blending and
depth use ordinary rounding for these formats. They have not been compared with
Cemu or a console. Nothing here has drawn a real game frame yet.
