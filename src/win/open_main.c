/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <stdio.h>
#include <string.h>

static void fail(const wchar_t *text)
{
    MessageBoxW(NULL, text, L"NomenCode", MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, PWSTR command_line, int show_command)
{
    (void)instance;
    (void)previous;
    (void)command_line;
    (void)show_command;

    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv || argc < 2) {
        if (argv) LocalFree(argv);
        fail(L"Usage: nomencode-open <file.nomen>");
        return 2;
    }

    wchar_t exe[32768];
    DWORD len = GetModuleFileNameW(NULL, exe, (DWORD)(sizeof(exe) / sizeof(exe[0])));
    if (len == 0 || len >= sizeof(exe) / sizeof(exe[0])) {
        LocalFree(argv);
        fail(L"Cannot locate nomencode.exe.");
        return 1;
    }
    wchar_t *slash = wcsrchr(exe, L'\\');
    if (!slash) {
        LocalFree(argv);
        fail(L"Cannot locate nomencode.exe.");
        return 1;
    }
    *slash = L'\0';

    wchar_t command[65536];
    int n = swprintf(command, sizeof(command) / sizeof(command[0]),
                     L"\"%ls\\nomencode.exe\" open \"%ls\" --desktop", exe, argv[1]);
    LocalFree(argv);
    if (n < 0 || n >= (int)(sizeof(command) / sizeof(command[0]))) {
        fail(L"The path to the document is too long.");
        return 1;
    }

    STARTUPINFOW si;
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi;
    memset(&pi, 0, sizeof(pi));
    if (!CreateProcessW(NULL, command, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        wchar_t message[256];
        swprintf(message, sizeof(message) / sizeof(message[0]),
                 L"Cannot start NomenCode (error %lu).", (unsigned long)GetLastError());
        fail(message);
        return 1;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 0;
}
