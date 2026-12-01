// SPDX-License-Identifier: GPL-2.0-or-later
/* Start a program with a DLL loaded before its own code runs.
 *
 * Usage: service-launcher.exe <dll> <program.exe>
 *
 * The program is created suspended and its entry point is replaced by a
 * two-byte loop.  Once the loader has finished and the main thread spins
 * there, the DLL is loaded with a remote LoadLibraryW, the entry point is
 * restored and the program continues normally.  The launcher then waits and
 * exits with the program's exit code, so it can stand in for the program.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winternl.h>
#include <stdio.h>

typedef NTSTATUS (NTAPI *QueryProcessFn)(HANDLE, PROCESSINFOCLASS, PVOID, ULONG, PULONG);

static BOOL read_remote(HANDLE process, ULONG_PTR address, void *buffer, SIZE_T size) {
    SIZE_T done = 0;
    return ReadProcessMemory(process, (LPCVOID)address, buffer, size, &done) && done == size;
}

static ULONG_PTR entry_point(HANDLE process) {
    FARPROC raw = GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationProcess");
    QueryProcessFn query;
    memcpy(&query, &raw, sizeof(query));
    PROCESS_BASIC_INFORMATION info;
    ULONG_PTR image = 0;
    IMAGE_DOS_HEADER dos;
    IMAGE_NT_HEADERS nt;
    if (!query || query(process, ProcessBasicInformation, &info, sizeof(info), NULL) != 0) return 0;
    /* PEB.ImageBaseAddress */
    if (!read_remote(process, (ULONG_PTR)info.PebBaseAddress + 2 * sizeof(PVOID), &image, sizeof(image))
        || !read_remote(process, image, &dos, sizeof(dos))
        || !read_remote(process, image + dos.e_lfanew, &nt, sizeof(nt))
        || nt.Signature != IMAGE_NT_SIGNATURE || !nt.OptionalHeader.AddressOfEntryPoint)
        return 0;
    return image + nt.OptionalHeader.AddressOfEntryPoint;
}

static BOOL patch(HANDLE process, ULONG_PTR address, const BYTE *bytes, BYTE *saved) {
    DWORD protect;
    SIZE_T done = 0;
    if (!VirtualProtectEx(process, (LPVOID)address, 2, PAGE_EXECUTE_READWRITE, &protect)) return FALSE;
    BOOL ok = (!saved || read_remote(process, address, saved, 2))
        && WriteProcessMemory(process, (LPVOID)address, bytes, 2, &done) && done == 2;
    VirtualProtectEx(process, (LPVOID)address, 2, protect, &protect);
    FlushInstructionCache(process, (LPCVOID)address, 2);
    return ok;
}

/* Let the main thread run until it reaches the loop at the entry point, then stop it there. */
static BOOL run_to(HANDLE thread, ULONG_PTR address) {
    CONTEXT context;
    for (int i = 0; i < 30000; ++i) {
        if (ResumeThread(thread) == (DWORD)-1) return FALSE;
        Sleep(1);
        if (SuspendThread(thread) == (DWORD)-1) return FALSE;
        context.ContextFlags = CONTEXT_CONTROL;
        if (GetThreadContext(thread, &context) && context.Rip == address) return TRUE;
    }
    return FALSE;
}

static BOOL load_library(HANDLE process, const WCHAR *dll) {
    SIZE_T size = (wcslen(dll) + 1) * sizeof(WCHAR), done = 0;
    LPVOID remote = VirtualAllocEx(process, NULL, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!remote) return FALSE;
    FARPROC load = GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW");
    LPTHREAD_START_ROUTINE start;
    memcpy(&start, &load, sizeof(start));
    DWORD loaded = 0;
    HANDLE thread = NULL;
    if (WriteProcessMemory(process, remote, dll, size, &done) && done == size)
        thread = CreateRemoteThread(process, NULL, 0, start, remote, 0, NULL);
    if (thread) {
        if (WaitForSingleObject(thread, 30000) != WAIT_OBJECT_0 || !GetExitCodeThread(thread, &loaded)) loaded = 0;
        CloseHandle(thread);
    }
    VirtualFreeEx(process, remote, 0, MEM_RELEASE);
    return loaded != 0;
}

int main(int argc, char **argv) {
    if (argc != 3) {
        fprintf(stderr, "usage: service-launcher.exe <dll> <program.exe>\n");
        return 2;
    }
    WCHAR dll[MAX_PATH], program[MAX_PATH], command[MAX_PATH + 2];
    if (!MultiByteToWideChar(CP_UTF8, 0, argv[1], -1, dll, MAX_PATH)
        || !MultiByteToWideChar(CP_UTF8, 0, argv[2], -1, program, MAX_PATH))
        return 2;
    swprintf(command, MAX_PATH + 2, L"\"%ls\"", program);

    STARTUPINFOW startup = {.cb = sizeof(startup)};
    PROCESS_INFORMATION child;
    if (!CreateProcessW(program, command, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &startup, &child)) {
        fprintf(stderr, "service-launcher: cannot start %s (error %lu)\n", argv[2], GetLastError());
        return 3;
    }
    static const BYTE spin[2] = {0xeb, 0xfe};
    BYTE saved[2];
    ULONG_PTR entry = entry_point(child.hProcess);
    BOOL ok = entry && patch(child.hProcess, entry, spin, saved) && run_to(child.hThread, entry);
    ok = ok && load_library(child.hProcess, dll);
    if (!ok || !patch(child.hProcess, entry, saved, NULL) || ResumeThread(child.hThread) == (DWORD)-1) {
        fprintf(stderr, "service-launcher: cannot load %s into %s\n", argv[1], argv[2]);
        TerminateProcess(child.hProcess, 1);
        return 3;
    }
    CloseHandle(child.hThread);
    DWORD code = 1;
    WaitForSingleObject(child.hProcess, INFINITE);
    GetExitCodeProcess(child.hProcess, &code);
    return (int)code;
}
