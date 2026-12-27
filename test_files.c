/* Counts the shaders in the files of Proper Shaders.   test_files.exe <files> */
#include "shaders.h"
#include <stdio.h>
#include <stdlib.h>
int main(int argc, char **argv) {
    int count[KINDS] = {0}, bad = 0;
    for (int i = 1; i < argc; i++) {
        FILE *f = fopen(argv[i], "rb");
        if (!f) continue;
        fseek(f, 0, SEEK_END); long size = ftell(f); rewind(f);
        uint8_t *b = malloc((size_t)size); size_t got = fread(b, 1, (size_t)size, f); fclose(f);
        for (size_t at = 0; at + 16 < got;) {
            int kind = shader_kind(b + at, got - at);
            size_t n = kind < 0 ? 0 : shader_size(b + at, got - at);
            if (n) count[kind]++; else if (kind >= 0) bad++;
            at += n ? n : 1;
        }
        free(b);
    }
    printf("vertex %d, pixel %d, without an end %d\n", count[VERTEX], count[PIXEL], bad);
    return bad;
}
