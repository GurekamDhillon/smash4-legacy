# GX2 tiling aperture

GX2AllocateTilingApertureEx creates a temporary, linear CPU view of one mip
and layer. GX2FreeTilingAperture writes its bytes back and releases the view.
The [wut declarations](https://github.com/devkitPro/wut/blob/master/include/gx2/aperture.h)
specify six arguments, two outputs and a void result. The descriptor follows
[GX2Surface](https://github.com/devkitPro/wut/blob/master/include/gx2/surface.h).
Mip one uses the separate mip allocation. Later levels use the offset table,
as in [Decaf's aperture model](https://github.com/decaf-emu/decaf-emu/blob/master/src/libdecaf/src/cafe/libraries/gx2/gx2_aperture.cpp).

The address calculation uses the project's surface::level results and the
[Latte coordinate rules](https://github.com/cemu-project/Cemu/blob/main/src/Cafe/HW/Latte/LatteAddrLib/LatteAddrLib_Coord.cpp).
Rows use padded pitch in elements, or 4 by 4 blocks for BC1 through BC5.
Each view covers the padded height. Physical groups can contain four slices.
The 8-bit tiled column and row adjustment, 32 concurrent handles, page
alignment, copied descriptors and failure outputs follow
[Cemu's aperture implementation](https://github.com/cemu-project/Cemu/blob/main/src/Cafe/OS/libs/gx2/GX2_TilingAperture.cpp).
The swap controls use [wut's enum](https://github.com/devkitPro/wut/blob/master/include/gx2/enum.h).
Explicit 16 and 32 bit byte reversals are applied in both directions.
Default currently preserves bytes, matching Cemu's copy behavior. Hardware
default-endian behavior has not been independently verified.

The slot table starts at GX2_STATE + 0x200. Scratch space is the 24 MiB
system portion of the existing foreground bucket after its application heap.
These are runtime implementation addresses. The slot, serial, scratch data
and source writes all use guest dirty tracking. Rewinding restores open
views and the handle sequence. Access through the original tiled address
while a view is open is incoherent until release. Avoid concurrent writes
through different views of the same slice.

This implements single-sample byte-addressable surfaces. A malformed
descriptor, missing allocation, exhausted table or space, multisampling,
planar video, unpaired 8-bit tiled columns or a partial endian unit returns
zero handle and address when both output locations are valid. Bad output
pairs are left untouched. Releasing an unknown handle does nothing.
A damaged live slot is a runtime error. GPU synchronization, rendered
screenshots and side-by-side hardware checks remain open.

## Reproduce

Use a Windows x64 developer shell with Clang and Python 3.12. Build the
small generated driver fixture first. Run from the repository root.

```text
python tests/gfx/aperture.py
```

The helper compiles the two changed translation units in a temporary
directory, using existing engine and fixture objects from the Ninja Release
build. Optionally supply the fixture output directory with --fixture.
Use objects built from the same tree for a release check. The executable
calls the registered GX2 functions with synthetic guest memory. It tests
known coordinates, byte order, BC edges, mip and array addressing, pitch,
guard bytes, 32 slots, invalid inputs and a saved open mapping. A separate
matrix checks the address permutations and round trips. Passing this
matrix alone cannot confirm placement on a physical GPU.
