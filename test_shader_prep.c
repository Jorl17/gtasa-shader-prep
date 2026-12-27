/* Runs the add-on with a real device of Direct3D 9 in a window that is never shown.   test_shader_prep.exe <AppRecipes.ShaderPrep.asi> <a .psfx file> [pure]
 * With "pure" the device has the mode that the game uses.
 * The program is linked to the address of the game, so that the add-on finds the variables of the game here. */
#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <stdio.h>
#include <stdlib.h>
#include "shaders.h"
static char g_memory[0x900000];
#define PUT(type, at, value) (*(volatile type *)(uintptr_t)(at) = (value))
static int failed;
static void check(int ok, const char *what) { printf("%s  %s\n", ok ? "ok    " : "FAILED", what); fflush(stdout); failed += !ok; }
static double ms(void) { LARGE_INTEGER f, t; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t); return (double)t.QuadPart * 1000 / (double)f.QuadPart; }
/* The device must report what we set, also in the mode of the game. */
static int textures_ok(IDirect3DDevice9 *device) {
    IDirect3DTexture9 *t = NULL;
    IDirect3DBaseTexture9 *got = NULL;
    DWORD srgb = 0, func = 0;
    IDirect3DDevice9_CreateTexture(device, 8, 8, 1, 0, D3DFMT_DXT1, D3DPOOL_DEFAULT, &t, NULL);
    IDirect3DDevice9_SetTexture(device, 3, (IDirect3DBaseTexture9 *)t);
    IDirect3DDevice9_SetSamplerState(device, 3, D3DSAMP_SRGBTEXTURE, 1);
    IDirect3DDevice9_SetRenderState(device, D3DRS_ALPHAFUNC, D3DCMP_GREATER);
    IDirect3DDevice9_GetTexture(device, 3, &got);
    IDirect3DDevice9_GetSamplerState(device, 3, D3DSAMP_SRGBTEXTURE, &srgb);
    IDirect3DDevice9_GetRenderState(device, D3DRS_ALPHAFUNC, &func);
    return t && got == (IDirect3DBaseTexture9 *)t && srgb == 1 && func == D3DCMP_GREATER;
}

int main(int argc, char **argv) {
    if (argc < 3 || (uintptr_t)g_memory > 0xC00000 || (uintptr_t)g_memory + sizeof g_memory < 0xC98000) return printf("linked to another address: %p\n", (void *)g_memory), 2;
    HWND window = CreateWindowA("STATIC", "", WS_POPUP, 0, 0, 64, 64, NULL, NULL, NULL, NULL);
    IDirect3D9 *d3d = Direct3DCreate9(D3D_SDK_VERSION);
    D3DPRESENT_PARAMETERS pp = {.BackBufferWidth = 64, .BackBufferHeight = 64, .BackBufferFormat = D3DFMT_A8R8G8B8, .BackBufferCount = 1, .SwapEffect = D3DSWAPEFFECT_DISCARD, .hDeviceWindow = window, .Windowed = TRUE, .PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE};
    IDirect3DDevice9 *device = NULL;
    check(d3d && SUCCEEDED(IDirect3D9_CreateDevice(d3d, 0, D3DDEVTYPE_HAL, window, D3DCREATE_HARDWARE_VERTEXPROCESSING | (argc > 3 ? D3DCREATE_PUREDEVICE : 0), &pp, &device)), "Direct3D has a device");
    if (!device) return 1;
    void *wrapper[2] = {g_memory, device}; /* as the object of Proper Shaders */
    PUT(int, 0xC8D4C0, 7);
    PUT(void *, 0xC97C28, wrapper);
    check(LoadLibraryA(argv[1]) != NULL, "the add-on loads");
    Sleep(1500);
    double start = ms(), longest = 0;
    int frames = 0;
    for (; frames < 4000 && ms() - start < 25000; frames++) {
        double a = ms();
        IDirect3DDevice9_Clear(device, 0, NULL, D3DCLEAR_TARGET, 0, 1, 0);
        IDirect3DDevice9_Present(device, NULL, NULL, NULL, NULL);
        a = ms() - a;
        if (a > longest) longest = a;
        if (frames > 60 && a < 5) break;
    }
    printf("        %d frames, %.0f ms, the longest %.0f ms\n", frames, ms() - start, longest);
    PUT(int, 0xC8D4C0, 9);
    FILE *f = fopen(argv[2], "rb");
    static uint8_t b[1 << 22];
    size_t size = f ? fread(b, 1, sizeof b, f) : 0;
    int same = 1, count = 0;
    double most = 0;
    for (size_t at = 0; at + 16 < size;) {
        int kind = shader_kind(b + at, size - at);
        size_t n = kind < 0 ? 0 : shader_size(b + at, size - at);
        if (n) {
            uint32_t *copy = malloc(n);
            memcpy(copy, b + at, n);
            IUnknown *x = NULL, *y = NULL;
            double a = ms();
            for (int i = 0; i < 2; i++)
                if (kind == VERTEX) IDirect3DDevice9_CreateVertexShader(device, (DWORD *)copy, (IDirect3DVertexShader9 **)(i ? &y : &x));
                else IDirect3DDevice9_CreatePixelShader(device, (DWORD *)copy, (IDirect3DPixelShader9 **)(i ? &y : &x));
            a = ms() - a;
            if (a > most) most = a;
            same &= x && x == y;
            if (x) IUnknown_Release(x);
            if (y) IUnknown_Release(y);
            free(copy);
            count++;
        }
        at += n ? n : 1;
    }
    printf("        %d shaders asked for, the longest took %.2f ms\n", count, most);
    check(count > 0 && same, "the game gets the prepared shaders");
    check(most < 5, "and it does not wait for them");
    static const DWORD other[] = {0xFFFF0200, 0x05000051, 0xA00F0000, 0x3F800000, 0, 0, 0x3F800000, 0x02000001, 0x800F0800, 0xA0E40000, 0x0000FFFF};
    IDirect3DPixelShader9 *own = NULL;
    check(SUCCEEDED(IDirect3DDevice9_CreatePixelShader(device, other, &own)) && own, "a shader that is not in the files works as before");
    IDirect3DDevice9_SetPixelShader(device, own);
    IDirect3DDevice9_SetFVF(device, D3DFVF_XYZRHW);
    float triangle[3][4] = {{0, 0, 0, 1}, {64, 0, 0, 1}, {0, 64, 0, 1}};
    IDirect3DDevice9_BeginScene(device);
    check(SUCCEEDED(IDirect3DDevice9_DrawPrimitiveUP(device, D3DPT_TRIANGLELIST, 1, triangle, 16)), "drawing works");
    IDirect3DDevice9_EndScene(device);
    IDirect3DPixelShader9_Release(own);
    IDirect3DDevice9_SetPixelShader(device, NULL);
    pp.BackBufferWidth = 96;
    void *before = (*(void ***)device)[92];
    check(SUCCEEDED(IDirect3DDevice9_Reset(device, &pp)), "the game can still change its resolution");
    check((*(void ***)device)[92] == before, "and our functions are still in the device after that");
    IDirect3DStateBlock9 *block = NULL, *all = NULL;
    IDirect3DDevice9_BeginStateBlock(device);
    IDirect3DDevice9_SetRenderState(device, D3DRS_ZENABLE, 0);
    IDirect3DDevice9_SetVertexShader(device, NULL);
    IDirect3DDevice9_EndStateBlock(device, &block);
    check(block && (*(void ***)device)[92] == before, "and after a state block was recorded");
    IDirect3DDevice9_CreateStateBlock(device, D3DSBT_ALL, &all);
    check(all && (*(void ***)device)[92] == before, "and after a state block was created");
    IDirect3DDevice9_CreatePixelShader(device, other, &own);
    /* draw with a shader of the file, so that the add-on learns a way */
    static const DWORD plain[] = {0xFFFE0200, 0x0200001F, 0x80000000, 0x900F0000, 0x02000001, 0xC00F0000, 0x90E40000, 0x0000FFFF};
    IDirect3DVertexShader9 *vertex = NULL;
    IDirect3DDevice9_CreateVertexShader(device, plain, &vertex);
    static const D3DVERTEXELEMENT9 elements[] = {{0, 0, D3DDECLTYPE_FLOAT4, 0, D3DDECLUSAGE_POSITION, 0}, D3DDECL_END()};
    IDirect3DVertexDeclaration9 *arrangement = NULL;
    IDirect3DDevice9_CreateVertexDeclaration(device, elements, &arrangement);
    IDirect3DTexture9 *into = NULL;
    IDirect3DSurface9 *surface = NULL, *back = NULL, *now = NULL;
    IDirect3DDevice9_CreateTexture(device, 32, 32, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A16B16G16R16F, D3DPOOL_DEFAULT, &into, NULL);
    IDirect3DTexture9_GetSurfaceLevel(into, 0, &surface);
    IDirect3DDevice9_GetRenderTarget(device, 0, &back);
    int drawn = 1;
    for (int i = 0; i < 40; i++) {
        IDirect3DDevice9_BeginScene(device);
        IDirect3DDevice9_SetRenderTarget(device, 0, i & 1 ? surface : back);
        IDirect3DDevice9_SetRenderState(device, D3DRS_ALPHATESTENABLE, i >> 1 & 1);
        IDirect3DDevice9_SetVertexDeclaration(device, arrangement);
        IDirect3DDevice9_SetVertexShader(device, vertex);
        IDirect3DDevice9_SetPixelShader(device, own);
        drawn &= SUCCEEDED(IDirect3DDevice9_DrawPrimitiveUP(device, D3DPT_TRIANGLELIST, 1, triangle, 16));
        IDirect3DDevice9_SetRenderTarget(device, 0, back);
        IDirect3DDevice9_EndScene(device);
        IDirect3DDevice9_Present(device, NULL, NULL, NULL, NULL);
    }
    DWORD state = 9;
    IDirect3DDevice9_GetRenderTarget(device, 0, &now);
    IDirect3DDevice9_GetRenderState(device, D3DRS_ALPHATESTENABLE, &state);
    check(drawn && now == back && state == 1 && textures_ok(device), "drawing with shaders works, and the states of the game are as it left them");
    Sleep(3600);
    printf("%d failed\n", failed);
    fflush(stdout);
    ExitProcess((UINT)failed);
}
