# check_game

`Tarea5.exe` for Seimy: double-click, no install. It reads `cross_f.rpx` straight from the `.wua` and writes
`resultado-tarea5.txt`: whether every instruction decodes, where the functions are, and which system functions the
game asks for. It only reads the game, uses no network, and the report holds no game code or data. Keep the report
out of the repository anyway.

- Build: `build.sh <zlib source> <zstd source> <output folder>` (Linux with mingw-w64)
- Test: `python test.py <check_game> <files.rpx>` compares it with `recomp/`
