/* Mod shop parts that fell off and were repaired: taken off and fitted again. Taken in by features.c before the script hook's part.

   After a repair the car has such a part again, with its joint in place, shown and on the list of what is drawn (recorded in the game six times, 1 January 2027), and still it is not to be seen until it is looked at in the mod shop,
   which takes it off and puts it on. So that is done here, for our own cars' parts only ([part1] of valet.ini), through ViceHook's getVehicleParts, removeVehiclePart and addVehiclePart (0.9.0 and newer).
   1. In the game's own thread, every frame (cars with [spoiler]: called from there): a panel's joint is hidden for 0x10 while the panel is off the car. Gone, then back: that panel was mended.
   2. On the script's thread: the car the player sits in, its parts on that panel (joint= in [part1]; without it every part of ours) off and on again. What else went off with them is put back too.
   Before including: f_peek, f_parts, f_part_count, say(). */
enum { RF_CARS = 8, RF_JOINTS = 8, RF_SETTLE = 50, RF_GAP = 100,          /* ms: after the repair, and between off and on, some frames each (900 and 250 in build 25: worked, but the part came a second late) */
       RF_GIVE_UP = 600000, RF_LIST = 400 };
typedef struct { uint8_t *phys; uint32_t gone; } RfCar;
static RfCar rf_car[RF_CARS]; static int rf_joint[RF_JOINTS], rf_joints, rf_next; static volatile LONG rf_mended, rf_frames, rf_went, rf_came; static volatile LONG rf_since;          /* one bit a joint of rf_joint */
static void rf_plan(void) {          /* the joints our parts hang on, once; bumpers, hood and boot of the Zion for parts that don't say */
    static const int usual[] = {5, 17, 44, 48}; int i, k, all = 0; rf_joints = 0;
    for (i = 0; i < f_part_count + 4; ++i) { int j; if (i < f_part_count) { j = f_parts[i].joint; if (j == -2) continue; if (j < 0) { all = 1; continue; } } else { if (!all) break; j = usual[i - f_part_count]; }
        if (j == 0) continue; for (k = 0; k < rf_joints && rf_joint[k] != j; ++k) ; if (k == rf_joints && k < RF_JOINTS) rf_joint[rf_joints++] = j; }          /* 0, the body itself, never comes off */
}
/* every frame, `inst` the car as spoiler.h has it */
static void rf_look(uint8_t *inst) {
    uint8_t *phys, *marks; int32_t n; uint32_t off = 0; int i; RfCar *c = NULL; ++rf_frames; if (!rf_joints || !f_peek(inst + 0x170, &phys, 8) || !phys || !f_peek(phys + 0x1c8, &marks, 8) || !marks || !f_peek(phys + 0x1c4, &n, 4)) return;
    for (i = 0; i < rf_joints; ++i) { uint8_t m; if (rf_joint[i] >= n || !f_peek(marks + 6 * (size_t)rf_joint[i] + 5, &m, 1)) return; if (m & 0x10) off |= 1u << i; }
    for (i = 0; i < RF_CARS; ++i) if (rf_car[i].phys == phys) { c = rf_car + i; break; }
    if (!c) { if (!off) return; c = rf_car + rf_next; rf_next = (rf_next + 1) % RF_CARS; c->phys = phys; c->gone = 0; }
    if (off & ~c->gone) InterlockedOr(&rf_went, (LONG)(off & ~c->gone));
    if (c->gone & ~off) { InterlockedOr(&rf_came, (LONG)(c->gone & ~off)); InterlockedExchange(&rf_since, (LONG)GetTickCount()); InterlockedOr(&rf_mended, (LONG)(c->gone & ~off)); }
    c->gone = off; if (!off) c->phys = NULL;
}
/* for the log, from our own thread: whether it is asked at all, what came off, what is back */
static void rf_told(void) {
    static int first, lines; const LONG went = InterlockedExchange(&rf_went, 0), came = InterlockedExchange(&rf_came, 0); int i; if (!first && rf_frames) { first = 1; say("refit: the game comes by; %d of the car's joints are looked at", rf_joints); }
    for (i = 0; i < rf_joints && lines < 60; ++i) { if (went >> i & 1) { ++lines; say("refit: the panel at joint %d is off the car", rf_joint[i]); } if (came >> i & 1) { ++lines; say("refit: the panel at joint %d is back", rf_joint[i]); } }
}
/* why nothing is done yet, once for each new reason */
static void rf_why(int code, const char *text, int number) { static int was, lines; if (code == was || lines >= 40) return; was = code; if (code) { ++lines; say("refit: %s (%d)", text, number); } }
/* --- the script's side --- */
typedef struct { uint64_t a, b; } RfEntity;          /* a car or a person is TWO cells in this game (ViceHook's types.h), handed over whole. Half of it is nobody: build 24 asked so and heard "sits in no car" */
typedef struct { void (*wait)(DWORD); void (*init)(uint64_t); void (*push)(uint64_t); uint64_t *(*call)(void); int (*parts)(RfEntity, uint32_t *, int); BOOL (*add)(RfEntity, uint32_t), (*off)(RfEntity, uint32_t); } RfHook;
static int rf_has(const uint32_t *l, int n, uint32_t id) { int i; for (i = 0; i < n; ++i) if (l[i] == id) return 1; return 0; }
static RfEntity rf_players_car(const RfHook *h) {
    static const RfEntity none; RfEntity ped; uint64_t *r; h->init(0x6471F11FF69D8A77ull); r = h->call(); if (!r) return none; ped.a = r[0]; ped.b = r[1]; if (!ped.a && !ped.b) return none;          /* PLAYER_PED_ID */
    h->init(0xE5D157829F6B52FEull); h->push(ped.a); h->push(ped.b); h->push(0); r = h->call(); if (!r) return none; ped.a = r[0]; ped.b = r[1]; return ped;          /* GET_VEHICLE_PED_IS_USING */
}
/* now and then from the script. 1: refitted something */
static int rf_script(const RfHook *h) {
    static uint32_t was[RF_LIST], now[RF_LIST], take[32]; static int told_old, told; int n, m, k, i, t, lost = 0, back = 0; RfEntity car; const LONG bits = rf_mended; const DWORD age = GetTickCount() - (DWORD)rf_since;
    if (!bits) { rf_why(0, "", 0); return 0; } if (age < RF_SETTLE) return 0;
    if (!h->parts || !h->add || !h->off || !h->init || !h->push || !h->call) { if (!told_old) { told_old = 1; say("refit: this ViceHook can't fit parts (needs 0.9.0)"); } InterlockedAnd(&rf_mended, ~bits); return 0; }
    if (age > RF_GIVE_UP) { rf_why(1, "given up, nobody sat in the car; minutes", (int)(age / 60000)); InterlockedAnd(&rf_mended, ~bits); return 0; }
    car = rf_players_car(h); if (!car.a && !car.b) { rf_why(2, "waiting: the player sits in no car", 0); return 0; }
    if ((n = h->parts(car, was, RF_LIST)) <= 0 || n > RF_LIST) { rf_why(3, "waiting: the hook can't tell this car's parts", n); return 0; }
    for (i = t = 0; i < f_part_count && t < 32; ++i) { int on = f_parts[i].joint == -1; for (k = 0; k < rf_joints; ++k) if (bits >> k & 1 && rf_joint[k] == f_parts[i].joint) on = 1; if (on && f_parts[i].kit && rf_has(was, n, f_parts[i].kit)) take[t++] = f_parts[i].kit; }
    if (!t) { int ours = 0; for (i = 0; i < f_part_count; ++i) ours |= f_parts[i].joint != -2 && rf_has(was, n, f_parts[i].kit); rf_why(4, ours ? "none of ours is fitted on that panel; parts on the car" : "waiting: not a car with parts of ours; parts on it", n); if (ours || age > 20000) InterlockedAnd(&rf_mended, ~bits); return 0; }          /* our car, but stock on that panel: nothing to do. Another car: for a while it may still be the other way round */
    InterlockedAnd(&rf_mended, ~bits);
    for (i = 0; i < t; ++i) h->off(car, take[i]);
    h->wait(RF_GAP); for (i = 0; i < t; ++i) h->add(car, take[i]);
    for (k = 0; k < 4; ++k) {          /* everything that was on must be on again */
        h->wait(250); m = h->parts(car, now, RF_LIST); if (m <= 0 || m > RF_LIST) break;
        for (i = lost = 0; i < n; ++i) if (!rf_has(now, m, was[i])) { ++lost; ++back; h->add(car, was[i]); } if (!lost) break;
    }
    if (told < 30) { ++told; say("refit: %d part%s of ours fitted again after a repair (first %08x); %d parts on the car before, %d after%s", t, t == 1 ? "" : "s", take[0], n, m, lost ? ", SOME DID NOT COME BACK" : back ? ", others put back as well" : ""); } return 1;
}
