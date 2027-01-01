/* Where the game's files are, so that nobody has to write it in s21carloader.ini. Taken in by s21carloader.c.
 * The loader runs inside the game, so it asks there first: what the layer was told (LARP_GAME_DIR), where the game's
 * program was loaded from, what the command line names, where the program works from. Then what is written down: the
 * player's game= line, what ViceHook was told, the folder picked in a launcher. Last, a folder near the mods folder.
 * Each place only counts if its folder holds game_scarlett_master.exe: a wrong one is passed over, never an end.
 * The answer goes to s21build.exe. */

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

/* a text file, whatever it was saved as. The caller's until the next call. NULL: not there */
static wchar_t *text_file(const wchar_t *path) {
    static char raw[262144 + 2];
    static wchar_t text[262144 + 1];
    FILE *f = _wfopen(path, L"rb");
    if (!f) return NULL;
    size_t n = fread(raw, 1, 262144, f);
    fclose(f);
    raw[n] = raw[n + 1] = 0;
    if (n >= 2 && (uint8_t)raw[0] == 0xff && (uint8_t)raw[1] == 0xfe) {
        n = n / 2 - 1;
        memcpy(text, raw + 2, n * 2);
    } else {
        int skip = n >= 3 && !memcmp(raw, "\xef\xbb\xbf", 3) ? 3 : 0;
        int w = n > (size_t)skip ? MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, raw + skip, (int)n - skip, text, 262144) : 0;
        if (!w && n > (size_t)skip) w = MultiByteToWideChar(CP_ACP, 0, raw + skip, (int)n - skip, text, 262144);
        n = (size_t)w;
    }
    text[n] = 0;
    return text;
}

/* the game= lines of an ini file. section: only those below it, NULL: all. 1: out has the folder; *wrong: a line that names none */
static int game_line(const wchar_t *path, const wchar_t *section, wchar_t *out, int *wrong) {
    wchar_t *t = text_file(path);
    int in = !section;
    while (t && *t) {
        wchar_t *next = t + wcscspn(t, L"\r\n");
        if (*next) *next++ = 0;
        while (*t == L' ' || *t == L'\t') t++;
        if (*t == L'[') in = !section || !_wcsnicmp(t + 1, section, wcslen(section));
        else if (in && !_wcsnicmp(t, L"game", 4)) {
            wchar_t *v = t + 4;
            while (*v == L' ' || *v == L'\t') v++;
            if (*v == L'=') {
                do v++; while (*v == L' ' || *v == L'\t');
                size_t n = wcslen(v);
                while (n && (v[n - 1] == L' ' || v[n - 1] == L'\t')) v[--n] = 0;
                if (game_at(v, out)) return 1;
                if (n) *wrong = 1;
            }
        }
        t = next;
    }
    return 0;
}

/* a text of a JSON file by its name, wherever it stands in it */
static int json_text(const wchar_t *t, const wchar_t *name, wchar_t *out, size_t cap) {
    size_t n = wcslen(name);
    const wchar_t *start = t;
    for (; (t = wcsstr(t, name)); t += n) {
        if (t == start || t[-1] != L'"' || t[n] != L'"') continue;
        const wchar_t *v = t + n + 1;
        v += wcsspn(v, L" \t\r\n");
        if (*v != L':') continue;
        v++;
        v += wcsspn(v, L" \t\r\n");
        if (*v != L'"') return 0;
        size_t k = 0;
        for (v++; *v && *v != L'"' && k + 1 < cap; v++) {
            if (*v != L'\\') { out[k++] = *v; continue; }
            if (!*++v) return 0;
            if (*v == L'u') {
                wchar_t hex[5] = {0}, *end;
                for (int i = 0; i < 4 && v[1]; i++) hex[i] = *++v;
                out[k++] = (wchar_t)wcstoul(hex, &end, 16);
            } else out[k++] = *v;          /* a path has no other than \\ \/ and \" */
        }
        out[k] = 0;
        return *v == L'"';
    }
    return 0;
}

/* the folder the player picked in a launcher. The launcher of the layer that runs now goes before all others; if that
 * can't be told, they have to agree */
static int game_of_launcher(wchar_t *out) {
    static wchar_t dir[GAME_PATH], p[2 * GAME_PATH], v[GAME_PATH], layer[GAME_PATH], got[GAME_PATH], self[GAME_PATH];
    int found = 0, differ = 0;
    DWORD n = GetModuleFileNameW(NULL, self, GAME_PATH);
    if (!n || n >= GAME_PATH) self[0] = 0;
    /* VODKA, VODKA Continued, Tequila and what else is made from them: %APPDATA%\<launcher>\launcher-config.json */
    n = GetEnvironmentVariableW(L"APPDATA", dir, GAME_PATH);
    if (n && n < GAME_PATH) {
        WIN32_FIND_DATAW fd;
        _snwprintf(p, 2 * GAME_PATH - 1, L"%ls\\*", dir);
        HANDLE find = FindFirstFileW(p, &fd);
        if (find != INVALID_HANDLE_VALUE) {
            do {
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') continue;
                _snwprintf(p, 2 * GAME_PATH - 1, L"%ls\\%ls\\launcher-config.json", dir, fd.cFileName);
                if (GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES) continue;
                const wchar_t *t = text_file(p);
                if (!t || !json_text(t, L"gameDir", v, GAME_PATH) || !game_at(v, got)) continue;
                if (json_text(t, L"larpExe", v, GAME_PATH) && (n = GetFullPathNameW(v, GAME_PATH, layer, NULL)) && n < GAME_PATH) {
                    wchar_t *end = wcsrchr(layer, L'\\');
                    if (end && !_wcsnicmp(layer, self, (size_t)(end - layer) + 1)) {          /* the running program is in its folder */
                        FindClose(find);
                        return wcscpy(out, got), 1;
                    }
                }
                if (found++ && _wcsicmp(out, got)) differ = 1;
                wcscpy(out, got);
            } while (FindNextFileW(find, &fd));
            FindClose(find);
        }
    }
    n = GetEnvironmentVariableW(L"LOCALAPPDATA", dir, GAME_PATH);
    if (n && n < GAME_PATH) {
        _snwprintf(p, 2 * GAME_PATH - 1, L"%ls\\darner\\game-folder.txt", dir);
        wchar_t *t = text_file(p);
        if (t) {
            t[wcscspn(t, L"\r\n")] = 0;
            if (game_at(t, got)) {
                const wchar_t *name = wcsrchr(self, L'\\');
                if (name && !_wcsnicmp(name + 1, L"darner", 6)) return wcscpy(out, got), 1;
                if (found++ && _wcsicmp(out, got)) differ = 1;
                wcscpy(out, got);
            }
        }
    }
    if (differ) say("game folder: the launchers on this PC name different ones, none of them taken");
    return found && !differ;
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

    wchar_t p[GAME_PATH];
    int wrong = 0;
    static const wchar_t *const names[] = {L"s21carloader.ini", L"s21carloader.ini.txt"};
    for (int i = 0; i < 2; i++) {
        _snwprintf(p, GAME_PATH - 1, L"%ls\\s21carloader\\%ls", mods, names[i]);
        p[GAME_PATH - 1] = 0;
        if (game_line(p, NULL, out, &wrong)) return *how = "s21carloader.ini", 1;
    }
    if (wrong) say("game folder: the game= line in s21carloader.ini names a folder without " "game_scarlett_master.exe, looking elsewhere");

    n = GetEnvironmentVariableW(L"VICEHOOK_GAME_DIR", v, 32768);
    if (n && n < 32768 && game_at(v, out)) return *how = "told to ViceHook", 1;
    _snwprintf(p, GAME_PATH - 1, L"%ls\\ViceHook.ini", mods);
    p[GAME_PATH - 1] = 0;
    if (game_line(p, L"vicerpf]", out, &wrong)) return *how = "ViceHook.ini", 1;

    n = GetEnvironmentVariableW(L"LOCALAPPDATA", v, 32768);
    if (n && n < GAME_PATH - 32) {          /* what ViceHook's installer asked for */
        wcscat(v, L"\\ViceHook\\installer.json");
        const wchar_t *t = text_file(v);
        if (t && (json_text(t, L"game", p, GAME_PATH) || json_text(t, L"gameDir", p, GAME_PATH)) && game_at(p, out)) return *how = "told to ViceHook's installer", 1;
    }

    if (game_of_launcher(out)) return *how = "picked in the launcher", 1;

    if (game_nearby(mods, out)) return *how = "found near the mods folder", 1;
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
