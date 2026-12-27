/* AppRecipes.ShaderPrep.asi 1.1.2: prepares the shaders of the game before it needs them.
 *
 * Proper Shaders creates a shader when it draws with it for the first time. The game then stands still, because the driver of the graphics card
 * finishes everything it had to do and compiles the shader. We create all of them while the menu and the loading screen are shown, some in each
 * frame. When Proper Shaders asks for one later, it gets the finished one. Two shaders with the same code are the same, so nothing looks different.
 *
 * Creating a shader is only the beginning. The driver compiles it when something is drawn with it, and again for another kind of picture to draw
 * into or another arrangement of the vertices. So we write down every combination that the game draws with (ways.h), and at the next start we
 * draw one triangle without a size with each of them, into small pictures that nobody sees.
 *
 * AppRecipes.ShaderPrep.log, next to the .asi, contains how many shaders are ready and how long it took, and then every shader and every draw
 * during the game for which the driver needed a long time. */

#define COBJMACROS
#include <windows.h>
#include "plugin_log.h"
#include "shaders.h"
#include <d3d9.h>
#include <stdlib.h>

#define VERSION "1.1.2"
#define GAME_DEVICE 0xC97C28u
#define GAME_STATE 0xC8D4C0u
#define PLAYING 9
#define BUDGET_MS 25.0
#define LONG_MS 15.0
#define MOST_LINES 400
#define TABLE_SIZE 8192
enum { SLOT_PRESENT = 17, SLOT_DRAW = 81, SLOT_DRAW_INDEXED = 82, SLOT_DRAW_UP = 83, SLOT_DRAW_INDEXED_UP = 84, SLOT_CREATE_VERTEX = 91, SLOT_CREATE_PIXEL = 106 };

typedef struct { uint64_t hash; const uint8_t *code; size_t size; IUnknown *shader; int kind; } Shader;
typedef HRESULT(WINAPI *Create)(IDirect3DDevice9 *, const DWORD *, IUnknown **);
typedef HRESULT(WINAPI *Present)(IDirect3DDevice9 *, const RECT *, const RECT *, HWND, const RGNDATA *);
typedef HRESULT(WINAPI *Draw)(IDirect3DDevice9 *, D3DPRIMITIVETYPE, UINT, UINT);
typedef HRESULT(WINAPI *DrawIndexed)(IDirect3DDevice9 *, D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT);
typedef HRESULT(WINAPI *DrawUp)(IDirect3DDevice9 *, D3DPRIMITIVETYPE, UINT, const void *, UINT);
typedef HRESULT(WINAPI *DrawIndexedUp)(IDirect3DDevice9 *, D3DPRIMITIVETYPE, UINT, UINT, UINT, const void *, D3DFORMAT, const void *, UINT);

static char g_log[MAX_PATH], g_folder[MAX_PATH];
static Shader *g_shaders;
static int g_count, g_room, g_done, g_failed, g_lines;
static int g_table[TABLE_SIZE]; /* hash -> number of the shader plus 1 */
static IDirect3DDevice9 *g_device;
static double g_spent;
static Create g_create[KINDS];
static Present g_present;
static Draw g_draw;
static DrawIndexed g_draw_indexed;
static DrawUp g_draw_up;
static DrawIndexedUp g_draw_indexed_up;

static void log_line(const char *format, ...) {
    va_list args;
    va_start(args, format);
    plugin_log_v(g_log, format, args);
    va_end(args);
}

static double now_ms(void) {
    static LARGE_INTEGER frequency;
    LARGE_INTEGER now;
    if (!frequency.QuadPart) QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&now);
    return (double)now.QuadPart * 1000 / (double)frequency.QuadPart;
}

static int playing(void) { return *(const volatile int *)GAME_STATE == PLAYING; }

static void slow(const char *what, double ms, uint64_t hash) {
    if (ms >= LONG_MS && playing() && g_lines < MOST_LINES && ++g_lines) log_line("%s took %.0f ms, shader %08X%08X", what, ms, (unsigned)(hash >> 32), (unsigned)hash);
}

/* ------------------------------------------------------------------------------------------------------------------------ the list */

static int find(int kind, uint64_t hash, const uint8_t *code, size_t size) {
    for (unsigned at = (unsigned)hash % TABLE_SIZE; g_table[at]; at = (at + 1) % TABLE_SIZE) {
        const Shader *s = &g_shaders[g_table[at] - 1];
        if (s->hash == hash && s->kind == kind && s->size == size && !memcmp(s->code, code, size)) return g_table[at] - 1;
    }
    return -1;
}

static void add(int kind, const uint8_t *code, size_t size) {
    uint64_t hash = hash_of(code, size);
    if (find(kind, hash, code, size) >= 0 || g_count >= TABLE_SIZE / 2) return;
    if (g_count == g_room) {
        Shader *more = realloc(g_shaders, sizeof *more * (size_t)(g_room = g_room ? g_room * 2 : 1024));
        if (!more) return;
        g_shaders = more;
    }
    g_shaders[g_count] = (Shader){hash, code, size, NULL, kind};
    unsigned at = (unsigned)hash % TABLE_SIZE;
    while (g_table[at]) at = (at + 1) % TABLE_SIZE;
    g_table[at] = ++g_count;
}

/* The files stay in memory, because the list has pointers into them. */
static void read_file(const char *path) {
    HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) return;
    DWORD size = GetFileSize(file, NULL), got = 0;
    uint8_t *bytes = size && size < (64u << 20) ? malloc(size) : NULL;
    if (bytes && ReadFile(file, bytes, size, &got, NULL) && got == size)
        for (size_t at = 0; at + 16 < size;) {
            int kind = shader_kind(bytes + at, size - at);
            size_t length = kind < 0 ? 0 : shader_size(bytes + at, size - at);
            if (length) add(kind, bytes + at, length);
            at += length ? length : 1;
        }
    CloseHandle(file);
}

static void read_all(void) {
    char pattern[MAX_PATH + 16], path[MAX_PATH * 2];
    WIN32_FIND_DATAA f;
    snprintf(pattern, sizeof pattern, "%s*.psfx", g_folder);
    HANDLE list = FindFirstFileA(pattern, &f);
    if (list == INVALID_HANDLE_VALUE) return;
    do {
        snprintf(path, sizeof path, "%s%s", g_folder, f.cFileName);
        read_file(path);
    } while (FindNextFileA(list, &f));
    FindClose(list);
}

/* ------------------------------------------------------------------------------------------------------------------------ creating */

static void prepare(double budget) {
    double start = now_ms();
    if (g_done >= g_count) return;
    while (g_done < g_count && now_ms() - start < budget) {
        Shader *s = &g_shaders[g_done++];
        if (FAILED(g_create[s->kind](g_device, (const DWORD *)(const void *)s->code, &s->shader))) s->shader = NULL, g_failed++;
    }
    g_spent += now_ms() - start;
    if (g_done >= g_count) log_line("%d shaders are ready after %.0f ms, %d could not be created%s.", g_count - g_failed, g_spent, g_failed, playing() ? ", and the last ones during the game" : "");
}

static HRESULT create(int kind, IDirect3DDevice9 *device, const DWORD *code, IUnknown **out) {
    const uint8_t *bytes = (const uint8_t *)code;
    size_t size = device == g_device && code && out && shader_kind(bytes, 16) == kind ? shader_size(bytes, 1u << 20) : 0;
    uint64_t hash = size ? hash_of(bytes, size) : 0;
    int n = size ? find(kind, hash, bytes, size) : -1;
    if (n >= 0 && g_shaders[n].shader) {
        IUnknown_AddRef(*out = g_shaders[n].shader);
        return D3D_OK;
    }
    double start = now_ms();
    HRESULT result = g_create[kind](device, code, out);
    slow(kind == PIXEL ? "Creating a pixel shader that was not prepared" : "Creating a vertex shader that was not prepared", now_ms() - start, hash);
    return result;
}

static HRESULT WINAPI create_vertex(IDirect3DDevice9 *device, const DWORD *code, IUnknown **out) { return create(VERTEX, device, code, out); }
static HRESULT WINAPI create_pixel(IDirect3DDevice9 *device, const DWORD *code, IUnknown **out) { return create(PIXEL, device, code, out); }

static void *change(void **slot, void *ours) {
    DWORD protection;
    void *before = *slot;
    if (!VirtualProtect(slot, sizeof *slot, PAGE_EXECUTE_READWRITE, &protection)) return NULL;
    *slot = ours;
    VirtualProtect(slot, sizeof *slot, protection, &protection);
    return before;
}

static int in_direct3d(const void *at) {
    HMODULE module = NULL, d3d9 = GetModuleHandleA("d3d9.dll");
    return d3d9 && GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)at, &module) && module == d3d9;
}

/* The functions of the device that we replace. Direct3D writes its own functions back into the table when the resolution changes and
 * when a state block has been recorded, so we put ours in again after that. We leave a place alone when the function of another program is in it. */
typedef struct { int slot; void *ours; void **before; } Hook;

static void put_in(void **functions, const Hook *hooks, int count) {
    for (int i = 0; i < count; i++) {
        void **slot = &functions[hooks[i].slot];
        if (*slot == hooks[i].ours || (*hooks[i].before && !in_direct3d(*slot))) continue;
        *hooks[i].before = *slot;
        change(slot, hooks[i].ours);
    }
}

static void put_in_all(void **functions);

/* 1 when Direct3D has written back exactly the functions that we replaced. While a state block is being recorded, others are in the table. */
static int all_gone(void **functions, const Hook *hooks, int count) {
    for (int i = 0; i < count; i++)
        if (functions[hooks[i].slot] != *hooks[i].before) return 0;
    return 1;
}

#include "ways.h"

/* The pixel shader that is set now, for the log. */
static uint64_t current(IDirect3DDevice9 *device) {
    IDirect3DPixelShader9 *shader = NULL;
    uint64_t hash = 0;
    if (FAILED(IDirect3DDevice9_GetPixelShader(device, &shader)) || !shader) return 0;
    for (int i = 0; i < g_count && !hash; i++)
        if (g_shaders[i].shader == (IUnknown *)shader) hash = g_shaders[i].hash;
    IDirect3DPixelShader9_Release(shader);
    return hash;
}

#define TIMED(call)                                                       \
    if (g_changed) remember(device);                                      \
    double start = now_ms();                                              \
    HRESULT result = call;                                                \
    double ms = now_ms() - start;                                         \
    if (ms >= LONG_MS) slow("Drawing", ms, current(device));              \
    return result;

static HRESULT WINAPI draw(IDirect3DDevice9 *device, D3DPRIMITIVETYPE type, UINT first, UINT count) { TIMED(g_draw(device, type, first, count)) }
static HRESULT WINAPI draw_indexed(IDirect3DDevice9 *device, D3DPRIMITIVETYPE type, INT base, UINT low, UINT vertices, UINT first, UINT count) {
    TIMED(g_draw_indexed(device, type, base, low, vertices, first, count))
}
static HRESULT WINAPI draw_up(IDirect3DDevice9 *device, D3DPRIMITIVETYPE type, UINT count, const void *vertices, UINT stride) { TIMED(g_draw_up(device, type, count, vertices, stride)) }
static HRESULT WINAPI draw_indexed_up(IDirect3DDevice9 *device, D3DPRIMITIVETYPE type, UINT low, UINT vertices, UINT count, const void *indices, D3DFORMAT format, const void *data, UINT stride) {
    TIMED(g_draw_indexed_up(device, type, low, vertices, count, indices, format, data, stride))
}

static HRESULT WINAPI present(IDirect3DDevice9 *device, const RECT *a, const RECT *b, HWND window, const RGNDATA *region) {
    if (device == g_device) {
        prepare(BUDGET_MS);
        if (g_done >= g_count) draw_ways(device);
    }
    return g_present(device, a, b, window, region);
}

static const Hook DRAWING[] = {{SLOT_CREATE_VERTEX, (void *)create_vertex, (void **)&g_create[VERTEX]}, {SLOT_CREATE_PIXEL, (void *)create_pixel, (void **)&g_create[PIXEL]},
                               {SLOT_DRAW, (void *)draw, (void **)&g_draw}, {SLOT_DRAW_INDEXED, (void *)draw_indexed, (void **)&g_draw_indexed},
                               {SLOT_DRAW_UP, (void *)draw_up, (void **)&g_draw_up}, {SLOT_DRAW_INDEXED_UP, (void *)draw_indexed_up, (void **)&g_draw_indexed_up},
                               {SLOT_PRESENT, (void *)present, (void **)&g_present}};
enum { DRAWING_COUNT = sizeof DRAWING / sizeof *DRAWING };

static void put_in_all(void **functions) {
    put_in(functions, STATE_HOOKS, STATE_HOOK_COUNT);
    put_in(functions, DRAWING, DRAWING_COUNT);
}

static int can_read(const void *at, size_t size) {
    MEMORY_BASIC_INFORMATION m;
    return at && VirtualQuery(at, &m, sizeof m) && m.State == MEM_COMMIT && !(m.Protect & (PAGE_NOACCESS | PAGE_GUARD)) && (const uint8_t *)at + size <= (const uint8_t *)m.BaseAddress + m.RegionSize;
}

/* The device of the game can be an object of Proper Shaders with the device of Direct3D behind it, in its second word. */
static IDirect3DDevice9 *real_device(void) {
    void **device = *(void **volatile *)GAME_DEVICE;
    for (int i = 0; i < 4 && can_read(device, 8); i++) {
        void **functions = device[0];
        if (can_read(functions, 119 * sizeof(void *)) && in_direct3d(functions[SLOT_CREATE_PIXEL])) return (IDirect3DDevice9 *)device;
        device = device[1];
    }
    return NULL;
}

static DWORD WINAPI wait_for_device(LPVOID unused) {
    (void)unused;
    for (int i = 0; i < 3000 && !g_device; i++) {
        Sleep(100);
        IDirect3DDevice9 *device = real_device();
        if (!device) continue;
        void **functions = *(void ***)device;
        read_all();
        read_ways();
        log_line(VERSION " on. %d different shaders in the files of Proper Shaders.", g_count);
        g_device = device;
        watch_states();
        put_in_all(functions);
    }
    if (!g_device) log_line(VERSION " off: we did not find the device of Direct3D.");
    while (g_device) {
        for (int i = 0; i < 30; i++) {
            Sleep(100);
            void **functions = *(void ***)g_device;
            if (all_gone(functions, STATE_HOOKS, STATE_HOOK_COUNT) && all_gone(functions, DRAWING, DRAWING_COUNT)) put_in_all(functions);
        }
        write_ways();
    }
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(self);
    DWORD n = GetModuleFileNameA(self, g_log, MAX_PATH);
    char *dot = strrchr(g_log, '.'), *name = strrchr(g_log, '\\');
    if (!n || n >= MAX_PATH || !dot || !name) return TRUE;
    snprintf(g_folder, sizeof g_folder, "%.*s\\..\\Proper Shaders\\resources\\shaders\\", (int)(name - g_log), g_log);
    strcpy(dot, ".log");
    HANDLE thread = CreateThread(NULL, 0, wait_for_device, NULL, 0, NULL);
    if (thread) CloseHandle(thread);
    return TRUE;
}
