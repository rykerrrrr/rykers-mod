# Known issues (Early Access Alpha 0.10.0)

This is the first public version, so things will break and change. If you find something that isn't here, please open an issue on the GitHub page.

## The app doesn't find Kerosene
- **The app says ViceHook and Kerosene are missing, but you installed them?** Close the game. In the download, open the folder **If the app does not work** and drag your **vodka.exe** onto **1 INSTALL Rykers Mod**. With a newer Americas Launcher, vodka.exe is in `%LOCALAPPDATA%\vodka` (paste that into Explorer's address bar). Then press Play in your launcher. The app may still say they're missing. You can ignore that.

## Only one game version
- Rykers Mod runs on GTA VI build 1.0.2.1. We tested it with Vodka 0.8.1. On another build it switches itself off and says why.
- With a much newer Vodka sandbox may refuse to start. That is the safe failure: your saves are untouched.
- An update of Vodka can empty or move the mods folder. If the mod is gone after an update, open the app and press Fix.
- A newer Kerosene may change its lists of people, vehicles and weapons, which the spawn menu reads.
- We test on NVIDIA. AMD support in Vodka is still experimental, and we haven't tested the mod on AMD.

## The online guard
- The mod checks at every start that the game is cut off from the internet, and stays off if it can't tell.
- If the mod switches itself off while you play, things you spawned stay until you close the game. Your saves are safe.

## Maps from your other games
- Maps use an early, temporary collision system, and it is buggy. Collision is what makes floors and walls solid. You may find holes, unseen walls and doorways you can't get through, and things or cars can sink into the ground or fall through it. A better one is planned. Stuck? Press V to fly, or use Leave Map.
- Some tools, the Physics Weapon and the Gravity Weapon may not work right on maps yet. They may not pick things up, or say that something belongs to the world. They work normally in the game's own city.
- You need the game itself. Without it the tab Maps says what to install.
- Maps need DLSS, FSR or XeSS on in the game's graphics settings.
- Maps need the normal Vodka 0.8.1. They don't work on Vodka-RDNA (AMD) or newer Vodka versions yet, and pressing Fix can't change that. After an update of Vodka they can be gone until there is a new Rykers Mod. The rest of the mod may still work.
- "Maps can't be shown right now": if you have Vodka 0.8.1, open the Rykers Mod app and press Fix.
- Most maps take about 1 to 3 minutes to make the first time, longer on slower PCs, and 0.2 to 1 GB. It stops when your disk would go under 10 GB free, and the Maps tab says so.
- Games marked "early" are less tested. Some maps can't be made; the tab says which one failed.
- Endless-world maps from addons have no floor: press V to fly there.
- The map's own people are new. They stand or sit, and turn to you when you come near. They don't walk or talk yet, you walk through them, and soldiers hold no weapons. Some only come when you get further into the map, and creatures are left out. Trouble? Go to the map and turn off "Map's Own People" in the tab Maps.
- After a crash on a map its people can stay away for a few starts. That is on purpose: the mod tries without them first.
- Story scenes and camera screens of the other game don't work on its maps.
- Rain can fall through roofs.
- The first map after you start the game can take up to 45 seconds to appear.
- Glass in windows looks empty, and lamps have no visible beams.

## The spawn menu
- It needs a keyboard and mouse. A controller can't open it yet.
- French keyboard: put your walking keys on Z Q S D in Vodka (F10). Then the menu is on A and taking back on W.
- Some menu pictures may be missing or not load in this first version, most likely those of props from your other games. You then see a simple symbol instead. The prop itself still works.
- Menu pictures can run out: after you've scrolled past about 3,000 of them, new ones show a symbol until you restart the game. Fixed in the next update.
- When the game's limit of script cars is reached (about 100), the menu says "the game refused".
- TVs and radios: if the game closes the first time you try one, start it again. That way of playing it is then left alone.
- Many of the tools were tested outside the game more than in it. Tell us which ones misbehave.
- A wheel can bump into the thing it is put on.
- The camera follows your size when you make yourself bigger or smaller. If the view does something odd then, press R with the Resize tool: normal size again.

## Installing
- Don't start anything inside the zip. Right-click the zip, Extract All, open the new folder and double-click **START HERE - Install Rykers Mod** there.
- Install stops if Kerosene or ViceHook isn't in your mods folder. It says which one is missing.
- After Play nothing may show for a minute or longer, or only black. Don't close anything: the game is loading. The app says for how long.
- Windows may show a warning, because the files aren't signed with a paid certificate. READ ME FIRST says what to press.

## Not in this version
- Playing together with friends: coming soon. The tab Friends is grey and can't be opened yet.
- Effects for the picture: coming soon. The tab Effects is grey too.
- Addons with scripts: the first version loads spawn lists only.
