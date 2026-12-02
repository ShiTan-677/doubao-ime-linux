// SPDX-License-Identifier: GPL-2.0-or-later
/* Injected into the original service by service-launcher.exe.
 *
 * Newer services give their dictionary directories a DOS device alias with
 * DefineDosDeviceW and open them through \\.\<alias>\...  Wine 11 records the
 * alias only as an object manager link, but resolves \??\<name>\... file paths
 * through the Unix symlink $WINEPREFIX/dosdevices/<name>, so every open through
 * the alias fails.  This DLL wraps the service's DefineDosDeviceW import and
 * asks the sandbox shell (doubao-engine-host) to mirror each alias as that
 * symlink, which is what older Wine versions did themselves.
 * Upstream: https://bugs.winehq.org/show_bug.cgi?id=60888
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>

typedef BOOL (WINAPI *DefineDosDeviceFn)(DWORD, LPCWSTR, LPCWSTR);
typedef char *(CDECL *UnixFileNameFn)(LPCWSTR);

static DefineDosDeviceFn real_define;
static UnixFileNameFn unix_file_name;

/* Device names become file names under dosdevices; Wine looks them up lower-cased. */
static BOOL link_name(const WCHAR *device, char *name, size_t size) {
    size_t i = 0;
    for (; device[i]; ++i) {
        WCHAR c = device[i];
        if (i + 1 >= size) return FALSE;
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.'))
            return FALSE;
        name[i] = (char)c;
    }
    name[i] = '\0';
    return i > 0 && name[0] != '.';
}

static BOOL request(const char *line) {
    WCHAR fifo[MAX_PATH];
    DWORD length = GetEnvironmentVariableW(L"DOUBAO_ALIAS_FIFO", fifo, MAX_PATH);
    if (!length || length >= MAX_PATH) return FALSE;
    HANDLE file = CreateFileW(fifo, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                              OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) return FALSE;
    DWORD size = (DWORD)strlen(line), written = 0;
    BOOL ok = WriteFile(file, line, size, &written, NULL) && written == size;
    CloseHandle(file);
    return ok;
}

static void mirror(DWORD flags, const WCHAR *device, const WCHAR *target) {
    char name[96], line[MAX_PATH * 3 + 128];
    if (!unix_file_name || !link_name(device, name, sizeof(name))) return;
    if (flags & DDD_REMOVE_DEFINITION) {
        snprintf(line, sizeof(line), "del\t%s\n", name);
        request(line);
        return;
    }
    if (!target) return;
    /* A raw target is an NT path; only \??\ paths have a DOS equivalent. */
    if (flags & DDD_RAW_TARGET_PATH) {
        if (wcsncmp(target, L"\\??\\", 4) != 0) return;
        target += 4;
    }
    char *path = unix_file_name(target);
    if (!path) return;
    int fits = !strpbrk(path, "\t\n") &&
               snprintf(line, sizeof(line), "add\t%s\t%s\n", name, path) < (int)sizeof(line);
    HeapFree(GetProcessHeap(), 0, path);
    if (!fits || !request(line)) return;
    /* The caller opens \\.\<alias> right away; wait until the symlink exists. */
    WCHAR probe[128];
    swprintf(probe, 128, L"\\\\.\\%ls", device);
    for (int i = 0; i < 500 && GetFileAttributesW(probe) == INVALID_FILE_ATTRIBUTES; ++i) Sleep(2);
}

static BOOL WINAPI define_dos_device(DWORD flags, LPCWSTR device, LPCWSTR target) {
    BOOL ok = real_define(flags, device, target);
    if (ok || (flags & DDD_REMOVE_DEFINITION)) mirror(flags, device, target);
    return ok;
}

/* Point every import of DefineDosDeviceW in the main executable at the wrapper. */
static void hook_imports(HMODULE module) {
    BYTE *base = (BYTE *)module;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_DATA_DIRECTORY *dir = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir->VirtualAddress) return;
    for (IMAGE_IMPORT_DESCRIPTOR *desc = (IMAGE_IMPORT_DESCRIPTOR *)(base + dir->VirtualAddress);
         desc->Name; ++desc) {
        for (IMAGE_THUNK_DATA *slot = (IMAGE_THUNK_DATA *)(base + desc->FirstThunk); slot->u1.Function; ++slot) {
            if (slot->u1.Function != (ULONG_PTR)real_define) continue;
            DWORD protect;
            if (!VirtualProtect(&slot->u1.Function, sizeof(slot->u1.Function), PAGE_READWRITE, &protect)) continue;
            slot->u1.Function = (ULONG_PTR)define_dos_device;
            VirtualProtect(&slot->u1.Function, sizeof(slot->u1.Function), protect, &protect);
        }
    }
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved) {
    (void)instance;
    (void)reserved;
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    HMODULE kernel32 = GetModuleHandleW(L"kernel32.dll");
    FARPROC define = GetProcAddress(kernel32, "DefineDosDeviceW");
    FARPROC unix_name = GetProcAddress(kernel32, "wine_get_unix_file_name");
    memcpy(&real_define, &define, sizeof(real_define));
    memcpy(&unix_file_name, &unix_name, sizeof(unix_file_name));
    if (real_define && unix_file_name) hook_imports(GetModuleHandleW(NULL));
    return TRUE;
}
