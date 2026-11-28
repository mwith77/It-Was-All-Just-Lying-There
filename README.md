# It Was All Just Lying There

Formerly Inventory and Pickups Modifier.

Changes what the player picks up in The Last of Us Part I and The Last of Us
Part II, how much of each kind of thing they may carry, and how many shots each
firearm holds before a reload. It multiplies the pickups of the crafting
materials, the kinds of ammunition, the items, and the parts and supplements,
sets a carry limit for each, and sets each firearm's capacity. A change to the
settings during play reaches the pickups already standing in the level and the
limits on what the player already holds, with no reload.

Each type is divided into up to ten ranges by how much a pickup holds, and each
range has its own multiplier, so a small pickup and a large one can be
multiplied differently. Randomise Pickup Sizes gives each pickup a random
amount between the game's own and its multiplied amount, and presets set many
settings at once. In Part II the settings follow the side played, Ellie's or
Abby's, and No Return has a set of its own.

Every default leaves the game as it is: every multiplier and Randomise Pickup
Sizes off, Number of Ranges Off, every carry limit at the game's own, every
Global Carry Limit off and Change Weapon Capacities off.

Version 1.1.0, for The Last of Us Part I 1.1.5.0 (`tlou-i.exe`) and The Last
of Us Part II 1.6.10721.105 (`tlou-ii.exe`), both from Steam, with the version
numbers each game's Options menu shows. One DLL serves both games, each with
its own default settings and its own pages.

It loads through
[Endure and Survive: Universal Mod Loader](https://github.com/mwith77/Endure-and-Survive)
(called TLOU Plugin Loader up to version 1.1.0), version 2.0.0 or later, and
does nothing without it. Its settings pages are drawn by
[Mod Menu Framework](https://github.com/mwith77/Mod-Menu-Framework), version
1.3.0 or later; without the framework the mod works as its settings file sets
it, and the file is edited directly.

The release ZIPs, one for each game, are on this repository's Releases page and
on Nexus Mods:
[The Last of Us Part I](https://www.nexusmods.com/thelastofuspart1/mods/228),
[The Last of Us Part II](https://www.nexusmods.com/thelastofuspart2/mods/975).
The loader is on Nexus Mods for
[The Last of Us Part I](https://www.nexusmods.com/thelastofuspart1/mods/226)
and [The Last of Us Part II](https://www.nexusmods.com/thelastofuspart2/mods/868),
and the framework for
[The Last of Us Part I](https://www.nexusmods.com/thelastofuspart1/mods/227)
and [The Last of Us Part II](https://www.nexusmods.com/thelastofuspart2/mods/869).

## What changed in 1.1.0

Since 1.0.1, which was for The Last of Us Part I only:

- The Last of Us Part II as well as Part I, with one DLL for both. In Part II:
  the settings of Ellie's side and of Abby's side; settings of their own for
  Abby's double barrel shotgun shells and revolver ammo in the Santa Barbara
  chapter; and a set of No Return's own, with a currency multiplier and the
  Run Bonus Parts, Trading Post and Starting Kit multipliers.
- Randomise Pickup Sizes, a switch for each type. With it on, each pickup the
  level places holds the same amount throughout one playthrough.
- Presets on each type's multipliers and on its CARRY CAPACITY page.
- Change Weapon Capacities, on each AMMO CARRY CAPACITY page.
- In Part II, a bonus to the carry limit of each item a craft-more upgrade
  raises, and the craft-more upgrades' descriptions show the carry limits set.
- A crafting material pickup the mod made larger that holds more than one
  whole item shows its amount on its prompt (1.25, 1.5, 1.75, 2 and so on),
  and its ring shows the quarters beyond the whole items. The game's pickup
  notice writes these amounts the same way (1.5 where it wrote 1.50).
- Multipliers run from 0.1 to 100 (they ran from 1 to 10). Below 1 a pickup
  holds less, never less than one item or one quarter. A multiplied amount
  stops at 32767, the most the game's count holds. Carry limits reach 9999
  (crafting materials 2499).
- Every default leaves the game as it is. 1.0.1's defaults multiplied
  crafting materials, ammo, parts, supplements, health kits, nail bombs, smoke
  bombs and shivs, and raised most carry limits.
- The page opens as an overlay. Each type's page opens with its CARRY CAPACITY
  and MULTIPLIER RANGES pages, then its multipliers; 1.0.1's separate
  MULTIPLIER RANGES and CARRY LIMITS pages, beside the four types, are gone.
- The default settings are built into the DLL, so the release carries no ini.
- Inventory and Pickups Modifier is renamed It Was All Just Lying There:
  `it_was_all_just_lying_there.dll`, `.ini` and `.log` in
  `Mods\It Was All Just Lying There`, and the page IT WAS ALL JUST LYING THERE
  (was INVENTORY AND PICKUPS). The settings file's sections and settings have
  new names, for example `[carryLimits]` and `limitAmmo9mm` where 1.0.1 had
  `[carry limits]` and `limit-ammo-9mm`.
- The log is one file, newest line first, at most 1 MB, with no `Logs` or
  `Archive` folder.
- Fixed: a change to the settings during play set every standing pickup
  again, so a pickup standing empty was given one item (a quarter, for a
  crafting material) and one the game had raised was put back down; a change
  now changes only the standing pickups whose amount it changes. A pickup set
  up at the same moment as another, on another of the game's loading threads,
  could miss every later change to the settings. The pickup the game shows in
  the player's hand while a pickup is taken was multiplied a second time. In
  Part I, a carry limit still at the game's number is now left to the game's
  data, so carry limits another mod sets stand.
- The build script is `build_lying.bat` (was
  `build_inventory_and_pickups_modifier.bat`).

## Files

| File | Contents |
| --- | --- |
| `it_was_all_just_lying_there.cpp` | The mod: the multipliers, ranges and randomised sizes of the pickups, the carry limits and weapon capacities, the amounts on the crafting pickups' prompts, the playthrough records, and Part II's sides and No Return. |
| `it_was_all_just_lying_there.rc` | The version resource, and, built into the DLL, each game's `it_was_all_just_lying_there.ini` as its default settings and each game's `pickup_ingredient.json`. |
| `tlou_plugin_sdk.h` | The loader header the mod includes (Endure and Survive 2.0.0's). |
| `build_lying.bat` | Builds the DLL. |
| `LICENSE` | The MIT License. |
| `The Last of Us - Part 1\Mods\It Was All Just Lying There\`, `The Last of Us - Part 2\Mods\It Was All Just Lying There\` | Each game's `it_was_all_just_lying_there.ini`, the settings with their defaults, and `pickup_ingredient.json`, the crafting material pickup prompt with room for its amount, which the mod gives the game when the game reads its own crafting pickup prompt. |
| `The Last of Us - Part 1\Mods\Mod Menu Framework\Mod Menus\` | Part I's page, `it_was_all_just_lying_there.menupage`. |
| `The Last of Us - Part 2\Mods\Mod Menu Framework\Mod Menus\` | Part II's page, `it_was_all_just_lying_there.menupage`, and the pages of its tabs: `it_was_all_just_lying_there_ellie.menupage`, `it_was_all_just_lying_there_abby.menupage` and `it_was_all_just_lying_there_no_return.menupage`. |

The folders `The Last of Us - Part 1` and `The Last of Us - Part 2` are laid
out as their files go into each game's folder.

## Building

From the x64 Native Tools Command Prompt for Visual Studio, which provides
`cl` and `rc`, run `build_lying.bat` in this folder. It builds
`it_was_all_just_lying_there.dll` and its map,
`it_was_all_just_lying_there.map`.

## Installing

Laid out as it goes into each game's folder, under a folder of its own in
`Mods`:

    Mods\It Was All Just Lying There\
        it_was_all_just_lying_there.dll
    Mods\Mod Menu Framework\Mod Menus\
        it_was_all_just_lying_there.menupage
        it_was_all_just_lying_there_ellie.menupage       (Part II only)
        it_was_all_just_lying_there_abby.menupage        (Part II only)
        it_was_all_just_lying_there_no_return.menupage   (Part II only)

Each game's release ZIP holds these files under `Mods`, and is extracted into
that game's folder, the one holding `tlou-i.exe` or `tlou-ii.exe`; the DLL is
the same in both. It needs Endure and Survive: Universal Mod Loader 2.0.0 or
later in the same game, which loads it, and Mod Menu Framework 1.3.0 or later
for its pages.

The ZIPs carry no ini. At its first start the mod writes
`it_was_all_just_lying_there.ini` beside its DLL, with that game's defaults,
where it is missing or empty, and adds any setting it lacks, keeping every
value already set, so updating never resets it.

Updating from Inventory and Pickups Modifier 1.0.1, which was for Part I only:

1. Update the loader to Endure and Survive: Universal Mod Loader 2.0.0 and the
   framework to Mod Menu Framework 1.3.0, as their READMEs say.
2. Extract the 1.1.0 ZIP for Part I into the game's folder. The old mod stays
   in `Mods\Inventory and Pickups Modifier` until that folder is deleted.
3. While `it_was_all_just_lying_there.dll` is in `Mods`, the loader does not
   load `inventory_and_pickups_modifier.dll`, and its log names it as one that
   can be removed. It also moves the old page,
   `inventory_and_pickups_modifier.menupage`, out of
   `Mods\Mod Menu Framework\Mod Menus` into
   `Mods\Inventory and Pickups Modifier`, which can then be deleted.

Uninstalling is deleting `Mods\It Was All Just Lying There` and the mod's
pages, `it_was_all_just_lying_there*.menupage` in
`Mods\Mod Menu Framework\Mod Menus`. No file of the game's own is changed.
Without the mod, pickups, carry limits and weapon capacities are the game's
own again. The playthrough records, `dataIdentifiers.ini` in the save folders,
stay where they are; the game does not read them.

## Settings

Each game's page, IT WAS ALL JUST LYING THERE, opens as an overlay and lists
the four types: CRAFTING MATERIALS, AMMO, ITEMS, and PARTS AND SUPPLEMENTS. A
type's page begins with two pages of its own, CARRY CAPACITY and MULTIPLIER
RANGES, and then lists the type's multipliers. The settings are kept in
`it_was_all_just_lying_there.ini`, and a change, from the pages or in the file,
takes effect during play.

The entries of each type:

| Type | The Last of Us Part I | The Last of Us Part II |
| --- | --- | --- |
| CRAFTING MATERIALS | Rag, binding, blade, alcohol, explosive, sugar. | Alcohol, binding, blade, canister, explosive, rag. |
| AMMO | 9mm pistol ammo, pump shotgun shells, hunting rifle ammo, revolver ammo, arrows, flamethrower fuel, assault rifle ammo, Shorty shells, El Diablo ammo. | ELLIE: semi-auto pistol ammo, revolver ammo, bolt-action rifle ammo, pump shotgun shells, arrows, explosive arrows, silenced submachine gun ammo. ABBY: military pistol ammo, hunting pistol ammo, semi-auto rifle ammo, double barrel shotgun shells, incendiary shells, crossbow bolts, flamethrower fuel, and for Santa Barbara double barrel shotgun shells and revolver ammo. NO RETURN: the ammo of both sides and Joel's revolver ammo. |
| ITEMS | Health kit, molotov, nail bomb, smoke bomb, shiv. | ELLIE: health kit, molotov, stun/smoke bomb, trap mine. ABBY: health kit, pipe bomb, shiv. NO RETURN: all six. |
| PARTS AND SUPPLEMENTS | Parts, supplements. | Parts, supplements; in NO RETURN also currency. |

### Multipliers

A type's own page:

| Setting | Default | What it does |
| --- | --- | --- |
| Presets | Default | Sets Randomise Pickup Sizes, Enable Global Multiplier and the Global Multiplier of every range at once; a preset is shown only while every range holds the preset's value. Scarce: pickups are randomised to as little as 10% of the game's amount, never less than one item, round, pill or part, or a quarter of a crafting material. Balanced: pickups are randomised up to double the game's amount. Smuggler (in Part II Bloater, Wolf, Patrol or Eugene's Stash): pickups are randomised up to 5 times the game's amount. With Balanced and the third preset a pickup always holds at least the game's amount. |
| Randomise Pickup Sizes | OFF | Randomises the multiplied amount. A randomised pickup holds a random amount between the game's own amount and what its multiplier gives, most often about halfway, rounded to whole items (quarters for crafting materials) and never less than one item or one quarter. A multiplier of 1 leaves the pickup as the game placed it, and a pickup whose multiplier is off is not randomised. |
| Enable Global Multiplier | OFF | One multiplier for every entry of the type. While it is OFF, each entry's own multiplier applies. |
| Global Multiplier Range | the first range | Shown while the type has more than one range: chooses which range the Global Multiplier row sets. |
| Global Multiplier | 1.0 | 0.1 to 100: what every pickup of the type holding an amount in the chosen range is multiplied by. The result is rounded to the nearest quarter for crafting materials, and to the nearest whole number otherwise. |
| Enable (entry) Multiplier | OFF | Multiplies what the entry's pickups hold. OFF leaves them as the game placed them. |
| (entry) Multiplier Range, (entry) Multiplier | the first range, 1.0 | As Global Multiplier Range and Global Multiplier, for the entry alone. |

An entry's rows can be changed only while Enable Global Multiplier is OFF, its
Multiplier Range and Multiplier only while its own Enable row is ON too, and
the Global rows only while Enable Global Multiplier is ON.

With Randomise Pickup Sizes on, each pickup the level places holds the same
amount every time the game sets it up in one playthrough, loads and checkpoint
restarts included. New Game, New Game Plus and Chapter Select begin a new
playthrough with new amounts, and in Part II so does an encounter started from
Encounters on the main menu, and each Next, Replay or Restart Encounter in it.
Pickups the game makes during play, such as enemies' drops, still vary. The
playthrough is recorded in `dataIdentifiers.ini` in each save's folder, a plain
text file the game does not read; a save made before 1.1.0 is given a
playthrough worked out from its playing time.

### MULTIPLIER RANGES

| Setting | Default | What it does |
| --- | --- | --- |
| Number of Ranges | Off | Off, or 2 to 10: how many ranges the type's pickups are divided into by the amount they hold, each range with its own multiplier. Off uses one multiplier for every amount. |
| Range 1 Size to Range 9 Size | 0.25, 0.5, 0.75 and so on for crafting materials; 1, 2, 3 and so on otherwise | Shown for each range but the last in use: the largest amount the range covers, up to 100 (ammo 500, parts and supplements 2500). A range covers every amount above the range before it up to its size, and the last range in use covers every amount above the range before it. Each row's description names the amounts its range covers. |

### CARRY CAPACITY

| Setting | Default | What it does |
| --- | --- | --- |
| Presets | Default | Sets the type's carry limits at once, and on the AMMO page the weapon capacities too. Light Traveller: 1 of each crafting material or item, 3 extra rounds for each weapon, up to 100 parts or supplements. Balanced: crafting material and item carry limits doubled; an extra clip for every weapon, and larger weapon capacities. Smuggler (in Part II Apostate, Payback or FOB): up to 40 of any crafting material, up to 400 rounds for every weapon with the weapon capacities at their maximum, up to 100 of any item. The parts and supplements presets are Light Traveller, Grounded (up to 300 parts and 200 supplements) and, in Part I, Unlimited (no limit). |
| Enable Global Carry Limit | OFF | One carry limit for every entry of the type. While it is OFF, each entry's own limit applies. In Part II it is the limit whatever upgrades are owned. |
| Global Carry Limit | 3; ammo 100; parts and supplements 9999 | The limit for each entry of the type. |
| (entry) | the game's own | How many of the entry the player may hold: 1 to 2499 whole crafting materials, 1 to 9999 of ammo or an item, 99 to 9999 parts or supplements. For parts and supplements, 9999 is the game's way of saying there is no limit. |
| Change Weapon Capacities | OFF | On the AMMO page: sets each firearm's capacity, the shots it holds before a reload, and what each level of its capacity upgrade adds. OFF, the game's own capacities apply. Bows are not included, and enemies' and allies' weapons keep the game's own capacities. |
| (weapon) Magazine, Cylinder, Capacity or Fuel Tank | the game's own | 1 to 9999: what the weapon holds without a capacity upgrade. |
| (weapon) Upgrade Capacity | the game's own | 0 to 20: what each level of the weapon's capacity upgrade adds. |
| (item) Upgrade Bonus | the game's own | Part II: how many more of the item the player may hold once its craft-more upgrade is owned, 0 to 50 (No Return's health kits 0 to 100). |
| Craft More (ammo) Upgrade Capacity | the game's own | Part II: how many more of the ammo the player may hold once its craft-more upgrade is owned, 0 to 200. |

An entry's carry limit and bonus can be changed only while Enable Global Carry
Limit is OFF, the Global Carry Limit only while it is ON, and the capacities
only while Change Weapon Capacities is ON. In Part II, with a craft-more
upgrade owned, the item's limit is its carry limit plus its bonus. The
upgrades' descriptions show the limits set: their Inventory Capacity line
gives the item's limit and its limit with the upgrade, Craft More Arrows and
Craft More Hunting Pistol Ammo get such a line, and the line is left out while
the item's type has its Global Carry Limit on.

### The Last of Us Part II: Ellie, Abby and No Return

Part II keeps three sets of these settings: Ellie's side, Abby's side and No
Return. Each type's page, and its CARRY CAPACITY and MULTIPLIER RANGES pages,
have three tabs, ELLIE, ABBY and NO RETURN, one for each set. The pages open
on the tab of the side played, or on NO RETURN during a No Return run.

- The settings follow the character played: Ellie, Dina, Lev, Yara, Mel and
  Marlene are played on Ellie's side; Abby, Jesse, Tommy, Manny, Bill and Joel
  on Abby's. Crafting materials, the pistol ammo both sides use, health kits,
  parts and supplements, and every setting for a whole type, are taken from
  the side played. Each side's own ammo, weapons and items keep their owner's
  settings, whoever picks them up or uses them.
- While Abby is played in the Santa Barbara chapter, her double barrel shotgun
  shells and revolver ammo use the settings under the Santa Barbara heading of
  the ABBY tab's AMMO pages, with the capacities of the two weapons she uses
  there.
- No Return has one set for every character, and the Ellie and Abby sets apply
  to the story. It holds every crafting material, the ammo of both sides and
  Joel's revolver ammo, every item, parts, supplements and currency, and the
  capacities of every gun a No Return character uses, Joel's Revolver, Tommy's
  Rifle, the Firefly Assault Rifle and Bill's Custom Shotgun among them.
- In No Return the currency a run awards, and the parts and supplements its
  encounters award, are multiplied as pickups are. The NO RETURN tab's PARTS
  AND SUPPLEMENTS page also has Enable Currency Multiplier and Currency
  Multiplier (currency pickups, and the currency of Gambits, encounter rewards
  and safes; currency has no carry limit), and three multipliers from 0.1 to
  100, each 1.0 by default: Run Bonus Parts Multiplier (the parts a run
  modifier gives for each item crafted), Trading Post Multiplier (the parts
  and supplements bought at the trading post, at the same price) and Starting
  Kit Multiplier (the crafting materials, items and ammo a run starts with;
  carry limits still apply).
- A No Return daily run is never given more than the game's own. A multiplier
  above 1 acts as 1, and a carry limit, upgrade bonus or weapon capacity above
  the game's own acts as the game's own; settings that give less, and
  Randomise Pickup Sizes, apply as set. Standard and custom runs and the story
  are not affected.
- Stun bombs and smoke bombs share one set of settings, Stun/Smoke Bomb.
  Silencers are left as the game has them.

## Logs

The mod keeps one log,
`Mods\It Was All Just Lying There\it_was_all_just_lying_there.log`, newest line
first, at most 1 MB (when it is full, the oldest lines are dropped), each line
with the date and time, and writes only failures and errors.
