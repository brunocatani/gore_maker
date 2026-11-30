# AGENTS.md — Gore Maker

Gore Maker is the offline lab for SCISSORS' blood, wounds and gore: it draws a Fallout 4 body outside the game and paints it with SCISSORS' own code and shaders, so a change to them is seen and tested without launching the game. It is a Windows command-line program (MSVC, CMake, vcpkg, D3D11).

## What is exact and what is approximate

- Exact: where SCISSORS lays paint and everything its paint pass writes into the G-buffer. The lab compiles `SurfacePaintLay.h` (the paint each shape holds and every laying function: soaks, bruises, flushes, speckles, burns, trails, wound openings), `SurfacePaintDraw.h` and `SurfacePaintShaders.h` (the marks, holes, their cell grid, the pass's states and the draws of one shape) from the SCISSORS checkout unchanged, answers their skin searches with SCISSORS' own triangle search (`SkinSearch.h`) on the cooked actor, hands them vertex buffers in the game's packed vertex layout, and gives them a G-buffer in the game's formats (albedo `R8G8B8A8_UNORM_SRGB`, normal `R16G16_UNORM`, material and specular `R8G8B8A8_UNORM`, depth `D24S8`) and a camera buffer laid out as the game's. A scenario's `hit` is exact from the hit onward: the lab compiles SCISSORS' `Blood.cpp` and `BodyRuns.cpp` unchanged, so the hit finds its skin (`DecalsCrossing.h`, the search `crossSkin` runs on each mesh), takes its wound plan and lays its openings, soaks, flushes, speckles, burns and bruises as in game, and blood runs down the skin from it. The lab describes the hit itself (cause, travel, damage, range, body part, round; for a blade or a blow its stroke, phase, depth and blade, and a swing's path over the skin) where the game reads it from the engine.
- Approximate: the body's own shading into the G-buffer and the light that turns the G-buffer into the `lit` picture (one sun, one ambient term). Judge colour and gloss in the `albedo`, `gloss` and `specular` views when the lit picture is in doubt.
- Counted, not drawn: what a hit asks of the SCISSORS modules the lab does not run (the game's own decals, pools, world stains, weapon blood, cut bodies). `report.json` lists them under `notDrawn`. The world round the actor is empty, so no spatter lands.
- Not here yet: hair, clothing classes read from worn items, cut bodies and ragdolls.

## Layout

- `src/Actor.*`: the cooked actor file. `src/Skin.*`: the posed skin on the CPU and where a scenario's line meets it. `src/Engine.*`: what SCISSORS is handed in place of the game's actor and shapes, and its posed-skin queries (`decals::`) answered from the cooked actor; `src/EngineTypes.h`: the CommonLibF4VR declarations those need, in the order they compile. `src/Renderer.*`: the D3D11 renderer and the owner of SCISSORS' paint; the only file that includes SCISSORS' paint headers. `src/Hits.*`: a described hit run through SCISSORS' blood code, what blood asks the engine (`blood::host`) answered for the lab's actor, and the answers for the modules the lab does not run. `src/Crash.*`: the call stack of a fault, which names the engine read SCISSORS code still makes. `src/Images.*`: image comparison. `src/main.cpp`: the command line.
- `tools/cook_actor.py`: turns body parts' `.glb` files (the NIF tool's glTF export of a body, head, hands or outfit NIF, each with what blood does on it: skin, absorbent or hard) into one `<name>.actor.json` and `.actor.bin`. A part marked `=skeleton` is the export of the race's skeleton NIF: its bones, by name, are the ones SCISSORS looks up on the actor (the wound bones blood is carried on and the limbs its drops land on).
- `tools/run_scenarios.py`: renders every scenario on the software rasteriser and compares with `tests/reference/`.
- `scenarios/`: one JSON file per scenario (comments allowed). `tests/reference/<scenario>/`: its approved images.
- `local/` (ignored): extracted game files, cooked actors and rendered output. Game assets never enter the repository.

## Build and test

- Set what the build needs in a preset of the ignored `CMakeUserPresets.json` that inherits `fast`: `SCISSORS_DIR` (the SCISSORS checkout), `COMMON_LIB_F4VR_PATH` (the CommonLibF4VR checkout, used for its headers only), `ROCK_INCLUDE_DIR` and `RPSUI_INCLUDE_DIR` (ROCK's and RPS UI Framework's public `include` folders, which SCISSORS' headers include) and `RPSFramework_DIR` (the RPS Framework package's CMake folder). Configure with that preset and build `build-fast` in `Release`.
- `gore_maker render <scenario.json> --out <folder> [--software] [--reference <folder>]` writes one PNG per camera and view and a `report.json` saying where each piece of paint landed. Exit 2: a piece of paint met no skin. Exit 3: an image differs from its reference.
- `python -I tools/run_scenarios.py` runs every scenario; `--approve` makes the rendered images the reference after they have been looked at. A change to SCISSORS' shaders is expected to change images: look at the `*_changed.png` files, then approve or fix.

## Invariants

- The lab never copies SCISSORS' source. What it needs from SCISSORS is made shareable there (code that reads nothing from the engine, in a header or source file the lab compiles) and stays the plugin's own code.
- A scenario speaks the actor's own frame in game units: Z up, his front toward +Y, his right toward +X. Paint and hits are aimed as a line from a point along a direction; where it first meets the skin, SCISSORS' code takes over.
- Time is the lab's. Every entry of a scenario happens at its `age` (seconds ago), oldest first, and SCISSORS' update runs frame by frame (90 a second) through the time between and up to now, on a clock the lab sets (`blood::host::seconds`, the paint clock): the same scenario always gives the same images.
- The actor and shapes handed to SCISSORS are identities only (`src/Engine.cpp`). SCISSORS code compiled here must reach the scene through its seams (its paint owner's functions, `decals::`, `blood::host`); an engine call on those objects is a crash, so code that makes one is not ready to be shared.
- Reference images come from the software rasteriser (`--software`), so they do not depend on the GPU or its driver.
