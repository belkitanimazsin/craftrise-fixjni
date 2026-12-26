#include <Windows.h>
#include <TlHelp32.h>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <string>

static DWORD FindProcessByName(const wchar_t* name) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;

    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    DWORD pid = 0;
    if (Process32FirstW(snap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, name) == 0) {
                pid = pe.th32ProcessID;
                break;
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return pid;
}

static bool IsModuleLoaded(DWORD pid, const wchar_t* modName) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snap == INVALID_HANDLE_VALUE) return false;

    MODULEENTRY32W me{};
    me.dwSize = sizeof(me);
    bool found = false;
    if (Module32FirstW(snap, &me)) {
        do {
            if (_wcsicmp(me.szModule, modName) == 0) {
                found = true;
                break;
            }
        } while (Module32NextW(snap, &me));
    }
    CloseHandle(snap);
    return found;
}

static int PauseExit(int code) {
    std::printf("\nPress Enter to exit...");
    std::fflush(stdout);
    std::getchar();
    return code;
}

int wmain(int argc, wchar_t* argv[]) {
    std::printf("========================================\n");
    std::printf("              SELY - ARDA               \n");
    std::printf("========================================\n\n");

    wchar_t fullDll[MAX_PATH]{};
    if (argc >= 3) {
        if (!GetFullPathNameW(argv[2], MAX_PATH, fullDll, nullptr)) {
            std::printf("GetFullPathNameW failed: %lu\n", GetLastError());
            return PauseExit(1);
        }
    } else {
        GetModuleFileNameW(nullptr, fullDll, MAX_PATH);
        wchar_t* slash = std::wcsrchr(fullDll, L'\\');
        if (slash) {
            std::wcscpy(slash + 1, L"esp.dll");
        } else {
            std::wcscpy(fullDll, L"esp.dll");
        }
    }

    if (GetFileAttributesW(fullDll) == INVALID_FILE_ATTRIBUTES) {
        std::printf("DLL not found: %ls\n", fullDll);
        return PauseExit(1);
    }

    DWORD pid = 0;
    if (argc >= 2) {
        pid = static_cast<DWORD>(_wtoi(argv[1]));
        if (pid == 0) {
            pid = FindProcessByName(argv[1]);
        }
        if (pid == 0) {
            std::printf("Process not found: %ls\n", argv[1]);
            return PauseExit(1);
        }
    } else {
        const char spin[4] = { '|', '/', '-', '\\' };
        int frame = 0;
        bool waited = false;
        while (true) {
            pid = FindProcessByName(L"craftrise-x64.exe");
            if (pid == 0) pid = FindProcessByName(L"craftrise.exe");
            if (pid != 0 && IsModuleLoaded(pid, L"jvm.dll") && IsModuleLoaded(pid, L"opengl32.dll")) {
                break;
            }
            waited = true;
            std::printf("\r  [%c] Waiting for CraftRise%s   ",
                        spin[frame % 4],
                        (pid != 0) ? " (loading JVM/GL)" : "...");
            std::fflush(stdout);
            ++frame;
            Sleep(180);
        }
        if (waited) {
            std::printf("\r  [+] CraftRise ready (PID %lu)!                \n", pid);
        }
    }

    HANDLE proc = OpenProcess(
        PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION |
        PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ,
        FALSE, pid);
    if (!proc) {
        std::printf("OpenProcess(%lu) failed: %lu\n", pid, GetLastError());
        return PauseExit(1);
    }

    size_t bytes = (std::wcslen(fullDll) + 1) * sizeof(wchar_t);
    void* remoteBuf = VirtualAllocEx(proc, nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!remoteBuf) {
        std::printf("VirtualAllocEx failed: %lu\n", GetLastError());
        CloseHandle(proc);
        return PauseExit(1);
    }

    if (!WriteProcessMemory(proc, remoteBuf, fullDll, bytes, nullptr)) {
        std::printf("WriteProcessMemory failed: %lu\n", GetLastError());
        VirtualFreeEx(proc, remoteBuf, 0, MEM_RELEASE);
        CloseHandle(proc);
        return PauseExit(1);
    }

    auto loadLib = reinterpret_cast<LPTHREAD_START_ROUTINE>(
        GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW"));
    HANDLE thread = CreateRemoteThread(proc, nullptr, 0, loadLib, remoteBuf, 0, nullptr);
    if (!thread) {
        std::printf("CreateRemoteThread failed: %lu\n", GetLastError());
        VirtualFreeEx(proc, remoteBuf, 0, MEM_RELEASE);
        CloseHandle(proc);
        return PauseExit(1);
    }

    WaitForSingleObject(thread, 10000);
    DWORD exitCode = 0;
    GetExitCodeThread(thread, &exitCode);
    std::printf("Injected PID %lu -> LoadLibraryW returned 0x%08lX\n", pid, exitCode);

    CloseHandle(thread);
    VirtualFreeEx(proc, remoteBuf, 0, MEM_RELEASE);
    CloseHandle(proc);
    return PauseExit((exitCode != 0) ? 0 : 1);
}
