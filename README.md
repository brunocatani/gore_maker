# Gore Maker

An offline lab for the blood, wounds and gore of SCISSORS, a Fallout 4 VR mod. It draws a Fallout 4 body outside the game and paints it with SCISSORS' own code and shaders, so a change to them can be seen and tested without launching the game.

**A personal tool.** The author will not release it on Nexus Mods, so do not expect it there: what is in this repository is all that is provided, with no packaged release and no support, and you use it at your own risk.

## What it does

- A window where shots, stabs, cuts and blows are aimed at the body with the mouse and time is run forward.
- A command line that renders a scenario file to pictures and a report of where each piece of paint landed, for tests against the approved images in `tests/reference`.

[AGENTS.md](AGENTS.md) says what the lab reproduces exactly, what it approximates, how the source is laid out and how scenarios work.

No game files are in this repository. The body it draws is cooked from your own installation with `tools/cook_actor.py`.

## Building

It is one Windows program built with MSVC, CMake and vcpkg. The build compiles headers from a SCISSORS checkout, and needs CommonLibF4VR, ROCK's and RPS UI Framework's public headers and the RPS Framework package, each named in your own `CMakeUserPresets.json` as [AGENTS.md](AGENTS.md) describes. SCISSORS has not been published, so the lab cannot be built without access to it.

```powershell
cmake --preset <your preset inheriting fast>
cmake --build build-fast --config Release
python -I tools/run_scenarios.py
```

## Credits

- **Omar Cornut** and the Dear ImGui contributors.
- The **CommonLibF4 and CommonLibF4VR maintainers**.

## License

[Personal Mod License](LICENSE). You may reuse its code in your own mods and tools; you may not release it or bundle it into your own mod, mod list or pack without the author's explicit permission.
