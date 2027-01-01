/* Firmer bodywork for add-on cars: only a share of every dent shows. Taken in by Valet's features.c.

   The game (1.0.2.1) keeps a soft body for each car. A hit pushes its corners about; 52a84c0 then copies the corners out (rcx the list of groups, rdx its settings, r8 the soft body, r9d which group, fifth the
   car's corners: 16 bytes each, places in the car, not shifts; back comes the sum of the squares of how far they moved). All that bends hangs on these corners: panels, zones of the parts, joints, lamps.
   There is no stiffness per car, neither in the handling nor in the model. So ours goes in front of that function and moves the corners back towards their place in the undamaged car. The soft body itself
   is not touched. But before a new hit the game gives it the dents the car SHOWS as its own shape (238170: 238e5c, 47fd170). Up to build 16 the share was taken of the whole dent, so of an already shrunk one
   again: after a hard crash every small bump put the car a little back into shape (1 January 2027). Now only what a hit ADDS is held back: from where the soft body was the last time, or from what the car shows
   when it began there again. A dent never gets smaller by itself, and a repair gives exactly the undamaged car.
   Only bodywork that is where it belongs: a bumper that hangs off, falls or lies in the road (its corners are then counted from the bumper, 2 m from where the car has them) is left entirely to the game, and so
   is all that is worked out for loose pieces (238170). Build 11 went on shrinking those up to 1.8 m off.
   A car is known by its own undamaged corners (print= in valet.ini, made by mods/sl63/src/install_valet.py): no other car has them.

   Before including: f_peek, f_room, f_sealed, say(). */
#include <math.h>
typedef struct { const char *name; uint32_t print; float ends, middle; } DnCar;          /* the share of a dent that is left at the front and rear, and at the doors */
enum { DN_COPY = 0x52a84c0, DN_BODY = 0x52a6380, DN_BODY_END = 0x52a6610, DN_MOST = 256, DN_ALL = 1024 };
static const uint8_t DN_WAS[] = {0x55, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x81, 0xec, 0x08};
typedef float (*DnCopy)(uint8_t *groups, uint8_t *settings, void *soft, uint32_t group, float *corners);
static uint8_t *dn_b; static DnCopy dn_copy; static DnCar dn_cars[16]; static int dn_n; static volatile LONG dn_ours, dn_others; static volatile float dn_deep; static uint8_t *volatile dn_state;          /* the car itself, last seen: for dn_watch */
/* where the soft body of a car was at the last copy, and what the car then showed */
typedef struct { uint8_t *state; uint32_t print; DWORD used; float soft[DN_ALL][3], shown[DN_ALL][3]; } DnMem;
static DnMem dn_mem[8]; static SRWLOCK dn_lock = SRWLOCK_INIT; static volatile LONG dn_again;
static DnMem *dn_of(uint8_t *state, uint32_t print) {          /* under the lock. A car not seen before: not-a-number everywhere, which fits nothing */
    DnMem *m = dn_mem; const DWORD t = GetTickCount(); int i;
    for (i = 0; i < 8; ++i) { if (dn_mem[i].state == state && dn_mem[i].print == print) { dn_mem[i].used = t; return dn_mem + i; } if (!dn_mem[i].state || (m->state && t - dn_mem[i].used > t - m->used)) m = dn_mem + i; }
    memset(m, 0xff, sizeof *m); m->state = state; m->print = print; m->used = t; return m;
}
static uint32_t dn_print(const uint32_t *rest, int corners) { uint32_t h = 2166136261u; for (int i = 0; i < corners * 3; ++i) h = (h ^ rest[i]) * 16777619u; return h; }
static float dn_share(const DnCar *c, float along) {          /* rows of corners stand about 2.4, 1.5 and .5 m from the middle: the outer two get the same, or the front would fold into itself */
    float t = (fabsf(along) - .6f) / .7f; t = t < 0 ? 0 : t > 1 ? 1 : t; return c->middle + (c->ends - c->middle) * t * t * (3 - 2 * t);
}
__attribute__((used)) static float dn_run(uint8_t *groups, uint8_t *settings, void *soft, uint32_t group, float *corners, uint8_t *rsi, const uint8_t *back) {
    const size_t from = (size_t)(back - dn_b); uint8_t *state, *table; const DnCar *c = NULL; const float *rest; float old[DN_MOST][3], was[DN_MOST][3], most = 0, sum = 0, keep, go = 0, on = 0, anew = 0, apart = 0; int same = 1; uint32_t print = 0; uint16_t n, first; int i, j;
    state = from > DN_BODY && from < DN_BODY_END ? rsi : NULL;          /* the car's state is at hand there */
    table = state ? *(uint8_t **)(state + 0x78) : NULL;
    if (!table || *(uint8_t **)(table + 0x30) != groups || *(uint8_t **)(table + 0xf0) != settings) return dn_copy(groups, settings, soft, group, corners);
    rest = *(const float **)(table + 0x40); n = *(uint16_t *)(table + 0x48);
    if (rest && n) { print = dn_print((const uint32_t *)rest, n); for (i = 0; i < dn_n && !c; ++i) if (dn_cars[i].print == print) c = dn_cars + i; }
    if (!c) { InterlockedIncrement(&dn_others); return dn_copy(groups, settings, soft, group, corners); }
    if (!group && !*(uint16_t *)(state + 0x98)) dn_state = state;
    first = *(uint16_t *)(groups + 22 * group + 6); { const uint16_t all = n; n = *(uint16_t *)(groups + 22 * group + 4); if (!n || n > DN_MOST || first + n > all || all > DN_ALL) return dn_copy(groups, settings, soft, group, corners); }
    corners += 4 * first; rest += 3 * first;
    for (i = 0; i < n; ++i) memcpy(old[i], corners + 4 * i, 12);
    dn_copy(groups, settings, soft, group, corners - 4 * first);
    for (i = 0; i < n; ++i) { float s = 0; for (j = 0; j < 3; ++j) { const float d = corners[4 * i + j] - rest[3 * i + j]; s += d * d; } if (s > most) most = s; }
    most = sqrtf(most); if (most > dn_deep && most < 3) dn_deep = most;
    keep = group ? (most - .35f) / .25f : (most - 1.2f) / .6f; keep = keep < 0 ? 0 : keep > 1 ? 1 : keep;          /* further away is no dent but a part on its own way: as the game has it, without a jump in between */
    if (!(most < 100)) keep = 1;
    AcquireSRWLockExclusive(&dn_lock); { const DnMem *m = dn_of(state, print);          /* only good when the car still shows what we last made: not after a repair, nor for another car in its place */
        for (i = 0; i < n; ++i) for (j = 0; j < 3; ++j) { was[i][j] = m->soft[first + i][j]; same &= fabsf(m->shown[first + i][j] - old[i][j]) < .001f; } } ReleaseSRWLockExclusive(&dn_lock);
    for (i = 0; i < n; ++i) for (j = 0; j < 3; ++j) { const float d = corners[4 * i + j] - was[i][j], e = corners[4 * i + j] - old[i][j], f = was[i][j] - old[i][j]; on += d * d; anew += e * e; apart += f * f; }
    if (!same || !(on < anew)) { if (same && apart > 1e-4f * n) InterlockedIncrement(&dn_again); memcpy(was, old, sizeof *old * n); }          /* it began again from what the car shows: nearer to that than to where it was */
    for (i = 0; i < n; ++i) { float s = 0; for (j = 0; j < 3; ++j) { const float d = corners[4 * i + j] - was[i][j]; s += d * d; } if (s > go) go = s; }
    go = sqrtf(go) * keep * 3;          /* the further away, the faster it catches up with the game: with the movement, so it neither jumps nor creeps while it stands still */
    AcquireSRWLockExclusive(&dn_lock); { DnMem *m = dn_of(state, print);
        for (i = 0; i < n; ++i) {
            const float k = dn_share(c, rest[3 * i + 1]); float raw[3], left = 0;
            for (j = 0; j < 3; ++j) { raw[j] = corners[4 * i + j]; if (most < 100 && most > .001f) corners[4 * i + j] = old[i][j] + (raw[j] - was[i][j]) * k; left += (raw[j] - corners[4 * i + j]) * (raw[j] - corners[4 * i + j]); }
            left = sqrtf(left);
            for (j = 0; j < 3; ++j) { float *at = corners + 4 * i + j, d; if (left > 0) *at += (raw[j] - *at) * (go < left ? go / left : 1); d = *at - old[i][j]; sum += d * d; m->soft[first + i][j] = raw[j]; m->shown[first + i][j] = *at; }
        } } ReleaseSRWLockExclusive(&dn_lock);
    InterlockedIncrement(&dn_ours); return sum;
}
__attribute__((naked, used)) static void dn_entry(void) {          /* the same four registers, then: the corners, rsi, who called */
    __asm__("mov (%rsp),%r10\n\tsub $0x48,%rsp\n\tmov 0x70(%rsp),%rax\n\tmov %rax,0x20(%rsp)\n\tmov %rsi,0x28(%rsp)\n\tmov %r10,0x30(%rsp)\n\tcall dn_run\n\tadd $0x48,%rsp\n\tret");
}
static const char *dn_install(uint8_t *b) {          /* NULL: done, else why not */
    uint8_t there[16], *at = b + DN_COPY, *m; uint64_t to; int64_t far_; int32_t rel; DWORD old, tmp; __int128 was, now; int done; static const char other[] = "the game's code isn't what it was read from, nothing touched";
    if (!f_peek(at, there, 16) || memcmp(there, DN_WAS, 16) || ((uintptr_t)at & 15)) return other;
    if (!(m = f_room(at))) return "no room near the game";
    memcpy(m, "\xff\x25\x0a\0\0\0", 6); to = (uint64_t)(void *)dn_entry; memcpy(m + 16, &to, 8);          /* 0: to ours */
    memcpy(m + 32, DN_WAS, 5); memcpy(m + 37, "\xff\x25\x05\0\0\0", 6); to = (uint64_t)(at + 5); memcpy(m + 48, &to, 8);          /* 32: the three pushes ours stands on, and on in the game's */
    if (!f_sealed(m)) return "no code allowed near the game";
    dn_b = b; dn_copy = (DnCopy)(void *)(m + 32); far_ = m - (at + 5); rel = (int32_t)far_;
    if (far_ != rel || !VirtualProtect(at, 16, PAGE_EXECUTE_READWRITE, &old)) return "the game's code can't be changed here";
    memcpy(&was, DN_WAS, 16); now = was; *(uint8_t *)&now = 0xe9; memcpy((uint8_t *)&now + 1, &rel, 4);
    done = __sync_bool_compare_and_swap((volatile __int128 *)at, was, now); VirtualProtect(at, 16, old, &tmp); FlushInstructionCache(GetCurrentProcess(), at, 16);
    return done ? NULL : "the code changed meanwhile";
}
/* a line for the log when there is something new, else NULL */
static const char *dn_told(void) {
    static int lines; static float said; static char t[160]; static LONG first; const float deep = dn_deep; if (!dn_n || lines >= 12) return NULL;
    if (!first && dn_others && !dn_ours) { first = 1; return "another car's dents seen, left alone"; }
    if (!dn_ours || (deep <= said + .10f && said > 0)) return NULL;
    said = deep > .001f ? deep : .001f; ++lines; snprintf(t, sizeof t, "ours held back %ld times, the deepest would have been %.0f cm, %ld hits began from the dents there were", (long)dn_ours, deep * 100, (long)dn_again); return t;
}
/* for the log: what the game says about the two bumpers whenever that changes, to see what a repair does. Groups 5 and 6 on the Zion; asked from our own thread, reading only */
static const char *dn_watch(void) {
    static int lines, was[2] = {-1, -1}; static float at[2]; static uint8_t *who; static char t[200]; uint8_t *state = dn_state, *table, *states, *groups, now[2]; const uint8_t *corners; const float *rest; int32_t count; int i, news = 0; float mid[2] = {0, 0};
    if (!state || lines >= 60 || !f_peek(state + 0x78, &table, 8) || !f_peek(table + 0x40, &rest, 8) || !f_peek(state + 0x12c, &count, 4) || count < 7 || !f_peek(state + 0x130, &states, 8) || !f_peek(states + 5, now, 2) || !f_peek(state + 0x140, &corners, 8) || !f_peek(table + 0x30, &groups, 8)) return NULL;
    for (i = 0; i < 2; ++i) {
        uint16_t g[11]; float c[16][4], r[16][3]; int j; if (!f_peek(groups + 22 * (5 + i), g, 22) || g[2] != 16 || !f_peek(corners + 16 * g[3], c, sizeof c) || !f_peek(rest + 3 * g[3], r, sizeof r)) return NULL;
        for (j = 0; j < 16; ++j) mid[i] += (c[j][1] - r[j][1]) / 16;
        if (now[i] != was[i] || fabsf(mid[i] - at[i]) > .25f) news = 1;
    }
    if (who == state && !news) return NULL;
    who = state; ++lines; for (i = 0; i < 2; ++i) { was[i] = now[i]; at[i] = mid[i]; }
    snprintf(t, sizeof t, "bumpers, front and rear: state %02x and %02x, %.0f and %.0f cm from their place", now[0], now[1], mid[0] * 100, mid[1] * 100); return t;
}
