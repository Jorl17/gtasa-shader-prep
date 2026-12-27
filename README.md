# Shader Preparation

Prepares shaders before the game needs them, so that it does not stand still when something is drawn for the first time.

An add-on for GTA San Andreas. It is part of [my custom GTA San Andreas mod set](https://github.com/Jorl17/gtasa-mods), the way in which I play the game. That repository lists all the parts.

## What you need

- GTA San Andreas **1.0 US** (`gta_sa.exe`). Other versions have other addresses, and Steam and Rockstar copies must be downgraded first.
- [Mod Loader](https://github.com/thelink2012/modloader) and an [ASI loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader).
- [SA Proper Shaders](https://www.patreon.com/djjr) 12-26 by Junior_Djjr and Jéssica Natália.

## Install

1. Install everything under "What you need".
2. Build the add-on, see "Build". There are no ready builds here yet.
3. Close the game and put the `.asi` file into a new folder in `modloader`, for example `modloader/Shader Preparation/`.
4. Start the game. The `.log` file next to the add-on says whether it works. To remove the add-on, delete the file again.

I install my own setup with [App Recipes](https://github.com/Jorl17/app-recipes), my personal tool that puts a whole modded game together from a recipe. You do not need it for this add-on.

## How it works

AppRecipes.ShaderPrep.asi 1.1.2: prepares the shaders of the game before it needs them.

Proper Shaders creates a shader when it draws with it for the first time. The game then stands still, because the driver of the graphics card
finishes everything it had to do and compiles the shader. We create all of them while the menu and the loading screen are shown, some in each
frame. When Proper Shaders asks for one later, it gets the finished one. Two shaders with the same code are the same, so nothing looks different.

Creating a shader is only the beginning. The driver compiles it when something is drawn with it, and again for another kind of picture to draw
into or another arrangement of the vertices. So we write down every combination that the game draws with (ways.h), and at the next start we
draw one triangle without a size with each of them, into small pictures that nobody sees.

AppRecipes.ShaderPrep.log, next to the .asi, contains how many shaders are ready and how long it took, and then every shader and every draw
during the game for which the driver needed a long time.

## Addresses

What we read, call or change in `gta_sa.exe` 1.0 US, with the names from the source:

| Address | Name | |
|---|---|---|
| `0xC8D4C0` | `GAME_STATE` |  |
| `0xC97C28` | `GAME_DEVICE` |  |

## Build

`sh build.sh`, with the `bin` folder of [llvm-mingw](https://github.com/mstorsjo/llvm-mingw) (i686) in `PATH`.

Tests: `test_files.c`, `test_shader_prep.c`. The comment at the top of each one says how to run it.

## Licence

GNU General Public License, version 3, see [LICENSE](LICENSE). GTA San Andreas belongs to Rockstar Games, and the other mods to their authors. This project has no connection to them.
