// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// areaa_off.h: Area A in the public build (RYKERS_PUBLIC): not there at all. No group numbers, no menu line, no file, nothing asked of the game.
// The same names as areaa.h, so places.h needs no other change. A friend's game that says it has Area A on is heard and left alone.
namespace areaa {
const uint64_t kGroups[1] = {0};
constexpr int kN = 0;
constexpr uint64_t kGo = 850, kShow = 851;  // keys in the tab OPTIONS: never put there
const bool g_show = false;
constexpr ULONGLONG g_busy = 0;  // maps.h asks
bool out() { return false; }
bool hear(int, net::In in) { in.get<uint8_t>(), in.get<uint32_t>(); return in.ok; }
bool act(const Item&) { return false; }
void tick(bool, bool, ULONGLONG) {}
void unloading() {}
int goTo(const Vector3&, bool) { return -1; }
void handOver() {}
}  // namespace areaa
