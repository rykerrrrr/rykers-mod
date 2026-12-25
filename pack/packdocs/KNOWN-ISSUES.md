# Known issues (Early Access Alpha {VERSION})

This is an early version, so things will break and change. If you find something that isn't here, please open an issue on the GitHub page.

## Only one game version
- Rykers Mod runs on GTA VI build 1.0.2.1. We tested it with Vodka 0.8.1. On another build of the game it switches itself off and says why.
{OLDLOCK}
- Sandbox can't start yet if your saves aren't in Vodka's usual folder (`%LOCALAPPDATA%\larp\data`). That is usually so with Vodka's own launcher, and with a `data` folder beside `vodka.exe`. The mod says so, and your saves are untouched.
{/OLDLOCK}
- With a much newer Vodka sandbox may refuse to start. That is the safe failure: your saves are untouched.
- An update of Vodka can empty or move the mods folder. If the mod is gone after an update, open the app and press Fix.
- A newer Kerosene may change its lists of people, vehicles and weapons, which the spawn menu reads.
- We test on NVIDIA cards. AMD support in Vodka is still experimental, and we haven't tested the mod on an AMD card. Do you have one? Please tell us how it goes.

## The online guard
- The mod checks at every start that the game is cut off from the internet, and stays off if it can't tell.
- If the mod switches itself off while you play, things you spawned stay until you close the game. Your saves are safe.

## Maps from your other games
- Maps use an early, temporary collision system, and it is buggy. Collision is what makes floors and walls solid. You may find holes, unseen walls and doorways you can't get through, and things or cars can sink into the ground or fall through it. A better one is planned. Stuck? Press V to fly, or use Leave Map.
- Some tools, the Physics Weapon and the Gravity Weapon may not work right on maps yet. They may not pick things up, or say that something belongs to the world. They work normally in the game's own city.
- You need the game itself. Without it the tab Maps says what to install.
- Maps need DLSS, FSR or XeSS on in the game's graphics settings.
- Maps are tested with Vodka 0.8.1. Since 0.10.1 they also come on Vodka-RDNA: we tried its version 1.4.2, on an NVIDIA card only. Nobody has tried them on an AMD card yet, so please tell us how it goes there.
- With another Vodka the mod checks every step first, so the first map takes longer. If something doesn't fit, only the maps stay off, and the menu says why.
- "Maps can't be shown right now": open the Rykers Mod app and press Fix.
- Most maps take about 1 to 3 minutes to make the first time, longer on slower PCs, and 0.2 to 1 GB. It stops when your disk would go under 10 GB free, and the Maps tab says so.
- Games marked "early" are less tested. Some maps can't be made; the tab says which one failed.
- Endless-world maps from addons have no floor: press V to fly there.
- The map's own people are new. They stand or sit, and turn to you when you come near. They don't walk or talk yet, you walk through them, and soldiers hold no weapons. Some only come when you get further into the map, and creatures are left out. Trouble? Go to the map and turn off "Map's Own People" in the tab Maps.
- After a crash on a map its people can stay away for a few starts. That is on purpose: the mod tries without them first.
- Story scenes of the other game don't play on its maps, like its intro. You may still hear their sounds. TV and camera screens stay blank.
- Rain can fall through roofs.
- The first map after you start the game can take up to 45 seconds to appear.
- Glass in windows looks empty, and lamps have no visible beams.

## The spawn menu
- It needs a keyboard and mouse. A controller can't open it yet.
- French keyboard: put your walking keys on Z Q S D in Vodka (F10). Then the menu is on A and taking back on W.
- Some menu pictures may be missing or not load, most likely those of props from your other games. You then see a simple symbol instead. The prop itself still works.
- Props from your other games: after about 1,100 of their pictures, new ones show only a name until you start the game again.
- When the game's limit of script cars is reached (about 100), the menu says "the game refused".
- TVs and radios: if the game closes the first time you try one, start it again. That way of playing it is then left alone.
- Many of the tools were tested outside the game more than in it. Tell us which ones misbehave.
- A wheel can bump into the thing it is put on.
- The camera follows your size when you make yourself bigger or smaller. If the view does something odd then, press R with the Resize tool: normal size again.

{COOP}
## Playing together
- At most 4 players. Everybody needs the same Rykers Mod and the same game build.
- It works on your own network or through your own relay. There is no server of ours and no list of games.
- Traffic, people and cars can jump a little on a friend's screen, and a friend's clothes may come late.

{/COOP}
## Installing
- Don't start anything inside the zip. Right-click the zip, Extract All, open the new folder and double-click **START HERE - Install Rykers Mod** there.
- Once the mod is in, that file is called **Rykers Mod**: open it each time you want to play. Does it still say START HERE? It works just the same.
- Install stops if Kerosene or ViceHook isn't in your mods folder. It says which one is missing.
- After Play nothing may show for a minute or longer, or only black. Don't close anything: the game is loading. The app says for how long.
- Windows may show a warning, because the files aren't signed with a paid certificate. READ ME FIRST says what to press.

## Not in this version
{SOON}
- Playing together with friends: coming soon. The tab Friends is grey and can't be opened yet.
- Effects for the picture: coming soon. The tab Effects is grey too.
{/SOON}
- Addons with scripts: this version loads spawn lists only.
