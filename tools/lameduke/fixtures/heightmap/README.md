# December 1994 heightmap fixtures

| Board | Coverage |
|---|---|
| HM1 | One room with a terraced hill |
| HM2 | Two height tiles, portals to flat sectors, sprites at several depths, and floor palette 1 with shade 6 |
| HM3 | A ridge higher than Duke's eye, with a recorded walk through it |

These are v5 MAPs written by `engineSaveBoardV5`. Each DMO is a short original DOS recording of Episode 1, Level 1 with that MAP installed as `L1.MAP`. The stock game treats the heightfield as a visual surface and clips movement against the flat sector.

`TILES007.ART` here contains four new tiles at indices 1748–1751. The fixture tools insert them into empty slots in a private copy of the shipped ART. Tile 1751 deliberately declares dimensions of 32×128 to exercise the original 4096-byte color lookup.

From the repository root, with the MinGW tools on PATH and Python with NumPy, Pillow and SciPy available, run the focused checkpoint with both game builds present.

```powershell
python -B tools/lameduke/run_checkpoint.py --heightmap-check --output-root obj/lameduke/heightmap-check
```

Regenerate the MAP and ART fixtures with the writer and optionally record fresh DOS demos with the pinned harness from the reconstruction.

```powershell
python -B tools/lameduke/generate_heightmap_fixtures.py
python -B tools/lameduke/record_heightmap_fixtures.py --output obj/lameduke/heightmap-record
```

Use `--publish-demos` to replace the checked-in DMO inputs with fresh recordings. Review changes in the input streams and framebuffer witnesses together if recapturing with different timing.
