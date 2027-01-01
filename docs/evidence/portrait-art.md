# Portrait provenance

The 1 January source review covers the US v16 base, v304 update and
the local outfit layer. The reader and recipe sources at
`098be0442f7980332a4387774bae386564d38745` match the reviewed tree.
The private digest manifest from the [slot audit](roster-observations.md)
has SHA-256 `04e09f61cfb77370a3c69bee9b7c272880b3487f1b626fefbeaff395c3928321`.
Keep the original pictures, mounted files and per-file list private.

## Follow a portrait

1. Read the donor slot and comparison slots from
   [the recipe](../../tools/presentation/recolors.json). In
   [Fighter.picture](../../tools/presentation/recolor.py), the input to
   paint is the donor's original picture of the same kind. Clothing masks
   use comparison colors. The name images use the donor directly.
2. [The texture writer](../../tools/presentation/textures.py) adjusts RGB
   at the original coordinates or changes the compressed block colors.
   It does not draw a new pose. The first texture receives a slot ID.
3. Regenerate each expected portrait bundle and stock icon in memory
   with [the source comparison](../../tools/roster_sets.py). Compare the
   actual mounted bytes against those results. Include optional portrait
   sizes. Resolve every regional reference from its own index.
4. Independently compare the layout, ID changes, alpha and compressed
   selectors against the donor. Check the entire backing storage and
   preserve each untouched picture. Require exact name copies.

## Observations

Across the common, US English, US French and US Spanish indexes,
11,772 pre-existing picture references were preserved. All 2,232 new
references resolved. After deduplicating identical storage pairs there
were 692 color comparisons and 18 unchanged name copies. All 692
colored pictures had changed color data. The reader checked 7,233,536
top-level storage units across 416 compressed and 276 RGBA pictures.
No unexpected references, layout differences, alpha changes, selector
errors, wrong IDs or regional color mismatches were found.

The 108 added outfits have 540 distinct required images across four
portrait kinds and one stock icon. The 448 original outfits and three
shared Mii entries kept 2,255 required images. The separate slot audit
verified 27 additional Mii kit recolors from the three shared originals.
They are in-memory kit previews and add no fighter-select entries.

This verifies donor history and pose preservation for `portrait-art`.
It does not approve colors or presentation, verify loaded models or
prove selection, HUD and results stay paired in the game.
