/* Where the game's files are, so that nobody has to write it in s21carloader.ini. Taken in by s21carloader.c.
 * The loader runs inside the game, so it can ask: what the layer was told (LARP_GAME_DIR), where the game's program
 * was loaded from, what the command line names, where the program works from. The answer goes to s21build.exe.
 * Only when none of that says anything, and the player has written no game= line, is a folder near the mods folder
 * looked for. A folder counts only if it holds game_scarlett_master.exe. */

#define GAME_EXE L"game_scarlett_master.exe"
#define GAME_PATH 1024

static int holds_game(const wchar_t *folder) {
    wchar_t p[GAME_PATH + 64];
    _snwprintf(p, GAME_PATH + 63, L"%ls\\" GAME_EXE, folder);
    p[GAME_PATH + 63] = 0;
    DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

/* what may name the game: its folder, a file in it, or the folder above its `game` folder. 1: out has the folder */
static int game_at(const wchar_t *what, wchar_t *out) {
    wchar_t p[GAME_PATH], full[GAME_PATH];
    while (*what == L'"' || *what == L' ') what++;
    size_t n = wcslen(what);
    while (n && (what[n - 1] == L'"' || what[n - 1] == L' ' || what[n - 1] == L'\\' || what[n - 1] == L'/')) n--;
    if (!n || n >= GAME_PATH - 8) return 0;
    memcpy(p, what, n * sizeof *p);
    p[n] = 0;
    DWORD got = GetFullPathNameW(p, GAME_PATH - 8, full, NULL);
    if (!got || got >= GAME_PATH - 8) return 0;
    DWORD a = GetFileAttributesW(full);
    if (a == INVALID_FILE_ATTRIBUTES) return 0;
    if (!(a & FILE_ATTRIBUTE_DIRECTORY)) {
        wchar_t *end = wcsrchr(full, L'\\');
        if (!end) return 0;
        *end = 0;
    }
    if (!holds_game(full)) {
        wcscat(full, L"\\game");
        if (!holds_game(full)) return 0;
    }
    wcscpy(out, full);
    return 1;
}

/* the player's own line, which the builder reads. 1: there is one */
static int game_written(const wchar_t *mods) {
    static const wchar_t *const names[] = {L"s21carloader.ini", L"s21carloader.ini.txt"};
    for (int i = 0; i < 2; i++) {
        wchar_t p[GAME_PATH];
        _snwprintf(p, GAME_PATH - 1, L"%ls\\s21carloader\\%ls", mods, names[i]);
        p[GAME_PATH - 1] = 0;
        FILE *f = _wfopen(p, L"rb");
        if (!f) continue;
        char text[4096];
        size_t n = fread(text, 1, sizeof text - 1, f);
        fclose(f);
        /* also a file saved as UTF-16: the zeros between the letters are left out */
        size_t k = 0;
        for (size_t j = 0; j < n; j++)
            if (text[j] && text[j] != ' ' && text[j] != '\t') text[k++] = (char)tolower((unsigned char)text[j]);
        text[k] = 0;
        if (strstr(text, "game=")) return 1;
    }
    return 0;
}

/* a folder beside the mods folder, or beside one above it, that holds the game. Only if it is the only one there */
static int game_nearby(const wchar_t *mods, wchar_t *out) {
    wchar_t up[GAME_PATH];
    wcsncpy(up, mods, GAME_PATH - 1);
    up[GAME_PATH - 1] = 0;
    for (int level = 0; level < 3; level++) {
        wchar_t *end = wcsrchr(up, L'\\');
        if (!end) return 0;
        *end = 0;
        if (holds_game(up)) return wcscpy(out, up), 1;
        wchar_t p[GAME_PATH + 8];
        _snwprintf(p, GAME_PATH + 7, L"%ls\\*", up);
        p[GAME_PATH + 7] = 0;
        WIN32_FIND_DATAW fd;
        HANDLE find = FindFirstFileW(p, &fd);
        if (find == INVALID_HANDLE_VALUE) continue;
        int found = 0;
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') continue;
            wchar_t sub[GAME_PATH];
            _snwprintf(sub, GAME_PATH - 1, L"%ls\\%ls", up, fd.cFileName);
            sub[GAME_PATH - 1] = 0;
            if (holds_game(sub) && !found++) wcscpy(out, sub);
        } while (FindNextFileW(find, &fd));
        FindClose(find);
        if (found == 1) return 1;
        if (found > 1) {
            say("game folder: %d folders near the mods folder hold the game: write the right one in s21carloader.ini as game=<folder>", found);
            return 0;
        }
    }
    return 0;
}

/* 1: out has the game's folder, *how says where it was learnt */
static int find_game_dir(const wchar_t *mods, wchar_t *out, const char **how) {
    static wchar_t v[32768];
    DWORD n = GetEnvironmentVariableW(L"LARP_GAME_DIR", v, 32768);
    if (n && n < 32768 && game_at(v, out)) return *how = "told to the layer", 1;

    static HMODULE all[1024];
    DWORD bytes = 0;
    if (K32EnumProcessModules(GetCurrentProcess(), all, sizeof all, &bytes)) {
        if (bytes > sizeof all) bytes = sizeof all;
        for (DWORD i = 0; i < bytes / sizeof *all; i++) {
            n = GetModuleFileNameW(all[i], v, 32768);
            if (!n || n >= 32768) continue;
            wchar_t *name = wcsrchr(v, L'\\');
            if (name && !_wcsicmp(name + 1, GAME_EXE) && game_at(v, out)) return *how = "the program that is loaded", 1;
        }
    }

    /* every part of the command line, and what follows a = in it */
    const wchar_t *c = GetCommandLineW();
    while (*c) {
        while (*c == L' ') c++;
        size_t k = 0;
        for (int quoted = 0; *c && (quoted || *c != L' '); c++) {
            if (*c == L'"') quoted = !quoted;
            else if (k < 32767) v[k++] = *c;
        }
        v[k] = 0;
        if (!k) continue;
        if (game_at(v, out)) return *how = "the command line", 1;
        wchar_t *eq = wcschr(v, L'=');
        if (eq && game_at(eq + 1, out)) return *how = "the command line", 1;
    }

    n = GetCurrentDirectoryW(32768, v);
    if (n && n < 32768 && game_at(v, out)) return *how = "the folder the game works from", 1;

    if (!game_written(mods) && game_nearby(mods, out)) return *how = "found near the mods folder", 1;
    return 0;
}

/* ---- telling the player. The builder says in its output when it found no game: then a window says what to do.
 * From a thread of its own, so the game's start doesn't wait for it, and without a script hook. */
#ifndef GAME_BOX
#define GAME_BOX(text) MessageBoxW(NULL, text, L"Valet", MB_OK | MB_ICONWARNING | MB_TOPMOST | MB_SETFOREGROUND)
#endif
static wchar_t g_no_game[GAME_PATH + 512];

static DWORD WINAPI say_no_game(LPVOID x) {
    (void)x;
    GAME_BOX(g_no_game);
    return 0;
}

/* 1: the builder's output says it found no game, and the player is told */
static int tell_if_no_game(const wchar_t *mods, const wchar_t *output) {
    static char text[16384];
    FILE *f = _wfopen(output, L"rb");
    if (!f) return 0;
    size_t n = fread(text, 1, sizeof text - 1, f);
    fclose(f);
    text[n] = 0;
    if (!strstr(text, "game's folder is not found")) return 0;
    _snwprintf(g_no_game, GAME_PATH + 511,
               L"Valet could not find your game, so new or changed add-on cars were not built.\n\n"
               L"Open (or create) this file:\n%ls\\s21carloader\\s21carloader.ini\n\n"
               L"Add this line, with the folder that holds game_scarlett_master.exe:\ngame=D:\\your\\game\\folder\n\n"
               L"Then start the game again.", mods);
    g_no_game[GAME_PATH + 511] = 0;
    HANDLE t = CreateThread(NULL, 0, say_no_game, NULL, 0, NULL);
    if (t) CloseHandle(t);
    return 1;
}
