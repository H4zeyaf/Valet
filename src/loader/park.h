/* [parked] of valet.ini: the car stands parked at one place of the map, so that nobody needs a menu to get one. The way of the R8 and the GT63 (car_park.h of the car tools, seen in the game), for any number of cars.
   Come near and it is put in the first free bay; drive or push it out and it is yours, the bay is filled again later; drive on without it and it goes back to the game, which takes it away like any car of the traffic.
   Nothing is ever deleted by hand: DELETE_VEHICLE has crashed the game on cars a script doesn't own. Runs on the script hook's thread, twice a second. Before including: F_CARS, say(), f_ini(), f_setting(). */
#include <math.h>
enum { PK_BAYS = 16, PK_WORLD = 1024 };
typedef struct { uint64_t a, b; } PkEntity;          /* two cells, as RfEntity */
typedef struct { float x, y, z, w; } PkSpot; typedef struct { float x, y, z, h; } PkBay;
typedef struct { void (*init)(uint64_t); void (*push)(uint64_t); uint64_t *(*call)(void); BOOL (*exists)(uint64_t); BOOL (*spawn)(uint64_t, PkSpot, float, PkEntity *); int (*world)(int, PkEntity *, int); int (*marker)(PkSpot, uint32_t); } PkHook;
typedef struct { const char *name; uint64_t code; char where[96]; PkBay bay[PK_BAYS]; int n, minutes, markers, marked, lines; struct { PkEntity car; int bay, set, fails; DWORD back, look; } stand; } PkCar;          /* back: not before that, and only once you have been away; look: not before that */
static PkCar pk_cars[F_CARS]; static int pk_n, pk_settle = 8; static PkEntity pk_world[PK_WORLD];
#define PLAYER_PED_ID 0x6471F11FF69D8A77ull
#define VEHICLE_USED 0xE5D157829F6B52FEull
#define IN_VEHICLE 0xE2DA35F466854298ull
#define EXISTS 0xD1F0E9882BD42914ull
#define MODEL_OF 0x6DEF2C9A2589560Cull
#define COORDS 0x6C660BB25792A0F9ull
#define IS_DEAD 0x18AFB44582A4E077ull
#define FREEZE 0x294E68AB82610485ull
#define ON_GROUND 0xFE1F80AD8D9CCCDAull
#define NOT_NEEDED 0xE9D4698BB68E2D07ull
#define LOCKED 0xF8A2AA2669087595ull
#define NEEDS_KEYS 0xE0EF4FFB6A7C23C7ull
#define HOTWIRE 0xEF7185CF3B34C7C6ull
#define DIRT 0x116EA2F58A73CB9Full
#define HEADING_OF 0x91D0AAF83DCF226Aull
static const uint64_t PK_NEEDS[] = {PLAYER_PED_ID, VEHICLE_USED, IN_VEHICLE, EXISTS, MODEL_OF, COORDS, IS_DEAD, FREEZE, ON_GROUND, NOT_NEEDED, LOCKED, NEEDS_KEYS, HOTWIRE, DIRT, HEADING_OF};
/* metres. BESIDE, ALONG: a car whose middle is nearer than that to a bay's, across and along the bay, stands in it. Not a circle: bays lie 2.9 to 3.2 m apart, and with a circle every car next door that stood a bit askew counted too */
static const float PK_COMING = 170, PK_LEAVE = 300, PK_GROUND = 75, PK_AWAY = 80, PK_BESIDE = 2.1f, PK_ALONG = 4.8f, PK_SEEN = 25;

/* where a car asks to stand: [parked] where=, bay1= to bay16= x y ground degrees. The player's <car>.ini: on, minutes, markers */
static void pk_read(const char *players, const char *ini, const char *name, uint64_t code) {
    PkCar *c = pk_cars + pk_n; char v[128], key[16]; int i; if (pk_n >= F_CARS) return;
    memset(c, 0, sizeof *c);
    for (i = 1; i <= PK_BAYS; ++i) {
        PkBay b; snprintf(key, sizeof key, "bay%d", i); f_ini(ini, "parked", key, "", v, sizeof v); if (!*v) continue;
        if (sscanf(v, "%f %f %f %f", &b.x, &b.y, &b.z, &b.h) != 4 || !(fabsf(b.x) < 20000 && fabsf(b.y) < 20000 && fabsf(b.z) < 3000 && fabsf(b.h) <= 360)) { say("%s: [parked] %s needs x y ground degrees, left out", name, key); continue; }
        c->bay[c->n++] = b;
    }
    if (!c->n) return;
    f_setting(players, ini, "parked", "on", "1", v, sizeof v); if (!atoi(v)) { say("%s: parked: switched off", name); return; }
    f_setting(players, ini, "parked", "minutes", "20", v, sizeof v); c->minutes = atoi(v); if (c->minutes < 0 || c->minutes > 1440) c->minutes = 20;
    f_setting(players, ini, "parked", "markers", "0", v, sizeof v); c->markers = atoi(v) != 0;
    f_ini(ini, "parked", "where", "its place", c->where, sizeof c->where); c->name = name; c->code = code; ++pk_n;
}
/* a native about an entity (or none: e NULL) with up to three more numbers */
static uint64_t *pk_ask(const PkHook *h, uint64_t id, const PkEntity *e, int n, uint64_t x, uint64_t y, uint64_t z) {
    h->init(id); if (e) { h->push(e->a); h->push(e->b); }
    if (n > 0) h->push(x);
    if (n > 1) h->push(y);
    if (n > 2) h->push(z);
    return h->call();
}
static PkEntity pk_entity(const uint64_t *r) { PkEntity e = {r[0], r[1]}; return e; }
static int pk_is(const PkEntity *e) { return e->a || e->b; }
static int pk_there(const PkHook *h, const PkEntity *e) { return pk_is(e) && (pk_ask(h, EXISTS, e, 0, 0, 0, 0)[0] & 0xff); }
static int pk_dead(const PkHook *h, const PkEntity *e) { return (pk_ask(h, IS_DEAD, e, 0, 0, 0, 0)[0] & 0xff) != 0; }
static PkSpot pk_where(const PkHook *h, const PkEntity *e) { PkSpot s; memcpy(&s, pk_ask(h, COORDS, e, 1, 0, 0, 0), 16); return s; }
static float pk_flat(const PkSpot *s, const PkBay *b) { const float x = s->x - b->x, y = s->y - b->y; return sqrtf(x * x + y * y); }
static float pk_rad(float d) { d = fmodf(d + 540, 360) - 180; return d * 3.14159265f / 180; }          /* the game's headings are radians, from -pi to pi */
static DWORD pk_later(DWORD t, DWORD ms) { return (t + ms) | 1; }          /* 0 says: may be filled */
static void pk_line(PkCar *c, const char *f, ...) { char t[200]; va_list v; if (++c->lines > 100) return; va_start(v, f); vsnprintf(t, sizeof t, f, v); va_end(v); say("%s: parked: %s", c->name, t); }
/* the first free bay you don't stand at; -1: none, -2: one of this kind is there already, also one that sank into the ground. Each car of the world is asked for its place once */
static int pk_free(const PkHook *h, const PkCar *c, const PkSpot *me, float *side, float *along) {
    char full[PK_BAYS] = {0}; int i, k, n = h->world(1, pk_world, PK_WORLD); *side = *along = 0;
    for (i = 0; i < n && i < PK_WORLD; ++i) {
        PkSpot s; if (!pk_there(h, &pk_world[i])) continue; s = pk_where(h, &pk_world[i]); if (pk_flat(&s, c->bay) > 200) continue;
        for (k = 0; k < c->n; ++k) {
            const PkBay *b = c->bay + k; const float a = pk_rad(b->h), x = s.x - b->x, y = s.y - b->y, up = fabsf(s.z - b->z), l = -sinf(a) * x + cosf(a) * y, q = cosf(a) * x + sinf(a) * y; if (fabsf(q) >= PK_BESIDE || fabsf(l) >= PK_ALONG || up >= 40) continue;
            if (pk_ask(h, MODEL_OF, &pk_world[i], 0, 0, 0, 0)[0] == c->code) return -2;
            if (up < 3) { full[k] = 1; if (!k) { *side = q; *along = l; } }
        }
    }
    for (k = 0; k < c->n; ++k) if (!full[k] && pk_flat(me, c->bay + k) > PK_SEEN) return k;
    return -1;
}
static void pk_let_go(const PkHook *h, PkCar *c) { _Alignas(16) PkEntity e = c->stand.car; if (pk_there(h, &e)) { pk_ask(h, FREEZE, &e, 1, 0, 0, 0); pk_ask(h, NOT_NEEDED, NULL, 1, (uint64_t)(uintptr_t)&e, 0, 0); } memset(&c->stand.car, 0, sizeof c->stand.car); c->stand.set = 0; }
static void pk_one(const PkHook *h, PkCar *c, const PkEntity *me, PkSpot p, DWORD t) {
    PkEntity mine = {0, 0}; int n, bay; float d, side, along;
    if (c->markers && !c->marked && h->marker) { const PkSpot m = {c->bay->x, c->bay->y, c->bay->z, 0}; c->marked = 1; h->marker(m, 0xFAAB68A9u); }
    if (pk_is(&c->stand.car)) {
        const PkBay *b = c->bay + c->stand.bay; PkSpot s; d = pk_flat(&p, b);
        if (!pk_there(h, &c->stand.car)) { pk_line(c, "gone"); memset(&c->stand.car, 0, sizeof c->stand.car); c->stand.set = 0; c->stand.back = pk_later(t, 60000); return; }
        if (pk_ask(h, IN_VEHICLE, me, 3, 0, 0, 0)[0] & 0xff) mine = pk_entity(pk_ask(h, VEHICLE_USED, me, 1, 0, 0, 0));
        s = pk_where(h, &c->stand.car); n = mine.a == c->stand.car.a && mine.b == c->stand.car.b;
        if (n || (c->stand.set && pk_flat(&s, b) > 5) || pk_dead(h, &c->stand.car)) { pk_line(c, "%s", n ? "taken" : "moved or wrecked"); pk_let_go(h, c); c->stand.back = pk_later(t, (DWORD)c->minutes * 60000); return; }
        if (d > PK_LEAVE) { pk_line(c, "left behind"); pk_let_go(h, c); c->stand.back = pk_later(t, 5000); return; }
        if (!c->stand.set && d < PK_GROUND) {          /* now the ground is loaded */
            float a; uint32_t u; pk_ask(h, FREEZE, &c->stand.car, 1, 0, 0, 0); pk_ask(h, ON_GROUND, &c->stand.car, 3, 1, 0, 1); c->stand.set = 1; u = (uint32_t)pk_ask(h, HEADING_OF, &c->stand.car, 0, 0, 0, 0)[0]; memcpy(&a, &u, 4); s = pk_where(h, &c->stand.car);
            pk_line(c, "stands %.2f m and %.0f degrees off its bay, %.2f m above its ground", pk_flat(&s, b), fabsf(remainderf(a - pk_rad(b->h), 6.2831853f)) * 57.29578f, s.z - b->z);
        }
        return;
    }
    d = pk_flat(&p, c->bay); if (c->stand.back) { if ((int32_t)(t - c->stand.back) < 0 || d < PK_AWAY) return; c->stand.back = 0; }          /* a second one never appears before your eyes: you have to be away once its time is up */
    if (d >= PK_COMING || fabsf(p.z - c->bay->z) >= 120) return;
    if (c->stand.look && (int32_t)(t - c->stand.look) < 0) return;
    bay = pk_free(h, c, &p, &side, &along);          /* asks for the list of all cars, slow with some hooks: only when a car is about to be made */
    if (bay == -2) { pk_line(c, "a car of this kind stands there already"); c->stand.back = pk_later(t, 30000); return; }
    if (bay < 0) { pk_line(c, "all %d bays full (in the first one a car %.1f m beside, %.1f m along) or you stand too near, looking again", c->n, side, along); c->stand.look = pk_later(t, 5000); return; }
    { const PkBay *b = c->bay + bay; const PkSpot at = {b->x, b->y, b->z + .8f, 0}; PkEntity e = {0, 0}; union { float f; uint32_t u; } clean = {0};
      if (!h->spawn(c->code, at, pk_rad(b->h), &e) || !pk_there(h, &e)) { c->stand.back = pk_later(t, ++c->stand.fails > 3 ? 600000 : 20000); if (c->stand.fails < 5) pk_line(c, "the game made no car"); return; }
      pk_ask(h, FREEZE, &e, 1, 1, 0, 0); pk_ask(h, LOCKED, &e, 1, 1, 0, 0); pk_ask(h, NEEDS_KEYS, &e, 1, 0, 0, 0); pk_ask(h, HOTWIRE, &e, 1, 0, 0, 0); pk_ask(h, DIRT, &e, 1, clean.u, 0, 0);
      c->stand.car = e; c->stand.bay = bay; c->stand.set = c->stand.fails = 0; c->stand.look = 0; pk_line(c, "made, bay %d", bay + 1); }
}
/* twice a second from the hook's script */
static void pk_script(const PkHook *h) {
    static int ready, first = 1; static PkSpot was; static DWORD calm; const DWORD t = GetTickCount(); PkEntity me; PkSpot p; int i;
    if (!pk_n || ready < 0) return;
    if (!ready) {
        ready = h->init && h->push && h->call && h->exists && h->spawn && h->world ? 1 : -1; for (i = 0; ready > 0 && i < (int)(sizeof PK_NEEDS / 8); ++i) if (!h->exists(PK_NEEDS[i])) ready = -1;
        if (ready < 0) { say("parked: this script hook or game can't park cars, none on the map"); return; }
        for (i = 0; i < pk_n; ++i) say("%s: parked: on, at %s, %d bays", pk_cars[i].name, pk_cars[i].where, pk_cars[i].n);
    }
    me = pk_entity(pk_ask(h, PLAYER_PED_ID, NULL, 0, 0, 0, 0)); if (!pk_there(h, &me) || pk_dead(h, &me)) return;
    p = pk_where(h, &me); if (p.x == 0 && p.y == 0) return;
    /* While a save loads, the player stands somewhere else for a moment, and the ground isn't there yet: a car made then sinks. So nothing until you have been in one piece of the world for a while, after the start and after every leap */
    { const float x = p.x - was.x, y = p.y - was.y; if (first || x * x + y * y > 200.f * 200.f) { calm = t; first = 0; } was = p; if (t - calm < (DWORD)pk_settle * 1000) return; }
    for (i = 0; i < pk_n; ++i) pk_one(h, pk_cars + i, &me, p, t);
}
