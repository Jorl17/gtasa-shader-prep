# Shader Preparation

Makes the short pauses go away that happen with [SA Proper Shaders](https://www.patreon.com/djjr) when something is drawn for the first time. The shaders are prepared while you see the menu and the loading screen.

This is one part of [my custom GTA San Andreas mod set](https://github.com/Jorl17/gtasa-mods), the way in which I play the game.

## What you need

- GTA San Andreas **1.0 US** (`gta_sa.exe`). If you have the Steam or the Rockstar version, downgrade it to 1.0 US first.
- [Mod Loader](https://github.com/thelink2012/modloader) and an [ASI loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader).
- [SA Proper Shaders](https://www.patreon.com/djjr) 12-26 by Junior_Djjr and Jéssica Natália.
- [llvm-mingw](https://github.com/mstorsjo/llvm-mingw), to build the add-on. There is no finished file to download yet.

## Install

1. Install everything under "What you need".
2. Download this repository and build the add-on, see [Build and tests](#build-and-tests). You get the file `AppRecipes.ShaderPrep.asi`.
3. Close the game. Make a new folder in `modloader`, for example `modloader/Shader Preparation`, and copy `AppRecipes.ShaderPrep.asi` into it. The folder must be directly in `modloader`, next to the folder `Proper Shaders`, which must have exactly this name.
4. Start the game. Then open `AppRecipes.ShaderPrep.log`, which is in the same folder. A line that starts with `1.1.2 on` contains the number of shaders that were found. When it is 0, the folder of [Proper Shaders](https://www.patreon.com/djjr) has another name, see step 3. The first game after the installation still has some pauses, because the add-on first has to record what is drawn.

To remove the add-on, delete that folder. It also contains the file with the recorded combinations.

I normally install my whole game with [App Recipes](https://github.com/Jorl17/app-recipes), my personal installer. You do not need it here.

## How it works

**The problem.** [Proper Shaders](https://www.patreon.com/djjr) creates a shader when something is drawn with it for the first time. The driver of the graphics card then finishes all its other work and compiles the shader, and the game stands still.

**Creating the shaders early.** We find all shaders in the `.psfx` files of [Proper Shaders](https://www.patreon.com/djjr) and create them while the menu and the loading screen are shown, some in each frame. When [Proper Shaders](https://www.patreon.com/djjr) asks for one later, it gets the finished one. It has the same code, so nothing looks different.

**Drawing with them once.** The driver finishes a shader only when something is drawn with it, and again for each new combination with the kind of picture and the layout of the points. While you play, we write each new combination to the file `AppRecipes.ShaderPrep.ways`. At the next start, we draw one triangle without a size for each of them, into small pictures that nobody sees. The code for this is in `ways.h`.

The log also contains each shader and each draw during the game that took 15 milliseconds or longer.

### Addresses in gta_sa.exe 1.0 US

We read, call or change these addresses:

| Address | Name in the source | What it is |
|---|---|---|
| `0xC8D4C0` | `GAME_STATE` | gGameState, 9 while you play |
| `0xC97C28` | `GAME_DEVICE` | the Direct3D device of the game |

## Build and tests

Put the `bin` folder of [llvm-mingw](https://github.com/mstorsjo/llvm-mingw) in `PATH` and run this in a shell such as [Git Bash](https://git-scm.com/downloads):

    sh build.sh

`build.sh` builds the add-on and `test_shader_prep.exe`.

Both tests need `.psfx` files from your own copy of [Proper Shaders](https://www.patreon.com/djjr), in `resources/shaders`:

- `test_shader_prep.exe <AppRecipes.ShaderPrep.asi> <a .psfx file> [pure]` runs the add-on with Direct3D 9 on your graphics card, in a window that is never shown. With `pure`, the device has the mode that the game uses.
- `test_files.exe <.psfx files>` counts the shaders in the files. Build it like this:

      i686-w64-mingw32-clang -O1 -static -o test_files.exe test_files.c

## Licence

GNU General Public License, version 3, see [LICENSE](LICENSE). GTA San Andreas belongs to Rockstar Games, and the other mods belong to their authors. This project has no connection to them.
