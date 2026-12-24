// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Between Sandbox.asi and SandboxSaves.dll.
#pragma once
enum { SANDBOX_STORY = 0, SANDBOX_LOCKING = 1, SANDBOX_ON = 2, SANDBOX_WAITING = 3 };  // WAITING: for the load of a story save
enum { SANDBOX_GO_IN = 1, SANDBOX_GO_BACK = 2, SANDBOX_GO_STAY = 3 };                  // STAY: changed their mind while waiting
struct SandboxInfo {
    int state, busy, seen, turned, denied, changed, bottom, reads, sinceSave;  // sinceSave: seconds, -1 none seen
    char said[300];
};
