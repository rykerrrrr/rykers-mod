// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// What is typed in the search box, and what it finds. Included by menu.h, inside its namespace.
//
// Names of maps and props have numbers and _ in them (gm_construct, d1_trainstation_02), so those can be typed, on every keyboard: Windows is asked what the key types,
// as - and _ are elsewhere on a French one. For finding, a space, _, - and . are the same: "gm construct" finds gm_construct, and the other way round.
char typedChar(int vk) {  // small letters, 0 to 9, - and _; 0: nothing for the search
    if (vk >= 'A' && vk <= 'Z') return char(tolower(vk));  // also on a Russian or Greek keyboard, where the key types something else
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return char('0' + vk - VK_NUMPAD0);
    if (vk == VK_SUBTRACT) return '-';
    BYTE held[256] = {};
    for (const int k : {VK_SHIFT, VK_CONTROL, VK_MENU}) if (GetAsyncKeyState(k) < 0) held[k] = 0x80;
    HKL on = GetKeyboardLayout(GetWindowThreadProcessId(GetForegroundWindow(), nullptr));
    wchar_t c[8] = {};
    if (ToUnicodeEx(UINT(vk), 0, held, c, 8, 4, on) == 1 && ((c[0] >= '0' && c[0] <= '9') || c[0] == '-' || c[0] == '_')) return char(c[0]);  // 4: leaves the keyboard's own state alone
    return vk >= '0' && vk <= '9' && !held[VK_SHIFT] ? char(vk) : 0;  // a number's key without Shift, where Shift types the number
}
char flatChar(char c) { return c == '_' || c == '-' || c == '.' ? ' ' : c; }
std::string searched() {  // what is looked for, as finds() wants it
    std::string s;
    for (const char c : g_search) s += flatChar(char(tolower(uint8_t(c))));
    while (!s.empty() && s.back() == ' ') s.pop_back();
    return s;
}
bool finds(const std::string& low, const std::string& s) {  // low: a name in small letters
    return std::search(low.begin(), low.end(), s.begin(), s.end(), [](char a, char b) { return flatChar(a) == b; }) != low.end() || s.empty();
}
