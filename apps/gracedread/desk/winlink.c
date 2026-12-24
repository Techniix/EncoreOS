/*
 * Windows: links of the form gracedread://join/CODE open the game. The user's
 * own part of the registry is told where the program is, at every start,
 * since its folder may have been moved. (A file of its own: <windows.h> and
 * the Toolbox share many names.)
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>
#include <wchar.h>

static void put(const wchar_t *key, const wchar_t *name, const wchar_t *value)
{
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, key, 0, NULL, 0, KEY_SET_VALUE, NULL, &k, NULL) != ERROR_SUCCESS) return;
    RegSetValueExW(k, name, 0, REG_SZ, (const BYTE *)value, (DWORD)((wcslen(value) + 1) * sizeof *value));
    RegCloseKey(k);
}

/* a copy of the game that is open already takes the link: it has a window that
   only gets messages, and the second copy ends again */
static const wchar_t kEar[] = L"Techniix.GraceDread.Links";
static void (*gHeard)(const char *link);

static LRESULT CALLBACK hear(HWND w, UINT m, WPARAM a, LPARAM b)
{
    const COPYDATASTRUCT *d = (const COPYDATASTRUCT *)b;
    if (m != WM_COPYDATA) return DefWindowProcW(w, m, a, b);
    if (!d || d->dwData != 0x47444C4B /* 'GDLK' */ || !d->lpData || !d->cbData || d->cbData > 200 || ((const char *)d->lpData)[d->cbData - 1]) return FALSE;
    gHeard(d->lpData);
    return TRUE;
}

int desk_hand_over(const char *link)
{
    HWND w = FindWindowExW(HWND_MESSAGE, NULL, kEar, NULL);
    COPYDATASTRUCT d = { 0x47444C4B, (DWORD)strlen(link) + 1, (void *)link };
    DWORD pid = 0;
    DWORD_PTR took = 0;
    if (!w || d.cbData > 200) return 0;
    GetWindowThreadProcessId(w, &pid);
    AllowSetForegroundWindow(pid);              /* it may come to the front */
    return SendMessageTimeoutW(w, WM_COPYDATA, 0, (LPARAM)&d, SMTO_ABORTIFHUNG, 5000, &took) && took;
}

void desk_take_links(void (*heard)(const char *link))
{
    WNDCLASSW c = { .lpfnWndProc = hear, .hInstance = GetModuleHandleW(NULL), .lpszClassName = kEar };
    wchar_t me[MAX_PATH], run[MAX_PATH + 16];
    DWORD n = GetModuleFileNameW(NULL, me, MAX_PATH);
    gHeard = heard;
    if (RegisterClassW(&c)) CreateWindowExW(0, kEar, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, c.hInstance, NULL);
    if (!n || n >= MAX_PATH) return;
    _snwprintf(run, sizeof run / sizeof *run, L"\"%ls\" \"%%1\"", me);
    put(L"Software\\Classes\\gracedread", NULL, L"URL:Invitation to Grace & Dread");
    put(L"Software\\Classes\\gracedread", L"URL Protocol", L"");
    put(L"Software\\Classes\\gracedread\\shell\\open\\command", NULL, run);
}
#endif
