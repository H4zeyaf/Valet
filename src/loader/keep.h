/* Parts of add-on cars that never come off. Taken in by features.c after dents.h.

   A hard hit goes to 268e570 (rcx the car's physics object, rdx 1024 bits, one a part: which breakable parts to take off). Nothing there asks how strong a part is: the strength in the part's record (model header +0x20, 112 bytes a part,
   half float at +0x66) is only looked at on the way there, and not on every way. So ours goes in front and takes out of the list every part marked with strength -2: the game's own cars have 100, 300, 5000 or -1, never -2,
   and below 0 already means never to the game. No car has to be told apart, the model says it. The other ways off ask 615870 (rcx the car's damage state, edx a group of its crash table): may it come off? Ours answers no for the joints named in a car's [keep] of valet.ini, the car known by the same print as in
   dents.h. The model's flag 4, which 615870 reads, must NOT be taken off instead: the game then finds no group for the part and crashes (SL63 builds 25 and 26). Only cars with a [keep] are touched. */
enum { KP_BREAK = 0x268e570, KP_MAY = 0x615870, KP_MARK = 0xc000 };
typedef struct { uint32_t print; int joint[6], n; } KpCar;
static KpCar kp_cars[16]; static int kp_n; static uint8_t (*kp_was_may)(uint8_t *, uint32_t);
__attribute__((used)) static uint8_t *kp_next; static volatile LONG kp_held;
__attribute__((used)) static void kp_filter(uint8_t *body, uint32_t *list) {
    uint8_t *model, *parts, bits[32]; uint16_t n, strength; int i;
    if (!f_peek(body + 0x1a8, &model, 8) || !f_peek(model + 0x20, &parts, 8) || !f_peek(model + 0x34, &n, 2) || !f_peek(list, bits, 32)) return;
    for (i = 0; i < n && i < 256; ++i) if (bits[i >> 3] & 1 << (i & 7) && f_peek(parts + 0x66 + 112 * i, &strength, 2) && strength == KP_MARK) { list[i >> 5] &= ~(1u << (i & 31)); InterlockedIncrement(&kp_held); }
}
__attribute__((naked, used)) static void kp_entry(void) {          /* the four arguments kept, the stack as it was, on into the game's */
    __asm__("push %rcx\n\tpush %rdx\n\tpush %r8\n\tpush %r9\n\tsub $0x28,%rsp\n\tcall kp_filter\n\tadd $0x28,%rsp\n\tpop %r9\n\tpop %r8\n\tpop %rdx\n\tpop %rcx\n\tjmp *kp_next(%rip)");
}
static uint8_t kp_may(uint8_t *state, uint32_t group) {
    const uint8_t yes = kp_was_may(state, group); const uint8_t *table, *rest; uint16_t n, joint; uint32_t h = 2166136261u; int i, k;
    if (!yes) return 0;          /* the game's own has read the table and found the group, so both are there */
    table = *(uint8_t **)(state + 0x78); rest = *(uint8_t **)(table + 0x40); n = *(uint16_t *)(table + 0x48);
    if (!rest || !n) return yes;
    for (i = 0; i < n * 3; ++i) h = (h ^ ((const uint32_t *)rest)[i]) * 16777619u;
    joint = *(uint16_t *)(*(uint8_t **)(table + 0x30) + 22 * group + 12);
    for (i = 0; i < kp_n; ++i) if (kp_cars[i].print == h) for (k = 0; k < kp_cars[i].n; ++k) if (kp_cars[i].joint[k] == joint) { InterlockedIncrement(&kp_held); return 0; }
    return yes;
}
static const uint8_t KP_MAY_WAS[] = {0x48, 0x8b, 0x41, 0x78, 0x44, 0x0f, 0xb7, 0x40, 0x38, 0x41, 0x39, 0xd0, 0x76, 0x47};
/* 'at' goes to 'ours'; back: the game's first 'moved' bytes, then on in the game's */
static const char *kp_hook(uint8_t *at, const uint8_t *were, size_t len, int moved, void *ours, uint8_t **back) {
    uint8_t there[16], *m; uint64_t to; int64_t far_; int32_t rel; DWORD old, tmp; __int128 was, now; int done; static const char other[] = "the game's code isn't what it was read from, nothing touched";
    if (!f_peek(at, there, 16) || memcmp(there, were, len) || ((uintptr_t)at & 15)) return other;
    if (!(m = f_room(at))) return "no room near the game";
    memcpy(m, "\xff\x25\x0a\0\0\0", 6); to = (uint64_t)ours; memcpy(m + 16, &to, 8);          /* 0: to ours */
    memcpy(m + 32, there, moved); memcpy(m + 32 + moved, "\xff\x25\0\0\0\0", 6); to = (uint64_t)(at + moved); memcpy(m + 38 + moved, &to, 8);
    if (!f_sealed(m)) return "no code allowed near the game";
    *back = m + 32; far_ = m - (at + 5); rel = (int32_t)far_;
    if (far_ != rel || !VirtualProtect(at, 16, PAGE_EXECUTE_READWRITE, &old)) return "the game's code can't be changed here";
    memcpy(&was, there, 16); now = was; *(uint8_t *)&now = 0xe9; memcpy((uint8_t *)&now + 1, &rel, 4);
    done = __sync_bool_compare_and_swap((volatile __int128 *)at, was, now); VirtualProtect(at, 16, old, &tmp); FlushInstructionCache(GetCurrentProcess(), at, 16);
    return done ? NULL : "the code changed meanwhile";
}
static const uint8_t KP_WAS[] = {0x55, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x53, 0xb8, 0x48, 0x27, 0x00};
static const char *kp_install(uint8_t *b) {          /* NULL: done, else why not. Both or a line that says which not */
    uint8_t *back = NULL; const char *no = kp_hook(b + KP_MAY, KP_MAY_WAS, sizeof KP_MAY_WAS, 9, (void *)kp_may, &back);
    if (no) return no;
    kp_was_may = (uint8_t (*)(uint8_t *, uint32_t))(void *)back;          /* set before any group of ours can be asked about: no car is out this early */
    return kp_hook(b + KP_BREAK, KP_WAS, sizeof KP_WAS, 5, (void *)kp_entry, &kp_next);
}
static const char *kp_told(void) {          /* a line for the log when there is something new, else NULL */
    static int lines; static LONG said; static char t[120]; const LONG n = kp_held; if (lines >= 8 || n == said) return NULL;
    said = n; ++lines; snprintf(t, sizeof t, "a hit tried to take off a held part, %ld times by now", (long)n); return t;
}
