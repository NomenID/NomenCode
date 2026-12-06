/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#include "platform.h"
#include "util.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <stdint.h>

#ifndef _WIN32
#include <pthread.h>
#endif

#ifdef _WIN32

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <process.h>
#include <shellapi.h>
#include <io.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <wchar.h>

wchar_t *nc_utf8_to_wide(const char *s)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    if (n <= 0) return NULL;
    wchar_t *w = (wchar_t *)nc_xmalloc((size_t)n * sizeof(wchar_t));
    MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    return w;
}

char *nc_wide_to_utf8(const wchar_t *s)
{
    int n = WideCharToMultiByte(CP_UTF8, 0, s, -1, NULL, 0, NULL, NULL);
    if (n <= 0) return NULL;
    char *p = (char *)nc_xmalloc((size_t)n);
    WideCharToMultiByte(CP_UTF8, 0, s, -1, p, n, NULL, NULL);
    return p;
}

FILE *nc_plat_fopen(const char *path, const char *mode)
{
    wchar_t *wp = nc_utf8_to_wide(path);
    wchar_t *wm = nc_utf8_to_wide(mode);
    if (!wp || !wm) {
        free(wp);
        free(wm);
        return NULL;
    }
    FILE *f = _wfopen(wp, wm);
    free(wp);
    free(wm);
    return f;
}

char *nc_plat_fullpath(NcArena *a, const char *path)
{
    wchar_t *wp = nc_utf8_to_wide(path);
    if (!wp) return nc_path_norm(a, path);
    wchar_t *full = _wfullpath(NULL, wp, 0);
    free(wp);
    if (!full) return nc_path_norm(a, path);
    char *utf8 = nc_wide_to_utf8(full);
    free(full);
    if (!utf8) return nc_path_norm(a, path);
    char *norm = nc_path_norm(a, utf8);
    free(utf8);
    return norm;
}

int nc_plat_stat(const char *path, int *is_dir)
{
    wchar_t *wp = nc_utf8_to_wide(path);
    if (!wp) return -1;
    struct _stat64 st;
    int rc = _wstat64(wp, &st);
    free(wp);
    if (rc != 0) return -1;
    if (is_dir) *is_dir = (st.st_mode & _S_IFDIR) != 0;
    return 0;
}

int nc_plat_list_dir(const char *path, int (*cb)(const char *name, void *ud), void *ud)
{
    wchar_t *wdir = nc_utf8_to_wide(path);
    if (!wdir) return -1;
    size_t n = wcslen(wdir);
    wchar_t *pattern = (wchar_t *)nc_xmalloc((n + 3) * sizeof(wchar_t));
    memcpy(pattern, wdir, n * sizeof(wchar_t));
    if (n > 0 && pattern[n - 1] != L'/' && pattern[n - 1] != L'\\') pattern[n++] = L'\\';
    pattern[n++] = L'*';
    pattern[n] = L'\0';
    free(wdir);

    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pattern, &fd);
    free(pattern);
    if (h == INVALID_HANDLE_VALUE) return -1;

    int rc = 0;
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        char *name = nc_wide_to_utf8(fd.cFileName);
        if (!name) continue;
        if (cb(name, ud) != 0) {
            free(name);
            rc = 1;
            break;
        }
        free(name);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return rc;
}

unsigned long nc_plat_now_ms(void)
{
    return (unsigned long)GetTickCount64();
}

char *nc_plat_getenv(const char *name)
{
    wchar_t *wname = nc_utf8_to_wide(name);
    if (!wname) return NULL;
    wchar_t *value = _wgetenv(wname);
    free(wname);
    if (!value) return NULL;
    return nc_wide_to_utf8(value);
}

int nc_plat_make_dirs(const char *path)
{
    wchar_t *w = nc_utf8_to_wide(path);
    if (!w) return -1;
    size_t n = wcslen(w);
    int rc = 0;
    size_t i;
    for (i = 1; i < n; i++) {
        if (w[i] != L'/' && w[i] != L'\\') continue;
        if (i == 2 && w[1] == L':') continue;
        wchar_t save = w[i];
        w[i] = L'\0';
        if (!CreateDirectoryW(w, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) rc = -1;
        w[i] = save;
        if (rc != 0) break;
    }
    if (rc == 0 && !CreateDirectoryW(w, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) rc = -1;
    free(w);
    return rc;
}

int nc_plat_remove_file(const char *path)
{
    wchar_t *w = nc_utf8_to_wide(path);
    if (!w) return -1;
    int rc = _wremove(w);
    free(w);
    return rc;
}

int nc_plat_has_console(void)
{
    return GetConsoleWindow() != NULL;
}

void nc_plat_sleep_ms(int ms)
{
    if (ms > 0) Sleep((DWORD)ms);
}

void nc_plat_notify(const char *text)
{
    if (nc_plat_has_console()) {
        fprintf(stderr, "%s\n", text);
        fflush(stderr);
        return;
    }
    HANDLE h = GetStdHandle(STD_ERROR_HANDLE);
    if (h && h != INVALID_HANDLE_VALUE) {
        DWORD type = GetFileType(h);
        if (type == FILE_TYPE_PIPE || type == FILE_TYPE_DISK) {
            fprintf(stderr, "%s\n", text);
            fflush(stderr);
            return;
        }
    }
    wchar_t *w = nc_utf8_to_wide(text);
    if (w) {
        MessageBoxW(NULL, w, L"NomenCode", MB_OK | MB_ICONWARNING | MB_SETFOREGROUND);
        free(w);
    }
}

int nc_plat_open_url(const char *url)
{
    wchar_t *w = nc_utf8_to_wide(url);
    if (!w) return -1;
    HINSTANCE rc = ShellExecuteW(NULL, L"open", w, NULL, NULL, SW_SHOWNORMAL);
    free(w);
    return (INT_PTR)rc > 32 ? 0 : -1;
}

typedef struct ChoiceState {
    int count;
    int choice;
} ChoiceState;

static LRESULT CALLBACK choice_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    ChoiceState *st = (ChoiceState *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
    case WM_COMMAND: {
        int id = LOWORD(wp);
        if (st && id >= 1000 && id < 1000 + st->count) {
            st->choice = id - 1000;
            DestroyWindow(hwnd);
            return 0;
        }
        if (id == IDCANCEL) {
            if (st) st->choice = -1;
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    }
    case WM_CTLCOLORSTATIC: {
        HDC dc = (HDC)wp;
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, GetSysColor(COLOR_WINDOWTEXT));
        return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
    }
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) {
            if (st) st->choice = -1;
            DestroyWindow(hwnd);
            return 0;
        }
        if (wp == VK_RETURN) {
            HWND focus = GetFocus();
            if (focus && focus != hwnd) SendMessageW(focus, BM_CLICK, 0, 0);
            return 0;
        }
        if (wp == VK_TAB && st) {
            HWND focus = GetFocus();
            HWND next = GetNextDlgTabItem(hwnd, focus, (GetKeyState(VK_SHIFT) & 0x8000) != 0);
            if (next) SetFocus(next);
            return 0;
        }
        break;
    case WM_CLOSE:
        if (st) st->choice = -1;
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static wchar_t *choice_text(const char *utf8)
{
    wchar_t *wide = nc_utf8_to_wide(utf8);
    if (!wide) return NULL;
    size_t len = wcslen(wide);
    size_t lines = 0;
    size_t i;
    for (i = 0; i < len; i++) {
        if (wide[i] == L'\n') lines++;
    }
    if (lines == 0) return wide;

    wchar_t *out = (wchar_t *)nc_xmalloc((len + lines + 1) * sizeof(wchar_t));
    size_t j = 0;
    for (i = 0; i < len; i++) {
        if (wide[i] == L'\n') {
            out[j++] = L'\r';
            out[j++] = L'\n';
        } else {
            out[j++] = wide[i];
        }
    }
    out[j] = L'\0';
    free(wide);
    return out;
}

int nc_plat_choose(const char *title, const char *text, const char *const *labels, int count)
{
    if (count < 1 || count > 4 || !labels) return -2;

    HINSTANCE instance = GetModuleHandleW(NULL);
    WNDCLASSW wc;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = choice_proc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = L"NomenCodeChoice";
    if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return -2;

    wchar_t *title_w = choice_text(title ? title : "NomenCode");
    wchar_t *text_w = choice_text(text ? text : "");
    if (!title_w || !text_w) {
        free(title_w);
        free(text_w);
        return -2;
    }

    DWORD style = WS_CAPTION | WS_SYSMENU | WS_POPUP;
    DWORD exstyle = WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT;
    RECT rc = {0, 0, 560, 300};
    AdjustWindowRectEx(&rc, style, FALSE, exstyle);
    int width = rc.right - rc.left;
    int height = rc.bottom - rc.top;
    RECT work;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int x = work.left + (work.right - work.left - width) / 2;
    int y = work.top + (work.bottom - work.top - height) / 2;

    HWND hwnd = CreateWindowExW(exstyle, L"NomenCodeChoice", title_w, style,
                                x, y, width, height, NULL, NULL, instance, NULL);
    free(title_w);
    if (!hwnd) {
        free(text_w);
        return -2;
    }

    ChoiceState state;
    state.count = count;
    state.choice = -1;
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)&state);

    HFONT font = NULL;
    HDC hdc = GetDC(hwnd);
    if (hdc) {
        int font_height = -MulDiv(9, GetDeviceCaps(hdc, LOGPIXELSY), 72);
        font = CreateFontW(font_height, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                           DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                           CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        ReleaseDC(hwnd, hdc);
    }

    HWND label = CreateWindowExW(0, L"STATIC", text_w,
                                 WS_CHILD | WS_VISIBLE | SS_LEFT,
                                 24, 20, 512, 180, hwnd, NULL, instance, NULL);
    free(text_w);
    if (!label) {
        DestroyWindow(hwnd);
        if (font) DeleteObject(font);
        return -2;
    }

    int button_w = 120;
    int button_h = 32;
    int gap = 12;
    int total = count * button_w + (count - 1) * gap;
    int bx = 560 - 24 - total;
    int by = 240;
    int i;
    for (i = 0; i < count; i++) {
        wchar_t *label_w = nc_utf8_to_wide(labels[i] ? labels[i] : "");
        if (!label_w) {
            DestroyWindow(hwnd);
            if (font) DeleteObject(font);
            return -2;
        }
        DWORD button_style = WS_CHILD | WS_VISIBLE | WS_TABSTOP |
                             (i == 0 ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON);
        CreateWindowExW(0, L"BUTTON", label_w, button_style,
                        bx + i * (button_w + gap), by, button_w, button_h,
                        hwnd, (HMENU)(INT_PTR)(1000 + i), instance, NULL);
        free(label_w);
    }

    if (font) {
        SendMessageW(label, WM_SETFONT, (WPARAM)font, TRUE);
        for (i = 0; i < count; i++) {
            HWND button = GetDlgItem(hwnd, 1000 + i);
            if (button) SendMessageW(button, WM_SETFONT, (WPARAM)font, TRUE);
        }
    }

    HWND first = GetDlgItem(hwnd, 1000);
    ShowWindow(hwnd, SW_SHOWNORMAL);
    UpdateWindow(hwnd);
    SetForegroundWindow(hwnd);
    if (first) SetFocus(first);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (font) DeleteObject(font);
    return state.choice;
}

long nc_plat_pid(void)
{
    return (long)GetCurrentProcessId();
}

int nc_plat_is_nomencode(long pid)
{
    if (pid <= 0) return 0;
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD)pid);
    if (!h) return GetLastError() == ERROR_INVALID_PARAMETER ? 0 : -1;
    wchar_t path[32768];
    DWORD size = (DWORD)(sizeof(path) / sizeof(path[0]));
    int ok = QueryFullProcessImageNameW(h, 0, path, &size);
    CloseHandle(h);
    if (!ok) return -1;
    wchar_t *slash = wcsrchr(path, L'\\');
    const wchar_t *base = slash ? slash + 1 : path;
    return _wcsicmp(base, L"nomencode.exe") == 0 ? 1 : 0;
}

int nc_plat_terminate(long pid)
{
    if (pid <= 0) return 1;
    HANDLE h = OpenProcess(PROCESS_TERMINATE | PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE,
                           FALSE, (DWORD)pid);
    if (!h) {
        return GetLastError() == ERROR_INVALID_PARAMETER ? 1 : -1;
    }
    DWORD code = 0;
    if (!GetExitCodeProcess(h, &code) || code != STILL_ACTIVE) {
        CloseHandle(h);
        return 1;
    }
    BOOL ok = TerminateProcess(h, 0);
    WaitForSingleObject(h, 2000);
    CloseHandle(h);
    return ok ? 0 : -1;
}

static void append_quoted_arg(NcBuf *b, const char *arg)
{
    int needs = (*arg == '\0');
    const char *p;
    for (p = arg; *p; p++) {
        if (*p == ' ' || *p == '\t' || *p == '"') needs = 1;
    }
    if (!needs) {
        nc_buf_puts(b, arg);
        return;
    }

    nc_buf_putc(b, '"');
    size_t backslashes = 0;
    for (p = arg; *p; p++) {
        if (*p == '\\') {
            backslashes++;
            continue;
        }
        if (*p == '"') {
            size_t i;
            for (i = 0; i < backslashes * 2 + 1; i++) nc_buf_putc(b, '\\');
            nc_buf_putc(b, '"');
        } else {
            size_t i;
            for (i = 0; i < backslashes; i++) nc_buf_putc(b, '\\');
            nc_buf_putc(b, *p);
        }
        backslashes = 0;
    }
    size_t i;
    for (i = 0; i < backslashes * 2; i++) nc_buf_putc(b, '\\');
    nc_buf_putc(b, '"');
}

static void win_error(char **err, const char *what)
{
    if (!err) return;
    DWORD code = GetLastError();
    char msg[512];
    snprintf(msg, sizeof(msg), "%s failed (error %lu)", what, (unsigned long)code);
    *err = nc_xstrdup(msg);
}

int nc_plat_run(const char *cwd, char *const argv[], const char *input, size_t input_len,
                int timeout_ms, char **out, size_t *out_len, char **err)
{
    if (out) *out = NULL;
    if (out_len) *out_len = 0;
    if (err) *err = NULL;
    if (!argv || !argv[0]) {
        if (err) *err = nc_xstrdup("empty command");
        return -1;
    }

    NcBuf cmd;
    nc_buf_init(&cmd);
    int i;
    for (i = 0; argv[i]; i++) {
        if (i) nc_buf_putc(&cmd, ' ');
        append_quoted_arg(&cmd, argv[i]);
    }

    wchar_t *wcmd = nc_utf8_to_wide(cmd.data ? cmd.data : "");
    nc_buf_free(&cmd);
    if (!wcmd) {
        if (err) *err = nc_xstrdup("cannot encode command");
        return -1;
    }
    wchar_t *wcwd = cwd ? nc_utf8_to_wide(cwd) : NULL;

    SECURITY_ATTRIBUTES sa;
    memset(&sa, 0, sizeof(sa));
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE in_r = NULL, in_w = NULL, out_r = NULL, out_w = NULL, err_r = NULL, err_w = NULL;
    if (!CreatePipe(&in_r, &in_w, &sa, 0) ||
        !CreatePipe(&out_r, &out_w, &sa, 0) ||
        !CreatePipe(&err_r, &err_w, &sa, 0)) {
        win_error(err, "CreatePipe");
        if (in_r) CloseHandle(in_r);
        if (in_w) CloseHandle(in_w);
        if (out_r) CloseHandle(out_r);
        if (out_w) CloseHandle(out_w);
        if (err_r) CloseHandle(err_r);
        if (err_w) CloseHandle(err_w);
        free(wcmd);
        free(wcwd);
        return -1;
    }
    SetHandleInformation(in_w, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(out_r, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(err_r, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si;
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = in_r;
    si.hStdOutput = out_w;
    si.hStdError = err_w;

    PROCESS_INFORMATION pi;
    memset(&pi, 0, sizeof(pi));

    if (!CreateProcessW(NULL, wcmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, wcwd, &si, &pi)) {
        win_error(err, "CreateProcess");
        CloseHandle(in_r);
        CloseHandle(in_w);
        CloseHandle(out_r);
        CloseHandle(out_w);
        CloseHandle(err_r);
        CloseHandle(err_w);
        free(wcmd);
        free(wcwd);
        return -1;
    }
    free(wcmd);
    free(wcwd);

    CloseHandle(in_r);
    CloseHandle(out_w);
    CloseHandle(err_w);

    if (input && input_len) {
        DWORD written = 0;
        WriteFile(in_w, input, (DWORD)input_len, &written, NULL);
    }
    CloseHandle(in_w);

    NcBuf obuf, ebuf;
    nc_buf_init(&obuf);
    nc_buf_init(&ebuf);
    int timed_out = 0;
    unsigned long started = nc_plat_now_ms();

    for (;;) {
        int did_read = 0;
        DWORD avail = 0;
        if (PeekNamedPipe(out_r, NULL, 0, NULL, &avail, NULL) && avail > 0) {
            char tmp[4096];
            DWORD got = 0;
            DWORD want = avail < sizeof(tmp) ? avail : (DWORD)sizeof(tmp);
            if (ReadFile(out_r, tmp, want, &got, NULL) && got > 0) {
                nc_buf_putn(&obuf, tmp, got);
                did_read = 1;
            }
        }
        avail = 0;
        if (PeekNamedPipe(err_r, NULL, 0, NULL, &avail, NULL) && avail > 0) {
            char tmp[4096];
            DWORD got = 0;
            DWORD want = avail < sizeof(tmp) ? avail : (DWORD)sizeof(tmp);
            if (ReadFile(err_r, tmp, want, &got, NULL) && got > 0) {
                nc_buf_putn(&ebuf, tmp, got);
                did_read = 1;
            }
        }

        DWORD wr = WaitForSingleObject(pi.hProcess, did_read ? 0 : 10);
        if (wr == WAIT_OBJECT_0) {
            for (;;) {
                avail = 0;
                if (!PeekNamedPipe(out_r, NULL, 0, NULL, &avail, NULL) || avail == 0) break;
                char tmp[4096];
                DWORD got = 0;
                DWORD want = avail < sizeof(tmp) ? avail : (DWORD)sizeof(tmp);
                if (!ReadFile(out_r, tmp, want, &got, NULL) || got == 0) break;
                nc_buf_putn(&obuf, tmp, got);
            }
            for (;;) {
                avail = 0;
                if (!PeekNamedPipe(err_r, NULL, 0, NULL, &avail, NULL) || avail == 0) break;
                char tmp[4096];
                DWORD got = 0;
                DWORD want = avail < sizeof(tmp) ? avail : (DWORD)sizeof(tmp);
                if (!ReadFile(err_r, tmp, want, &got, NULL) || got == 0) break;
                nc_buf_putn(&ebuf, tmp, got);
            }
            break;
        }
        if (timeout_ms > 0 && (long)(nc_plat_now_ms() - started) > timeout_ms) {
            TerminateProcess(pi.hProcess, 124);
            timed_out = 1;
            break;
        }
    }

    CloseHandle(out_r);
    CloseHandle(err_r);
    WaitForSingleObject(pi.hProcess, 2000);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);

    char *o = nc_buf_take(&obuf);
    char *e = nc_buf_take(&ebuf);
    size_t olen = strlen(o);
    if (out) *out = o;
    else free(o);
    if (out_len) *out_len = olen;

    if (timed_out) {
        if (err) *err = nc_xstrdup("module timed out");
        free(e);
        return -1;
    }
    if (code != 0) {
        if (err) {
            char detail[2048];
            snprintf(detail, sizeof(detail), "%s", e);
            *err = nc_xstrdup(detail);
        }
        free(e);
        return (int)code;
    }
    free(e);
    return 0;
}

#else

#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <dirent.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <fcntl.h>
#include <poll.h>
#if defined(__APPLE__)
#include <libproc.h>
#endif

FILE *nc_plat_fopen(const char *path, const char *mode)
{
    return fopen(path, mode);
}

char *nc_plat_fullpath(NcArena *a, const char *path)
{
    char *resolved = realpath(path, NULL);
    if (resolved) {
        char *norm = nc_path_norm(a, resolved);
        free(resolved);
        return norm;
    }
    if (nc_path_is_abs(path)) return nc_path_norm(a, path);
    char cwd[4096];
    if (!getcwd(cwd, sizeof(cwd))) return nc_path_norm(a, path);
    return nc_join_path(a, cwd, path);
}

int nc_plat_stat(const char *path, int *is_dir)
{
    struct stat st;
    if (stat(path, &st) != 0) return -1;
    if (is_dir) *is_dir = S_ISDIR(st.st_mode);
    return 0;
}

int nc_plat_list_dir(const char *path, int (*cb)(const char *name, void *ud), void *ud)
{
    DIR *d = opendir(path);
    if (!d) return -1;
    struct dirent *ent;
    int rc = 0;
    while ((ent = readdir(d)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
        if (cb(ent->d_name, ud) != 0) {
            rc = 1;
            break;
        }
    }
    closedir(d);
    return rc;
}

unsigned long nc_plat_now_ms(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
    return (unsigned long)ts.tv_sec * 1000ul + (unsigned long)(ts.tv_nsec / 1000000);
}

char *nc_plat_getenv(const char *name)
{
    const char *value = getenv(name);
    return value ? nc_xstrdup(value) : NULL;
}

int nc_plat_make_dirs(const char *path)
{
    char buf[4096];
    size_t n = strlen(path);
    if (n == 0 || n >= sizeof(buf)) return -1;
    memcpy(buf, path, n + 1);
    if (n > 1 && buf[n - 1] == '/') buf[--n] = '\0';
    char *p;
    for (p = buf + 1; *p; p++) {
        if (*p != '/') continue;
        *p = '\0';
        if (mkdir(buf, 0700) != 0 && errno != EEXIST) return -1;
        *p = '/';
    }
    if (mkdir(buf, 0700) != 0 && errno != EEXIST) return -1;
    return 0;
}

int nc_plat_remove_file(const char *path)
{
    return remove(path);
}

int nc_plat_has_console(void)
{
    return isatty(2);
}

void nc_plat_sleep_ms(int ms)
{
    if (ms <= 0) return;
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
}

void nc_plat_notify(const char *text)
{
    fprintf(stderr, "%s\n", text);
    fflush(stderr);
}

int nc_plat_choose(const char *title, const char *text, const char *const *labels, int count)
{
    (void)title;
    (void)text;
    (void)labels;
    (void)count;
    return -2;
}

int nc_plat_open_url(const char *url)
{
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        pid_t child = fork();
        if (child == 0) {
#if defined(__APPLE__)
            execlp("open", "open", url, (char *)NULL);
#else
            execlp("xdg-open", "xdg-open", url, (char *)NULL);
            execlp("sensible-browser", "sensible-browser", url, (char *)NULL);
#endif
            _exit(127);
        }
        _exit(child < 0 ? 1 : 0);
    }
    int status = 0;
    if (waitpid(pid, &status, 0) < 0) return -1;
    return status == 0 ? 0 : -1;
}

long nc_plat_pid(void)
{
    return (long)getpid();
}

int nc_plat_is_nomencode(long pid)
{
    if (pid <= 0) return 0;
#if defined(__APPLE__)
    char path[PROC_PIDPATHINFO_MAXSIZE];
    int n = proc_pidpath((pid_t)pid, path, sizeof(path));
    if (n <= 0) return 0;
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    return strcmp(base, "nomencode") == 0 ? 1 : 0;
#elif defined(__linux__)
    char link[64];
    char target[4096];
    snprintf(link, sizeof(link), "/proc/%ld/exe", pid);
    ssize_t n = readlink(link, target, sizeof(target) - 1);
    if (n <= 0) return 0;
    target[n] = '\0';
    const char *base = strrchr(target, '/');
    base = base ? base + 1 : target;
    return strcmp(base, "nomencode") == 0 ? 1 : 0;
#else
    (void)pid;
    return -1;
#endif
}

int nc_plat_terminate(long pid)
{
    if (pid <= 0) return 1;
    if (kill((pid_t)pid, 0) != 0) return errno == ESRCH ? 1 : -1;
    return kill((pid_t)pid, SIGTERM) == 0 ? 0 : -1;
}

int nc_plat_run(const char *cwd, char *const argv[], const char *input, size_t input_len,
                int timeout_ms, char **out, size_t *out_len, char **err)
{
    if (out) *out = NULL;
    if (out_len) *out_len = 0;
    if (err) *err = NULL;
    if (!argv || !argv[0]) {
        if (err) *err = nc_xstrdup("empty command");
        return -1;
    }

    signal(SIGPIPE, SIG_IGN);

    int in_pipe[2], out_pipe[2], err_pipe[2];
    if (pipe(in_pipe) != 0 || pipe(out_pipe) != 0 || pipe(err_pipe) != 0) {
        if (err) *err = nc_xstrdup("cannot create pipes");
        return -1;
    }

    pid_t pid = fork();
    if (pid < 0) {
        if (err) *err = nc_xstrdup("cannot fork");
        return -1;
    }
    if (pid == 0) {
        if (cwd && chdir(cwd) != 0) _exit(126);
        dup2(in_pipe[0], 0);
        dup2(out_pipe[1], 1);
        dup2(err_pipe[1], 2);
        close(in_pipe[0]);
        close(in_pipe[1]);
        close(out_pipe[0]);
        close(out_pipe[1]);
        close(err_pipe[0]);
        close(err_pipe[1]);
        execvp(argv[0], argv);
        _exit(127);
    }

    close(in_pipe[0]);
    close(out_pipe[1]);
    close(err_pipe[1]);
    if (input && input_len) {
        size_t off = 0;
        while (off < input_len) {
            ssize_t n = write(in_pipe[1], input + off, input_len - off);
            if (n <= 0) break;
            off += (size_t)n;
        }
    }
    close(in_pipe[1]);

    NcBuf obuf, ebuf;
    nc_buf_init(&obuf);
    nc_buf_init(&ebuf);
    unsigned long started = nc_plat_now_ms();
    int timed_out = 0;
    int finished = 0;
    int status = 0;

    while (!finished) {
        struct pollfd fds[2];
        fds[0].fd = out_pipe[0];
        fds[0].events = POLLIN;
        fds[1].fd = err_pipe[0];
        fds[1].events = POLLIN;
        int pr = poll(fds, 2, 50);
        if (pr > 0) {
            char tmp[4096];
            if (fds[0].revents & (POLLIN | POLLHUP)) {
                ssize_t n = read(out_pipe[0], tmp, sizeof(tmp));
                if (n > 0) nc_buf_putn(&obuf, tmp, (size_t)n);
                else if (n == 0) { close(out_pipe[0]); out_pipe[0] = -1; }
            }
            if (fds[1].revents & (POLLIN | POLLHUP)) {
                ssize_t n = read(err_pipe[0], tmp, sizeof(tmp));
                if (n > 0) nc_buf_putn(&ebuf, tmp, (size_t)n);
                else if (n == 0) { close(err_pipe[0]); err_pipe[0] = -1; }
            }
        }
        pid_t w = waitpid(pid, &status, WNOHANG);
        if (w == pid) {
            finished = 1;
            char tmp[4096];
            if (out_pipe[0] >= 0) {
                ssize_t n;
                while ((n = read(out_pipe[0], tmp, sizeof(tmp))) > 0) nc_buf_putn(&obuf, tmp, (size_t)n);
            }
            if (err_pipe[0] >= 0) {
                ssize_t n;
                while ((n = read(err_pipe[0], tmp, sizeof(tmp))) > 0) nc_buf_putn(&ebuf, tmp, (size_t)n);
            }
        } else if (timeout_ms > 0 && (long)(nc_plat_now_ms() - started) > timeout_ms) {
            kill(pid, SIGKILL);
            waitpid(pid, &status, 0);
            timed_out = 1;
            finished = 1;
        }
    }
    if (out_pipe[0] >= 0) close(out_pipe[0]);
    if (err_pipe[0] >= 0) close(err_pipe[0]);

    char *o = nc_buf_take(&obuf);
    char *e = nc_buf_take(&ebuf);
    size_t olen = strlen(o);
    if (out) *out = o;
    else free(o);
    if (out_len) *out_len = olen;

    if (timed_out) {
        if (err) *err = nc_xstrdup("module timed out");
        free(e);
        return -1;
    }
    int code = 0;
    if (WIFEXITED(status)) code = WEXITSTATUS(status);
    else if (WIFSIGNALED(status)) code = 128 + WTERMSIG(status);
    if (code != 0) {
        if (err) *err = nc_xstrdup(e[0] ? e : "module failed");
        free(e);
        return code;
    }
    free(e);
    return 0;
}

#endif

#ifdef _WIN32

typedef struct NcWinThreadCtx {
    NcThreadFn fn;
    void *arg;
} NcWinThreadCtx;

static unsigned __stdcall nc_win_thread_main(void *raw)
{
    NcWinThreadCtx *ctx = (NcWinThreadCtx *)raw;
    NcThreadFn fn = ctx->fn;
    void *arg = ctx->arg;
    free(ctx);
    fn(arg);
    return 0;
}

#endif

int nc_plat_run_threads(int count, NcThreadFn fn, void *arg)
{
    int i;
    if (!fn) return -1;
    if (count < 1) count = 1;
    if (count > NC_MAX_WORKERS) count = NC_MAX_WORKERS;

#ifdef _WIN32
    HANDLE handles[NC_MAX_WORKERS];
    int spawned = 0;
    for (i = 1; i < count; i++) {
        NcWinThreadCtx *ctx = (NcWinThreadCtx *)nc_xmalloc(sizeof(NcWinThreadCtx));
        ctx->fn = fn;
        ctx->arg = arg;
        uintptr_t h = _beginthreadex(NULL, 0, nc_win_thread_main, ctx, 0, NULL);
        if (h == 0) {
            free(ctx);
            break;
        }
        handles[spawned++] = (HANDLE)h;
    }
    fn(arg);
    for (i = 0; i < spawned; i++) {
        WaitForSingleObject(handles[i], INFINITE);
        CloseHandle(handles[i]);
    }
#else
    pthread_t tids[NC_MAX_WORKERS];
    int spawned = 0;
    for (i = 1; i < count; i++) {
        if (pthread_create(&tids[spawned], NULL, fn, arg) == 0) spawned++;
        else break;
    }
    fn(arg);
    for (i = 0; i < spawned; i++) pthread_join(tids[i], NULL);
#endif
    return 0;
}
