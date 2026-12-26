# Rykers Mod

### Early Access Alpha

**A sandbox mode for GTA VI on PC.** Spawn anything, build with it, blow it up, and go back to your story when you're done.

> [!NOTE]
> **Windows Defender warning on the app? It's a false positive.** There is no virus in it. Our app is new and not signed yet, and Defender's automatic check started flagging it on December 24. The files here are exactly the ones we published, and all of our code is open on this page for anyone to check. We're reporting it to Microsoft.
>
> **Did Windows remove the app?** The mod installs without it too. Get Kerosene first, close the game, open the folder **If the app does not work** in the download and double-click **1 INSTALL Rykers Mod**. On Vodka-RDNA, paste `%APPDATA%\app.vglalala.vodka-rdna` into Explorer's address bar and drag the **mods** folder you see there onto **1 INSTALL Rykers Mod**.
>
> Keep your antivirus on. If you'd rather not use the app, the "mods folder" download works without it and scans clean. To install it: close the game, unzip it, and copy everything into your mods folder, the one with ViceHook.dll in it.

[![Rykers Mod trailer: click to watch it with sound on YouTube](docs/media/trailer.gif)](https://youtu.be/wfDnfqd93zM)

*Click the picture for the full trailer with sound.*

**[Download](https://github.com/rykerrrrr/rykers-mod/releases/latest)** · **[Workshop](https://stream.striatagames.com/workshop/)** · **[YouTube](https://www.youtube.com/@RykerHyena)** · **[Discord](https://discord.gg/za4wBtXfQS)** · **[Make an addon](https://github.com/rykerrrrr/rykers-addon-template)** · **[Report a bug](https://github.com/rykerrrrr/rykers-mod/issues/new/choose)**

## What you can do

- **Spawn menu on Q:** props, vehicles, weapons, people, animals and weather.
- **Physics Weapon:** pick up almost anything, swing it around and freeze it in the air.
- **Tool Weapon:** weld, wheels, thrusters, balloons, ropes, lights and more.
- **Gravity Weapon:** grab it, launch it.
- **Dupes:** save what you built and put it down again later.
- **Creature Puppet:** walk around as an animal.
- **Posing and Photo Mode.**
- **Play on maps from games you own**, right inside GTA VI. [See below](#play-on-maps-from-your-other-games).
- **No Spoilers** is on from the start: people and things you haven't met in your story yet stay hidden.

**Your story saves are safe.** By default, in sandbox the game saves into a separate copy, never into your story. The sandbox option **Autosave: Story Goes On** (off by default) turns that protection off and saves into your real story saves instead; [How that works](docs/SAVES.md#the-one-way-the-story-can-be-saved-from-sandbox-you-turn-it-on).

## Play on maps from your other games

![Half-Life 2's train station plaza inside GTA VI](docs/media/hl2-plaza.gif)

*Half-Life 2's train station plaza, standing in GTA VI's world.*

The map mounter finds the games you already have and lists their maps in the **Maps** tab, Workshop maps included. Pick one, and it is made
ready on your PC. The first time that takes about 1 to 3 minutes for most maps, longer on slower PCs, and 0.2 to 1 GB. Then you're there, without restarting the game. Walk around, drive and build on it, in GTA's own sun and weather.

**Games:** Half-Life 2, Episode One and Two, Lost Coast, Garry's Mod, Black Mesa, and their Workshop maps. Early, less tested: Half-Life,
Opposing Force, Blue Shift and Sven Co-op.

The maps are read from your own games on your own PC. None of them are in the download, so you need to own the game. Turn on DLSS, FSR or
XeSS in GTA's graphics settings to see them.

## What you need

- GTA VI already running on your PC, game build **1.0.2.1**, with **Vodka**. Tested with 0.8.1.
- **Kerosene** 0.11.0 or newer, the mod loader. It brings **ViceHook** with it. How to get it is step 1 below.
- Windows 10 or 11, with a **keyboard and mouse**. A controller works for walking and driving, but it can't open the menu yet.
- For maps: only the games the maps are from.
- A graphics card that runs the game well. We test on NVIDIA. AMD support in Vodka is still experimental, and we haven't tested the mod on AMD: please tell us how it goes.

The download holds only Rykers Mod. The game and Kerosene aren't in it.

## Install

![The Rykers Mod app, ready to install](docs/media/app.png)

Your GTA VI has to run already, without mods. Then:

**1. Get Kerosene.** Close the game first. Which launcher do you press Play in?

*Americas Launcher*
1. Open **Mods** and pick **Kerosene**.
2. Press **Install**, pick **Vodka** and press **Install** again. A black window opens while Kerosene installs. That is normal: wait until it closes by itself.

*Vodka's own launcher*
1. Get the newest zip with **larp** in its name from [Kerosene's page](https://github.com/ACDevkit/Kerosene/releases). It is also the one for Vodka.
2. Right-click it, **Extract All**, and double-click **install.bat** in the new folder.
3. A black window opens, that is normal. Press **1** in it. It finds Vodka and asks before it changes anything.

*Vodka-RDNA, with any launcher:* the button above doesn't put Kerosene there. Get that zip and unzip it, but don't start anything yet. Do steps 2 and 3 first and pick **Vodka-RDNA**. The app then says which folder to drag onto **install.bat**.

**2. Get Rykers Mod.** Download the newest zip here, right-click it, **Extract All**. Open the new folder, and in it the folder **Rykers Mod**.

**3. Double-click START HERE - Install Rykers Mod** and press **Install**. It copies your saves first.
Does Windows show a warning? The app is new. If you got it from this page: **More info**, then **Run anyway**.
Does it ask where your game is? Press **Find vodka.exe** and pick that file. With Vodka's own launcher it is in the folder you start Vodka from.
Does it say there are two Vodkas? Press **Keep this Vodka**, or press **Find vodka.exe** and pick the one you play with.
Does it ask which Vodka you play with? Press **Vodka** or **Vodka-RDNA**.

**4. Press Play.** Your game starts, or your launcher opens. If your launcher opens, press **Play** there too.
Then load your story and walk. Sandbox starts by itself. Hold **Q** for the menu.

No **Play** button yet? The big button always shows the next step:
- **Open launcher**: install Kerosene there (step 1), then come back to the app.
- **Fix**: press it. The app puts things right, or says in one line what to do.
- **Find vodka.exe**: pick the vodka.exe that starts your game.
- **Try it anyway**: we haven't tested your version of Vodka, ViceHook or Kerosene yet. You can still play. Your saves are copied first.

Does it say "Now start the game the way you always do"? Then the app didn't find your launcher. The mod is in: start your game yourself.

**Windows shows a warning?** That is because the app is new. A blue window: click **More info**, then **Run anyway**. A small window with only Run and Cancel: click **Run**.
Only do this if you got it from our page. No such button? Don't switch your protection off. Tell us.

**A newer version?** The app looks for one each time you open it. Press **Update**.  
**Stopped working after an update of the game or Vodka?** Open the app and press **Fix**.  
**Want it gone?** Press **Remove**. Only our files go. Your saves and other mods stay.

## Keys

| Key | What it does |
|---|---|
| `Q` | Spawn menu. Hold it, or tap it to keep it open |
| `X` | Physics Weapon. Left mouse holds, right mouse freezes, the wheel moves things closer or further |
| `R` | From the Tool Weapon back to the Physics Weapon |
| `Z` | Undo the last thing you made |
| `*` twice | Into sandbox, and back to your story. Sandbox also starts by itself, a few seconds after your story has loaded |

`*` is Shift and 8 together, or the `*` on the number pad. All keys are in the menu under **Options > Help**.

**Back to your story:** press `*` twice, then pause menu, **Load Game**. Load your newest save, at the top of the list, and press `*` when it asks. Nothing you did in sandbox is in it, provided **Autosave: Story Goes On** was left off (it is off every time you enter sandbox).

## 🎮 Want to play your story the normal way?

> [!IMPORTANT]
> **You still can, with the mod installed.** Pick one:
>
> - **Just this once:** press `*` while it counts down, and you stay in your story.
> - **Always:** turn off **Options > Start In Sandbox**. Sandbox then never starts by itself.
> - **No mods at all:** switch off **Native mods** on the **Mods** page of Vodka's launcher, then start the game.

## Addons and the Workshop

Addons add your own groups of things to the menu. For now the mod loads **spawn lists**: props, vehicles, people and animals.
Find them in the **Workshop** tab in the game or on the [Workshop page](https://stream.striatagames.com/workshop/).

Making one takes no programming. Start from the [addon template](https://github.com/rykerrrrr/rykers-addon-template).

## Coming soon

- **Play with friends.** The tab is already there, greyed out for now.
- **Effects:** change how the picture looks. Its tab is greyed out too.
- **Bigger addons:** your own tools and game modes.
- **Official addons by us**, starting with a nuke pack.

## Known bugs

- **Maps on an AMD card: we don't know yet.** Maps are tested with Vodka 0.8.1, and since 0.10.1 they also come on Vodka-RDNA, but we tried that on an NVIDIA card only. With another Vodka the mod checks every step first, and maps may stay off. Do you have an AMD card? Tell us how it goes on [Discord](https://discord.gg/za4wBtXfQS).
- **Maps use an early, temporary collision system, and it is buggy.** Collision is what makes floors and walls solid. You may find holes, unseen walls and doorways you can't get through, and things or cars can sink into the ground or fall through it. A better one is planned. Stuck? Press **V** to fly, or use **Leave Map**.
- **Some tools, the Physics Weapon and the Gravity Weapon may not work right on maps yet.** They may not pick things up, or say that something belongs to the world. They work normally in the game's own city.
- **Some menu pictures may be missing or not load**, most likely those of props from your other games. You then see a simple symbol instead. The prop itself still works.
- Props from your other games: after about 1,100 of their pictures, new ones show only a name until you start the game again.
- Windows on maps look empty and lamps have no visible beams yet.
- The map's own people stand there and turn to you, but they don't walk or talk yet, and you walk through them. Story scenes don't play, like a game's intro: you may still hear their sounds. TV screens on maps stay blank.
- Some maps can't be loaded yet.
- Rain can fall through roofs on maps.

The whole list: [KNOWN-ISSUES.md](KNOWN-ISSUES.md).

## Early Access Alpha

This is an early version, so things will break and change. Mark a bug in the game with the **Feedback** tab, then press **Report a bug** in the app. You see the whole
report before anything is posted, and nothing is sent by itself.

## 🔍 How do maps from other games work?

**Rykers Mod doesn't come with any maps, models or sounds from other games.** You need to own and install those games yourself. The mod reads your own copy, on your own PC, and nothing from it gets uploaded or shared.

It's a similar idea to RTX Remix: the map is drawn into the picture while you play. GTA's own files are never changed, and pressing **Remove** takes the mod out again.

## Licence

Free software, GPL-3.0-or-later. See [LICENSE](LICENSE). `addon/kit/` keeps its own MIT licences. Want to build it yourself? See
[BUILDING.md](docs/BUILDING.md).

Rykers Mod is a fan project. It isn't made by, supported by or connected to Rockstar Games, Take-Two Interactive, Valve or anyone else whose games it works with.
AI tools were used to help make it.
