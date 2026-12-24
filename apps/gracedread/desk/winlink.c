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
#include <wchar.h>

static void put(const wchar_t *key, const wchar_t *name, const wchar_t *value)
{
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, key, 0, NULL, 0, KEY_SET_VALUE, NULL, &k, NULL) != ERROR_SUCCESS) return;
    RegSetValueExW(k, name, 0, REG_SZ, (const BYTE *)value, (DWORD)((wcslen(value) + 1) * sizeof *value));
    RegCloseKey(k);
}

void desk_take_links(void)
{
    wchar_t me[MAX_PATH], run[MAX_PATH + 16];
    DWORD n = GetModuleFileNameW(NULL, me, MAX_PATH);
    if (!n || n >= MAX_PATH) return;
    _snwprintf(run, sizeof run / sizeof *run, L"\"%ls\" \"%%1\"", me);
    put(L"Software\\Classes\\gracedread", NULL, L"URL:Invitation to Grace & Dread");
    put(L"Software\\Classes\\gracedread", L"URL Protocol", L"");
    put(L"Software\\Classes\\gracedread\\shell\\open\\command", NULL, run);
}
#endif
