// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// A thread of ours in a global. The game may close without a word to the add-ons (no kerosene_addon_shutdown): by then Windows has ended every other
// thread, and a std::thread nobody joined would end the program with an error of its own (0xC0000409) as the add-on's globals go. This one lets go.
// Insert and the online guard still wait for each thread before the add-on goes (stop(), end(), over(), join()).
#pragma once
#include <thread>
struct Worker : std::thread {
    Worker() = default;
    using std::thread::thread;
    Worker(Worker&&) = default;
    Worker& operator=(Worker&&) = default;
    ~Worker() { if (joinable()) detach(); }
};
