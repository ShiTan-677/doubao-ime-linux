// SPDX-License-Identifier: GPL-2.0-or-later
/* Local, offline loader probe for the official Windows RPC component.
 * This source contains no vendor code. Input comes only from command arguments.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>

/* ABI recovered from this sample's export wrappers and checked against x64
 * assembly. These interfaces are version-specific, not a published vendor SDK.
 * The first argument is a UTF-8 pipe address. This sample's actual service
 * listener was observed inside the isolated Wine environment.
 */
typedef int (__cdecl *ReadText)(const char *, char *, int);
typedef int (__cdecl *ReadComposition)(const char *, char *, int, int *);
typedef int (__cdecl *ReadCandidates)(const char *, char *, int, int *, unsigned int *, unsigned int *);
typedef void (__cdecl *FocusIn)(const char *, const char *);
typedef void (__cdecl *FocusOut)(const char *);
typedef unsigned long long (__cdecl *KeyDown)(const char *, unsigned int, unsigned long long, const char *);
typedef int (__cdecl *KeyEvent)(const char *, unsigned int, unsigned long long, const char *, int, int, int, int,
                                char, char *, int, int *, char *, int, int *, unsigned int *);
static int query(HMODULE module);
static const char *pipe_address = "\\\\.\\pipe\\ObricIme\\oime-server";
/* The service's settings pipe, the one the original settings program uses. */
static const char *settings_pipe = "\\\\.\\pipe\\DoubaoIme\\settings-rpc";

/* Owned protocol v1: one bounded ASCII request per line, one JSON snapshot.
 * The original pipe protocol remains entirely inside the original DLL.
 */
static void json_string(const char *text) {
    putchar('"');
    for (const unsigned char *p = (const unsigned char *)text; *p; ++p) {
        if (*p == '"' || *p == '\\') {
            putchar('\\');
            putchar(*p);
        } else if (*p < 32) {
            printf("\\u%04x", (unsigned int)*p);
        } else {
            putchar(*p);
        }
    }
    putchar('"');
}

/* Keys go through RpcPipe_KeyEvent, whose reply carries the composition and
 * any committed text. The reply takes the committed text, so
 * RpcPipe_GetCommitTextUtf8 has nothing left; from 1.1.1.12 on
 * RpcPipe_GetCompTextUtf8 also stays empty and the reply is the only place to
 * read the composition. RpcPipe_KeyDown is the fallback when the export is missing.
 */
static KeyEvent key_event;
static char key_preedit[4096], key_commit[4096];
static int key_cursor;

static unsigned long long send_key(KeyDown key, unsigned int vk, unsigned long long flags) {
    if (!key_event) return key(pipe_address, vk, flags, "");
    char committed[4096] = {0};
    int committed_len = 0, preedit_len = 0;
    unsigned int cursor = 0;
    int result = key_event(pipe_address, vk, flags, "", 0, 0, 0, 0, 0, committed, sizeof(committed),
                           &committed_len, key_preedit, sizeof(key_preedit), &preedit_len, &cursor);
    key_cursor = (int)cursor;
    /* Several keys can pass before the next snapshot (SELECT); keep all text. */
    size_t used = strlen(key_commit);
    if (used + strlen(committed) < sizeof(key_commit)) strcpy(key_commit + used, committed);
    return result < 0 ? 0 : (unsigned long long)result;
}

static unsigned long long press(KeyDown key, unsigned int vk) {
    unsigned long long flags = 1ULL | ((unsigned long long)MapVirtualKeyA(vk, MAPVK_VK_TO_VSC) << 16);
    return send_key(key, vk, flags);
}

/* The composition from the getter, or from the last key when the getter is empty. */
static int read_composition(ReadComposition composition, char *text, int size, int *cursor) {
    int status = composition(pipe_address, text, size, cursor);
    if (status != 0 || !key_preedit[0]) return status;
    snprintf(text, size, "%s", key_preedit);
    *cursor = key_cursor;
    return (int)strlen(text);
}

static int read_selected(ReadCandidates candidates) {
    char choices[4096];
    int selected = -1;
    unsigned int flag1 = 0, flag2 = 0;
    return candidates(pipe_address, choices, sizeof(choices), &selected, &flag1, &flag2) < 0 ? -1 : selected;
}

/* Whether `after` is `before` with `typed` appended. Syllable separators are
 * ignored because the engine may re-split the letters when the key arrives.
 */
static int typed_after(const char *before, const char *after, char typed) {
    for (;;) {
        while (*before == '\'') ++before;
        while (*after == '\'') ++after;
        if (!*before) return after[0] == typed && !after[1];
        if (*before++ != *after++) return 0;
    }
}

/* Press digit 1-9 on the engine's current page. Returns 1 and sets *result
 * when the digit selected a candidate. When the page is shorter, the engine
 * takes the digit as typed input instead; that is undone with Backspace,
 * which also returns the engine to its first page, and 0 is returned.
 */
static int try_digit(KeyDown key, ReadComposition composition, int digit, unsigned long long *result) {
    char before[4096] = {0}, after[4096] = {0};
    int cursor = 0;
    if (digit < 1 || digit > 9 || read_composition(composition, before, sizeof(before) - 1, &cursor) < 0) return 0;
    *result = press(key, '0' + digit);
    /* The composition can lag behind the key; a digit always changes it. */
    for (int wait = 0; wait < 50; ++wait) {
        if (read_composition(composition, after, sizeof(after) - 1, &cursor) < 0) return 1;
        if (strcmp(after, before) != 0) break;
        Sleep(2);
    }
    if (!typed_after(before, after, '0' + digit)) return 1;
    press(key, VK_BACK);
    return 0;
}

/* Page forward from the first page; returns the highlighted (first) index. */
static int page_forward(KeyDown key, ReadCandidates candidates, int pages) {
    for (int i = 0; i < pages; ++i) press(key, VK_NEXT);
    return read_selected(candidates);
}

/* Commit candidate `index` of the full list. The engine selects with digits
 * relative to its own page, and its pages hold at most six candidates but
 * often fewer: its candidate window lays a page out as a row of six cells and
 * wide candidates (kaomoji, English phrases) take several. Before any paging
 * the window is a fixed-width bar, and first-page candidates cut off from the
 * bar cannot be picked with a digit. So page
 * forward until the candidate is within six of the page start and try the
 * digit there; failing that, highlight the candidate with the arrow keys and
 * commit it with Space. Paging is slow (tens of milliseconds) and changes how
 * the engine treats Enter for the rest of the composition, as it does when a
 * user pages, so the first page is always tried without it.
 */
static unsigned long long select_candidate(KeyDown key, ReadComposition composition,
                                           ReadCandidates candidates, int index) {
    unsigned long long result = 0;
    if (read_selected(candidates) != 0) return 0;
    if (index < 6 && try_digit(key, composition, index + 1, &result)) return result;
    int start = 0, pages = 0;
    while (pages < 32) {
        if (start > 0 && index - start < 6) {
            if (try_digit(key, composition, index - start + 1, &result)) return result;
            /* Backspace returned the engine to its first page. */
            start = page_forward(key, candidates, pages);
            break;
        }
        press(key, VK_NEXT);
        int next = read_selected(candidates);
        if (next <= start) break;
        if (next > index) {
            press(key, VK_PRIOR);
            break;
        }
        start = next;
        ++pages;
    }
    int selected = read_selected(candidates);
    for (int step = 0; step < 32 && selected >= 0 && selected < index; ++step) {
        press(key, VK_RIGHT);
        selected = read_selected(candidates);
    }
    return selected == index ? press(key, VK_SPACE) : 0;
}

/* Change settings while the service runs, as the original settings program
 * does. Each request gets its own connection and is one message each way: a
 * 4-byte little-endian length, then UTF-8 JSON. The request is
 * {"version":1,"requestId":...,"method":"settings.update","payload":{"patch":...}}
 * and the reply {"ok":true,"payload":{"snapshot":...}} carries all settings.
 * The service saves the change to config.json itself. Returns 0 on success.
 */
static int update_settings(unsigned long long id, const char *patch) {
    static char request[8192], reply[65536];
    int length = snprintf(request, sizeof(request),
                          "{\"version\":1,\"requestId\":\"doubao-linux-%llu\",\"method\":\"settings.update\","
                          "\"payload\":{\"patch\":%s}}", id, patch);
    if (length <= 0 || length >= (int)sizeof(request)) return 5;
    if (!WaitNamedPipeA(settings_pipe, 2000)) return 6;
    HANDLE pipe = CreateFileA(settings_pipe, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (pipe == INVALID_HANDLE_VALUE) return 6;
    unsigned char header[4] = {length & 0xff, (length >> 8) & 0xff, (length >> 16) & 0xff, (length >> 24) & 0xff};
    DWORD done = 0, total, size;
    int status = 7;
    if (WriteFile(pipe, header, 4, &done, NULL) && done == 4 &&
        WriteFile(pipe, request, (DWORD)length, &done, NULL) && done == (DWORD)length) {
        for (total = 0; total < 4 && ReadFile(pipe, header + total, 4 - total, &done, NULL) && done; total += done) {}
        size = header[0] | header[1] << 8 | header[2] << 16 | (DWORD)header[3] << 24;
        if (total == 4 && size < sizeof(reply)) {
            for (total = 0; total < size && ReadFile(pipe, reply + total, size - total, &done, NULL) && done;
                 total += done) {}
            reply[total] = '\0';
            if (total == size) status = strstr(reply, "\"ok\":true") ? 0 : 8;
            if (getenv("DOUBAO_BRIDGE_DEBUG")) fprintf(stderr, "settings reply: %s\n", reply);
        }
    }
    CloseHandle(pipe);
    return status;
}

static int json_snapshot(HMODULE module, unsigned long long id, unsigned long long key_result) {
    ReadText commit;
    ReadComposition composition;
    ReadCandidates candidates;
    FARPROC raw_commit = GetProcAddress(module, "RpcPipe_GetCommitTextUtf8");
    FARPROC raw_composition = GetProcAddress(module, "RpcPipe_GetCompTextUtf8");
    FARPROC raw_candidates = GetProcAddress(module, "RpcPipe_GetCandidateListUtf8");
    memcpy(&commit, &raw_commit, sizeof(commit));
    memcpy(&composition, &raw_composition, sizeof(composition));
    memcpy(&candidates, &raw_candidates, sizeof(candidates));
    if (!commit || !composition || !candidates) return 3;
    char preedit[4096] = {0}, choices[4096] = {0}, committed[4096] = {0};
    int cursor = 0, selected = 0;
    unsigned int flag1 = 0, flag2 = 0;
    int comp_status = read_composition(composition, preedit, sizeof(preedit), &cursor);
    int candidates_status = candidates(pipe_address, choices, sizeof(choices), &selected, &flag1, &flag2);
    int commit_status = commit(pipe_address, committed, sizeof(committed));
    if (commit_status == 0 && key_commit[0]) {
        snprintf(committed, sizeof(committed), "%s", key_commit);
        commit_status = (int)strlen(committed);
    }
    key_commit[0] = '\0';
    preedit[sizeof(preedit) - 1] = choices[sizeof(choices) - 1] = committed[sizeof(committed) - 1] = '\0';
    int failed = comp_status < 0 || candidates_status < 0 || commit_status < 0
        || comp_status >= (int)sizeof(preedit) - 1 || candidates_status >= (int)sizeof(choices) - 1
        || commit_status >= (int)sizeof(committed) - 1;
    printf("{\"version\":1,\"id\":%llu,\"ok\":%s,\"key_result\":%llu,\"preedit\":",
           id, failed ? "false" : "true", key_result);
    json_string(preedit);
    printf(",\"cursor_native\":%d,\"candidates_text\":", cursor);
    json_string(choices);
    printf(",\"selected\":%d,\"flag1\":%u,\"flag2\":%u,\"commit\":", selected, flag1, flag2);
    json_string(committed);
    printf(",\"composition_status\":%d,\"candidate_status\":%d,\"commit_status\":%d}\n",
           comp_status, candidates_status, commit_status);
    fflush(stdout);
    return failed ? 4 : 0;
}

static int session(HMODULE module) {
    FocusIn focus;
    FocusOut unfocus;
    KeyDown key;
    ReadComposition composition;
    ReadCandidates candidates;
    FARPROC raw_focus = GetProcAddress(module, "RpcPipe_FocusIn");
    FARPROC raw_unfocus = GetProcAddress(module, "RpcPipe_FocusOut");
    FARPROC raw_key = GetProcAddress(module, "RpcPipe_KeyDown");
    FARPROC raw_composition = GetProcAddress(module, "RpcPipe_GetCompTextUtf8");
    FARPROC raw_candidates = GetProcAddress(module, "RpcPipe_GetCandidateListUtf8");
    memcpy(&focus, &raw_focus, sizeof(focus));
    memcpy(&unfocus, &raw_unfocus, sizeof(unfocus));
    memcpy(&key, &raw_key, sizeof(key));
    memcpy(&composition, &raw_composition, sizeof(composition));
    memcpy(&candidates, &raw_candidates, sizeof(candidates));
    if (!focus || !unfocus || !key || !composition || !candidates) return 3;
    FARPROC raw_key_event = GetProcAddress(module, "RpcPipe_KeyEvent");
    memcpy(&key_event, &raw_key_event, sizeof(key_event));
    static char line[8192];
    char operation[24];
    unsigned long long id, result;
    unsigned int vk, modifiers;
    while (fgets(line, sizeof(line), stdin)) {
        if (!strchr(line, '\n')) return 5;
        vk = modifiers = 0;
        int fields = sscanf(line, "%llu %23s %u %u", &id, operation, &vk, &modifiers);
        if (fields < 2) return 5;
        result = 0;
        if (strcmp(operation, "FOCUS") == 0 && fields == 2) {
            send_key(key, VK_ESCAPE, 1);
            unfocus(pipe_address);
            focus(pipe_address, "doubao-linux-bridge");
        } else if (strcmp(operation, "BLUR") == 0 && fields == 2) {
            result = send_key(key, VK_ESCAPE, 1);
            unfocus(pipe_address);
        } else if (strcmp(operation, "RESET") == 0 && fields == 2) {
            result = send_key(key, VK_ESCAPE, 1);
        } else if (strcmp(operation, "READ") == 0 && fields == 2) {
            /* Read getters exactly once; commit is consumed by the original DLL. */
        } else if (strcmp(operation, "KEY") == 0 && fields == 4 && vk > 0 && vk < 256 && modifiers < 8) {
            BYTE states[256] = {0};
            if (modifiers & 1) states[VK_SHIFT] = 0x80;
            if (modifiers & 2) states[VK_CONTROL] = 0x80;
            if (modifiers & 4) states[VK_MENU] = 0x80;
            SetKeyboardState(states);
            unsigned long long flags = 1ULL | ((unsigned long long)MapVirtualKeyA(vk, MAPVK_VK_TO_VSC) << 16);
            result = send_key(key, vk, flags);
        } else if (strcmp(operation, "SELECT") == 0 && fields == 3 && vk < 1024) {
            result = select_candidate(key, composition, candidates, (int)vk);
        } else if (strcmp(operation, "SETTINGS") == 0) {
            /* "<id> SETTINGS <patch JSON>", answered only with whether it applied. */
            char *patch = strstr(line, "SETTINGS") + 8;
            patch[strcspn(patch, "\r\n")] = '\0';
            int status = update_settings(id, patch);
            printf("{\"version\":1,\"id\":%llu,\"ok\":%s,\"settings_status\":%d}\n",
                   id, status ? "false" : "true", status);
            fflush(stdout);
            continue;
        } else if (strcmp(operation, "QUIT") == 0 && fields == 2) {
            key(pipe_address, VK_ESCAPE, 1, "");
            unfocus(pipe_address);
            return 0;
        } else {
            return 5;
        }
        json_snapshot(module, id, result);
    }
    key(pipe_address, VK_ESCAPE, 1, "");
    unfocus(pipe_address);
    return 0;
}

static int type_example(HMODULE module, const char *text) {
    size_t count = strlen(text);
    if (count == 0 || count > 64) return 5;
    for (const char *p = text; *p; ++p) {
        if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z'))) return 5;
    }
    FocusIn focus;
    FocusOut unfocus;
    KeyDown key;
    FARPROC raw_focus = GetProcAddress(module, "RpcPipe_FocusIn");
    FARPROC raw_unfocus = GetProcAddress(module, "RpcPipe_FocusOut");
    FARPROC raw_key = GetProcAddress(module, "RpcPipe_KeyDown");
    memcpy(&focus, &raw_focus, sizeof(focus));
    memcpy(&unfocus, &raw_unfocus, sizeof(unfocus));
    memcpy(&key, &raw_key, sizeof(key));
    if (!focus || !unfocus || !key) return 3;
    focus(pipe_address, "doubao-linux-probe");
    for (const char *p = text; *p; ++p) {
        unsigned int vk = (unsigned char)((*p >= 'a' && *p <= 'z') ? *p - 'a' + 'A' : *p);
        unsigned long long flags = 1ULL | ((unsigned long long)MapVirtualKeyA(vk, MAPVK_VK_TO_VSC) << 16);
        printf("KEY %c result=%llu\n", vk, key(pipe_address, vk, flags, ""));
    }
    int result = query(module);
    printf("SELECT_FIRST result=%llu\n", key(pipe_address, VK_SPACE, 1, ""));
    int selected_result = query(module);
    printf("REPEAT_READ\n");
    int repeat_result = query(module);
    key(pipe_address, 'N', 1, "");
    printf("CANCEL result=%llu\n", key(pipe_address, VK_ESCAPE, 1, ""));
    int cancelled_result = query(module);
    unfocus(pipe_address);
    return result || selected_result || repeat_result || cancelled_result ? 4 : 0;
}

static int query(HMODULE module) {
    ReadText commit;
    ReadComposition composition;
    ReadCandidates candidates;
    FARPROC raw_commit = GetProcAddress(module, "RpcPipe_GetCommitTextUtf8");
    FARPROC raw_composition = GetProcAddress(module, "RpcPipe_GetCompTextUtf8");
    FARPROC raw_candidates = GetProcAddress(module, "RpcPipe_GetCandidateListUtf8");
    _Static_assert(sizeof(commit) == sizeof(FARPROC), "Win64 function pointer ABI");
    memcpy(&commit, &raw_commit, sizeof(commit));
    memcpy(&composition, &raw_composition, sizeof(composition));
    memcpy(&candidates, &raw_candidates, sizeof(candidates));
    if (!commit || !composition || !candidates) return 3;
    char buffer[4096] = {0};
    int cursor = 0, selected = 0;
    unsigned int flag1 = 0, flag2 = 0;
    int comp_result = composition(pipe_address, buffer, sizeof(buffer), &cursor);
    buffer[sizeof(buffer) - 1] = '\0';
    printf("COMPOSITION result=%d cursor=%d text=%s\n", comp_result, cursor, buffer);
    memset(buffer, 0, sizeof(buffer));
    int candidate_result = candidates(pipe_address, buffer, sizeof(buffer), &selected, &flag1, &flag2);
    buffer[sizeof(buffer) - 1] = '\0';
    printf("CANDIDATES result=%d selected=%d flag1=%u flag2=%u text=%s\n",
           candidate_result, selected, flag1, flag2, buffer);
    memset(buffer, 0, sizeof(buffer));
    int commit_result = commit(pipe_address, buffer, sizeof(buffer));
    buffer[sizeof(buffer) - 1] = '\0';
    printf("COMMIT result=%d text=%s\n", commit_result, buffer);
    return comp_result < 0 || candidate_result < 0 || commit_result < 0 ? 4 : 0;
}

int main(int argc, char **argv) {
    const char *library = argc > 1 ? argv[1] : "rpc.dll";
    char directory[MAX_PATH];
    GetCurrentDirectoryA(sizeof(directory), directory);
    printf("CURRENT_DIRECTORY %s\n", directory);
    printf("DLL_ATTRIBUTES %lu\n", (unsigned long)GetFileAttributesA(library));
    const char *symbols[] = {
        "CreateRpcClient", "DestroyRpcClient", "RpcPipe_KeyEvent",
        "RpcPipe_FocusIn", "RpcPipe_FocusOut", "RpcPipe_GetInputState",
        "RpcPipe_GetCompTextUtf8", "RpcPipe_GetCandidateListUtf8",
        "RpcPipe_GetCommitTextUtf8", "RpcPipe_UpdateHostContextUtf8"
    };
    HMODULE module = LoadLibraryA(library);
    if (module == NULL) {
        printf("LOAD_FAILED error=%lu\n", (unsigned long)GetLastError());
        return 2;
    }
    printf("LOAD_OK\n");
    int missing = 0;
    for (unsigned int i = 0; i < sizeof(symbols) / sizeof(symbols[0]); ++i) {
        int found = GetProcAddress(module, symbols[i]) != NULL;
        printf("EXPORT %s %s\n", symbols[i], found ? "FOUND" : "MISSING");
        missing += !found;
    }
    int result = missing ? 3 : 0;
    if (!missing && argc > 2 && strcmp(argv[2], "--query") == 0) result = query(module);
    if (!missing && argc > 2 && strcmp(argv[2], "--type-nihao") == 0) result = type_example(module, "nihao");
    if (!missing && argc > 3 && strcmp(argv[2], "--type") == 0) result = type_example(module, argv[3]);
    if (!missing && argc > 2 && strcmp(argv[2], "--session") == 0) result = session(module);
    /* No FreeLibrary: newer versions leave a worker thread running in rpc.dll. */
    return result;
}
