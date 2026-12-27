/* Finds the shaders in the .psfx files of Proper Shaders. They are in there as Direct3D 9 code, one after the other, with a table that we do
 * not need: each shader starts with its version and a comment with its constants (CTAB), and ends with 0x0000FFFF. */
#pragma once
#include <stdint.h>
#include <string.h>

enum { VERTEX = 0, PIXEL = 1, KINDS = 2 };
#define END_OF_SHADER 0x0000FFFFu
#define COMMENT 0xFFFEu
#define CONSTANTS 0x42415443u /* "CTAB" */

static uint32_t word_at(const uint8_t *p) {
    uint32_t w;
    memcpy(&w, p, sizeof w);
    return w;
}

/* The size of the shader at p in bytes, or 0. Every instruction of shader model 2 and 3 has its length in bits 24 to 27, a comment in 16 to 30. */
static size_t shader_size(const uint8_t *p, size_t room) {
    size_t at = 4;
    while (at + 4 <= room) {
        uint32_t w = word_at(p + at);
        if (w == END_OF_SHADER) return at + 4;
        if ((w & 0xFFFF) == COMMENT) at += 4 + 4 * (size_t)(w >> 16 & 0x7FFF);
        else if (w & 0x80000000u) return 0;
        else at += 4 + 4 * (size_t)(w >> 24 & 0xF);
    }
    return 0;
}

/* VERTEX, PIXEL or -1. */
static int shader_kind(const uint8_t *p, size_t room) {
    if (room < 16) return -1;
    uint32_t version = word_at(p);
    int kind = version >> 16 == 0xFFFE ? VERTEX : version >> 16 == 0xFFFF ? PIXEL : -1;
    uint32_t model = version >> 8 & 0xFF;
    if (kind < 0 || (model != 2 && model != 3) || (word_at(p + 4) & 0xFFFF) != COMMENT || word_at(p + 8) != CONSTANTS) return -1;
    return kind;
}

__attribute__((unused)) static uint64_t hash_of(const uint8_t *p, size_t size) {
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < size; i++) h = (h ^ p[i]) * 1099511628211ull;
    return h;
}
