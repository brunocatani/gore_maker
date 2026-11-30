# AGENTS.md — Gore Maker

Gore Maker is the offline lab for SCISSORS' blood, wounds and gore: it draws a Fallout 4 body outside the game and paints it with SCISSORS' own code and shaders, so a change to them is seen and tested without launching the game. It is a Windows command-line program (MSVC, CMake, vcpkg, D3D11).

## What is exact and what is approximate

- Exact: everything SCISSORS' paint pass writes into the G-buffer. The lab compiles `SurfacePaintDraw.h` and `SurfacePaintShaders.h` from the SCISSORS checkout unchanged (the marks, holes, their cell grid, the pass's states and the draws of one shape), hands them vertex buffers in the game's packed vertex layout, and gives them a G-buffer in the game's formats (albedo `R8G8B8A8_UNORM_SRGB`, normal `R16G16_UNORM`, material and specular `R8G8B8A8_UNORM`, depth `D24S8`) and a camera buffer laid out as the game's.
- Approximate: the body's own shading into the G-buffer and the light that turns the G-buffer into the `lit` picture (one sun, one ambient term). Judge colour and gloss in the `albedo`, `gloss` and `specular` views when the lit picture is in doubt.
- Not here yet: SCISSORS' game-thread logic (which marks and holes a hit lays), hair, clothing classes read from worn items, world blood, cut bodies and ragdolls. A scenario lays explicit marks and holes.

## Layout

- `src/Actor.*`: the cooked actor file. `src/Skin.*`: the posed skin on the CPU and where a line meets it, carried into bind space. `src/Renderer.*`: the D3D11 renderer; the only file that includes SCISSORS' paint headers. `src/Images.*`: image comparison. `src/main.cpp`: the command line.
- `tools/cook_actor.py`: turns body parts' `.glb` files (the NIF tool's glTF export of a body, head, hands or outfit NIF, each with what blood does on it: skin, absorbent or hard) into one `<name>.actor.json` and `.actor.bin`.
- `tools/run_scenarios.py`: renders every scenario on the software rasteriser and compares with `tests/reference/`.
- `scenarios/`: one JSON file per scenario (comments allowed). `tests/reference/<scenario>/`: its approved images.
- `local/` (ignored): extracted game files, cooked actors and rendered output. Game assets never enter the repository.

## Build and test

- Set the two folders the build needs in a preset of the ignored `CMakeUserPresets.json` that inherits `fast`: `SCISSORS_SOURCE_DIR` (the SCISSORS checkout's `src`) and `COMMONLIB_INCLUDE_DIR` (CommonLibF4VR's `include`). Configure with that preset and build `build-fast` in `Release`.
- `gore_maker render <scenario.json> --out <folder> [--software] [--reference <folder>]` writes one PNG per camera and view and a `report.json` saying where each piece of paint landed. Exit 2: a piece of paint met no skin. Exit 3: an image differs from its reference.
- `python -I tools/run_scenarios.py` runs every scenario; `--approve` makes the rendered images the reference after they have been looked at. A change to SCISSORS' shaders is expected to change images: look at the `*_changed.png` files, then approve or fix.

## Invariants

- The lab never copies SCISSORS' source. What it needs from SCISSORS is made shareable there (code that reads nothing from the engine, in a header or source file the lab compiles) and stays the plugin's own code.
- A scenario speaks the actor's own frame in game units: Z up, his front toward +Y, his right toward +X. Paint is aimed as a line from a point along a direction and laid where it first meets the skin; it is stored in the hit shape's bind space, as SCISSORS stores it.
- Reference images come from the software rasteriser (`--software`), so they do not depend on the GPU or its driver.
