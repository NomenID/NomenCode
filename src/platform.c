/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#include "platform.h"
#include "util.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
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
