# Procedural Armor Destruction, VR edition 0.3.1: first trial

**Nobody has seen this version in VR yet.** It was only built and tested outside the game. It may crash or do nothing. Use a separate profile and a save you can lose, and do not keep playing on that save.

## What you need
- Skyrim VR 1.4.15 with SKSEVR
- VR Address Library for SKSEVR, latest version (without it the game stops at the start)
- Core Impact Framework: recommended, but do test 10 without it
- A crash logger that supports VR: strongly advised
- Not needed: Community Shaders, SKSE Menu Framework, VRIK, HIGGS, PLANCK. If you use them, tell us.

Install the zip with your mod manager and enable `ProceduralArmorDestruction.esp`. Do not install the SE/AE version of the mod with it. All settings are in `Data\SKSE\Plugins\ProceduralArmorDestruction.ini`.

## What this version does
Enemies' and followers' armour wears down, gets holes, loses pieces and shows the body underneath. **Your own armour wears down and can be repaired, but holes are not drawn on it** (`[VR] bPlayerMesh=0`). **New in 0.3: the repair kit mends the piece you choose** (see below). Fine shader marks, helmet hair, weapon wear, spoken lines and prices by wear are off.

## The repair kit in VR
1. Get one: make a "Field Repair Kit" at a forge (3 iron ingots, 1 leather, 2 leather strips, 1 firewood), or in the console: `help "field repair kit" 4`, then `player.additem <number> 1`. Take the one listed as MISC, not the "(old)" one.
2. Lay it down: click it in the inventory (Misc), or drop it. It unrolls on the ground before you.
3. Activate it as you would a chest. It asks: mend a piece, take back, leave.
4. "Mend a piece": choose Armour or Clothes, then the number of the piece in the list, then "Mend it". It is mended **at once**, for its own material, as at an armour workbench (iron ingot for iron, leather strips for leather...); nothing if it is only a little worn. No kneeling, no camera change, nothing is taken out of your hands. Weapons are not in the list: weapon wear is off in this version.
5. To move it: take it back, lay it down elsewhere.

**Trial, off by default:** with `[VR] bKitHands=1`, you mend it yourself: choose a piece and "Mend it", then strike the small anvil with your hand, a hammer or any weapon. Each blow rings and throws sparks; the 6th mends (`iKitBlows`).

## Tests (about 30 minutes; stop when you like)
Write for each: OK, wrong or crash.
1. The game reaches the main menu, and your save loads. If the mod then does nothing at all, look in its log for "does NOT load": your VR Address Library is too old. Send us that log.
2. Stand close to someone in armour, look at them and press **F8** on the keyboard (game window active) several times. Do holes appear, then does a piece fall?
3. **Close one eye, then the other.** Are the hole and the body underneath in the same place in both eyes? Any flicker?
4. Is the body under the hole right (skin colour, position, nothing invisible)?
5. Hit a bandit in armour with a weapon, about ten times on one shoulder. Is the damage where you hit?
6. Same with a bow, then with a spell. If someone wears an outfit in several pieces (separate skirt, stockings, sleeves), hit one of those pieces too: does it open on the skin, with nothing empty behind it?
7. Pick up a fallen piece. Does it lie on the ground normally?
8. Let an enemy hit you, then use an armour workbench or a forge. Is your armour repaired, and the material paid? **Shift + F8** repairs everything you wear for free.
9. Repair kit, with your armour damaged:
   - a. Click it in the inventory. Does it lie flat on the ground, **in front of you**, visible in both eyes?
   - b. Take it back, then drop it instead. Same result?
   - c. Activate it. Does the question show, and can you answer with your controllers? If it crashes or cannot be answered, set `[VR] bKitMenu=0` and try again.
   - d. With two or more damaged pieces, choose one. **Can you read the whole list in the headset, and reach every number and "Back"?** Is only that piece mended, and its material paid? Does the list come back? Then take the kit back.
   - e. Set `[VR] bKitHands=1`, restart, damage your armour, mend. Strike the anvil slowly, then briskly; bare hand, then with a weapon. Does each blow count once? Too hard, too easy? Is the anvil too low?
10. Disable Core Impact Framework and do test 5 again.
11. Save, quit, reload: is the kit still where you laid it, and is a follower's damaged armour still damaged?
12. Fight five or more people: does the frame rate drop?
13. Last, only if all went well: set `[VR] bPlayerMesh=1`, restart, look at your arms and body while you get hit. Say if you use VRIK.
14. If you have RaceMenu or OBody: change the body of a **follower** whose armour is damaged. Any crash? If the log says "the shape RaceMenu keeps is too short", set `[VR] bFitKeptShape=1` and try again.
15. Only with test 13 on, and if you have RaceMenu: with damaged armour on, open RaceMenu (`showracemenu` in the console), change race or body, then close it. It should no longer crash here; nobody has checked it in a game yet.

## What to send back
From `Documents\My Games\Skyrim VR\SKSE\`:
- `ProceduralArmorDestruction.log`, and `ProceduralArmorDestruction.1.log` to `.4.log` if they exist
- `ProceduralArmorDestruction_diagnostic.txt` if it exists
- `sksevr.log`
- the crash logger's file if the game crashed

Add your answers, your headset, your list of mods, and a picture through each eye if something looks wrong. Logs can contain your Windows user name in folder paths: remove it before posting them in public.
