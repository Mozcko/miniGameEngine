# mge CLI Tool

The `mge` CLI tool is a cargo-like developer utility for `miniGameEngine`. It provides commands to create, build, run, test, format, and check projects built with the engine.

## Subcommands

- `mge new <name> [--template 3d|2d|headless] [--dir <path>] [--no-git]`: Scaffolds a new standalone or in-tree game project from standard templates.
- `mge build [--release] [--preset <p>]`: Configures and compiles the project using CMake presets.
- `mge run [--release] [--preset <p>] [-- <args...>]`: Builds and executes the game binary, passing optional runtime arguments.
- `mge test [--release] [--preset <p>]`: Runs project unit tests via CTest.
- `mge check [--fix]`: Checks source file formatting (exits 1 on errors; pass `--fix` to format in place with `clang-format`).
- `mge clean`: Deletes generated build directories.
- `mge android [--target <name>] [--id <id>] [--title <text>] [-o <dir>]`: Writes the Gradle project of an Android app (#387, `docs/MOBILE.md`).
- `mge pack [<assets-dir>] [-o <file>]` / `mge pack --list <file>`: Packs the assets folder into one archive (`assets.pak`, #219).
- `mge capture`: Runs the game offscreen and saves chosen frames as PNG + JSON (`MGE_CAPTURE`, #357).
- `mge snapshot`: Compares captured frames with golden images listed in `snapshots.json` (#358).
- `mge inspect`: Runs the game with `MGE_INSPECT` and summarizes its world, profiler and render stats (#360).
- `mge crash`: Prints a crash report with the functions and lines of its stack, from `addr2line` (#539).
- `mge replay`: Records a run of the game, or plays one again and tells if it did the same (#537).
- `mge validate`: Checks scenes, prefabs, Yarn dialogue, localization CSVs and asset packs; JSON-lines errors (#359).
- `mge doctor`: Verifies development environment prerequisites and tools.

## Architecture

- `Process.h` / `Process.cpp`: Fork/execvp-based process runner preventing shell injection.
- `Colors.h`: ANSI terminal colors with automatic TTY and `NO_COLOR` detection.
- `Project.h` / `Project.cpp`: Project metadata and detection, template interpolation, name validation.
- `wizard/WizardModel.h` / `WizardModel.cpp`: Pure headless model for the interactive project wizard, state navigation, file tree planning, and snapshot testing.
- `wizard/TerminalView.h` / `TerminalView.cpp`: Thin ANSI terminal view layer handling raw termios mode, keyboard events, and live validation rendering.
- `Doctor.h` / `Doctor.cpp`: Diagnostics checks for C++17 compiler, CMake, Ninja, SDL3, glslang, Vulkan loader + ICD, GLM.
- `Commands.h` / `Commands.cpp`: Subcommand implementations.
- `FontTools.h` / `FontTools.cpp`: `mge font`, fonts that are sharp at any size (#533), with msdfgen and stb_truetype.
- `LipSyncTools.h` / `LipSyncTools.cpp`: `mge lipsync`, from a recorded voice to visemes (#542), with `analyseSpeech` of `mge_synth` and stb_vorbis.
- `Main.cpp`: CLI entry point.
