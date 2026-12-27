/* The ways in which the game draws: vertex shader, pixel shader, arrangement of the vertices, kinds of pictures that it draws into and reads
 * from, and the states that change the compiled shader. We learn them during the game and keep them in AppRecipes.ShaderPrep.ways, together
 * with the code of the shaders. This file belongs to shader_prep.c. */
#pragma once

#define WAYS_MARK 0x31594157u /* "WAY1" */
#define TARGETS 4
#define SAMPLERS 16
#define MOST_ELEMENTS (MAXD3DDECLLENGTH + 1)
#define MOST_WAYS 6000
#define SEEN_SIZE 32768
#define WAY_BUDGET_MS 60.0
#define REST_BUDGET_MS 20000.0
#define SMALL 16

static const D3DRENDERSTATETYPE STATES[] = {D3DRS_ALPHATESTENABLE, D3DRS_ALPHAFUNC, D3DRS_FOGENABLE, D3DRS_FOGTABLEMODE, D3DRS_FOGVERTEXMODE, D3DRS_RANGEFOGENABLE, D3DRS_CLIPPLANEENABLE,
                                            D3DRS_POINTSPRITEENABLE, D3DRS_SRGBWRITEENABLE, D3DRS_ALPHABLENDENABLE, D3DRS_SRCBLEND, D3DRS_DESTBLEND, D3DRS_BLENDOP, D3DRS_COLORWRITEENABLE,
                                            D3DRS_COLORWRITEENABLE1, D3DRS_SHADEMODE, D3DRS_FILLMODE, D3DRS_ZENABLE};
enum { STATE_COUNT = sizeof STATES / sizeof *STATES };
typedef struct { uint32_t type, format, usage, srgb; } Picture;
typedef struct {
    uint64_t shader[KINDS];
    uint32_t targets[TARGETS], depth, states[STATE_COUNT], elements;
    Picture pictures[SAMPLERS];
    D3DVERTEXELEMENT9 element[MOST_ELEMENTS];
} Way;
typedef struct { uint64_t hash; uint32_t kind, size; uint8_t *code; } Code;

static Way *g_ways;
static int g_way_count, g_ways_at_start, g_ways_drawn, g_ways_written, g_code_count, g_code_written, g_learning = 1;
static Code g_codes[4096];
static uint64_t g_seen[SEEN_SIZE], g_known[SEEN_SIZE];
static volatile int g_changed, g_drawing;
static double g_way_ms, g_longest_way;
static const void *g_now[KINDS + 1 + TARGETS + 1]; /* what is set: the shaders, the arrangement, the pictures to draw into, the depth */
static uint32_t g_state_now[256];
static uint8_t g_tracked[256];

/* 1 when the number is new. 0 also when the table is nearly full. */
static int is_new(uint64_t *table, uint64_t hash) {
    unsigned at = (unsigned)(hash ^ hash >> 32) % SEEN_SIZE;
    hash |= 1;
    for (int i = 0; i < 512; i++, at = (at + 1) % SEEN_SIZE) {
        if (table[at] == hash) return 0;
        if (!table[at]) return table[at] = hash, 1;
    }
    return 0;
}

static Code *find_code(uint64_t hash, uint32_t kind) {
    for (int i = 0; i < g_code_count; i++)
        if (g_codes[i].hash == hash && g_codes[i].kind == kind) return &g_codes[i];
    return NULL;
}

static int add_code(uint64_t hash, uint32_t kind, uint32_t size, uint8_t *code) {
    if (find_code(hash, kind)) return free(code), 1;
    if (g_code_count == sizeof g_codes / sizeof *g_codes) return free(code), 0;
    g_codes[g_code_count] = (Code){hash, kind, size, code};
    MemoryBarrier();
    g_code_count++;
    return 1;
}

static uint64_t code_of(IDirect3DDevice9 *device, int kind) {
    IDirect3DVertexShader9 *shader = NULL; /* GetFunction is at the same place in both kinds */
    UINT size = 0;
    uint64_t hash = 0;
    HRESULT result = kind == VERTEX ? IDirect3DDevice9_GetVertexShader(device, &shader) : IDirect3DDevice9_GetPixelShader(device, (IDirect3DPixelShader9 **)&shader);
    if (FAILED(result) || !shader) return 0;
    if (SUCCEEDED(IDirect3DVertexShader9_GetFunction(shader, NULL, &size)) && size) {
        uint8_t *code = malloc(size);
        if (code && SUCCEEDED(IDirect3DVertexShader9_GetFunction(shader, code, &size)) && add_code(hash = hash_of(code, size), (uint32_t)kind, size, code)) (void)0;
        else hash = 0;
    }
    IDirect3DVertexShader9_Release(shader);
    return hash;
}

static uint32_t format_of(IDirect3DSurface9 *surface) {
    D3DSURFACE_DESC d;
    return surface && SUCCEEDED(IDirect3DSurface9_GetDesc(surface, &d)) ? (uint32_t)d.Format : 0;
}

static void look_at_picture(IDirect3DDevice9 *device, DWORD sampler, Picture *p) {
    IDirect3DBaseTexture9 *t = NULL;
    D3DSURFACE_DESC s;
    D3DVOLUME_DESC v;
    DWORD srgb = 0;
    if (FAILED(IDirect3DDevice9_GetTexture(device, sampler, &t)) || !t) return;
    p->type = (uint32_t)IDirect3DBaseTexture9_GetType(t);
    if (p->type == D3DRTYPE_TEXTURE && SUCCEEDED(IDirect3DTexture9_GetLevelDesc((IDirect3DTexture9 *)t, 0, &s))) p->format = (uint32_t)s.Format, p->usage = s.Usage;
    if (p->type == D3DRTYPE_CUBETEXTURE && SUCCEEDED(IDirect3DCubeTexture9_GetLevelDesc((IDirect3DCubeTexture9 *)t, 0, &s))) p->format = (uint32_t)s.Format, p->usage = s.Usage;
    if (p->type == D3DRTYPE_VOLUMETEXTURE && SUCCEEDED(IDirect3DVolumeTexture9_GetLevelDesc((IDirect3DVolumeTexture9 *)t, 0, &v))) p->format = (uint32_t)v.Format, p->usage = v.Usage;
    p->usage &= D3DUSAGE_RENDERTARGET | D3DUSAGE_DEPTHSTENCIL;
    IDirect3DDevice9_GetSamplerState(device, sampler, D3DSAMP_SRGBTEXTURE, &srgb);
    p->srgb = srgb;
    IDirect3DBaseTexture9_Release(t);
}

/* Before a draw, when something was set since the last one. Nearly always we have seen the combination already. */
static void remember(IDirect3DDevice9 *device) {
    g_changed = 0;
    if (!g_learning || g_drawing || device != g_device || !g_now[VERTEX] || !g_now[PIXEL]) return;
    uint64_t h = hash_of((const uint8_t *)g_now, sizeof g_now);
    for (int i = 0; i < STATE_COUNT; i++) h = (h ^ g_state_now[STATES[i]]) * 1099511628211ull;
    if (!is_new(g_seen, h) || g_way_count >= MOST_WAYS) return;
    static Way w;
    memset(&w, 0, sizeof w);
    for (int kind = 0; kind < KINDS; kind++)
        if (!(w.shader[kind] = code_of(device, kind))) return;
    for (DWORD i = 0; i < TARGETS; i++) {
        IDirect3DSurface9 *s = NULL;
        if (SUCCEEDED(IDirect3DDevice9_GetRenderTarget(device, i, &s)) && s) w.targets[i] = format_of(s), IDirect3DSurface9_Release(s);
    }
    IDirect3DSurface9 *depth = NULL;
    if (SUCCEEDED(IDirect3DDevice9_GetDepthStencilSurface(device, &depth)) && depth) w.depth = format_of(depth), IDirect3DSurface9_Release(depth);
    for (int i = 0; i < STATE_COUNT; i++) if (FAILED(IDirect3DDevice9_GetRenderState(device, STATES[i], (DWORD *)&w.states[i]))) return;
    IDirect3DVertexDeclaration9 *arrangement = NULL;
    UINT elements = MOST_ELEMENTS;
    if (FAILED(IDirect3DDevice9_GetVertexDeclaration(device, &arrangement)) || !arrangement) return;
    if (FAILED(IDirect3DVertexDeclaration9_GetDeclaration(arrangement, w.element, &elements))) elements = 0;
    IDirect3DVertexDeclaration9_Release(arrangement);
    w.elements = elements;
    for (DWORD i = 0; i < SAMPLERS; i++) look_at_picture(device, i, &w.pictures[i]);
    if (!elements || !is_new(g_known, hash_of((const uint8_t *)&w, sizeof w))) return;
    g_ways[g_way_count] = w;
    MemoryBarrier();
    g_way_count++;
}

/* ------------------------------------------------------------------------------------------------------------------------ the file */

static void ways_path(char *path) {
    strcpy(path, g_log);
    strcpy(strrchr(path, '.'), ".ways");
}

/* Mod Loader redirects the file functions of add-ons, so we take them from kernel32. */
static HANDLE open_ways(DWORD access, DWORD how) {
    typedef HANDLE(WINAPI * Open)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
    char path[MAX_PATH + 8];
    ways_path(path);
    return ((Open)(void *)GetProcAddress(GetModuleHandleA("kernel32.dll"), "CreateFileA"))(path, access, FILE_SHARE_READ, NULL, how, FILE_ATTRIBUTE_NORMAL, NULL);
}

static void read_ways(void) {
    g_ways = calloc(MOST_WAYS, sizeof *g_ways);
    if (!g_ways) { g_learning = 0; return; }
    HANDLE file = open_ways(GENERIC_READ, OPEN_EXISTING);
    if (file == INVALID_HANDLE_VALUE) return;
    uint32_t head[4]; /* mark, 0 for a shader or 1 for a way, kind, size */
    DWORD got;
    while (ReadFile(file, head, sizeof head, &got, NULL) && got == sizeof head && head[0] == WAYS_MARK && head[3] < (1u << 20)) {
        uint8_t *bytes = malloc(head[3]);
        if (!bytes || !ReadFile(file, bytes, head[3], &got, NULL) || got != head[3]) { free(bytes); break; }
        if (!head[1]) add_code(hash_of(bytes, head[3]), head[2], head[3], bytes);
        else {
            if (head[3] == sizeof(Way) && g_way_count < MOST_WAYS && is_new(g_known, hash_of(bytes, head[3]))) memcpy(&g_ways[g_way_count++], bytes, sizeof(Way));
            free(bytes);
        }
    }
    CloseHandle(file);
    g_ways_at_start = g_ways_written = g_way_count;
    g_code_written = g_code_count;
}

/* On our own thread, so that the game never waits for the disk. */
static void write_ways(void) {
    int codes = g_code_count, ways = g_way_count;
    if (codes == g_code_written && ways == g_ways_written) return;
    HANDLE file = open_ways(FILE_APPEND_DATA, OPEN_ALWAYS);
    if (file == INVALID_HANDLE_VALUE) return;
    DWORD got;
    for (; g_code_written < codes; g_code_written++) {
        const Code *c = &g_codes[g_code_written];
        const uint32_t head[4] = {WAYS_MARK, 0, c->kind, c->size};
        WriteFile(file, head, sizeof head, &got, NULL);
        WriteFile(file, c->code, c->size, &got, NULL);
    }
    for (; g_ways_written < ways; g_ways_written++) {
        const uint32_t head[4] = {WAYS_MARK, 1, 0, sizeof(Way)};
        WriteFile(file, head, sizeof head, &got, NULL);
        WriteFile(file, &g_ways[g_ways_written], sizeof(Way), &got, NULL);
    }
    CloseHandle(file);
}

/* ------------------------------------------------------------------------------------------------------------------------ drawing */

/* Direct3D cannot change the resolution while our pictures exist, so we give them back when we have drawn, or before a change. */
static IUnknown *g_made[1024];
static int g_made_count;

static void keep_until_drawn(void *made) {
    if (made && g_made_count < (int)(sizeof g_made / sizeof *g_made)) g_made[g_made_count++] = made;
}

static void give_back(void) {
    while (g_made_count) {
        IUnknown *made = g_made[--g_made_count];
        IUnknown_Release(made);
    }
}

static IUnknown *shader_for(IDirect3DDevice9 *device, int kind, uint64_t hash) {
    static IUnknown *made[sizeof g_codes / sizeof *g_codes];
    Code *c = find_code(hash, (uint32_t)kind);
    if (!c) return NULL;
    IUnknown **m = &made[c - g_codes];
    if (!*m) create(kind, device, (const DWORD *)(const void *)c->code, m);
    return *m;
}

static IDirect3DSurface9 *target_for(IDirect3DDevice9 *device, uint32_t format, int number) {
    static struct { uint32_t format; IDirect3DSurface9 *surface; } made[64][TARGETS];
    for (int i = 0; i < 64; i++) {
        if (made[i][number].format == format) return made[i][number].surface;
        if (made[i][number].format) continue;
        made[i][number].format = format;
        IDirect3DTexture9 *t = NULL;
        if (SUCCEEDED(IDirect3DDevice9_CreateTexture(device, SMALL, SMALL, 1, D3DUSAGE_RENDERTARGET, (D3DFORMAT)format, D3DPOOL_DEFAULT, &t, NULL))) IDirect3DTexture9_GetSurfaceLevel(t, 0, &made[i][number].surface);
        else IDirect3DDevice9_CreateRenderTarget(device, SMALL, SMALL, (D3DFORMAT)format, D3DMULTISAMPLE_NONE, 0, FALSE, &made[i][number].surface, NULL);
        keep_until_drawn(t);
        keep_until_drawn(made[i][number].surface);
        return made[i][number].surface;
    }
    return NULL;
}

static IDirect3DSurface9 *depth_for(IDirect3DDevice9 *device, uint32_t format) {
    static struct { uint32_t format; IDirect3DSurface9 *surface; } made[16];
    for (int i = 0; i < 16; i++) {
        if (made[i].format == format) return made[i].surface;
        if (made[i].format) continue;
        made[i].format = format;
        IDirect3DTexture9 *t = NULL;
        if (FAILED(IDirect3DDevice9_CreateDepthStencilSurface(device, SMALL, SMALL, (D3DFORMAT)format, D3DMULTISAMPLE_NONE, 0, FALSE, &made[i].surface, NULL)) &&
            SUCCEEDED(IDirect3DDevice9_CreateTexture(device, SMALL, SMALL, 1, D3DUSAGE_DEPTHSTENCIL, (D3DFORMAT)format, D3DPOOL_DEFAULT, &t, NULL)))
            IDirect3DTexture9_GetSurfaceLevel(t, 0, &made[i].surface);
        keep_until_drawn(t);
        keep_until_drawn(made[i].surface);
        return made[i].surface;
    }
    return NULL;
}

static IDirect3DBaseTexture9 *picture_for(IDirect3DDevice9 *device, const Picture *p) {
    static struct { Picture p; IDirect3DBaseTexture9 *t; } made[256];
    Picture want = *p;
    want.srgb = 0;
    if (!want.type) return NULL;
    for (int i = 0; i < 256; i++) {
        if (made[i].t && !memcmp(&made[i].p, &want, sizeof want)) return made[i].t;
        if (made[i].p.type) continue;
        made[i].p = want;
        if (want.type == D3DRTYPE_TEXTURE) IDirect3DDevice9_CreateTexture(device, SMALL, SMALL, 1, want.usage, (D3DFORMAT)want.format, D3DPOOL_DEFAULT, (IDirect3DTexture9 **)&made[i].t, NULL);
        if (want.type == D3DRTYPE_CUBETEXTURE) IDirect3DDevice9_CreateCubeTexture(device, SMALL, 1, want.usage, (D3DFORMAT)want.format, D3DPOOL_DEFAULT, (IDirect3DCubeTexture9 **)&made[i].t, NULL);
        if (want.type == D3DRTYPE_VOLUMETEXTURE) IDirect3DDevice9_CreateVolumeTexture(device, SMALL, SMALL, 4, 1, 0, (D3DFORMAT)want.format, D3DPOOL_DEFAULT, (IDirect3DVolumeTexture9 **)&made[i].t, NULL);
        keep_until_drawn(made[i].t);
        return made[i].t;
    }
    return NULL;
}

static void draw_way(IDirect3DDevice9 *device, const Way *w) {
    static const uint8_t vertices[3 * 256];
    IDirect3DVertexDeclaration9 *arrangement = NULL;
    IUnknown *vertex = shader_for(device, VERTEX, w->shader[VERTEX]), *pixel = shader_for(device, PIXEL, w->shader[PIXEL]);
    if (!vertex || !pixel || !w->targets[0] || FAILED(IDirect3DDevice9_CreateVertexDeclaration(device, w->element, &arrangement))) return;
    for (DWORD i = 0; i < TARGETS; i++) IDirect3DDevice9_SetRenderTarget(device, i, w->targets[i] ? target_for(device, w->targets[i], (int)i) : i ? NULL : target_for(device, D3DFMT_A8R8G8B8, 0));
    IDirect3DDevice9_SetDepthStencilSurface(device, w->depth ? depth_for(device, w->depth) : NULL);
    for (int i = 0; i < STATE_COUNT; i++) IDirect3DDevice9_SetRenderState(device, STATES[i], w->states[i]);
    for (DWORD i = 0; i < SAMPLERS; i++) {
        IDirect3DDevice9_SetTexture(device, i, picture_for(device, &w->pictures[i]));
        IDirect3DDevice9_SetSamplerState(device, i, D3DSAMP_SRGBTEXTURE, w->pictures[i].srgb);
    }
    IDirect3DDevice9_SetVertexDeclaration(device, arrangement);
    IDirect3DDevice9_SetVertexShader(device, (IDirect3DVertexShader9 *)vertex);
    IDirect3DDevice9_SetPixelShader(device, (IDirect3DPixelShader9 *)pixel);
    g_draw_up(device, D3DPT_TRIANGLELIST, 1, vertices, 255);
    IDirect3DVertexDeclaration9_Release(arrangement);
}

/* Between two pictures of the game. Once the game itself begins, we draw the rest in one go. */
static void draw_ways(IDirect3DDevice9 *device) {
    if (g_ways_drawn >= g_ways_at_start) return;
    IDirect3DStateBlock9 *before = NULL;
    IDirect3DSurface9 *targets[TARGETS] = {0}, *depth = NULL;
    IDirect3DQuery9 *finished = NULL;
    double start = now_ms(), budget = playing() ? REST_BUDGET_MS : WAY_BUDGET_MS;
    if (FAILED(IDirect3DDevice9_CreateStateBlock(device, D3DSBT_ALL, &before))) {
        log_line("We cannot save the state of the device, so we draw nothing.");
        g_ways_drawn = g_ways_at_start;
        return;
    }
    g_drawing = 1;
    for (DWORD i = 0; i < TARGETS; i++) IDirect3DDevice9_GetRenderTarget(device, i, &targets[i]);
    IDirect3DDevice9_GetDepthStencilSurface(device, &depth);
    IDirect3DDevice9_CreateQuery(device, D3DQUERYTYPE_EVENT, &finished);
    int began = SUCCEEDED(IDirect3DDevice9_BeginScene(device));
    while (g_ways_drawn < g_ways_at_start && now_ms() - start < budget) {
        double one = now_ms();
        draw_way(device, &g_ways[g_ways_drawn++]);
        /* The driver compiles on its own thread. We wait for it here, so that the game does not have to. */
        if (finished && SUCCEEDED(IDirect3DQuery9_Issue(finished, D3DISSUE_END)))
            while (IDirect3DQuery9_GetData(finished, NULL, 0, D3DGETDATA_FLUSH) == S_FALSE && now_ms() - one < 2000) SwitchToThread();
        one = now_ms() - one;
        if (one > g_longest_way) g_longest_way = one;
    }
    if (began) IDirect3DDevice9_EndScene(device);
    for (DWORD i = 0; i < TARGETS; i++) {
        if (i || targets[0]) IDirect3DDevice9_SetRenderTarget(device, i, targets[i]);
        if (targets[i]) IDirect3DSurface9_Release(targets[i]);
    }
    IDirect3DDevice9_SetDepthStencilSurface(device, depth);
    if (depth) IDirect3DSurface9_Release(depth);
    IDirect3DStateBlock9_Apply(before);
    IDirect3DStateBlock9_Release(before);
    if (finished) IDirect3DQuery9_Release(finished);
    g_drawing = 0;
    g_changed = 1;
    g_way_ms += now_ms() - start;
    if (g_ways_drawn >= g_ways_at_start) give_back();
    if (g_ways_drawn >= g_ways_at_start) log_line("Drew once in %d ways that the game used before: %.0f ms, the longest %.0f ms%s.", g_ways_at_start, g_way_ms, g_longest_way, playing() ? ", the last ones when the game began" : "");
}

/* ------------------------------------------------------------------------------------------------------------------------ watching */

enum { SLOT_RESET = 16, SLOT_TARGET = 37, SLOT_DEPTH = 39, SLOT_STATE = 57, SLOT_BEGIN_BLOCK = 60, SLOT_END_BLOCK = 61, SLOT_ARRANGEMENT = 87, SLOT_FVF = 89, SLOT_VERTEX = 92, SLOT_PIXEL = 107 };
typedef HRESULT(WINAPI *SetOne)(IDirect3DDevice9 *, void *);
typedef HRESULT(WINAPI *SetNumbered)(IDirect3DDevice9 *, DWORD, void *);
typedef HRESULT(WINAPI *SetState)(IDirect3DDevice9 *, D3DRENDERSTATETYPE, DWORD);
static SetOne g_set_vertex, g_set_pixel, g_set_arrangement, g_set_fvf, g_set_depth;
static SetNumbered g_set_target;
static SetState g_set_state;
static HRESULT(WINAPI *g_reset)(IDirect3DDevice9 *, D3DPRESENT_PARAMETERS *);
static HRESULT(WINAPI *g_begin_block)(IDirect3DDevice9 *);
static HRESULT(WINAPI *g_end_block)(IDirect3DDevice9 *, IDirect3DStateBlock9 **);

static HRESULT WINAPI reset(IDirect3DDevice9 *device, D3DPRESENT_PARAMETERS *p) {
    if (device == g_device && g_made_count) {
        g_ways_drawn = g_ways_at_start;
        give_back();
    }
    HRESULT result = g_reset(device, p);
    if (device == g_device) {
        put_in_all(*(void ***)device);
        memset(g_now, 0, sizeof g_now);
        g_changed = 1;
    }
    return result;
}

static void note(int place, const void *what) {
    if (g_now[place] == what) return;
    g_now[place] = what;
    g_changed = 1;
}
static HRESULT WINAPI set_vertex(IDirect3DDevice9 *device, void *shader) { return note(VERTEX, shader), g_set_vertex(device, shader); }
static HRESULT WINAPI set_pixel(IDirect3DDevice9 *device, void *shader) { return note(PIXEL, shader), g_set_pixel(device, shader); }
static HRESULT WINAPI set_arrangement(IDirect3DDevice9 *device, void *a) { return note(KINDS, a), g_set_arrangement(device, a); }
static HRESULT WINAPI set_fvf(IDirect3DDevice9 *device, void *fvf) { return note(KINDS, (const void *)((uintptr_t)fvf | 1)), g_set_fvf(device, fvf); }
static HRESULT WINAPI set_target(IDirect3DDevice9 *device, DWORD i, void *s) { return i < TARGETS ? note(KINDS + 1 + (int)i, (const void *)(uintptr_t)format_of(s)) : (void)0, g_set_target(device, i, s); }
static HRESULT WINAPI set_depth(IDirect3DDevice9 *device, void *s) { return note(KINDS + 1 + TARGETS, (const void *)(uintptr_t)format_of(s)), g_set_depth(device, s); }
static HRESULT WINAPI set_state(IDirect3DDevice9 *device, D3DRENDERSTATETYPE state, DWORD value) {
    if ((unsigned)state < 256 && g_tracked[state] && g_state_now[state] != value) g_state_now[state] = value, g_changed = 1;
    return g_set_state(device, state, value);
}

/* While a state block is being recorded, Direct3D has other functions in the table. We only need to see the end of it. */
static HRESULT WINAPI end_block(IDirect3DDevice9 *device, IDirect3DStateBlock9 **out) {
    HRESULT result = g_end_block(device, out);
    if (device == g_device) put_in_all(*(void ***)device);
    return result;
}
static HRESULT WINAPI begin_block(IDirect3DDevice9 *device) {
    static const Hook end = {SLOT_END_BLOCK, (void *)end_block, (void **)&g_end_block};
    HRESULT result = g_begin_block(device);
    if (device == g_device && SUCCEEDED(result)) put_in(*(void ***)device, &end, 1);
    return result;
}

static const Hook STATE_HOOKS[] = {{SLOT_VERTEX, (void *)set_vertex, (void **)&g_set_vertex}, {SLOT_PIXEL, (void *)set_pixel, (void **)&g_set_pixel},
                                   {SLOT_ARRANGEMENT, (void *)set_arrangement, (void **)&g_set_arrangement}, {SLOT_FVF, (void *)set_fvf, (void **)&g_set_fvf},
                                   {SLOT_DEPTH, (void *)set_depth, (void **)&g_set_depth}, {SLOT_TARGET, (void *)set_target, (void **)&g_set_target},
                                   {SLOT_STATE, (void *)set_state, (void **)&g_set_state}, {SLOT_RESET, (void *)reset, (void **)&g_reset},
                                   {SLOT_BEGIN_BLOCK, (void *)begin_block, (void **)&g_begin_block}, {SLOT_END_BLOCK, (void *)end_block, (void **)&g_end_block}};
enum { STATE_HOOK_COUNT = sizeof STATE_HOOKS / sizeof *STATE_HOOKS };

static void watch_states(void) {
    for (int i = 0; i < STATE_COUNT; i++) g_tracked[STATES[i]] = 1;
    log_line("%d ways of drawing are known from before.", g_ways_at_start);
}
