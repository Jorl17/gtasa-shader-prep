#!/bin/sh
# Builds AppRecipes.ShaderPrep.asi. The 32-bit clang of llvm-mingw must be in PATH.
set -e
cd "$(dirname "$0")"
i686-w64-mingw32-clang -O2 -Wall -Wextra -Werror -shared -static -s -o AppRecipes.ShaderPrep.asi shader_prep.c
i686-w64-mingw32-clang -O1 -Wall -Wextra -static -Wl,--image-base,0x400000 -Wl,--disable-dynamicbase -o test_shader_prep.exe test_shader_prep.c -ld3d9 -lgdi32
