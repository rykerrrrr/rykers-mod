# Your saves, and what SandboxSaves.dll does

Short version: **sandbox mode can never write into your story saves.** While you are in sandbox, the game saves and
loads in a throwaway copy of your save folder. A small DLL, `SandboxSaves.dll`, does the redirecting. This page says
exactly what it does, so you (and anyone checking the mod for malware) can see why it touches file calls.

Its whole source is one file: `sandbox/saves.cpp`, plus the small `sandbox/saves.h` it shares with
`Sandbox.asi`. It is built plainly, with no packer and nothing hidden.

## Why it is needed

In sandbox mode you spawn cars, props and people, fly around and break things. None of that may end up in your real
story. The game itself saves whenever it likes (autosaves). So the only safe way is to make sure the game **cannot
reach** your story's save folder while sandbox is on.

## Where your saves are

Vodka keeps each save of GTA VI as a folder below `7952987A\saves` in its data folder. Which data folder depends on how you start the game:

- usually `%LOCALAPPDATA%\larp\data`
- the `data` folder beside your `vodka.exe`, if there is one
- the folder your launcher names (`LARP_DATA_DIR`). Vodka's own launcher always names one, often `data` in your game folder.

That `saves` folder is "your story's save folder" on this page. The app says which one it copied.
{OLDLOCK}

**This version can lock only the usual one.** If your saves are in another folder, sandbox doesn't start and says so. You stay in your story, and
nothing happens to your saves.
{/OLDLOCK}
{NEWLOCK}

The DLL looks for it the same way Vodka does. If it never sees the game use that folder, sandbox stays off.
{/NEWLOCK}

## What the DLL does, step by step

1. **When the game starts.** Vodka loads every DLL in the mods folder before the game starts, so `SandboxSaves.dll`
   is there before the game's first save.
   - The game's file work goes through ordinary Windows calls. Those calls all end in five functions of Windows' `ntdll`:
     `NtCreateFile`, `NtOpenFile`, `NtSetInformationFile`, `NtQueryAttributesFile` and `NtQueryFullAttributesFile`.
   - The DLL swaps the entries for these five functions in the **import tables** of three modules: Vodka's own exe,
     `kernelbase.dll` and `kernel32.dll`. An import table is the list of addresses a program uses to find Windows'
     functions. Only those list entries are changed, in this one game process.
   - **No code is changed**, no code is injected, and no other program is touched.
   - If it can't watch all of Windows' file calls (fewer than 3 of 3), it says so in its log and sandbox mode stays off.
2. **While you play your story (sandbox off).** The swapped calls only **look**: they count how often the game uses the
   save folder and when it last saved, so the mod can say "the game last saved 5 minutes ago". Every call goes on
   unchanged.
   - This is also all it does when the online guard keeps the mod off (KNOWN-ISSUES.md, "The online guard"): Vodka still loads
     the DLL, but without Sandbox.asi nothing ever asks it to lock, so the calls only count.
{SELF}
3. **When sandbox starts (by itself after you load your story and walk, or when you press `*` twice).** Before anything is locked:
{/SELF}
{HAND}
3. **When you switch to sandbox (press `*` twice).** Before anything is locked:
{/HAND}
   - The DLL waits until the game hasn't saved for 2 seconds and no save is half-written.
   - It copies your whole save folder to `Documents\GTA6 save backups\<date time> before sandbox (Vodka)`.
     Every file is read back and compared. If the copy isn't right, sandbox stays off.
   - It makes the throwaway copy in `%LOCALAPPDATA%\larp\sandbox\saves-1` (or `saves-2`), and compares that too.
   - It switches on and then **proves** the lock: it makes a test file in the story's folder the way the game would.
     That file must land in the copy and **not** in your story's folder. If the proof fails, the lock is undone and
     sandbox stays off.
   - Only then is sandbox on. If your story's folder changed while it was copying (the game saved), it starts over,
     a few times. If the game keeps saving, sandbox stays off and says so.
4. **While sandbox is on.** Any path inside your story's save folder is sent to the same path in the throwaway copy.
   The game sees a normal save folder and saves and loads there.
   - Writes through a folder handle that was opened before the lock are refused.
   - Every 10 seconds it checks that your story's folder is still exactly as it was. If another program changed it, it
     writes a warning to its log, and the copy in Documents is there.
   - The copy may hold your last autosave a second time, in a save slot of its own. That is only ever made **in the
     copy**, and only if the slot was free. In the game's Load list you then see that save twice. Both are the same.
5. **When you go back to your story (press `*` twice, then load a save).**
   - The throwaway copy is made new from your story, so no sandbox autosave lies there to be loaded by mistake.
   - You load **your newest save** from the pause menu: the one at the top of the list. The list goes by date, so the
     bottom one is your oldest.
   - The DLL checks that the save the game read is, **byte for byte**,
     one of your story's saves. Only then does the lock open. A save made in sandbox keeps the lock on.
   - An older save of your story opens the lock as well. Your story then goes on from that one, and the game's next
     autosave takes the place of your newest autosave. Loaded the wrong one? Load your newest save at once. If it is
     already gone, the copy in Documents from before sandbox still has it.
   - The game then saves in the real folder again. The throwaway copies are deleted.
6. **Closing the game, or a crash.** The lock lives only in the game's memory. When the game closes or crashes, the next
   start is a plain story start with your story's folder as it was. Throwaway copies left over from a crash are deleted
   at the next start.

## What it never does

- It **never writes, renames or deletes anything in your story's save folder.** Its own file work goes only to
  `%LOCALAPPDATA%\larp\sandbox` (the throwaway copies, which it may delete) and to `Documents\GTA6 save backups`
  (which it only adds to, and never deletes).
- It never sends anything over the network. It reads only your story's save folder, its own copies and backups, and
  writes only those and its own log.
- It doesn't hook anything in other programs, and it changes no game code.

## The one way the story CAN be saved from sandbox: you turn it on

In sandbox, Q > Options > Sandbox has a box **"Autosave: Story Goes On"**. It is **off every time** you go into sandbox. If you
turn it on (it asks twice), the game saves for real again, with everything you do. A red sign shows at the top as long
as it is on. Before it turns on, `Sandbox.asi` (not the DLL):

- copies your whole save folder to `Documents\GTA6 save backups\<date time> before autosave on (Vodka)`, compared file
  by file, and
- may put your last autosave from before sandbox into your real folder once more, in a save slot that is **free**. It is
  written beside the slot first, compared, then moved in with one rename that can't replace anything. A slot already in
  use is left alone. Nothing in your real folder is ever changed or deleted: at most one folder is added.

{COOP}
It isn't offered while playing together.
{/COOP}

## Other copies of your saves

- **Install** and **Play** in the app, and the scripts in `If the app does not work`, also copy your saves to `Documents\GTA6 save backups`, and check
  the copy. They look in the `data` folder beside your `vodka.exe` and in `LARP_DATA_DIR` as well, and say which folder they copied.
  If nothing changed since the last copy, no new one is made. Close the game before you make a copy yourself.
- **If you put the files in by hand**, none of that runs. That is fine: the copy
  that matters, the one before sandbox starts, is made by the mod itself, as described above.
- The mod never deletes old backups. They are yours: delete old ones when you like.

## Which Vodka versions

The save lock was tried in the game with Vodka **0.8.1**. If another Vodka saves in a different way, the lock's own checks
(step 1 and the proof in step 3) fail and sandbox stays off, rather than taking a risk.

## Getting a backup back

1. Close the game.
2. Open the folder `7952987A` in your data folder ("Where your saves are", above). Usually that is
   `%LOCALAPPDATA%\larp\data\7952987A` (Windows key + R, paste it, Enter).
3. Rename the folder `saves` to something like `saves old`. Don't delete it: it is what you have now.
4. Make a new, empty folder named `saves`.
5. Open the backup you want in `Documents\GTA6 save backups`. If it has a `7952987A` folder, open that, then `saves`.
   Copy everything you see into the new, empty `saves` folder. Never use a backup with "not finished" in its name:
   it was cut off halfway.

Never copy saves into a `saves` folder that still has files in it.

## Logs

`SandboxSaves.log` in the mods folder says what the DLL did, one line per step (for example "the game now saves in a
copy; the story's 42 files are out of reach"). Its lines name save slots and counts.
Only when sandbox can't start may a line also name the folder of your saves, and with it your Windows user name. The app's bug report takes that name
out. If you post the log yourself, look for it first.

## Why antivirus may look at it

Swapping import table entries and calling `VirtualProtect` to do so is also what some malware does. That is why this
page exists, why the source is public, and why the DLL is built plainly. You can build it yourself from
`sandbox/saves.cpp` with `sandbox/build.bat` and compare.
