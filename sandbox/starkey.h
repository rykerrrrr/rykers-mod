// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The key that types *, on this keyboard. Included by sandbox.cpp, inside its namespace, in front of the switch.
//
// On a US, UK, Polish, Brazilian or Russian keyboard * is Shift+8. On a German, Spanish, Italian or Portuguese one it is Shift and the key beside Enter, on a Nordic
// one Shift and the key beside that, on a French one a key without Shift. Windows knows (VkKeyScanEx), so the real * key works everywhere, and so do Shift+8 and the * on
// the number pad, as the texts say. Looked up again every second: a player can switch the keyboard while the game runs.
namespace starkey {
struct Key { int vk = '8', mods = 1; } g;  // mods as VkKeyScanEx says: 1 Shift, 2 Ctrl, 4 Alt (AltGr is 2 and 4)
bool g_eightTypes = false;                  // Shift+8 types an 8 here (French, Belgian, Czech): in the menu's search that is an 8, no *
void look(ULONGLONG t) {
    static ULONGLONG at = 0;
    if (at && t - at < 1000) return;
    at = t ? t : 1;
    const HKL on = GetKeyboardLayout(GetWindowThreadProcessId(GetForegroundWindow(), nullptr));  // the window's own: each has one
    int star = VkKeyScanExW(L'*', on), eight = VkKeyScanExW(L'8', on);
    Key k;
    if (const int s = short(star); s != -1 && (s & 0xFF) && (s & 0xFF) != VK_MULTIPLY) k = {s & 0xFF, s >> 8 & 7};  // none on this keyboard (Greek has one, some haven't): Shift+8 it is
    if (k.vk != g.vk || k.mods != g.mods) logf("keys: * is key %02X with %d here", k.vk, k.mods);
    g = k, g_eightTypes = eight == ('8' | 0x100);
}
bool isEight() { return g.vk == '8' && g.mods == 1; }
int modsHeld() { return (GetAsyncKeyState(VK_SHIFT) < 0 ? 1 : 0) | (GetAsyncKeyState(VK_CONTROL) < 0 ? 2 : 0) | (GetAsyncKeyState(VK_MENU) < 0 ? 4 : 0); }
// For the texts. * means the key with the * on it, wherever that is; Shift+8 helps where it is that
const char* text() { return isEight() ? "* (Shift+8)" : "*"; }
}  // namespace starkey
