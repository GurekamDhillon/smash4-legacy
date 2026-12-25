# Menus

Design v9 for the main menu, character select and stage select. It is a design: nothing here is in the game yet.

- `layers/`: the pieces as PNG. `layers/layout.json` has the position and size of each one
- `vector/`: logo, emblem, question mark and letters as SVG
- `fonts/`: open fonts with their licenses
- `source/`: the Python that draws everything. It needs character images that are not in the repository

Pieces marked `"in_repo": false` in `layout.json` contain icons or silhouettes taken from a Smash 4 screenshot, so they stay out.
