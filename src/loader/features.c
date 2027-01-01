/* Valet's car features: what every add-on car's own .dll used to do to the game's memory, done once for all cars.
 * A car asks for them in <mods>\<car>\valet.ini (see docs/valet-ini.md); its <car>.dll stays the empty on/off switch.
 * Cars without a valet.ini are left alone, so cars with a .dll of their own go on as before.
 *
 *   sound    the engine sound of a car of the game (the game looks a car's sound up by its name code: def290)
 *   gauges   needles on the dials: the donor's line of the list of live displays, once more under the car's name
 *   roof     room for more convertibles than the game's pool of 11 (5ab9467)
 *   lights   strength, reach and size of the car's own lamps, set as each light is made (14ae85)
 *   glow     more points of light than the shared list of models has room for
 *   item     the car's OWN catalogue item: a new one, added to the game's item list and price lists, so that no unused
 *            entry of the game has to be borrowed. Mod shop slots come with the kind of the item it is copied from.
 *   parts    mod shop parts of the car's own: [part1] to [part24], each with an item of its own that names the part
 *   parked   one of the cars stands parked on the map, through a script hook (park.h)
 *   names    brand, model and item name, through a script hook (ViceHook or VISE) if one is there
 *
 * No code is changed unless its bytes are exactly the ones this was read from (Xbox Series 1.0.2.1). Nothing handed to
 * the game is ever freed. Where another plugin already sent the same call through its own code, ours goes in front and
 * hands on to it.
 * Included by s21carloader.c, which gives say(). */
#include <windows.h>
#include <psapi.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

enum { F_CARS = 16, F_WORDS = 8, F_LAMPS = 96, F_GROUPS = 8, F_BARS = 64, F_SPOTS = 4000 };
typedef struct { uint32_t lamp; int group; float lumens, reach, along, across; int how, placed; float at[3]; } FLamp;          /* how: 1 lights smoke, 2 casts shadows. placed: only the light with that offset on its joint */
typedef struct { uint32_t lamp; uint16_t first, n; } FBar;
typedef struct { uint32_t text; char words[64]; } FWord;
typedef struct {
    char name[64];
    uint64_t code, donor;
    uint32_t sound;                                   /* 0: the game's default */
    int gauges, roof;
    uint32_t item, kit, item_from, price_from;        /* item 0: no item of its own */
    int joint;          /* a shop part: the car's joint it hangs on, -1 not said (refit.h) */
    FWord words[F_WORDS]; int n_words;
    FLamp lamps[F_LAMPS]; int n_lamps; float strength[F_GROUPS], haze;
    FBar bars[F_BARS]; int n_bars; float (*spots)[4]; int n_spots;
    uint8_t *line, *points, *table; int glow_bad, glow_told;
    int item_told, item_bad, id_told, unlock_told;
    char id[96];                                      /* the item's internal name: its code is the hash of it */
    int spoiler, spoiler_on; float hinge[3], cruise, brake, up, down, air;          /* the joint it hangs on (0: none), degrees, km/h */
    uint32_t keep; int keep_joint[6], keep_n;          /* [keep] of valet.ini, see keep.h */
    uint32_t dents; float dents_ends, dents_middle;          /* print of the undamaged corners (0: dents as the game makes them), see dents.h */
} FCar;
static FCar *f_cars;
static int f_count;
enum { F_NO_JOINT = -2 };          /* joint=none: a colour, hangs on nothing (refit.h leaves it alone) */
#define F_PARTS 64          /* mod shop parts of the cars' own: each has an item like a car's, nothing else of FCar is used */
static FCar *f_parts;
static int f_part_count;

/* can these bytes be read? Through the system: says no instead of crashing */
static int f_peek(const void *p, void *out, size_t n) { SIZE_T got = 0; return p && ReadProcessMemory(GetCurrentProcess(), p, out, n, &got) && got == n; }
static int f_poke(void *p, const void *v, size_t n) { SIZE_T w = 0; return WriteProcessMemory(GetCurrentProcess(), p, v, n, &w) && w == n; }

#define peek f_peek
#include "spoiler.h"          /* the same file as src/car-tools/spoiler.h of the car tools */
#undef peek
static uint32_t f_name_code(const char *s) {
    uint32_t h = 0;
    for (; *s; ++s) { h += (uint8_t)tolower((unsigned char)*s); h += h << 10; h ^= h >> 6; }
    h += h << 3; h ^= h >> 11; return h + (h << 15);
}

/* ---- the cars' wishes ---- */

static void f_ini(const char *file, const char *section, const char *key, const char *otherwise, char *out, int size) {
    GetPrivateProfileStringA(section, key, otherwise, out, (DWORD)size, file);
    char *c = strchr(out, ';'); if (c) *c = 0;
    for (size_t n = strlen(out); n && (out[n - 1] == ' ' || out[n - 1] == '\t'); ) out[--n] = 0;
}
/* the player's <car>.ini beside the DLLs goes before what the car itself asks */
static void f_setting(const char *players, const char *cars, const char *section, const char *key, const char *otherwise, char *out, int size) {
    char theirs[128];
    f_ini(cars, section, key, otherwise, theirs, sizeof theirs);
    f_ini(players, section, key, theirs, out, size);
}
static uint64_t f_hex(const char *file, const char *section, const char *key) {
    char v[64]; f_ini(file, section, key, "", v, sizeof v); return _strtoui64(v, NULL, 16);
}
static void f_word(FCar *c, uint32_t text, const char *words) {
    if (!text || !*words || c->n_words >= F_WORDS) return;
    c->words[c->n_words].text = text; snprintf(c->words[c->n_words].words, 64, "%.63s", words); ++c->n_words;
}

/* valet_lights.txt: "group <name>" lines, then "lamp <code> <group number> <lumens> <reach> <along> <across> [<how> [<place>]]" */
static void f_lights_file(FCar *c, const char *path, const char *players) {
    FILE *f = fopen(path, "r"); char line[200], g[F_GROUPS][32], v[32]; int groups = 0;
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        FLamp l; int got;
        memset(&l, 0, sizeof l);
        if (groups < F_GROUPS && sscanf(line, "group %31s", g[groups]) == 1) { ++groups; continue; }
        got = sscanf(line, "lamp %x %d %f %f %f %f %d %f %f %f", &l.lamp, &l.group, &l.lumens, &l.reach, &l.along, &l.across, &l.how, l.at, l.at + 1, l.at + 2); l.placed = got == 10;
        if (c->n_lamps < F_LAMPS && (got == 6 || got == 7 || got == 10) && l.group >= 0 && l.group < groups) c->lamps[c->n_lamps++] = l;
    }
    fclose(f);
    for (int i = 0; i < groups; ++i) {
        f_ini(players, "lights", g[i], "1", v, sizeof v); c->strength[i] = (float)atof(v);
        if (!(c->strength[i] >= 0 && c->strength[i] <= 100)) c->strength[i] = 1;
    }
    f_ini(players, "lights", "shadows", "1", v, sizeof v);
    if (!atoi(v)) for (int i = 0; i < c->n_lamps; ++i) c->lamps[i].how &= ~2;
    f_ini(players, "lights", "haze", "1", v, sizeof v); c->haze = (float)atof(v);
    if (!(c->haze >= 0 && c->haze <= 100)) c->haze = 1;
    f_ini(players, "lights", "on", "1", v, sizeof v);
    if (!atoi(v)) c->n_lamps = 0;
}

/* valet_glow.txt: "bar <lamp code> <first point> <how many>" and "point <x> <y> <z> <w>" */
static void f_glow_file(FCar *c, const char *path) {
    FILE *f = fopen(path, "r"); char line[200]; int i;
    if (!f) return;
    if (!(c->spots = malloc(sizeof *c->spots * F_SPOTS))) { fclose(f); return; }
    while (fgets(line, sizeof line, f)) {
        unsigned lamp, first, n; float p[4];
        if (c->n_bars < F_BARS && sscanf(line, "bar %x %u %u", &lamp, &first, &n) == 3) {
            c->bars[c->n_bars].lamp = lamp; c->bars[c->n_bars].first = (uint16_t)first; c->bars[c->n_bars].n = (uint16_t)n; ++c->n_bars;
        } else if (c->n_spots < F_SPOTS && sscanf(line, "point %f %f %f %f", p, p + 1, p + 2, p + 3) == 4) memcpy(c->spots[c->n_spots++], p, 16);
    }
    fclose(f);
    for (i = 0; i < c->n_bars; ++i)          /* a bar past the last point: none of it */
        if (c->bars[i].first + c->bars[i].n > c->n_spots) { say("%s: valet_glow.txt names points it does not have, no points of light", c->name); c->n_bars = 0; }
}

/* the game goes by the item in the car's register file: without it there, the added item is never used */
static void f_check_register(const char *mods, const FCar *c) {
    char path[MAX_PATH * 4]; static uint8_t d[1 << 20]; size_t n, i; FILE *f;
    snprintf(path, sizeof path, "%s\\%s\\%s.s21reg", mods, c->name, c->name);
    if (!(f = fopen(path, "rb"))) return;
    n = fread(d, 1, sizeof d, f); fclose(f);
    for (i = 0; i + 4 <= n; ++i) if (!memcmp(d + i, &c->item, 4)) return;
    say("%s: WARNING: %s.s21reg does not name item %08x: the car will not use it", c->name, c->name, c->item);
}

#include "park.h"          /* [parked] */

/* one car folder. 1: it asks for something */
static int f_read_car(FCar *c, const char *mods, const char *name) {
    char ini[MAX_PATH * 4], players[MAX_PATH * 4], path[MAX_PATH * 4], v[128], key[32];
    memset(c, 0, sizeof *c);
    snprintf(c->name, sizeof c->name, "%.63s", name);
    snprintf(ini, sizeof ini, "%s\\%s\\valet.ini", mods, name);
    snprintf(players, sizeof players, "%s\\%s.ini", mods, name);
    c->code = f_hex(ini, "car", "code");
    c->donor = f_hex(ini, "car", "donor");
    if (!c->code) { say("%s: valet.ini has no [car] code, left alone", name); return 0; }
    f_setting(players, ini, "sound", "like", "off", v, sizeof v);
    c->sound = *v && _stricmp(v, "off") ? f_name_code(v) : 0;
    f_setting(players, ini, "gauges", "on", "0", v, sizeof v);
    c->gauges = atoi(v) && c->donor;
    f_ini(ini, "roof", "on", "0", v, sizeof v);
    c->roof = atoi(v) != 0;
    f_ini(ini, "spoiler", "parent", "0", v, sizeof v); c->spoiler = atoi(v);
    f_ini(ini, "spoiler", "hinge", "", v, sizeof v);
    if (c->spoiler > 0 && sscanf(v, "%f %f %f", c->hinge, c->hinge + 1, c->hinge + 2) != 3) { say("%s: [spoiler] needs hinge=x y z, it stays as the game moves it", name); c->spoiler = 0; }
    { static const char *const key[] = {"cruise", "brake", "up", "down", "air"}, *const usual[] = {"16", "26.5", "65", "50", "50"}; float *const to[] = {&c->cruise, &c->brake, &c->up, &c->down, &c->air};
      for (int i = 0; i < 5; ++i) { f_ini(ini, "spoiler", key[i], usual[i], v, sizeof v); *to[i] = (float)atof(v); } }
    f_setting(players, ini, "spoiler", "on", "1", v, sizeof v); c->spoiler_on = atoi(v) != 0;
    c->dents = (uint32_t)f_hex(ini, "dents", "print");
    c->keep = (uint32_t)f_hex(ini, "keep", "print"); f_ini(ini, "keep", "joints", "", v, sizeof v);
    { char *p = v, *end; while (c->keep_n < 6) { const long j = strtol(p, &end, 10); if (end == p) break; c->keep_joint[c->keep_n++] = (int)j; p = end; } }
    f_setting(players, ini, "dents", "ends", "1", v, sizeof v); c->dents_ends = (float)atof(v); f_setting(players, ini, "dents", "middle", "1", v, sizeof v); c->dents_middle = (float)atof(v);
    if (!(c->dents_ends >= 0 && c->dents_ends <= 1 && c->dents_middle >= 0 && c->dents_middle <= 1)) { say("%s: [dents] ends and middle go from 0 (stiff) to 1 (as the game has it), left alone", name); c->dents = 0; }
    f_ini(ini, "item", "id", "", c->id, sizeof c->id);
    c->item = (uint32_t)f_hex(ini, "item", "code");
    if (*c->id && c->item && c->item != f_name_code(c->id)) { say("%s: [item] code %08x is not the hash of id %s (%08x), no item of its own", name, c->item, c->id, f_name_code(c->id)); c->item = 0; *c->id = 0; }
    else if (*c->id) c->item = f_name_code(c->id);
    c->kit = (uint32_t)f_hex(ini, "item", "kit");
    c->item_from = (uint32_t)f_hex(ini, "item", "copy");
    c->price_from = (uint32_t)f_hex(ini, "item", "prices");
    if (c->item && (!c->item_from || !c->kit)) { say("%s: [item] needs code, kit and copy, no item of its own", name); c->item = 0; }
    f_ini(ini, "item", "name", "", v, sizeof v);
    f_word(c, c->item, v);
    if (c->item) f_check_register(mods, c);
    for (int i = 1; i < F_WORDS; ++i) {          /* [names] text1=<code> <words> */
        snprintf(key, sizeof key, "text%d", i); f_ini(ini, "names", key, "", v, sizeof v);
        char *end; uint32_t code = strtoul(v, &end, 16); while (*end == ' ') ++end;
        f_word(c, code, end);
    }
    for (int i = 1; i <= 48 && (f_parts || (f_parts = calloc(F_PARTS, sizeof *f_parts))) && f_part_count < F_PARTS; ++i) {          /* [part1] id, part, copy, name; prices: another item to take the prices and the shop's line from, when the copied one is never sold */
        FCar *q = f_parts + f_part_count; snprintf(key, sizeof key, "part%d", i); memset(q, 0, sizeof *q);
        f_ini(ini, key, "id", "", q->id, sizeof q->id); if (!*q->id) continue;
        q->item = f_name_code(q->id); q->kit = (uint32_t)f_hex(ini, key, "part"); { char j[16]; f_ini(ini, key, "joint", "-1", j, sizeof j); q->joint = strcmp(j, "none") ? atoi(j) : F_NO_JOINT; } q->item_from = (uint32_t)f_hex(ini, key, "copy"); if (!(q->price_from = (uint32_t)f_hex(ini, key, "prices"))) q->price_from = q->item_from;
        snprintf(q->name, sizeof q->name, "%.40s: %.16s", c->name, key);
        if (!q->kit || !q->item_from) { say("%s: needs id, part and copy, left out", q->name); continue; }
        f_ini(ini, key, "name", "", v, sizeof v); f_word(q, q->item, v); ++f_part_count;
    }
    snprintf(path, sizeof path, "%s\\%s\\valet_lights.txt", mods, name);
    f_lights_file(c, path, players);
    snprintf(path, sizeof path, "%s\\%s\\valet_glow.txt", mods, name);
    f_glow_file(c, path);
    pk_read(players, ini, c->name, c->code);
    return 1;
}

static void f_read_cars(const char *mods) {
    char pattern[MAX_PATH * 3], path[MAX_PATH * 4]; WIN32_FIND_DATAA d; HANDLE h;
    if (!f_cars && !(f_cars = calloc(F_CARS, sizeof *f_cars))) return;
    f_count = f_part_count = pk_n = 0;
    snprintf(pattern, sizeof pattern, "%s\\*", mods);
    if ((h = FindFirstFileA(pattern, &d)) == INVALID_HANDLE_VALUE) return;
    do {
        if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || d.cFileName[0] == '.' || f_count >= F_CARS) continue;
        snprintf(path, sizeof path, "%s\\%s\\valet.ini", mods, d.cFileName);
        if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) continue;
        snprintf(path, sizeof path, "%s\\%s.dll", mods, d.cFileName);          /* the car's switch */
        if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) continue;
        f_count += f_read_car(f_cars + f_count, mods, d.cFileName);
    } while (FindNextFileA(h, &d));
    FindClose(h);
}

/* ---- places in the game ---- */

enum { ASK = 0xdef290, CALL = 0xdef2c3, SHOW = 0x25c7842, LISTED = 0x25c7845, FILE_IT = 0x5538ed0, TABLE = 0x76611a8, LINE = 0x38 };
static const uint8_t F_ASK[] = {0x56, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0x81, 0xb0, 0, 0, 0, 0x48, 0x89, 0xce, 0x41, 0xb8, 0xb8, 0xa6, 0xea, 0x5d, 0xba, 0xcb, 0x76, 0x75, 0xfb, 0x8a, 0x80, 0xfa, 0, 0, 0,
                                0x8d, 0x48, 0xf9, 0x80, 0xf9, 0x02, 0x48, 0x89, 0xf1, 0x41, 0x0f, 0x42, 0xd0, 0x3c, 0x02, 0x41, 0x0f, 0x44, 0xd0, 0xe8, 0xb8, 0x01, 0, 0};
enum { F_ASK_CALL = CALL + 1 - ASK };          /* the four bytes that say where the call goes: a car's own .dll may have changed them */

/* a page of ours near enough for a call from the game's code */
static uint8_t *f_room(uint8_t *near_) {
    uint8_t *m = NULL; uintptr_t a;
    for (a = ((uintptr_t)near_ & ~0xffffull) - 0x10000; !m && a > 0x10000 && (uintptr_t)near_ - a < 0x70000000ull; a -= 0x100000) m = VirtualAlloc((void *)a, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    for (a = ((uintptr_t)near_ & ~0xffffull) + 0xc000000; !m && a - (uintptr_t)near_ < 0x70000000ull; a += 0x100000) m = VirtualAlloc((void *)a, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    return m;
}
static int f_sealed(uint8_t *m) {
    DWORD old;
    if (!VirtualProtect(m, 4096, PAGE_EXECUTE_READ, &old)) return 0;
    FlushInstructionCache(GetCurrentProcess(), m, 4096); return 1;
}
/* where the call at 'at' goes now */
static uint8_t *f_target(uint8_t *at) { int32_t rel; memcpy(&rel, at + 1, 4); return at + 5 + rel; }
/* let that call go to 'to' instead, if it still goes to 'was'. Sixteen bytes in one go: another thread may be there */
static int f_redirect(uint8_t *at, const uint8_t *was, const uint8_t *to) {
    uint8_t *cell = (uint8_t *)((uintptr_t)at & ~15ull); DWORD old, tmp; __int128 before, after; int done, k = (int)((uintptr_t)at & 15);
    int64_t far_ = to - (at + 5); int32_t rel = (int32_t)far_, had = (int32_t)(was - (at + 5));
    if (far_ != rel || k > 11 || !VirtualProtect(cell, 16, PAGE_EXECUTE_READWRITE, &old)) return 0;
    memcpy(&before, cell, 16); after = before; memcpy((uint8_t *)&after + k + 1, &rel, 4);
    done = !memcmp((uint8_t *)&before + k + 1, &had, 4) && __sync_bool_compare_and_swap((volatile __int128 *)cell, before, after);
    VirtualProtect(cell, 16, old, &tmp); FlushInstructionCache(GetCurrentProcess(), cell, 16); return done;
}
static int f_is_game(const uint8_t *b) {
    uint8_t there[sizeof F_ASK];
    return f_peek(b + ASK, there, sizeof there) && !memcmp(there, F_ASK, F_ASK_CALL) && !memcmp(there + F_ASK_CALL + 4, F_ASK + F_ASK_CALL + 4, sizeof there - F_ASK_CALL - 4);
}
static uint8_t *f_game(void) {
    static HMODULE all[2048]; DWORD n = 0; MODULEINFO m;
    if (!EnumProcessModules(GetCurrentProcess(), all, sizeof all, &n)) return NULL;
    for (DWORD i = 0; i < n / sizeof *all && i < 2048; ++i)
        if (GetModuleInformation(GetCurrentProcess(), all[i], &m, sizeof m) && m.SizeOfImage >= (64u << 20) && f_is_game((uint8_t *)all[i])) return (uint8_t *)all[i];
    return NULL;
}

/* ---- roofs: the pool of 11 ---- */
enum { SIZED = 0x5ab944d, ASKED = 0x5ab9467, ROOF_POOL = 0x8fe0bb0, F_ROOFS = 64 };
static const uint8_t F_MAKES[] = {0x48, 0x8b, 0x05, 0x9c, 0x5a, 0x10, 0x05, 0x41, 0xb8, 0x86, 0xc1, 0xe0, 0xf9, 0x41, 0xb9, 1, 0, 0, 0, 0x48, 0x8b, 0x48, 0x08, 0x8b, 0x50, 0x10, 0xe8, 0xd4, 0x5a, 0x61, 0xff,
                                  0x48, 0x89, 0xf1, 0x89, 0xc2, 0x41, 0xb8, 0x18, 0, 0, 0};
static void f_roofs(uint8_t *b) {
    uint8_t there[sizeof F_MAKES], *at = b + ASKED, *cell = (uint8_t *)((uintptr_t)at & ~15ull); uint64_t pool = 0; uint32_t size; DWORD old, tmp; __int128 was, now; int done; const int k = (int)((uintptr_t)at & 15), c = ASKED - SIZED;
    if (!f_peek(b + SIZED, there, sizeof there)) { say("roofs: the game's code can't be read"); return; }
    memcpy(&size, there + c + 1, 4);
    if (there[c] == 0xb8 && size >= F_ROOFS && size <= 4096) { say("roofs: the room is made already"); return; }
    if (memcmp(there, F_MAKES, sizeof there) || k > 11) { say("roofs: the game's code isn't what it was read from, nothing touched"); return; }
    if (!f_peek(b + ROOF_POOL, &pool, 8) || pool) { say("roofs: too late, the game has made its pool of 11 already"); return; }
    if (!VirtualProtect(cell, 16, PAGE_EXECUTE_READWRITE, &old)) { say("roofs: the game's code can't be changed here"); return; }
    size = F_ROOFS; memcpy(&was, cell, 16); now = was; ((uint8_t *)&now)[k] = 0xb8; memcpy((uint8_t *)&now + k + 1, &size, 4);          /* mov eax, ROOFS */
    done = __sync_bool_compare_and_swap((volatile __int128 *)cell, was, now);
    VirtualProtect(cell, 16, old, &tmp); FlushInstructionCache(GetCurrentProcess(), cell, 16);
    say(done ? "roofs: room for %d convertibles instead of 11" : "roofs: the code changed meanwhile", F_ROOFS);
}

/* ---- gauges ---- */
typedef struct { uint8_t *line; uint16_t n, room; uint32_t more; } FList;
static void (*f_file)(FList *);
static const uint8_t F_SHOW[] = {0xc5, 0xf8, 0x77, 0xe8, 0x86, 0x16, 0xf7, 0x02, 0xe9, 0xea, 0xfe, 0xff, 0xff};          /* vzeroupper; call FILE_IT; jmp */
static void f_listed(FList *l) {
    FList big = *l; int added = 0; uint8_t *m;
    if (l->n + F_CARS < 0xffff && (m = VirtualAlloc(NULL, (size_t)LINE * (l->n + F_CARS), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE))) {
        memcpy(m, l->line, (size_t)LINE * l->n);
        for (int c = 0; c < f_count; ++c) {
            int from = -1, there = 0;
            if (!f_cars[c].gauges) continue;
            for (int i = 0; i < l->n + added; ++i) { uint64_t k; memcpy(&k, m + LINE * i, 8); if (k == f_cars[c].donor) from = i; if (k == f_cars[c].code) there = 1; }
            if (there || from < 0) { say("%s: gauges: %s", f_cars[c].name, there ? "already on the list" : "the donor is not on the list"); continue; }
            memcpy(m + LINE * (l->n + added), m + LINE * from, LINE); memcpy(m + LINE * (l->n + added), &f_cars[c].code, 8); ++added;
            say("%s: gauges: on the game's list of displays", f_cars[c].name);
        }
        if (added) { big.line = m; big.n = big.room = (uint16_t)(l->n + added); f_file(&big); return; }
        VirtualFree(m, 0, MEM_RELEASE);
    }
    f_file(l);
}
static void f_gauges(uint8_t *b) {
    uint8_t there[sizeof F_SHOW], *m, *was; uint32_t filed = 0; const uint64_t to = (uint64_t)(void *)f_listed;
    if (!f_peek(b + SHOW, there, sizeof there) || memcmp(there, F_SHOW, 4) || memcmp(there + 8, F_SHOW + 8, sizeof there - 8)) { say("gauges: the game's code isn't what it was read from, nothing touched"); return; }
    if (!f_peek(b + TABLE, &filed, 4) || filed) { say("gauges: the game had read its list already, no needles"); return; }
    if (!(m = f_room(b + LISTED))) { say("gauges: no room near the game"); return; }
    was = f_target(b + LISTED); f_file = (void (*)(FList *))(void *)was;          /* the game's, or another car's that hands on to it */
    memcpy(m, "\xff\x25\0\0\0\0", 6); memcpy(m + 6, &to, 8);
    if (!f_sealed(m) || !f_redirect(b + LISTED, was, m)) { say("gauges: the game's code can't be changed here"); return; }
    say("gauges: waiting for the game's list of displays");
}

/* ---- lights ---- */
enum { MAKE = 0x14ae76, MADE = 0x14ae85 };
static const uint8_t F_MAKE[] = {0x4c, 0x89, 0xe9, 0x41, 0x0f, 0x95, 0xc7, 0x48, 0x8b, 0x40, 0x10, 0x48, 0x8b, 0x14, 0xe8, 0xe8, 0x56, 0xbc, 0x51, 0, 0x45, 0x8b, 0xa5, 0x98, 0, 0, 0, 0x41, 0x8b, 0x85, 0xf0, 0, 0, 0};
static uint16_t f_half(float v) {          /* for sizes and strengths: 0, or 0.0001 to 60000 */
    uint32_t u; int e; if (!(v > 0.0001f)) return 0; memcpy(&u, &v, 4); u += 0x1000; e = (int)(u >> 23) - 112; return e > 30 ? 0x7bff : e < 1 ? 0 : (uint16_t)(e << 10 | (u >> 13 & 0x3ff));
}
static float f_whole(uint16_t h) { uint32_t u = (h & 0x7fffu) << 13; float v; if (!(h & 0x7c00)) return 0; u += 112u << 23; memcpy(&v, &u, 4); return v; }
static int f_there(const FLamp *l, const uint32_t *row) {          /* a lamp's code can be one the game's own cars have too: then the place on the joint, row +48, says whose it is */
    float p[3]; if (!l->placed) return 1; memcpy(p, row + 12, 12);
    for (int i = 0; i < 3; ++i) { const float d = p[i] - l->at[i]; if (!(d > -.0002f && d < .0002f)) return 0; }
    return 1;
}
static void f_made(uint8_t *light, const uint32_t *row) {          /* the light just made, and the car's row for it: lamp first */
    FCar *c = NULL; FLamp *l = NULL; uint32_t f; uint16_t h; float v;
    for (int i = 0; i < f_count && !l; ++i)
        for (int j = 0; j < f_cars[i].n_lamps; ++j) if (f_cars[i].lamps[j].lamp == row[0] && f_there(f_cars[i].lamps + j, row)) { c = f_cars + i; l = c->lamps + j; break; }
    if (!l) return;
    v = l->lumens * c->strength[l->group]; memcpy(light + 0x2c, &v, 4); memcpy(light + 0xc, &l->reach, 4);
    h = f_half(l->along); memcpy(light + 0xc0, &h, 2); h = f_half(l->across); memcpy(light + 0xc2, &h, 2);
    memcpy(&f, light + 0x98, 4); f = (l->how & 1 ? f : f | 0x800000u) & ~0x40000u;          /* not on smoke and glass; no cutting plane */
    if (l->how & 2) f |= 0x100u;          /* shadows of what moves, cars and people: the bit the game's own bars and cabin lamps have. For a bar it looks from its middle only */
    memcpy(light + 0x98, &f, 4);
    if (c->haze != 1) for (int i = 0xe0; i <= 0xe2; i += 2) { memcpy(&h, light + i, 2); h = f_half(f_whole(h) * c->haze); memcpy(light + i, &h, 2); }
}
static void f_lights(uint8_t *b) {
    static const uint8_t code[32] = {0x48, 0x83, 0xec, 0x28, 0xff, 0x15, 0x16, 0, 0, 0,          /* sub rsp,28; call [the copy, at 32] */
                                     0x4c, 0x89, 0xe9, 0x48, 0x89, 0xda, 0xff, 0x15, 0x12, 0, 0, 0,          /* mov rcx,r13 the light; mov rdx,rbx the row; call [made, at 40] */
                                     0x48, 0x83, 0xc4, 0x28, 0xc3};
    uint8_t there[sizeof F_MAKE], *m, *was; uint64_t to[2];
    if (!f_peek(b + MAKE, there, sizeof there) || memcmp(there, F_MAKE, 16) || memcmp(there + 20, F_MAKE + 20, sizeof there - 20)) { say("lights: the game's code isn't what it was read from, nothing touched"); return; }
    if (!(m = f_room(b + MADE))) { say("lights: no room near the game"); return; }
    was = f_target(b + MADE); to[0] = (uint64_t)was; to[1] = (uint64_t)(void *)f_made;
    memcpy(m, code, 32); memcpy(m + 32, to, 16);
    if (!f_sealed(m) || !f_redirect(b + MADE, was, m)) { say("lights: the game's code can't be changed here"); return; }
    say("lights: ready");
}

/* ---- sound. rcx: the car's sound object, edx: the default name ---- */
static uint8_t *f_stub(uint8_t *near_, uint64_t car, uint32_t sound, const uint8_t *next) {
    static const uint8_t code[] = {0x48, 0x8b, 0x81, 0xb0, 0, 0, 0,                         /* mov rax,[rcx+b0]   the vehicle */
                                   0x48, 0x85, 0xc0, 0x74, 0x25,                               /* none: out */
                                   0x48, 0x8b, 0x40, 0x20,                                     /* mov rax,[rax+20]   its model */
                                   0x48, 0x85, 0xc0, 0x74, 0x1c,                               /* none: out */
                                   0x49, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0,                         /* mov r8, CAR        at 23 */
                                   0x4c, 0x39, 0x40, 0x60,                                     /* cmp [rax+60], r8   the model's name */
                                   0x75, 0x05,                                                 /* another car: out */
                                   0xba, 0, 0, 0, 0,                                           /* mov edx, sound     at 38 */
                                   0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90,
                                   0xff, 0x25, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};            /* jmp next           at 55 */
    uint8_t *m = f_room(near_); const uint64_t to = (uint64_t)next;
    if (!m) return NULL;
    memcpy(m, code, sizeof code); memcpy(m + 23, &car, 8); memcpy(m + 38, &sound, 4); memcpy(m + 55, &to, 8);
    return f_sealed(m) ? m : NULL;
}
static void f_sound(uint8_t *b, const FCar *c) {
    for (int tries = 0; tries < 20; ++tries) {          /* another plugin may be at the same call in the same moment */
        uint8_t *was = f_target(b + CALL), *m = f_stub(b + CALL, c->code, c->sound, was);
        if (!m) break;
        if (f_redirect(b + CALL, was, m)) { say("%s: sound: set (%08X)", c->name, c->sound); return; }
        VirtualFree(m, 0, MEM_RELEASE);
    }
    say("%s: sound: the game's code can't be changed here", c->name);
}

/* ---- the car's own item: a line in each of the two item lists and the four price lists ---- */
enum { CATALOGUE = 0xabb75a0, PRICES = 0xabb9aa8, ITEM_ROW = 0x68, PRICE_ROW = 40 };

/* Two of the lines lead on to data that names the item once more (what one gets for the money). Shared with the item the
 * line was copied from, it would hand out that one: so the new item gets copies of its own, naming itself. 0: can't */
static uint8_t *f_copy(const void *from, size_t n) {
    uint8_t *m = VirtualAlloc(NULL, n, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (m && !f_peek(from, m, n)) { VirtualFree(m, 0, MEM_RELEASE); m = NULL; }
    return m;
}
static void f_rename(uint8_t *at, uint32_t from, uint32_t code) { if (!memcmp(at, &from, 4)) memcpy(at, &code, 4); }
static uint32_t f_label;          /* not 0: the text that names the new item in shops (a mod shop part's own; its words come from [part] name) */
static int f_own_data(uint8_t *row, int size, uint32_t from, uint32_t code) {
    const int at = size == 48 ? 0x10 : 0x20, entry = size == 48 ? 24 : 32; uint8_t *old, *entries; uint16_t n;
    if (size != 48 && size != 64) return 1;          /* the other lines lead to nothing that names an item */
    memcpy(&old, row + at, 8); memcpy(&n, row + at + 8, 2);
    if (!old || !n) return 1;
    if (n > 64 || !(entries = f_copy(old, (size_t)entry * n))) return 0;
    for (int i = 0; i < n; ++i) {
        uint8_t *e = entries + entry * i, *codes; uint16_t m;
        if (size == 64) { f_rename(e, from, code); continue; }          /* the entry begins with the item */
        memcpy(&codes, e + 8, 8); memcpy(&m, e + 16, 2);          /* the entry has a list of items */
        if (!codes || !m) continue;
        if (m > 256 || !(codes = f_copy(codes, 4u * m))) return 0;
        for (int j = 0; j < m; ++j) f_rename(codes + 4 * j, from, code);
        { uint32_t key; memcpy(&key, e, 4); if (f_label && (key == 0x1e32a1bb || key == 0x73186832)) for (int j = 0; j < m; ++j) memcpy(codes + 4 * j, &f_label, 4); }          /* its name, long and short */
        memcpy(e + 8, &codes, 8);
    }
    memcpy(row + at, &entries, 8);
    return 1;
}

/* is that code in a sorted list? Asked again and again, so without a copy of the whole */
static int f_known(const uint8_t *rows, int size, int n, uint32_t code) {
    int lo = 0, hi = n; uint32_t k;
    while (lo < hi) { const int m = (lo + hi) / 2; if (!f_peek(rows + (size_t)size * m, &k, 4)) return 0; if (k < code) lo = m + 1; else hi = m; }
    return lo < n && f_peek(rows + (size_t)size * lo, &k, 4) && k == code;
}
/* a row like 'src' under another code, as it goes into the list. 0: can't */
static int f_row(uint8_t *row, const uint8_t *src, int size, uint32_t code, uint32_t from, uint32_t kit) {
    uint32_t own;
    memcpy(row, src, size);
    memcpy(row, &code, 4);
    for (int o = 8; o <= 16; o += 8) { memcpy(&own, row + o, 4); if (own == from) memcpy(row + o, &code, 4); }
    if (kit) memcpy(row + 0x30, &kit, 4);
    return f_own_data(row, size, from, code);
}
/* The list at 'head' {rows, u16 count, u16 room} gets a copy of the row 'from' under 'code', in a longer copy, sorted as
 * before. Every line names its code again at +8 or +10.
 * kit: written into an item's row, 0 for the others. 1 added now, 2 there already, 0 not yet (being read in),
 * -1 no row to copy, -2 not what we know */
static int f_append(uint8_t *head, int size, uint32_t code, uint32_t from, uint32_t kit) {
    struct { uint8_t *rows; uint16_t n, room; } l, again; uint8_t *copy, *src = NULL, *dst; uint32_t k, last = 0; int at = -1, i;
    if (!f_peek(head, &l, 12) || !l.rows || l.n < 100 || l.n == 0xffff) return 0;
    if (f_known(l.rows, size, l.n, code)) return 2;
    if (!(copy = VirtualAlloc(NULL, (size_t)size * (l.n + 1), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE))) return -2;
    if (!f_peek(l.rows, copy, (size_t)size * l.n)) { VirtualFree(copy, 0, MEM_RELEASE); return 0; }
    for (i = 0; i < l.n; ++i) {
        memcpy(&k, copy + (size_t)size * i, 4);
        if (i && k <= last) { VirtualFree(copy, 0, MEM_RELEASE); return -2; }          /* not sorted: not the list, or not read in yet */
        last = k;
        if (k == code) { VirtualFree(copy, 0, MEM_RELEASE); return 2; }
        if (k == from) src = copy + (size_t)size * i;
        if (at < 0 && k > code) at = i;
    }
    if (!src) { VirtualFree(copy, 0, MEM_RELEASE); return -1; }
    if (at < 0) at = l.n;
    { uint8_t row[ITEM_ROW];
      if (!f_row(row, src, size, code, from, kit)) { VirtualFree(copy, 0, MEM_RELEASE); return -2; }
      dst = copy + (size_t)size * at;
      memmove(dst + size, dst, (size_t)size * (l.n - at));
      memcpy(dst, row, size); }
    if (!f_peek(head, &again, 12) || again.rows != l.rows || again.n != l.n) { VirtualFree(copy, 0, MEM_RELEASE); return 0; }          /* changed under our hands */
    again.rows = copy; again.n = again.room = (uint16_t)(l.n + 1);
    /* the longer list first, then its length: who reads in between sees a sorted list of the old length */
    if (!f_poke(head, &again.rows, 8) || !f_poke(head + 8, &again.n, 4)) return -2;
    return 1;          /* the old list is left as it is: the game keeps pointers into its rows */
}

/* The same for many items at once: one longer copy of the list in place of one for each item (a car with twenty parts would leave 150 MB behind).
 * What can't be done here is left to f_append, which says why. How many were added */
typedef struct { uint32_t code, from, kit, label; } FNew;
static int f_by_code(const void *a, const void *b) { const uint32_t x = ((const FNew *)a)->code, y = ((const FNew *)b)->code; return (x > y) - (x < y); }
static int f_append_all(uint8_t *head, int size, FNew *want, int n) {
    struct { uint8_t *rows; uint16_t n, room; } l, again; uint8_t *was, *now = NULL, *dst; uint32_t k, last = 0; int i, j, m = 0, done = 0; static uint8_t row[F_PARTS + F_CARS][ITEM_ROW];
    if (!f_peek(head, &l, 12) || !l.rows || l.n < 100) return 0;
    for (i = 0; i < n && m < F_PARTS + F_CARS; ++i) if (want[i].code && want[i].from && !f_known(l.rows, size, l.n, want[i].code) && f_known(l.rows, size, l.n, want[i].from)) want[m++] = want[i];
    if (m < 2 || l.n + m >= 0xffff) return 0;          /* a single one: f_append */
    qsort(want, m, sizeof *want, f_by_code);
    if (!(was = VirtualAlloc(NULL, (size_t)size * l.n, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE))) return 0;
    if (!f_peek(l.rows, was, (size_t)size * l.n)) goto out;
    for (i = 0; i < l.n; ++i) { memcpy(&k, was + (size_t)size * i, 4); if (i && k <= last) goto out; last = k; }          /* not read in yet */
    for (i = j = 0; i < m; ++i) {          /* the rows, for those whose model is there */
        int lo = 0, hi = l.n; if (j && want[j - 1].code == want[i].code) continue;
        while (lo < hi) { const int c = (lo + hi) / 2; memcpy(&k, was + (size_t)size * c, 4); if (k < want[i].from) lo = c + 1; else hi = c; }
        if (lo == l.n || (memcpy(&k, was + (size_t)size * lo, 4), k != want[i].from)) continue;
        f_label = want[i].label; if (!f_row(row[j], was + (size_t)size * lo, size, want[i].code, want[i].from, want[i].kit)) continue;
        want[j++] = want[i];
    }
    if (!(m = j) || !(now = VirtualAlloc(NULL, (size_t)size * (l.n + m), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE))) goto out;
    for (i = j = 0, dst = now; i < l.n || j < m; dst += size) {
        if (i < l.n) memcpy(&k, was + (size_t)size * i, 4);
        if (j < m && (i == l.n || want[j].code < k)) memcpy(dst, row[j++], size); else memcpy(dst, was + (size_t)size * i++, size);
    }
    if (!f_peek(head, &again, 12) || again.rows != l.rows || again.n != l.n) goto out;          /* changed under our hands */
    again.rows = now; again.n = again.room = (uint16_t)(l.n + m);
    if (f_poke(head, &again.rows, 8)) { done = f_poke(head + 8, &again.n, 4) ? m : 0; now = NULL; }          /* the longer list first, then its length, as above */
out:
    VirtualFree(was, 0, MEM_RELEASE); if (now) VirtualFree(now, 0, MEM_RELEASE);
    return done;
}

/* The game's index code -> internal name, which every item of the game is in. *NAMES: +10 u32 groups (a power of two), +14 u32
 * names, +18 the groups: 16 control bytes (80: free, else the code's low 7 bits), 16 slots {code, 0, name}.
 * 1 added now, 2 there already, 0 not there yet, -1 not what we know */
enum { NAMES = 0x99fed10, NAME_GROUP = 0x110 };
static int f_add_name(uint8_t *b, uint32_t code, const char *id, uint32_t like) {
    struct { uint32_t groups, names; uint8_t *at; } m; uint8_t *p, *g, d[NAME_GROUP], low = (uint8_t)(code & 0x7f); uint32_t c; char *text; int s, freed = -1;
    if (!f_peek(b + NAMES, &p, 8) || !p || !f_peek(p + 0x10, &m, 16) || !m.at || !m.groups || m.names < 1000) return 0;
    if (m.groups & (m.groups - 1) || m.groups > 1u << 20 || m.names > m.groups * 16) return -1;
    if (!f_peek(m.at + (size_t)NAME_GROUP * (like >> 7 & (m.groups - 1)), d, sizeof d)) return 0;
    for (s = 0; s < 16; ++s) if (d[s] == (like & 0x7f) && !memcmp(d + 16 + 16 * s, &like, 4)) break;
    if (s == 16) return 0;          /* a known item isn't where it belongs: not read in yet, or not the index */
    g = m.at + (size_t)NAME_GROUP * (code >> 7 & (m.groups - 1));
    if (!f_peek(g, d, sizeof d)) return 0;
    for (s = 0; s < 16; ++s) {
        memcpy(&c, d + 16 + 16 * s, 4);
        if (d[s] == low && c == code) return 2;
        if (d[s] == 0x80 && freed < 0) freed = s;
    }
    if (freed < 0) return -1;          /* a full group: another id has another place */
    if (!(text = VirtualAlloc(NULL, 128, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE))) return -1;
    snprintf(text, 128, "%s", id);
    memset(d, 0, 16); memcpy(d, &code, 4); memcpy(d + 8, &text, 8); ++m.names;
    /* the slot first, then the byte that makes it count */
    return f_poke(g + 16 + 16 * freed, d, 16) && f_poke(g + freed, &low, 1) && f_poke(p + 0x14, &m.names, 4) ? 1 : -1;
}
/* A table beside the price data has three codes for nearly every item that costs something: the list e3a29974 of
 * *AWARDS. NULL: not read in yet, or not there */
enum { AWARDS = 0xabb81f8, AWARD_ROW = 112 };
static uint8_t *f_award_list(uint8_t *b) {
    uint8_t *p, *rows; uint16_t n; uint32_t k, lo = 0, hi; const uint32_t key = 0xe3a29974;
    if (!f_peek(b + AWARDS, &p, 8) || !p || !f_peek(p + 0x18, &rows, 8) || !f_peek(p + 0x20, &n, 2) || !rows) return NULL;
    for (hi = n; lo < hi;) { const uint32_t m = (lo + hi) / 2; if (!f_peek(rows + (size_t)AWARD_ROW * m, &k, 4)) return NULL; if (k < key) lo = m + 1; else hi = m; }
    return lo < n && f_peek(rows + (size_t)AWARD_ROW * lo, &k, 4) && k == key ? rows + (size_t)AWARD_ROW * lo + 0x30 : NULL;
}

/* The game's unlock record: a byte of flags per item, 8 = may be bought (UNLOCK_IS_UNLOCK_FLAG_SET(item, 0)). An item its
 * data doesn't know gets a record with none, and "Can't register this vehicle". *UNLOCKS: +0 u32 slots (a power of two),
 * +4 u32 used, +8 the slots {code, 0, flags}, a taken place moves on to the next. The new item gets the flags of 'like',
 * and only while it has none at all. 1 done now, 2 has some already, 0 no record yet, -1 not what we know */
enum { UNLOCKS = 0xa922f90 };
static uint8_t *f_flags(uint8_t *b, uint32_t code) {
    struct { uint32_t slots, used; uint8_t *at; } m; struct { uint32_t code, zero; uint8_t *flags; } s; uint8_t *p;
    if (!f_peek(b + UNLOCKS, &p, 8) || !p || !f_peek(p, &m, 16) || !m.at || !m.slots || m.slots & (m.slots - 1) || m.slots > 1u << 22 || !m.used) return NULL;
    for (uint32_t i = 0; i < 4096 && i < m.slots; ++i) {
        if (!f_peek(m.at + 16ull * ((code + i) & (m.slots - 1)), &s, 16) || !s.code) return NULL;
        if (s.code == code) return s.flags;
    }
    return NULL;
}
static int f_unlock(uint8_t *b, uint32_t code, uint32_t like) {
    uint8_t *mine = f_flags(b, code), *other = f_flags(b, like), have, want;
    if (!mine || !other || !f_peek(mine, &have, 1) || !f_peek(other, &want, 1)) return 0;
    if (have) return 2;
    if (!(want & 8)) return 0;          /* not unlocked itself, or not read in yet */
    return f_poke(mine, &want, 1) ? 1 : -1;
}

/* A shop part of our own: shops only list what has the flags 4 (to be seen, UNLOCK_IS_VISIBLE) and 8 (may be bought), and nothing else ever unlocks it.
 * 1 set now, 2 has them, 0 no record yet, -1 can't */
static int f_show(uint8_t *b, uint32_t code) {
    uint8_t *mine = f_flags(b, code), have;
    if (!mine || !f_peek(mine, &have, 1)) return 0;
    if ((have & 0xc) == 0xc) return 2;
    have |= 0x8e;          /* as the game's own have it */
    return f_poke(mine, &have, 1) ? 1 : -1;
}
/* for the log: how many of them are there to be seen */
static void f_shown(const int *r, int n) {
    static int was[4] = {-1}, told; int c[4] = {0}, i;
    for (i = 0; i < n; ++i) ++c[r[i] + 1];
    if (!n || told >= 8 || !memcmp(c, was, sizeof c)) return;
    memcpy(was, c, sizeof c); ++told;
    say("shop parts of our own: %d of %d can be seen in shops%s", c[2] + c[3], n, c[1] ? "; the others have no unlock record yet" : c[0] ? "; the others can't be changed" : "");
}
/* all items of our own into all the lists at once; f_items looks after each one afterwards */
static void f_items_at_once(uint8_t *b, uint8_t *cat, uint8_t *db) {
    static FNew w[F_PARTS + F_CARS]; static int told; uint8_t *awards = f_award_list(b); int k, i, lines = 0, items = 0;
    for (k = 0; k < 7; ++k) {          /* prices first, the item itself last */
        static const struct { int where, at, size; } TO[7] = {{0, 0x30, PRICE_ROW}, {0, 0x60, PRICE_ROW}, {1, 0x110, 48}, {0, 0x18, 64}, {0, 0xc0, 32}, {2, 0, 24}, {1, 0x58, ITEM_ROW}};
        int n = 0, got; uint8_t *head = TO[k].where == 2 ? awards : (TO[k].where ? cat : db) + TO[k].at; if (!head) continue;
        for (i = 0; i < f_count + f_part_count && n < F_PARTS + F_CARS; ++i) {
            const FCar *c = i < f_count ? f_cars + i : f_parts + i - f_count; const FNew x = {c->item, k == 6 ? c->item_from : k < 2 || c->price_from ? c->price_from : c->item_from, k == 6 ? c->kit : 0, i >= f_count && c->n_words ? c->item : 0};
            if (c->item && c->item_bad < 120) w[n++] = x;
        }
        got = f_append_all(head, TO[k].size, w, n); if (k == 6) items = got; else lines += got;
    }
    f_label = 0;
    if (items) for (i = 0; i < f_count + f_part_count; ++i) { FCar *c = i < f_count ? f_cars + i : f_parts + i - f_count; if (!c->item_told) c->item_told = 4; }
    if ((items || lines) && told < 6) ++told, say("%d items of our own added to the game's catalogue, %d lines with prices and names", items, lines);
}
/* again and again: the game may read its catalogue anew */
static void f_items(uint8_t *b) {
    uint8_t *cat, *db;
    if (!f_peek(b + CATALOGUE, &cat, 8) || !cat || !f_peek(b + PRICES, &db, 8) || !db) return;
    static int seen[F_PARTS]; int n_seen = 0;
    memset(seen, 0, sizeof seen);
    f_items_at_once(b, cat, db);
    for (int i = 0; i < f_count + f_part_count; ++i) {
        FCar *c = i < f_count ? f_cars + i : f_parts + i - f_count; int item, price = 2, shop = 2; uint32_t like;
        if (!c->item || c->item_bad >= 120) continue;
        f_label = i >= f_count && c->n_words ? c->item : 0;
        like = c->price_from ? c->price_from : c->item_from;          /* an item that can be registered and sold */
        if (c->price_from) {          /* prices first: an item without a price can't be registered */
            price = f_append(db + 0x30, PRICE_ROW, c->item, c->price_from, 0);
            shop = f_append(db + 0x60, PRICE_ROW, c->item, c->price_from, 0);
        }
        /* the three other lists a car's item has a line in; without them it can't be registered */
        for (int k = 0; k < 3; ++k) {
            static const struct { int catalogue, at, size; } MORE[3] = {{1, 0x110, 48}, {0, 0x18, 64}, {0, 0xc0, 32}};
            const int r = f_append((MORE[k].catalogue ? cat : db) + MORE[k].at, MORE[k].size, c->item, like, 0);
            if (r == -2 || r == -1) price = r == -2 ? -2 : price;
            if (r == 1 && c->item_told < 8) ++c->item_told, say("%s: line added to %s list +%X", c->name, MORE[k].catalogue ? "the catalogue's" : "the price data's", MORE[k].at);
        }
        if (*c->id) {
            const int r = f_add_name(b, c->item, c->id, like);
            if (r == 1 && c->id_told < 4) ++c->id_told, say("%s: internal name %s added", c->name, c->id);
            if (r == -1 && c->id_told < 100) c->id_told = 100, say("%s: the internal name could not be added: try another id", c->name);
        }
        { uint8_t *awards = f_award_list(b), *rows; uint16_t n;          /* many items have no line there */
          if (awards && f_peek(awards, &rows, 8) && f_peek(awards + 8, &n, 2) && f_known(rows, 24, n, like) && f_append(awards, 24, c->item, like, 0) == 1 && c->item_told < 8) ++c->item_told, say("%s: line added to list e3a29974", c->name); }
        if (i >= f_count) { seen[i - f_count] = f_show(b, c->item); ++n_seen; }
        else if (f_unlock(b, c->item, like) == 1 && c->unlock_told < 4) ++c->unlock_told, say("%s: item %08x may be bought now, as %08x", c->name, c->item, like);
        item = f_append(cat + 0x58, ITEM_ROW, c->item, c->item_from, c->kit);
        if (item == 1 && c->item_told < 4) ++c->item_told, say("%s: item %08x added to the game's catalogue, a copy of %08x", c->name, c->item, c->item_from);
        if ((price == 1 || shop == 1) && c->item_told < 12) ++c->item_told, say("%s: prices added, copies of %08x's", c->name, c->price_from);
        if (item == 2 && !c->item_told) c->item_told = 1, say("%s: item %08x is in the catalogue already: nothing added", c->name, c->item);
        if (item == -2 || price == -2 || shop == -2) {
            if (++c->item_bad < 60) continue;          /* while it is being read in it may look odd for a while */
            say("%s: the game's lists aren't what we know, no item of its own", c->name);
        }
        if (item == -1) { if (++c->item_bad >= 120) say("%s: the item to copy (%08x) is not in the catalogue", c->name, c->item_from); continue; }
        if (c->item_bad < 60) c->item_bad = 0;
    }
    if (n_seen) f_shown(seen, f_part_count);
}

/* ---- points of light ---- */
enum { REGISTER = 0x9a631e8, FROM_HERE = 0xab83ec0, MODEL_KIND = 0x63e2e80, GROUP_SIZE = 272 };
/* the car's line of the register of car models. NULL: not read in yet, or not what we know */
static uint8_t *f_line(uint8_t *b, uint64_t car) {
    uint8_t *reg, *from, *list, *o, *line; uint32_t n, far_, lo = 0, hi; uint8_t flag[2]; uint64_t k, kind;
    if (!f_peek(b + REGISTER, &reg, 8) || !reg || !f_peek(b + FROM_HERE, &from, 8) || !from || !f_peek(reg + 0x14, &n, 4) || !f_peek(reg + 0x18, &list, 8) || !f_peek(reg + 0x20, flag, 2) || !list || !n || n > 1u << 20) return NULL;
    if (flag[0] != 1 || flag[1] == 1) return NULL;
    for (hi = n; lo < hi;) {
        const uint32_t m = (lo + hi) / 2; if (!f_peek(list + 4ull * m, &far_, 4) || !far_ || !f_peek((o = from + far_) + 0x20, &k, 8)) return NULL;
        if (k == car) return f_peek(o + 0x10, &line, 8) && f_peek(line, &kind, 8) && kind == (uint64_t)(b + MODEL_KIND) && f_peek(line + 8, &k, 8) && k == car ? line : NULL;
        if (k < car) lo = m + 1; else hi = m;
    }
    return NULL;
}
/* 1 done now, 2 was so already, 0 not (yet), -1 not what we know */
static int f_points(uint8_t *b, FCar *c) {
    uint8_t *line = c->line, *pts, *tab, *t; uint64_t k; uint32_t count[2], groups, g, s, code; uint16_t at[2]; const DWORD size = GROUP_SIZE * 16;
    if (line && f_peek(line + 8, &k, 8) && k == c->code && f_peek(line + 0x78, &pts, 8) && pts == c->points && f_peek(line + 0xa8, &tab, 8) && tab == c->table) return 2;
    if (!(line = f_line(b, c->code))) return 0;
    if (!f_peek(line + 0x70, count, 8) || !f_peek(line + 0x78, &pts, 8) || !f_peek(line + 0xa0, &groups, 4) || !f_peek(line + 0xa8, &tab, 8)) return 0;
    if (count[0] != count[1] || !count[0] || count[0] + c->n_spots > 8000 || !groups || groups > 16) return -1;
    if (!(t = VirtualAlloc(NULL, size + 16ull * (count[0] + c->n_spots), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE))) return -1;
    if (!f_peek(tab, t, GROUP_SIZE * (size_t)groups) || !f_peek(pts, t + size, 16ull * count[0])) { VirtualFree(t, 0, MEM_RELEASE); return -1; }
    memcpy(t + size + 16ull * count[0], c->spots, 16ull * c->n_spots);          /* the old points stay before ours */
    for (int i = 0; i < c->n_bars; ++i) {
        for (g = 0; g < groups; ++g) { for (s = 0; s < 16; ++s) if (t[GROUP_SIZE * g + s] < 0x80 && (memcpy(&code, t + GROUP_SIZE * g + 16 + 16 * s, 4), code == c->bars[i].lamp)) break; if (s < 16) break; }
        if (g == groups || (memcpy(at, t + GROUP_SIZE * g + 24 + 16 * s, 4), at[0] + at[1] > count[0])) { VirtualFree(t, 0, MEM_RELEASE); return -1; }
        at[0] = (uint16_t)(count[0] + c->bars[i].first); at[1] = c->bars[i].n; memcpy(t + GROUP_SIZE * g + 24 + 16 * s, at, 4);
    }
    count[0] = count[1] = count[0] + c->n_spots; pts = t + size;
    if (!f_poke(line + 0x78, &pts, 8) || !f_poke(line + 0x70, count, 8) || !f_poke(line + 0xa8, &t, 8)) return -1;
    c->line = line; c->points = pts; c->table = t; return 1;
}
static void f_glow(uint8_t *b) {
    for (int i = 0; i < f_count; ++i) {
        FCar *c = f_cars + i; int r;
        if (!c->n_bars || c->glow_bad) continue;
        r = f_points(b, c);
        if (r == 1 && c->glow_told < 4) ++c->glow_told, say("%s: points of light: %d for %d lamps", c->name, c->n_spots, c->n_bars);
        if (r < 0) c->glow_bad = 1, say("%s: points of light: the car's line isn't what we know, nothing touched", c->name);
    }
}

/* ---- parts that fell off and were repaired, through a script hook ---- */
#include "refit.h"

/* ---- names, through a script hook ---- */
/* ViceHook and VISE both bring a ViceHook.dll. If both are there only one of them runs scripts: sign up with each */
typedef struct { HMODULE module; void (*scriptRegister)(HMODULE, void (*)(void)); void (*scriptWait)(DWORD); BOOL (*textLabelSet)(uint32_t, const char *); RfHook refit; PkHook park; } FHook;
static FHook f_hooks[4];
static int f_named;
static HMODULE f_self;
static volatile LONG f_runs = -1;
static void f_name_script(int which) {
    const FHook h = f_hooks[which]; int had = -1;
    if (InterlockedCompareExchange(&f_runs, which, -1) != -1) for (;;) h.scriptWait(60000);
    if (!h.textLabelSet) say("names: this ViceHook can't change texts (needs 0.16.0)");
    for (;;) {
        int n = 0, all = 0;
        for (int c = 0; h.textLabelSet && c < f_count; ++c)
            for (int i = 0; i < f_cars[c].n_words; ++i, ++all) n += h.textLabelSet(f_cars[c].words[i].text, f_cars[c].words[i].words) != 0;
        for (int q = 0; h.textLabelSet && q < f_part_count; ++q)
            for (int i = 0; i < f_parts[q].n_words; ++i, ++all) n += h.textLabelSet(f_parts[q].words[i].text, f_parts[q].words[i].words) != 0;
        if (n > had) { say("names: %d of %d taken by the hook", n, all); had = n; }
        pk_script(&h.park);
        for (const DWORD t = GetTickCount(); GetTickCount() - t < 500;) { rf_script(&h.refit); h.scriptWait(0); }          /* every frame: one look at a flag as long as nothing was repaired */
    }
}
static void f_script0(void) { f_name_script(0); }
static void f_script1(void) { f_name_script(1); }
static void f_script2(void) { f_name_script(2); }
static void f_script3(void) { f_name_script(3); }
static void f_names(void) {          /* asked again and again: a hook may come later */
    static void (*const run[])(void) = {f_script0, f_script1, f_script2, f_script3}; static HMODULE all[2048]; DWORD n = 0;
    if (f_runs >= 0 || !EnumProcessModules(GetCurrentProcess(), all, sizeof all, &n)) return;
    for (DWORD k = 0; k < n / sizeof *all && k < 2048 && f_named < 4; ++k) {
        char name[MAX_PATH]; int i; FHook *h = &f_hooks[f_named];
        if (!GetModuleBaseNameA(GetCurrentProcess(), all[k], name, MAX_PATH) || lstrcmpiA(name, "ViceHook.dll")) continue;
        for (i = 0; i < f_named && f_hooks[i].module != all[k]; ++i) ;
        if (i < f_named) continue;
        h->module = all[k]; h->scriptRegister = (void *)GetProcAddress(all[k], "scriptRegister"); h->scriptWait = (void *)GetProcAddress(all[k], "scriptWait"); h->textLabelSet = (void *)GetProcAddress(all[k], "textLabelSet");
        { RfHook *r = &h->refit; r->wait = h->scriptWait; r->init = (void *)GetProcAddress(all[k], "nativeInit"); r->push = (void *)GetProcAddress(all[k], "nativePush64"); r->call = (void *)GetProcAddress(all[k], "nativeCall"); r->parts = (void *)GetProcAddress(all[k], "getVehicleParts"); r->add = (void *)GetProcAddress(all[k], "addVehiclePart"); r->off = (void *)GetProcAddress(all[k], "removeVehiclePart"); } ++f_named;
        { PkHook *q = &h->park; q->init = h->refit.init; q->push = h->refit.push; q->call = h->refit.call; q->exists = (void *)GetProcAddress(all[k], "nativeExists"); q->spawn = (void *)GetProcAddress(all[k], "spawnVehicle"); q->world = (void *)GetProcAddress(all[k], "worldGetAll"); q->marker = (void *)GetProcAddress(all[k], "mapMarkerAdd"); }
        if (h->scriptRegister && h->scriptWait) h->scriptRegister(f_self, run[f_named - 1]);
    }
}

/* ---- the whole ---- */
static int f_wants(int what) {          /* 0 roof, 1 gauges, 2 lights, 3 words or a parked car: a script hook */
    for (int i = 0; i < f_count; ++i)
        if ((what == 0 && f_cars[i].roof) || (what == 1 && f_cars[i].gauges) || (what == 2 && f_cars[i].n_lamps) || (what == 3 && f_cars[i].n_words)) return 1;
    return what == 3 && pk_n;
}
/* the changes to the game's code, once */
static void f_patch(uint8_t *b) {
    if (f_wants(1)) f_gauges(b);
    if (f_wants(2)) f_lights(b);
    for (int i = 0; i < f_count; ++i) if (f_cars[i].sound) f_sound(b, f_cars + i);
}
static void f_spoilers(uint8_t *b) {
    const char *no; int i;
    for (i = 0; i < f_count && sp_n < (int)(sizeof sp_cars / sizeof *sp_cars); ++i) if (f_cars[i].spoiler > 0) {
        const FCar *c = f_cars + i; const float deg = c->spoiler_on ? .0174532925f : 0;          /* switched off: it is ours all the same and lies flat, or the game would lift it by 14 cm */
        SpCar s = {c->code, c->spoiler, {c->hinge[0], c->hinge[1], c->hinge[2]}, c->cruise * deg, c->brake * deg, c->up / 3.6f, c->down / 3.6f, c->air / 3.6f}; sp_cars[sp_n++] = s;
    }
    if (!sp_n) return;
    no = sp_install(b);
    for (i = 0; i < f_count; ++i) if (f_cars[i].spoiler > 0) say("%s: spoiler: %s", f_cars[i].name, no ? no : f_cars[i].spoiler_on ? "moves with the speed" : "stays down");
}
static void f_spoiler_told(void) { const char *s = sp_n ? sp_told() : NULL; if (s) say("spoiler: %s", s); }
#include "dents.h"
#include "keep.h"
#ifdef PARTS_TRACE          /* test builds only */
#include "../../../tests/trace/parts_trace.h"
#endif
static void f_dents(uint8_t *b) {
    const char *no; int i;
    for (i = 0; i < f_count && dn_n < (int)(sizeof dn_cars / sizeof *dn_cars); ++i) if (f_cars[i].dents && (f_cars[i].dents_ends < 1 || f_cars[i].dents_middle < 1)) { DnCar d = {f_cars[i].name, f_cars[i].dents, f_cars[i].dents_ends, f_cars[i].dents_middle}; dn_cars[dn_n++] = d; }
    if (!dn_n) return;
    no = dn_install(b); if (no) say("dents: %s", no); else for (i = 0; i < dn_n; ++i) say("%s: dents: %.0f%% of them at the ends, %.0f%% in the middle", dn_cars[i].name, dn_cars[i].ends * 100, dn_cars[i].middle * 100);
}
static void f_keep(uint8_t *b) {
    const char *no; int i, k;
    for (i = 0; i < f_count && kp_n < (int)(sizeof kp_cars / sizeof *kp_cars); ++i) if (f_cars[i].keep && f_cars[i].keep_n) { KpCar c = {f_cars[i].keep, {0}, f_cars[i].keep_n}; for (k = 0; k < c.n; ++k) c.joint[k] = f_cars[i].keep_joint[k]; kp_cars[kp_n++] = c; }
    if (!kp_n) return;          /* no car asks: the game's code stays as it is */
    no = kp_install(b); say("kept parts: %s", no ? no : "ready");
}
static void f_told(void) {
#ifdef PARTS_TRACE
    pt_told();
#endif
    const char *s; if (rf_joints) rf_told(); if ((s = kp_told())) say("kept parts: %s", s); f_spoiler_told(); if ((s = dn_told())) say("dents: %s", s); if ((s = dn_watch())) say("dents: %s", s); }
static int f_roofed;
static DWORD WINAPI f_thread(LPVOID x) {
    uint8_t *b = NULL; int i; (void)x;
    for (i = 0; i < 12000 && !(b = f_game()); ++i) Sleep(10);
    if (!b) { say("car features: the game's code isn't what it was read from, nothing touched"); return 0; }
    if (f_wants(0) && !f_roofed) f_roofs(b);
    Sleep(100);          /* cars with a .dll of their own put their code in first: ours goes in front of it and hands on */
    f_patch(b);
    rf_plan(); if (rf_joints) sp_look = rf_look;
    f_spoilers(b);
    f_dents(b);
    f_keep(b);
#ifdef PARTS_TRACE
    pt_install(b);
#endif
    for (i = 0; i < 6000; ++i) { f_items(b); f_glow(b); if (i % 50 == 0) { if (f_wants(3)) f_names(); f_told(); } Sleep(20); }          /* items before a save is read; a hook may come any moment */
    for (i = 0;; ++i) { f_items(b); f_glow(b); if (f_wants(3) && i < 300) f_names(); f_told(); Sleep(1000); }
}
/* from the loader's DllMain: <mods>, and the loader's own module for the script hook */
static void features_start(const wchar_t *dir, HMODULE self) {
    char mods[MAX_PATH * 2]; uint8_t *b; HANDLE t;
    if (!WideCharToMultiByte(CP_ACP, 0, dir, -1, mods, sizeof mods, NULL, NULL)) return;
    f_read_cars(mods);
    if (!f_count) return;
    f_self = self;
    say("car features for %d car%s with a valet.ini", f_count, f_count == 1 ? "" : "s");
    if (f_wants(0) && (b = f_game())) { f_roofs(b); f_roofed = 1; }          /* before the game runs on */
    if ((t = CreateThread(NULL, 0, f_thread, NULL, 0, NULL))) CloseHandle(t);
}
