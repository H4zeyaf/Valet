/* dstorage.c: the patches for reads that go through Microsoft's DirectStorage (native ports). Part of the fork, included
 * by s21carloader.c: it uses its patches, its check of the archive and its log.
 *
 * LarpMoreBetter 0.9.x reads the game's archives with dstorage.dll, which opens and reads the files itself, so the
 * NtReadFile hook never sees those reads and the game gets a mix of new and old bytes. Here a request for a patched
 * place is pointed at the same bytes inside the .carpatch file. A request that is only partly in one is put together in
 * a small file of its own. Nothing in the game's own files is written. */
#include <winioctl.h>

typedef HRESULT(WINAPI *DsGetFactory)(const GUID *, void **);
typedef void(WINAPI *DsEnqueue)(void *, uint8_t *);
#define DS_SLOT(obj, n) ((*(void ***)(obj))[n])
#define DS_MIXES 512

static const GUID ds_iid_factory = {0x6924ea0c, 0xc3cd, 0x4826, {0xb1, 0x0a, 0xf6, 0x4f, 0x4e, 0xd9, 0x27, 0xc1}};
static const GUID ds_iid_file = {0x5de95e7b, 0x955a, 0x4868, {0xa7, 0x3c, 0x24, 0x3b, 0x29, 0xf4, 0xb8, 0xda}};
static const GUID ds_iid_queue = {0xcfdbd83f, 0x9e06, 0x4fda, {0x8e, 0xa5, 0x69, 0x04, 0x21, 0x37, 0xf4, 0x9b}};

typedef struct { const Patch *patch; uint64_t from; uint32_t size; void *file; } DsMix; /* kept: the same read comes again */

static DsEnqueue g_ds_enqueue;
static void *g_ds_factory, *g_ds_file[MAX_PATCHES]; /* each patch file, opened for DirectStorage */
static wchar_t g_ds_dir[MAX_PATH + 32];             /* <mods>\s21carloader */
static DsMix g_ds_mix[DS_MIXES];
static int g_ds_mixes;
static volatile LONG g_ds_said[MAX_PATCHES], g_ds_trouble;
static SRWLOCK g_ds_lock = SRWLOCK_INIT;

static HRESULT ds_open(const wchar_t *path, void **out) {
    typedef HRESULT(WINAPI * Open)(void *, const wchar_t *, const GUID *, void **);
    return ((Open)DS_SLOT(g_ds_factory, 4))(g_ds_factory, path, &ds_iid_file, out);
}

/* the archive behind a request, opened again without knowing its path */
static HANDLE ds_open_same(const BY_HANDLE_FILE_INFORMATION *f) {
    wchar_t drive[] = L"A:\\";
    HANDLE root = INVALID_HANDLE_VALUE;
    for (DWORD m = GetLogicalDrives(); m && root == INVALID_HANDLE_VALUE; m >>= 1, drive[0]++) {
        DWORD serial = 0;
        if (!(m & 1) || GetDriveTypeW(drive) == DRIVE_REMOVABLE ||
            !GetVolumeInformationW(drive, NULL, 0, &serial, NULL, NULL, NULL, 0) || serial != f->dwVolumeSerialNumber) continue;
        root = CreateFileW(drive, 0, 7, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    }
    if (root == INVALID_HANDLE_VALUE) return root;
    FILE_ID_DESCRIPTOR d = {0};
    d.dwSize = sizeof d;
    d.Type = FileIdType;
    d.FileId.LowPart = f->nFileIndexLow;
    d.FileId.HighPart = (LONG)f->nFileIndexHigh;
    HANDLE h = OpenFileById(root, &d, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, 0);
    CloseHandle(root);
    return h;
}

static int ds_ours(const Part *r, uint64_t from, uint32_t size) {
    return from < r->offset + r->new_length && from + size > r->offset && (!r->start_count || starts_at(r, from));
}

/* The bytes of a request that is only partly ours: the archive's own, with our new ones laid over. NULL: not possible. */
static void *ds_mix(const Patch *p, const BY_HANDLE_FILE_INFORMATION *f, uint64_t from, uint32_t size) {
    void *file = NULL;
    uint8_t *b = NULL;
    HANDLE archive = INVALID_HANDLE_VALUE;
    AcquireSRWLockExclusive(&g_ds_lock);
    for (int i = 0; i < g_ds_mixes; i++)
        if (g_ds_mix[i].patch == p && g_ds_mix[i].from == from && g_ds_mix[i].size == size) {
            file = g_ds_mix[i].file;
            goto done;
        }
    if (g_ds_mixes == DS_MIXES || !(b = malloc(size)) || (archive = ds_open_same(f)) == INVALID_HANDLE_VALUE) goto done;
    IO_STATUS_BLOCK io = {0};
    LARGE_INTEGER at;
    at.QuadPart = (LONGLONG)from;
    /* the real function: these must be the archive's own bytes */
    if (g_read(archive, NULL, NULL, NULL, &io, b, size, &at, NULL) != 0 || io.Information != size) goto done;
    for (int i = p->first; i < p->first + p->count; i++) {
        const Part *r = &g_parts[i];
        if (!ds_ours(r, from, size)) continue;
        uint64_t s = from > r->offset ? from : r->offset;
        uint64_t e = from + size < r->offset + r->new_length ? from + size : r->offset + r->new_length;
        memcpy(b + (s - from), r->new_bytes + (s - r->offset), e - s);
    }
    wchar_t path[MAX_PATH + 64];
    DWORD put = 0;
    _snwprintf(path, MAX_PATH + 64, L"%ls\\ds_mix_%d.tmp", g_ds_dir, g_ds_mixes);
    HANDLE out = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (out == INVALID_HANDLE_VALUE) goto done;
    int ok = WriteFile(out, b, size, &put, NULL) && put == size;
    CloseHandle(out);
    if (!ok || FAILED(ds_open(path, &file))) {
        file = NULL;
        goto done;
    }
    g_ds_mix[g_ds_mixes++] = (DsMix){p, from, size, file};
done:
    ReleaseSRWLockExclusive(&g_ds_lock);
    if (archive != INVALID_HANDLE_VALUE) CloseHandle(archive);
    free(b);
    return file;
}

/* DSTORAGE_REQUEST: options 16 bytes (the source is a file when bit 0 of byte 8 is 0), then file, offset, size.
 * The call copies the request, so it is changed for the call and put back. */
static void WINAPI ds_enqueue_hook(void *queue, uint8_t *request) {
    if (!request || (request[8] & 1)) goto pass;
    void **file = (void **)(request + 16);
    uint64_t *offset = (uint64_t *)(request + 24);
    uint32_t size = *(uint32_t *)(request + 32);
    const uint64_t from = *offset;
    if (!*file || from >= g_last || from + size <= g_first) goto pass;
    BY_HANDLE_FILE_INFORMATION info;
    int known = 0;
    for (int k = 0; k < g_patch_count; k++) {
        Patch *p = &g_patches[k];
        if (p->state == 2 || !g_ds_file[k]) continue;
        const Part *hit = NULL;
        int hits = 0;
        for (int i = p->first; i < p->first + p->count; i++)
            if (ds_ours(&g_parts[i], from, size)) hit = &g_parts[i], hits++;
        if (!hits) continue;
        if (!known) {
            typedef HRESULT(WINAPI * Info)(void *, BY_HANDLE_FILE_INFORMATION *);
            if (FAILED(((Info)DS_SLOT(*file, 4))(*file, &info))) goto pass;
            known = 1;
        }
        if (((uint64_t)info.nFileSizeHigh << 32 | info.nFileSizeLow) != p->archive_size) continue;
        if (!p->state) {
            HANDLE archive = ds_open_same(&info);
            if (archive == INVALID_HANDLE_VALUE) {
                if (InterlockedIncrement(&g_ds_trouble) <= 20)
                    say("DirectStorage: %ls: the archive cannot be opened (%lu), this read is left alone", p->name, GetLastError());
                goto pass;
            }
            usable(archive, p);
            CloseHandle(archive);
        }
        if (p->state != 1) goto pass;
        void *to = g_ds_file[k];
        uint64_t at = 0;
        int whole = hits == 1 && from >= hit->offset && from + size <= hit->offset + hit->new_length;
        if (whole) {
            at = (uint64_t)(hit->new_bytes - p->data) + (from - hit->offset);
        } else if (!(to = ds_mix(p, &info, from, size))) {
            if (InterlockedIncrement(&g_ds_trouble) <= 20)
                say("DirectStorage: %ls: %u bytes at %llu could NOT be put together, the original is read", p->name, size, (unsigned long long)from);
            goto pass;
        }
        if (InterlockedIncrement(&g_ds_said[k]) <= 8)
            say("DirectStorage: %ls: part %d given%s (%u bytes at +%lld)", p->name, (int)(hit - g_parts) - p->first,
                whole ? "" : ", put together", size, (long long)(from - hit->offset));
        void *before = *file;
        *file = to;
        *offset = at;
        g_ds_enqueue(queue, request);
        *file = before;
        *offset = from;
        return;
    }
pass:
    g_ds_enqueue(queue, request);
}

static DWORD WINAPI ds_thread(void *unused) {
    (void)unused;
    HMODULE ds = NULL;
    for (int i = 0; i < 60000 && !(ds = GetModuleHandleW(L"dstorage.dll")); i++) Sleep(5);
    if (!ds) {
        say("DirectStorage: not loaded by the game, nothing to do");
        return 0;
    }
    DsGetFactory get = (DsGetFactory)(void *)GetProcAddress(ds, "DStorageGetFactory");
    if (!get || FAILED(get(&ds_iid_factory, &g_ds_factory))) {
        say("DirectStorage: no factory, its reads stay as they are");
        return 0;
    }
    wchar_t path[MAX_PATH + 200];
    WIN32_FIND_DATAW fd;
    _snwprintf(path, MAX_PATH + 200, L"%ls\\ds_mix_*.tmp", g_ds_dir); /* those of the last run */
    HANDLE find = FindFirstFileW(path, &fd);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            _snwprintf(path, MAX_PATH + 200, L"%ls\\%ls", g_ds_dir, fd.cFileName);
            DeleteFileW(path);
        } while (FindNextFileW(find, &fd));
        FindClose(find);
    }
    for (int k = 0; k < g_patch_count; k++) {
        _snwprintf(path, MAX_PATH + 200, L"%ls\\cache\\%ls", g_ds_dir, g_patches[k].name);
        if (FAILED(ds_open(path, &g_ds_file[k]))) {
            g_ds_file[k] = NULL;
            say("DirectStorage: %ls: cannot be opened, its reads stay as they are", g_patches[k].name);
        }
    }
    struct { uint64_t source; uint16_t capacity; int8_t priority; const char *name; void *device; } desc = {0, 0x80, 0, "s21carloader", NULL};
    typedef HRESULT(WINAPI * Create)(void *, const void *, const GUID *, void **);
    void *queue = NULL; /* kept: all queues share this one's table */
    HRESULT hr = ((Create)DS_SLOT(g_ds_factory, 3))(g_ds_factory, &desc, &ds_iid_queue, &queue);
    if (FAILED(hr) || !queue) {
        say("DirectStorage: no queue (%08lx), its reads stay as they are", hr);
        return 0;
    }
    void **slot = &DS_SLOT(queue, 3);
    DWORD old;
    g_ds_enqueue = (DsEnqueue)*slot;
    if (!VirtualProtect(slot, sizeof *slot, PAGE_READWRITE, &old)) {
        say("DirectStorage: the table cannot be changed (%lu)", GetLastError());
        return 0;
    }
    InterlockedExchangePointer(slot, (void *)ds_enqueue_hook);
    VirtualProtect(slot, sizeof *slot, old, &old);
    say("DirectStorage: ready");
    return 0;
}

/* From DllMain: DirectStorage itself can only be asked once the loading is over, so on a thread of its own. */
static void ds_start(const wchar_t *mods) {
    _snwprintf(g_ds_dir, MAX_PATH + 32, L"%ls\\s21carloader", mods);
    HANDLE t = CreateThread(NULL, 0, ds_thread, NULL, 0, NULL);
    if (t) CloseHandle(t);
}
