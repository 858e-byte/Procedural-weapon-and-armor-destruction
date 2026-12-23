// Procedural Armor Destruction - settings (Data\SKSE\Plugins\ProceduralArmorDestruction.ini), also shown in the in-game
// menu (SKSE Menu Framework). One table describes every setting: the INI, the menu and saving use it.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace PAD
{
	enum PieceKind : int
	{
		kKindBody = 0,
		kKindHead,
		kKindHands,
		kKindFeet,
		kKindOther,
		kKindShield,
		kKindCount
	};

	struct Settings
	{
		// [General]
		int   testKey = 0x42;       // F8: a test blow on a shoulder of the player's body armour (0 = off)
		int   repairKey = 0;        // a key of its own for the free repair (0 = none: Shift + the test key does it)
		bool  debugLog = true;
		std::string language;          // 0.29.4: [General] sLanguage, the language of our texts; "" = the game's (not in Table: a word, not a number)
		// 0.32.0 (KSAB's sUnderBodyFemaleModel): [Break] sOwnBodyFemaleModel / sOwnBodyMaleModel, the body lent in third person (a path under
		// Data\meshes, the _1 model; its _0 twin beside it): for a game whose body is not the one its armours were made for (a 3BA body
		// built in BodySlide for 3BA outfits under GT Softbody...). "" = the skin's own body, as before. Not in the menu (a path)
		std::string ownBodyFemaleModel, ownBodyMaleModel;
		// 0.32.5: two choices instead of iOwnBodyWay (1 a copy where a part is gone, 2 an equipped body, removed: invisible
		// in the author's game, 3 the whole copy). An old iOwnBodyWay of 2 or 3 in the INI ticks bWholeBody when bWholeBody is not there yet
		// 0.32.7: 1 = where a part is gone (the whole body, the armour's own skin hidden, when it carries one), 2 = always the whole body
		int         bodyUnder = 1;         // [Break] iBodyUnder (Cut.cpp ShowBody)
		int         bodyBounce = 1;        // [Break] iBodyBounce: the lent body's own physics: 1 as the armour allows, 2 everywhere, 3 plate by plate (BounceCore.h)
		bool  shaderInject = true;
		bool  keepFollowers = true;      // co-save: the player's pieces always, followers' too if set
		bool  notifyFollowers = true;    // a message when a follower's piece breaks
		// [VR] 0.1.0 of the VR edition (Vr.h); read only when the game is Skyrim VR
		bool  vrPlayerMesh = false;      // the player's own armour is cut too (its body in VR is VRIK's: not seen yet); off: it wears down, unseen
		bool  vrKitMenu = true;          // the repair kit's question box (Kit.cpp Ask)
		bool  vrKitHands = false;        // ... mended by blows struck with one's own hands (HandCore.h); off: at once
		int   vrKitBlows = 6;            // ... how many
		bool  vrFitKept = false;         // PAD 0.36.4: the shape RaceMenu keeps made to fit ours (Cut.cpp GuardKept): what RaceMenu VR does with it was not read
		// [Break] pauldrons
		float zoneDamagePerHit = 25.0f;  // a part (pauldron, tasset...) breaks at 100
		bool  dropPiece = true;
		float pieceSeconds = 60.0f;      // the fallen plate stays this long
		float plateWeightShare = 0.35f;  // a separate piece is a pauldron plate if this share of its weight is on one shoulder's bones
		float plateOtherMax = 0.10f;     // and at most this share on the other shoulder's
		float plateBelowJoint = 10.0f;   // and its centre is no lower than this under the shoulder joint (rest pose, units)
		float plateMaxShare = 0.35f;     // never take more than this share of a mesh's triangles
		float minPartSize = 8.0f;        // a zone's parts dropped when smaller than this across (units)...
		float minPartShare = 0.15f;      // ...and than this share of their mesh's size (buckles, rings, studs)
		float cutDistance = 1800.0f;     // enemies farther than this are cut when they come closer (0 = always)
		int   maxCutActors = 8;          // at most this many enemies cut at once (player and followers always; 0 = no limit)
		float frameBudgetMs = 4.0f;      // cuts shown again each second: at most this much work, the rest waits a second
		bool  easeUnderLoad = true;      // 0.27.9: under 45 frames a second in a fight, less detail on the enemies (Watch::Strained)
		bool  excludeHairJewellery = true;  // hair, amulets, rings, circlets, ears never wear down or break
		bool  preloadWorn = true;           // the worn meshes of the player and followers are read in advance
		bool  firstPersonFollows = true;  // first person takes off only the zones that came off in third person
		bool  firstPersonWelded = true;   // 0.8.8: in first person, a plate gone in third person with no separate part there is cut welded
		bool  cutPhysicsParts = true;      // HDT-SMP / FSMP armours are cut and dented too (0 = wear and destruction only)
		bool  remorphKeepOriginal = true;  // a new partition from another mod (body morphs): keep our triangles, take its vertices
		float coverRadius = 6.0f;        // a part comes off only with something under it: within this distance (units)
		float coverMin = 0.5f;           // ... for this share of its vertices
		bool  weldedPlates = true;       // 0.9.2: a pauldron welded to the rest is cut out where skin is right under it
		bool  ownBodyMorphs = true;      // 0.16.3: RaceMenu / OBody may morph the lent body (off until 0.16.1's RaceMenu fix is seen in the game)
		bool  openOverWorn = true;       // 0.37.1: pieces worn apart from the body one (belt, skirt, stockings, sleeves...) open on what is drawn under them
		bool  ownBody = true;            // 0.9.4: where the armour has no skin, the actor's own body is shown in place of the part. 0.31.2: off by default; a hole opens and a part falls only where the armour has something under it.
		                                 // 0.32.1: on again (Cut.cpp MissingSoftBone)
		bool  underBody = true;          // 0.18.0 on (group 3: the author's gauntlets one side at a time): option: a one-layer gauntlet/boot side comes off and the actor's own hand/foot shows
		// [Pieces] the whole piece: damaged at 50, destroyed at 100
		bool  perCopy = true;            // 0.20.0: each copy of an item has its own wear
		bool  lootKeepsWear = true;      // 0.20.0: what is taken from the dead is as worn as it was on them
		bool  priceByWear = true;        // 0.20.0
		float priceLoss = 0.5f;          // share of its price a piece has lost just before it is destroyed
		float priceBroken = 0.8f;        // ... in ruins, destroyed or snapped
		bool  leaveToSimple = true;      // 0.20.0: with Simple Degradation on, the player's numbers are its own
		bool  destroyPieces = true;
		bool  weaponSpells = true;       // 0.21.0: a spell stopped with a weapon harms it
		bool  weaponLook = true;         // 0.26.0 (idea 24): the wear shows on the weapon: scuffs, a dull and flaking finish (Community Shaders)
		bool  weaponBlood = true;        // 0.26.0 (idea 25): blood stays on what struck flesh, until a grindstone or a forge cleans it
		float weaponSpellWear = 1.5f;
		float weaponBrittle = 2.5f;
		int   preWornChance = 0;         // 0.33.0: bandits and Forsworn met with armour already worn, in a hundred (0: none)
		float preWornStrength = 0.6f;    // ... and how much, at most
		float enemyMult = 2.5f;          // 0.18.0: pieces of enemies (not the player, not followers) suffer this much more: they fight for a few blows only
		bool  creatures = false;         // 0.18.0, trial: automatons and the undead whose armour is part of their skin are marked too
		bool  destroyBody = true;        // the cuirass too (else it stops at "damaged")
		bool  ruin = true;               // 0.17.0: at 100 the piece stays on, in ruins, instead of falling off
		bool  pairSides = true;          // 0.17.0: gauntlets and boots lose one side at a time
		int   who = 2;                   // 0.25.0: 0 the player only, 1 followers too, 2 everyone
		float helmetSplitAt = 97.0f;     // 0.24.0: ... from this wear; at 100 what is left of it falls
		bool  helmetSplit = true;        // 0.17.0: a helmet in ruins splits in two, the struck half falls
		bool  chestSplit = true;         // 0.28.2: a cuirass of plates in ruins splits down the front, the struck half of the breastplate falls
		bool  helmetHair = true;         // 0.17.6; 0.17.7 on: under a split helmet, the face and hair shown again (the game hid them)
		bool  hairFit = true;            // 0.22.0: the whole hair shows, tucked under what is left of the helmet
		bool  hairHold = true;           // ... and hair with physics follows the head where the metal covers it
		float hairMargin = 0.45f;        // ... this far under the metal
		bool  shieldSplit = true;        // 0.17.4: a rigid shield at 100 splits in two, both halves fall; it stays in the bag, unusable
		float pairSideLeft = 60.0f;      // the pair's wear once one side is gone
		int   ruinSites = 20;            // places where the ruin opens holes (pictures RUINE_*.png, 11/12: 12 places at 6 left a third
		float ruinEnergy = 9.0f;         // of the surface open; more places open more than stronger blows) - each blow's strength
		float ruinRatingLoss = 0.95f;    // what a piece in ruins no longer gives to the armour rating
		float perHit[kKindCount]{ 4.0f, 10.0f, 7.0f, 7.0f, 6.0f, 6.0f };  // shield: per blow blocked
		float metalMult = 1.0f;
		float leatherMult = 1.2f;
		float clothMult = 1.6f;
		float skillReduction = 0.5f;     // armour skill 100 = this much less damage to the piece
		float ratingReduction = 0.3f;    // a piece's own armour rating (60 and more) = this much less
		float levelReduction = 0.2f;     // the wearer's level (80 and more) = this much less
		bool  breakSound = true;         // the piece's own put-down sound when a part breaks off or the piece is destroyed
		bool  enemyLosesPiece = true;    // an enemy's destroyed piece is gone (nothing to loot)
		bool  dropRealItem = true;       // the player's / a follower's destroyed piece falls to the ground as the item itself
		// [Protection]
		float bareDamageMult = 1.25f;    // blows on a shoulder whose pauldron broke off
		float wornProtectionLoss = 0.2f; // a worn-down piece: blows there do up to this much more (at 100)
		float ratingLoss = 0.5f;         // 0.15.0: share of its armour rating a piece has lost just before it is destroyed
		// [Magic] 0.15.0
		bool  spells = true;
		float elementWear = 2.2f;        // x the wear spells do to pieces (1.0 up to the 0.18.1, 1.6 up to the 0.20.0)
		float elementMarks = 3.0f;       // 0.20.1: x what a spell does to the look of a piece (melting, burns, cracks, holes)
		bool  elementByMaterial = true;  // 0.19.0: steel carries lightning, glass cracks in the cold, Daedric metal hardly minds fire...
		bool  spellsDestroy = true;      // 0.19.0: a spell may be what finishes a piece (before: never past 99)
		float fireForce = 1.0f, frostForce = 1.0f, shockForce = 1.0f, corrosionForce = 1.0f, otherForce = 1.0f;
		float hotColdMult = 1.35f;       // x the force of blows on metal heated, or metal and leather frozen, in the last 8 s
		bool  scorchMarks = true;        // darkened marks: vertex colours are added to most models (seen in the author's game, 11/12: on since the 0.18.0)
		bool  blowGrime = true;          // 0.17.2: blows darken where they fell (the same vertex colours; on since the 0.18.0)
		bool  localFlaps = true;         // 0.17.4: on cloth, leather and fur a big hole keeps one or two still flaps; 0.18.0: held by its lower edge, the hole stays open
		// [Enchanted] 0.15.2
		bool  enchantFades = false;      // 0.18.0, trial: what a worn piece's enchantment gives goes down with its wear
		float enchantFade = 0.5f;        // ... by this share of it just before it is destroyed
		bool  enchantWard = true;        // a piece's resistances protect the piece itself from spells
		float enchantFloor = 0.5f;       // share of them it keeps for itself just before it is destroyed
		float enchantCap = 0.85f;        // never more than this is stopped
		float enchantPersonal = 0.25f;   // share of the wearer's other resistances that counts for the piece
		float enchantSturdier = 0.2f;    // any enchanted piece suffers this much less
		float withLocationalDamage = 1.0f;  // with Locational Damage AE loaded: our extra damage is scaled by this (stacking)
		bool  withTrueArmor = true;      // 0.30.1: with TrueArmor, the loss of a worn piece is counted on the blow
		bool  withArmourZones = true;    // 0.30.6: Zones.h
		bool  armourZonesFound = false;  // set at start-up, not in the INI
		bool  trueArmorFound = false;    // set at start-up, not in the INI
		bool  locationalDamageFound = false;  // set at start-up, not in the INI
		bool  archeryDamageFound = false;     // 0.30.1: Archery Locational Damage: the same, for arrows and bolts only. Not in the INI
		// [Repair]
		bool  repairAtArmorTable = true;
		int   benchScars = 3;             // 0.32.0 (idea 6): blows a metal or leather piece mended at the armour table or grindstone keeps, faint (0: as new)
		bool  repairAtForge = true;
		bool  repairByImprove = true;  // 0.27.0: Improve on a worn-down piece mends it first; nothing is mended just by sitting at a bench
		int   materialPerBroken = 2;     // a broken-off pauldron
		int   materialPerDamaged = 1;    // a damaged pauldron (50 and more)
		int   materialPerDestroyed = 3;  // a destroyed piece
		int   materialPerDamagedPiece = 1;  // a damaged piece (50 and more)
		bool  repairFollowers = true;    // followers near the bench too (the player pays)
		float repairFollowerRange = 1500.0f;
		bool  salvage = true;           // 0.18.0: pieces lying on the ground can be picked up; enough of them give a unit of the material
		int   salvagePieces = 3;
		bool  restMend = true;          // 0.17.2: followers nearby patch up their pieces when the player wakes up
		float restMendAmount = 25.0f;   // ... this much wear off, for one unit of the piece's material from their own pack
		// [Wear] / [Marks]: the fine marks, Community Shaders only
		float powerMult = 1.8f;
		float blockedMult = 0.3f;
		float wearPerHit = 0.06f;
		bool  rust = true;            // 0.18.0: worn iron and steel rust in the rain and in water
		float rustRate = 1.0f;
		float hitRadius = 7.0f;    // 5.5 up to the 0.23.0
		float dentDepth = 1.1f;    // 0.6
		float scratch = 2.4f;      // 1.7
		float grime = 0.6f;
		float noiseScale = 0.35f;
		// [Dents]: dents pressed into the mesh where blows land (no Community Shaders needed)
		bool  dents = true;
		float meshDentDepth = 1.0f;   // units, a full-strength dent on metal (leather: half; cloth: none)
		float meshDentRadius = 5.0f;  // units
		float dentShade = 2.0f;       // how much the light shows the hollow (normals tilted)
		int   maxDents = 24;          // per piece; the oldest goes (also for tears and chips)
		bool  gameDecals = false;     // experiment: also play the weapon's own impact effect on the bone hit (the game's marks)
		// [Local] 0.10.0: damage where each blow lands, by the material there (replaces [Dents] and [Tears] when on)
		bool  localDamage = true;
		float localDepth = 4.5f;       // units, the deepest dent (2.0 up to the 0.17.7; the author's wish: more dents)
		float localBulge = 2.3f;       // 0.18.0: x the wide shallow hollow around each blow
		float spreadBlows = 0.75f;     // 0.24.0: share of the melee blows given to the hands and feet that land anywhere on the side they came from
		float leastSeen = 1.0f;        // 0.23.0 (0.6 then): the least that shows of a plain blow, whatever the skill, the level and the rating
		int   extraDents = 3;          // 0.18.0: small dents beside each plain blow on metal
		float localToughness = 0.85f;  // x the blows a place takes before a piece comes off
		float localChunk = 1.0f;       // x the size of what comes off
		float localWholeMult = 0.4f;   // the whole piece wears down this much as fast as without local damage
		float localZoneMult = 0.5f;    // ... and whole parts (pauldrons, tassets)
		float localMaxGone = 0.45f;    // destroyed when this share of its surface is off
		int   localMaxBlows = 96;      // remembered per piece; beyond, the nearest two become one
		int   testWeapon = 0;          // the test key strikes with: 0 in turn, 1 a mace, 2 a blade, 3 an arrow
		// [WeaponWear] 0.12.0: weapons wear down with the blows they give, get nicked, then snap
		bool  weaponWear = true;
		bool  weaponBreak = true;         // off: they stop at 95
		bool  weaponEnemies = true;
		float weaponPerHit = 0.6f;        // x 1.5 on plate, 1.8 on a shield or a weapon, 0.5 on leather, 0.2 or less on cloth and skin
		float weaponEnemyMult = 3.0f;
		float weaponWornLoss = 0.15f;     // damage lost by a weapon about to snap (none with Simple Degradation, which does it)
		float weaponBrokenDamage = 0.35f; // what a snapped weapon still does
		int   weaponMaterialWorn = 1;
		int   weaponMaterialBroken = 2;
		bool  bowWear = true;             // 0.16.3: bows wear down with the arrows that hit
		float bowPerHit = 0.5f;           // per arrow that hits (about 200 for a steel bow; Smithing and better woods last longer)
		float bowPerShot = 0.3f;          // 0.17.1: the player's bow, per shot (instead of per hit; 0 = per hit as the others)
		bool  bowString = true;           // a snapped bow's string is hidden
		bool  snappedUnusable = true;     // 0.17.1: a snapped weapon (or bow) leaves the hand and cannot be used until a forge mends it
		bool  staffWear = true;           // 0.17.5: staves wear with every spell they cast; at 100 the shaft snaps
		float staffPerCast = 0.8f;        // ... per spell (about 125 for an iron-less staff; Enchanting lasts longer)
		// [Feel] 0.14.0
		bool  hangingParts = true;     // pauldrons and tassets hang askew before they fall
		float hangFrom = 60.0f;        // their wear from which they do
		bool  materialSounds = true;   // what breaks and lands sounds like its material
		float creakAt = 90.0f;         // 0.32.0 (idea 12): a low creak when a piece of the player or a follower passes this wear (0: never)
		bool  flyingBits = true;       // sparks, splinters, dust where a piece breaks
		// [Tears] cloth and leather: holes where blows land, once the piece is worn enough
		bool  tears = true;
		float tearFrom = 40.0f;       // piece damage from which blows tear it
		float tearRadius = 3.5f;      // units; grows with the damage (x2 at 100)
		// [Chips] small separate pieces (helmet visor bands, horns, trims) knocked off
		bool  chips = true;
		float chipEvery = 25.0f;      // one chip each time the piece's damage passes a multiple of this
		float chipMaxShare = 0.10f;   // a chip is at most this share of its mesh
		float chipMaxSize = 12.0f;    // ... and this big across (units)
		float tearMaxShare = 0.35f;   // tears stop when this share of a part is torn
		bool  showStateInName = false;  // step 22 (off: the name is kept in the save)
		bool  handOverLooping = true;   // step 24: a destroyed piece a follower keeps putting on is handed to the player
		int   hitSource = 0;          // step 15: 0 = Core Impact Framework when loaded, else the game; 1 = always the game; 2 = CIF only
		bool  groundRayCast = true;   // step 9: fallen parts land on the real ground (the game's ray cast), one bounce
		bool  dentsGrow = true;
		bool  dullWorn = true;           // less shine past 50, on a material copy of each part (never a PBR material: 0.9.4)
		float parryWindow = 0.25f;       // step 12: a blow blocked this soon (s) after raising the guard does no wear (0 = off)
		bool  gameHitsExtraDamage = true;  // step 15: with the game's hits, the extra damage on bare or worn zones right after the blow       // step 8: dents deepen with the piece's wear (x2 at 100)
		bool  fieldRepair = true;     // step 11
		int   fieldRepairKey = 0;     // a key for it (0 = menu only)
		bool  smithRepair = true;     // step 10
		bool  kit = true;             // 0.35.0: the repair kit: kneel and work; off: mended at once
		bool  kitCost = true;         // the piece's own material, as at the benches
		int   kitTurns = 2;           // how long: turns of 6 seconds
		float smithPrice = 0.3f;      // x the piece's value, by its wear
		float smithRange = 400.0f;    // the blacksmith within this distance (units)
		int   smithKey = 0;           // 0.30.1: off (G is also Bonds of Skyrim's; one asks by dialogue). 0.30.0: looking at a blacksmith, have them mend everything (SkyPrompt shows it if installed; 0 = off)
		bool  beastShred = true;      // 0.30.0: turning into a werewolf or a vampire lord tears the worn pieces
		float beastDamage = 100.0f;   // ... by this much each (100: destroyed or in ruins)
		bool  beastShield = false;    // ... the shield too
		bool  react = true;           // 0.30.0: people comment on the state of the player's armour
		float reactRange = 350.0f;    // ... within this distance
		float reactEvery = 45.0f;     // ... seconds at least between two remarks
		float reactSame = 600.0f;     // ... seconds before the same person speaks of it again
		bool  reactVoice = true;      // ... a voice file is played when one exists (Sound\PAD\Voice\...)
		float reactVolume = 1.0f;
		bool  reactCombat = true;     // 0.31.0: enemies and followers speak when a piece breaks in a fight
		float reactCombatEvery = 15.0f;  // ... seconds at least between two
		bool  reactUnkind = true;     // ... unkind remarks too
		bool  reactGreet = true;      // 0.32.0: someone the player starts talking to may say a line about the armour first
		float smithMax = 300.0f;      // 0.30.0: at most this many gold a piece (0 = no cap); the price is on the value without enchantment
		float bluntVsMetal = 1.3f;    // step 12: maces, hammers, fists on metal
		float bladeVsSoft = 1.3f;     // swords, axes, daggers, claws on leather and cloth
		float pierceMult = 0.8f;      // arrows and bolts (they go through)
		float pierceTearSize = 0.6f;  // ... and their tears are smaller
		bool  legendary = true;       // step 13: Daedric artifacts, quest items, [Legendary] lists
		float legendaryWearMult = 0.25f;
		bool  legendaryNeverDestroyed = true;

		enum class Type
		{
			kBool,
			kInt,
			kKey,
			kFloat
		};
		struct Entry
		{
			const char* section;
			const char* key;
			Type        type;
			void*       ptr;
			float       min, max;
			const char* label;  // the menu's words
			const char* help;
		};

		std::vector<Entry> Table()
		{
			using T = Type;
			return {
				{ "General", "bKeepFollowers", T::kBool, &keepFollowers, 0, 1, "Keep followers' pieces in the save", "The player's pieces are always kept. Enemies never." },
				{ "General", "bNotifyFollowers", T::kBool, &notifyFollowers, 0, 1, "Tell me when a follower's piece breaks", "" },
				{ "General", "iTestKey", T::kKey, &testKey, 0, 255, "Test blow key", "DirectX key code, 66 = F8, 0 = off. With Shift: everything repaired for free" },
				{ "General", "iRepairKey", T::kKey, &repairKey, 0, 255, "Free repair key", "DirectX key code, 0 = none (Shift + the test blow key does it)" },
				{ "General", "bDebugLog", T::kBool, &debugLog, 0, 1, "Log every blow", "ProceduralArmorDestruction.log" },
				{ "VR", "bPlayerMesh", T::kBool, &vrPlayerMesh, 0, 1, "VR: holes in your own armour too", "Trial. Off: your armour wears down and gets mended, but its look does not change; everyone else's does" },
				{ "VR", "bKitMenu", T::kBool, &vrKitMenu, 0, 1, "VR: the repair kit asks what to do", "Mend a piece, take back or leave. Off: it mends all you can pay for, the most damaged first; with nothing it can mend, you take it back" },
				{ "VR", "bKitHands", T::kBool, &vrKitHands, 0, 1, "VR: mend by striking the anvil yourself", "Trial. Your hand, a hammer or any weapon: each blow rings, the last one mends. Off: mended at once" },
				{ "VR", "iKitBlows", T::kInt, &vrKitBlows, 1, 30, "VR: how many blows", "With the setting above" },
				{ "VR", "bFitKeptShape", T::kBool, &vrFitKept, 0, 1, "VR: keep RaceMenu's copy of a shape long enough", "Trial. Only for a crash when RaceMenu or OBody changes a body under damaged armour, with the line 'the shape RaceMenu keeps' in the log" },
				{ "General", "bShaderInject", T::kBool, &shaderInject, 0, 1, "Fine marks (Community Shaders)", "Read at start-up only. Ignored without Community Shaders." },

				{ "Pieces", "bDestroyPieces", T::kBool, &destroyPieces, 0, 1, "Pieces can be destroyed", "At 100 a piece falls off and cannot be worn until repaired" },
				{ "Pieces", "bPerCopy", T::kBool, &perCopy, 0, 1, "Each item has its own wear", "Two identical cuirasses or swords wear down apart. Off: they share it, as before" },
				{ "Pieces", "bLootKeepsWear", T::kBool, &lootKeepsWear, 0, 1, "Loot stays damaged", "What you take from the dead is as worn as it was on them. Needs the setting above. Off: it is whole" },
				{ "Pieces", "bPriceByWear", T::kBool, &priceByWear, 0, 1, "Worn things are worth less", "The value shown and the merchants' offers. Needs each item to have its own wear" },
				{ "Pieces", "fPriceLoss", T::kFloat, &priceLoss, 0, 1, "Price lost, worn out", "Share, just before it is destroyed" },
				{ "Pieces", "fPriceBroken", T::kFloat, &priceBroken, 0, 1, "Price lost, broken", "In ruins, destroyed, snapped" },
				{ "Pieces", "fEnemyMult", T::kFloat, &enemyMult, 0, 10, "Enemies' armour: wear", "x. Enemies take a few blows only before they die: more, so that it shows on them. Not for followers" },
				{ "Pieces", "bCreatures", T::kBool, &creatures, 0, 1, "Automatons and the undead too", "Trial: creatures whose armour is part of their skin get dents and marks; nothing comes off them" },
				{ "Pieces", "bDestroyBody", T::kBool, &destroyBody, 0, 1, "The cuirass can be destroyed too", "Off: the cuirass stops at 'damaged'" },
				{ "Pieces", "bPairSides", T::kBool, &pairSides, 0, 1, "Gauntlets and boots: one side at a time", "At 100 only the more worn side comes off (with the hand or foot under it: the piece's own, or 'Show the hand / foot'); the pair goes once both sides are gone" },
				{ "Pieces", "fPairSideLeft", T::kFloat, &pairSideLeft, 0, 99, "Pair: wear left with one side", "The pair's wear once a side is gone; at 100 again, the other side goes" },
				{ "Pieces", "bHelmetHair", T::kBool, &helmetHair, 0, 1, "Split helmet: face and hair show", "Where a split helmet's half is gone, the face and the hair show again (the game's own, or its model loaded)" },
				{ "Pieces", "bHairFit", T::kBool, &hairFit, 0, 1, "Split helmet: hair tucked under it", "The whole hair shows; what the rest of the helmet covers is tucked under the metal, and what would still come through is hidden. Off: the hair is left as it is" },
				{ "Pieces", "bHairHold", T::kBool, &hairHold, 0, 1, "Split helmet: covered hair does not swing", "Hair with physics (SMP): what the metal covers follows the head, the rest moves freely" },
				{ "Pieces", "fHairMargin", T::kFloat, &hairMargin, 0.1f, 2, "Split helmet: hair under the metal by", "In game units. More: if strands still come through" },
				{ "Pieces", "bShieldSplit", T::kBool, &shieldSplit, 0, 1, "Shields split in two", "At 100 a shield splits along its length and both halves fall; it stays in your bag, unusable until a forge mends it. Off: it falls whole" },
				{ "Pieces", "iPreWorn", T::kInt, &preWornChance, 0, 100, "Bandits with armour already damaged", "In a hundred; bandits and Forsworn. Always the same for one person. Their armour protects less and sells for less. 0 = none" },
				{ "Pieces", "fPreWornStrength", T::kFloat, &preWornStrength, 0.05f, 1, "... how damaged, at most", "0.3 = marks and small holes, 1 = big holes; now and then a part is missing. Never in ruins" },
				{ "Pieces", "iWho", T::kInt, &who, 0, 2, "Who wears armour down", "0 = you only, 1 = you and your followers, 2 = everyone. Fewer people, more frames a second in big fights. Takes effect at once" },
				{ "Pieces", "fHelmetSplitAt", T::kFloat, &helmetSplitAt, 50, 100, "Helmets split at", "From this wear, a half falls; at 100 the other half falls too and the helmet is taken off, kept in the bag until a forge mends it" },
				{ "Pieces", "bHelmetSplit", T::kBool, &helmetSplit, 0, 1, "Helmets split in two", "In ruins, a helmet splits; the half on the struck side falls, the other stays on (under it, the head: the game hides the hair under a helmet)" },
				{ "Pieces", "bChestSplit", T::kBool, &chestSplit, 0, 1, "Breastplates split", "In ruins, a cuirass of metal or leather splits down the front; the half of the breastplate on the struck side falls, the back and the other half stay on" },
				{ "Pieces", "bRuin", T::kBool, &ruin, 0, 1, "Destroyed pieces stay on, in ruins", "The parts fall, big holes open all over, straps and rims stay; it protects almost nothing until a forge mends it. Off: it falls off as before. Shields still break and fall" },
				{ "Pieces", "iRuinSites", T::kInt, &ruinSites, 2, 30, "Ruin: places torn open", "How many places of the piece get a big hole" },
				{ "Pieces", "fRuinEnergy", T::kFloat, &ruinEnergy, 1, 20, "Ruin: strength of its blows", "More: bigger holes" },
				{ "Pieces", "fRuinRatingLoss", T::kFloat, &ruinRatingLoss, 0, 1, "Ruin: armour lost", "Share of the piece's armour rating it no longer gives" },
				{ "Pieces", "fBodyPerHit", T::kFloat, &perHit[kKindBody], 0, 50, "Cuirass: damage per blow", "100 = destroyed" },
				{ "Pieces", "fHeadPerHit", T::kFloat, &perHit[kKindHead], 0, 50, "Helmet: damage per blow", "" },
				{ "Pieces", "fHandsPerHit", T::kFloat, &perHit[kKindHands], 0, 50, "Gauntlets: damage per blow", "" },
				{ "Pieces", "fFeetPerHit", T::kFloat, &perHit[kKindFeet], 0, 50, "Boots: damage per blow", "" },
				{ "Pieces", "fOtherPerHit", T::kFloat, &perHit[kKindOther], 0, 50, "Other pieces: damage per blow", "" },
				{ "Pieces", "fShieldPerBlock", T::kFloat, &perHit[kKindShield], 0, 50, "Shield: damage per blow blocked", "Block skill protects it" },
				{ "Pieces", "fMetalMult", T::kFloat, &metalMult, 0, 3, "Metal takes", "x damage" },
				{ "Pieces", "fLeatherMult", T::kFloat, &leatherMult, 0, 3, "Leather takes", "x damage" },
				{ "Pieces", "fClothMult", T::kFloat, &clothMult, 0, 3, "Cloth takes", "x damage" },
				{ "Pieces", "fSkillReduction", T::kFloat, &skillReduction, 0, 1, "Armour skill protects the piece", "At skill 100, the piece takes this much less (0.5 = half)" },
				{ "Pieces", "fRatingReduction", T::kFloat, &ratingReduction, 0, 1, "Armour rating protects the piece", "A piece rated 60 or more takes this much less (0.3 = 30 % less)" },
				{ "Pieces", "fLevelReduction", T::kFloat, &levelReduction, 0, 1, "Wearer's level protects the piece", "At level 80 or more, this much less" },
				{ "Pieces", "bBreakSound", T::kBool, &breakSound, 0, 1, "Sound when a part breaks", "The piece's own sound (metal, leather...)" },
				{ "Pieces", "bDropRealItem", T::kBool, &dropRealItem, 0, 1, "Your destroyed pieces fall as items", "Yours and your followers': the item itself lands on the ground, to pick up and repair. Off: it stays in the inventory" },
				{ "Pieces", "bEnemyLosesPiece", T::kBool, &enemyLosesPiece, 0, 1, "Enemies lose destroyed pieces", "Nothing to loot. Off: unworn, still in their inventory" },

				{ "Break", "fZoneDamagePerHit", T::kFloat, &zoneDamagePerHit, 0, 100, "Parts: damage per blow", "Pauldrons, tassets, knee and arm plates: they break off at 100" },
				{ "Break", "bDropPiece", T::kBool, &dropPiece, 0, 1, "Broken parts fall to the ground", "Off: they just disappear" },
				{ "Break", "fPieceSeconds", T::kFloat, &pieceSeconds, 0, 600, "Fallen parts stay (seconds)", "0 = as long as you stay around" },
				{ "Break", "fPlateWeightShare", T::kFloat, &plateWeightShare, 0.05f, 1, "Plate: weight on one shoulder", "Advanced: what counts as a pauldron plate" },
				{ "Break", "fPlateOtherMax", T::kFloat, &plateOtherMax, 0, 1, "Plate: at most on the other shoulder", "Advanced" },
				{ "Break", "fPlateBelowJoint", T::kFloat, &plateBelowJoint, 0, 40, "Plate: lowest under the joint", "Advanced, game units" },
				{ "Break", "fPlateMaxShare", T::kFloat, &plateMaxShare, 0.05f, 1, "Plate: largest share of a mesh", "Advanced" },
				{ "Break", "fMinPartSize", T::kFloat, &minPartSize, 0, 30, "Part: smallest size", "Advanced, game units. Smaller parts (buckles, rings, studs) do not come off, if also small for their mesh; 0 = no minimum" },
				{ "Break", "fMinPartShare", T::kFloat, &minPartShare, 0, 1, "Part: smallest share of its mesh", "Advanced. With the size above: a part smaller than both is not a part" },
				{ "Break", "fCutDistance", T::kFloat, &cutDistance, 0, 10000, "Cut enemies within", "Game units. Farther, an enemy's pieces wear down but are cut when it comes closer; 0 = always" },
				{ "Break", "iMaxCutActors", T::kInt, &maxCutActors, 0, 64, "Enemies cut at once, at most", "Player and followers always; 0 = no limit" },
				{ "Break", "fFrameBudgetMs", T::kFloat, &frameBudgetMs, 0.5f, 50, "Work per second, at most (ms)", "Cuts shown again after a reload or a new dent: the rest waits for the next second" },
				{ "Break", "bEaseUnderLoad", T::kBool, &easeUnderLoad, 0, 1, "Ease off when frames drop", "Under 45 frames a second in a fight: enemies get less detail, at most 3 of them are cut at once and their weapons wait; full detail again from 52" },
				{ "Break", "bExcludeHairJewellery", T::kBool, &excludeHairJewellery, 0, 1, "Hair and jewellery never break", "Pieces worn only on hair, amulet, ring, circlet or ear slots: no wear, no cut, no tear, no chip" },
				{ "Break", "bPreloadWorn", T::kBool, &preloadWorn, 0, 1, "Read worn meshes in advance", "What you and your followers wear is read outside combat, two meshes a second, so the first blow costs less" },
				{ "Break", "bFirstPersonFollows", T::kBool, &firstPersonFollows, 0, 1, "First person follows third person", "In first person, a zone comes off only if it really came off on the third-person piece" },
				{ "Break", "bFirstPersonWelded", T::kBool, &firstPersonWelded, 0, 1, "First person: welded plates too", "In first person, a pauldron or arm plate gone in third person but welded to the first-person mesh is cut out with a jagged edge (else it stays on your arms)" },
				{ "Break", "bCutPhysicsParts", T::kBool, &cutPhysicsParts, 0, 1, "Physics armours (HDT-SMP) break too", "Off: armours with HDT-SMP/FSMP physics only wear down, then fall whole when destroyed: nothing comes off or gets dented" },
				{ "Break", "bRemorphKeepOriginal", T::kBool, &remorphKeepOriginal, 0, 1, "Body morphs: keep our complete original", "When RaceMenu/OBody gives a cut piece a new shape: take its shape, keep our triangles and take our dents out (else the repair could not bring the part back)" },
				{ "Break", "fCoverRadius", T::kFloat, &coverRadius, 1, 20, "Part: something under it within", "Advanced, game units. A part with nothing under it never comes off (the hand would vanish)" },
				{ "Break", "fCoverMin", T::kFloat, &coverMin, 0, 1, "Part: share of it covered", "Advanced" },
				{ "Break", "bOwnBodyMorphs", T::kBool, &ownBodyMorphs, 0, 1, "Real body follows OBody / RaceMenu", "The body shown in a hole or in place of a part has the wearer's own shape (RaceMenu or OBody sliders)" },
				{ "Break", "iBodyUnder", T::kInt, &bodyUnder, 1, 2, "Body under the armour", "1: where a part is gone. 2: your whole body under any broken piece. Never two bodies" },
				{ "Break", "iBodyBounce", T::kInt, &bodyBounce, 1, 3, "Body bounce under the armour", "1: all stiff or all free, as the armour is. 2: free everywhere, may go through. 3: held under the plates left, free elsewhere" },
				{ "Break", "bOpenOverWorn", T::kBool, &openOverWorn, 0, 1, "Outfits in many pieces open too", "Belts, skirts, stockings, sleeves... open where your skin or another piece is under them. Off: they only get dents and marks" },
				{ "Break", "bOwnBody", T::kBool, &ownBody, 0, 1, "Show the real body where the armour has none", "Sleeves, greaves and pauldrons with nothing under them can come off: the arm or leg of the wearer is added" },
				{ "Break", "bUnderBody", T::kBool, &underBody, 0, 1, "Show the hand / foot under a broken gauntlet / boot", "Experimental: the actor's own hands or feet (its skin) are shown, so one side of a one-layer gauntlet or boot can break off" },
				{ "Break", "bWeldedPlates", T::kBool, &weldedPlates, 0, 1, "Also break welded pauldrons", "Metal and leather: a pauldron that is one with the rest of the mesh is cut out, only where the skin is right under it" },

				{ "Protection", "bLeaveToSimple", T::kBool, &leaveToSimple, 0, 1, "Leave the numbers to Simple Degradation / Equipment Durability System", "When one of them is there and switched on: it lowers the tempering of your gear, so ours no longer lowers your armour rating and weapon damage little by little (ruins and snapped weapons still count; with TrueArmor, a worn piece still protects less). Off: both" },
				{ "Protection", "fBareDamageMult", T::kFloat, &bareDamageMult, 1, 3, "Bare shoulder: damage taken", "x damage on a shoulder whose pauldron broke off. Stacks with locational damage mods" },
				{ "Protection", "fWithLocationalDamage", T::kFloat, &withLocationalDamage, 0, 1, "With Locational Damage AE, Accuracy or Archery Locational Damage: our extra damage x", "Their own damage by zone (head, limbs) stacks with ours (Archery Locational Damage: arrows and bolts only). 1 = keep ours whole, 0 = leave the extra damage to them" },
				{ "Protection", "bWithArmourZones", T::kBool, &withArmourZones, 0, 1, "With Armour Zones: work together", "A blow in a hole of the armour counts as on bare skin, a blow on bare skin wears no armour, and its piece and place are taken for the wear. With its armour system, the loss of a worn piece is counted on the blow. No effect without Armour Zones" },
				{ "Protection", "bWithTrueArmor", T::kBool, &withTrueArmor, 0, 1, "With TrueArmor: worn pieces protect less", "TrueArmor protects by the kind of armour and hardly looks at the armour rating: the loss of a worn piece is counted on the blow instead (Worn piece: protection lost). No effect without TrueArmor" },
				{ "Protection", "fRatingLoss", T::kFloat, &ratingLoss, 0, 1, "Worn pieces lose armour rating", "The number shown in the inventory goes down with their wear: this share of it just before they are destroyed. Nothing is kept in the save. 0 = off" },
				{ "Enchanted", "bFades", T::kBool, &enchantFades, 0, 1, "Enchantments fade with wear", "Trial, you and your followers: the bonus a worn piece gives goes down as it wears, and comes back when it is mended" },
				{ "Enchanted", "fFade", T::kFloat, &enchantFade, 0, 1, "Enchantment: share lost", "Just before the piece is destroyed" },
				{ "Enchanted", "bWard", T::kBool, &enchantWard, 0, 1, "Resistances protect the piece", "A piece enchanted against fire burns less, and so on (frost, lightning, poison for acid, magic for all)" },
				{ "Enchanted", "fWardFloor", T::kFloat, &enchantFloor, 0, 1, "Resistance kept when worn out", "The more worn the piece, the less it protects itself; never under this share. What it gives you stays whole" },
				{ "Enchanted", "fWardCap", T::kFloat, &enchantCap, 0, 1, "Stopped at most", "0.85 = 15 % of a spell always gets to the piece" },
				{ "Enchanted", "fPersonal", T::kFloat, &enchantPersonal, 0, 1, "Your own resistance counts", "Race, potions, other pieces: this share of it" },
				{ "Enchanted", "fSturdier", T::kFloat, &enchantSturdier, 0, 0.9f, "Enchanted pieces are sturdier", "This much less from every blow and spell" },
				{ "Magic", "bSpells", T::kBool, &spells, 0, 1, "Spells damage armour", "Fire burns holes in cloth, fur and leather; acid eats everything, metal too; stone strikes as a mace; hot metal dents more easily, frozen metal and leather break sooner, for 8 seconds" },
				{ "Magic", "fElementWear", T::kFloat, &elementWear, 0, 5, "Spells: wear", "x" },
				{ "Magic", "fElementMarks", T::kFloat, &elementMarks, 0, 5, "Spells: visible damage", "x. Melting, burns, cracks and holes, whatever the wear" },
				{ "Magic", "bByMaterial", T::kBool, &elementByMaterial, 0, 1, "Each metal has its weakness", "Lightning runs through steel, silver and Dwarven metal, hardly through glass, bone or leather; glass and bone crack in the cold; ebony and Daedric metal stand fire; iron corrodes" },
				{ "Magic", "bSpellsDestroy", T::kBool, &spellsDestroy, 0, 1, "Spells can finish a piece", "Off: a spell alone stops at 99" },
				{ "Magic", "fFire", T::kFloat, &fireForce, 0, 5, "Fire", "x. Metal sags, runs and melts through; cloth and leather burn. Sun and holy spells count as a weaker fire" },
				{ "Magic", "fFrost", T::kFloat, &frostForce, 0, 5, "Frost", "x. Hairline cracks in metal, bone and wood; blows go further there" },
				{ "Magic", "fShock", T::kFloat, &shockForce, 0, 5, "Lightning", "x. Melted pits; on a metal that carries it, it strikes other places of the armour too" },
				{ "Magic", "fCorrosion", T::kFloat, &corrosionForce, 0, 5, "Acid, poison and decay", "x. Acid and poison eat everything; shadow and decay rot leather and cloth" },
				{ "Magic", "fOther", T::kFloat, &otherForce, 0, 5, "Arcane, wind, water, stone", "x. They strike as blows; water also rusts" },
				{ "Magic", "fHotColdMult", T::kFloat, &hotColdMult, 1, 3, "Hot or frozen armour: blows", "x the force of blows" },
				{ "Magic", "bGrime", T::kBool, &blowGrime, 0, 1, "Grime where blows fall", "Trial: metal and leather darken a little where they are struck (the same added colours as the scorch marks)" },
				{ "Magic", "bScorchMarks", T::kBool, &scorchMarks, 0, 1, "Scorch marks", "Trial: blackened cloth, browned metal, marks of lightning. Colours are added to the models" },
				{ "Protection", "fWornProtectionLoss", T::kFloat, &wornProtectionLoss, 0, 1, "Worn-down piece: extra damage", "Only if the armour rating above is off or not followed by the game. Blows on a piece do up to this much more as it wears down (0.2 = +20% just before it breaks). 0 = off" },

				{ "Repair", "bByImprove", T::kBool, &repairByImprove, 0, 1, "Mend with Improve", "At the armour table or the grindstone, Improve on a worn-down piece mends it (the armour's own material); once whole, Improve improves it. What the menu does not list (followers' pieces, enchanted ones without Arcane Blacksmith, pieces with no improving recipe) is mended as soon as you sit down. Off: everything is mended as soon as you sit at the bench" },
				{ "Repair", "bAtArmorTable", T::kBool, &repairAtArmorTable, 0, 1, "Repair at the armour table", "Pays with the armour's own material" },
				{ "Repair", "iBenchScars", T::kInt, &benchScars, 0, 8, "Marks kept when mended by hand", "Metal and leather mended at the armour table or the grindstone keep this many faint dents and scratches. The forge and a blacksmith make it new. 0 = always new" },
				{ "Repair", "bAtForge", T::kBool, &repairAtForge, 0, 1, "Repair at the forge", "" },
				{ "Repair", "iMaterialPerBroken", T::kInt, &materialPerBroken, 0, 10, "Broken pauldron costs", "units of material" },
				{ "Repair", "iMaterialPerDamaged", T::kInt, &materialPerDamaged, 0, 10, "Damaged pauldron costs", "" },
				{ "Repair", "iMaterialPerDestroyed", T::kInt, &materialPerDestroyed, 0, 10, "Destroyed piece costs", "" },
				{ "Repair", "iMaterialPerDamagedPiece", T::kInt, &materialPerDamagedPiece, 0, 10, "Damaged piece costs", "" },
				{ "Repair", "bFollowers", T::kBool, &repairFollowers, 0, 1, "Repair followers' pieces too", "Followers near the bench; you pay. A destroyed piece is put back on" },
				{ "Repair", "bSalvage", T::kBool, &salvage, 0, 1, "Pick up broken pieces", "Look toward a piece lying on the ground, nothing else under the crosshair, and press Activate: enough of them give a unit of its material" },
				{ "Repair", "iSalvagePieces", T::kInt, &salvagePieces, 1, 20, "Pieces for one unit", "" },
				{ "Repair", "bRestMend", T::kBool, &restMend, 0, 1, "Followers mend at rest", "When you wake up, followers nearby patch up their worn pieces a little, with a unit of the material from their own pack (parts that came off still need a forge)" },
				{ "Repair", "fRestMend", T::kFloat, &restMendAmount, 0, 100, "Rest: wear mended", "Per piece and per sleep" },
				{ "Repair", "fFollowerRange", T::kFloat, &repairFollowerRange, 200, 5000, "Followers within", "Game units from you" },

				{ "Wear", "fPowerAttackMult", T::kFloat, &powerMult, 1, 5, "Power attacks do", "x damage to armour" },
				{ "Wear", "fBlockedMult", T::kFloat, &blockedMult, 0, 1, "Blocked blows do", "x damage to armour" },
				{ "Wear", "bRust", T::kBool, &rust, 0, 1, "Iron and steel rust", "Worn metal pieces, in the rain and in water; a repair takes it off. Seen with Community Shaders only. Never ebony, Dwarven, glass, Daedric..." },
				{ "Wear", "fRustRate", T::kFloat, &rustRate, 0, 10, "Rust: speed", "x. 1 = about 40 minutes of rain, or 10 in water, for a badly worn piece" },
				{ "Wear", "fWearPerHit", T::kFloat, &wearPerHit, 0, 0.5f, "Fine marks: wear per blow", "Community Shaders only" },

				{ "Local", "bEnabled", T::kBool, &localDamage, 0, 1, "Damage where the blow lands", "Only the place struck suffers: metal is dented, split, then a piece comes off; cloth and leather are cut and torn. Off: the dents and tears of 0.9" },
				{ "Local", "fDepth", T::kFloat, &localDepth, 0, 8, "Dents: depth", "Game units, metal" },
				{ "Local", "fBulge", T::kFloat, &localBulge, 0, 4, "Dents: hollow around", "x the wide shallow hollow around each blow on metal" },
				{ "Local", "fSpreadBlows", T::kFloat, &spreadBlows, 0, 1, "Blows: spread over the body", "Share of the melee blows given to the hands and feet that land elsewhere on the armour, on the side they came from (0 = none)" },
				{ "Local", "fLeastSeen", T::kFloat, &leastSeen, 0, 2, "Blows: the least that shows", "1 = a plain blow in full. Skill, level and rating slow the wear down, they no longer hide the dents and slashes" },
				{ "Local", "iExtraDents", T::kInt, &extraDents, 0, 4, "Dents: small ones beside", "Beside each plain blow on metal" },
				{ "Local", "fToughness", T::kFloat, &localToughness, 0.2f, 5, "Blows before a piece comes off", "x; 1 = about 5 plain blows on the same place of a metal plate, 3 on cloth" },
				{ "Local", "fPieceSize", T::kFloat, &localChunk, 0.3f, 2, "Size of what comes off", "x" },
				{ "Local", "fWholeMult", T::kFloat, &localWholeMult, 0, 1, "Whole piece: wear", "x; the piece as a whole wears down slower, since it breaks place by place" },
				{ "Local", "fPartMult", T::kFloat, &localZoneMult, 0, 1, "Whole parts (pauldrons...): wear", "x" },
				{ "Local", "fMaxGone", T::kFloat, &localMaxGone, 0.05f, 1, "Destroyed when this share is gone", "Of the piece's surface" },
				{ "Local", "iMaxBlows", T::kInt, &localMaxBlows, 8, 128, "Blows remembered per piece", "Beyond, the two nearest become one" },
				{ "Local", "bFlaps", T::kBool, &localFlaps, 0, 1, "Flaps that hang", "Cloth, leather and fur: one or two tongues stay, hanging from the lower edge of a big hole; the rest falls" },
				{ "Local", "iTestWeapon", T::kInt, &testWeapon, 0, 14, "Test key strikes with", "0 = six blows of each in turn, 1 = mace, 2 = blade, 3 = arrow, 4 = fire, 5 = frost, 6 = lightning, 7 = acid, 8 = stone, 9 = poison, 10 = shadow, 11 = arcane, 12 = wind, 13 = water, 14 = sun" },
				{ "WeaponWear", "bWeapons", T::kBool, &weaponWear, 0, 1, "Weapons wear down", "Melee weapons: nicks on the edge, by what they strike. Never artifacts, unique, quest or bound weapons" },
				{ "WeaponWear", "bSnap", T::kBool, &weaponBreak, 0, 1, "Weapons can snap", "At 100: the far end falls, the rest stays in hand, weaker, until a forge mends it. The item is never lost" },
				{ "WeaponWear", "bEnemyWeapons", T::kBool, &weaponEnemies, 0, 1, "Enemies' weapons too", "Looted, they stay as worn as they were (see Loot stays damaged)" },
				{ "WeaponWear", "fWeaponPerHit", T::kFloat, &weaponPerHit, 0, 5, "Wear per blow given", "x1.5 on plate, x1.8 on a shield or a weapon, x0.5 on leather, x0.2 or less on cloth and skin. Better metals and Smithing last longer" },
				{ "WeaponWear", "fEnemyMult", T::kFloat, &weaponEnemyMult, 0, 10, "Enemies' weapons: wear", "x" },
				{ "WeaponWear", "fWornLoss", T::kFloat, &weaponWornLoss, 0, 0.9f, "Worn weapon: damage lost", "Just before it snaps. Not applied with Simple Degradation, which already does it" },
				{ "WeaponWear", "fSnappedDamage", T::kFloat, &weaponBrokenDamage, 0.05f, 1, "Snapped weapon: damage left", "x. Needs Core Impact Framework" },
				{ "WeaponWear", "iMaterialWorn", T::kInt, &weaponMaterialWorn, 0, 10, "Worn weapon costs", "units of material, at the grindstone or the forge; free under 50" },
				{ "WeaponWear", "iMaterialSnapped", T::kInt, &weaponMaterialBroken, 0, 10, "Snapped weapon costs", "units of material, at the forge" },
				{ "WeaponWear", "bSnappedUnusable", T::kBool, &snappedUnusable, 0, 1, "Snapped weapons cannot be used", "Yours only: NPCs go on with what is left, weaker. As Wuuthrad's fragments: the snapped weapon or bow leaves the hand and cannot be taken up until a forge mends it (the same item: enchantment and tempering kept). Off: it goes on striking, weaker" },
				{ "WeaponWear", "bStaves", T::kBool, &staffWear, 0, 1, "Staves wear down", "With every spell they cast; at 100 the shaft snaps and the staff cannot be used until a forge mends it. Never Daedric artifacts" },
				{ "WeaponWear", "fStaffPerCast", T::kFloat, &staffPerCast, 0, 5, "Staff: wear per spell", "About 125 spells; Enchanting makes it last up to 40 % longer" },
				{ "WeaponWear", "bLook", T::kBool, &weaponLook, 0, 1, "Wear shows on the weapon", "Community Shaders: from 20 of wear, scuffs on the bare metal; past 30, a duller finish that flakes off in places" },
				{ "WeaponWear", "bBlood", T::kBool, &weaponBlood, 0, 1, "Blood stays on the weapon", "Community Shaders: what struck flesh keeps dark stains of dried blood until the grindstone or the forge cleans it (free)" },
				{ "WeaponWear", "bSpells", T::kBool, &weaponSpells, 0, 1, "Spells stopped with a weapon", "Guard raised towards the caster, no shield: fire bends and blackens the weapon, acid and poison eat it, lightning burns notches in it, frost makes it brittle for 8 seconds. By its metal" },
				{ "WeaponWear", "fSpellWear", T::kFloat, &weaponSpellWear, 0, 5, "Spells stopped: wear", "x" },
				{ "WeaponWear", "fBrittle", T::kFloat, &weaponBrittle, 1, 6, "Frozen weapon: wear of blows", "x. Given or stopped, for 8 seconds" },
				{ "WeaponWear", "bBows", T::kBool, &bowWear, 0, 1, "Bows wear down", "With every arrow that hits. At 100 the string snaps: the bow does little damage until a forge mends it" },
				{ "WeaponWear", "fBowPerHit", T::kFloat, &bowPerHit, 0, 5, "Bow: wear per arrow that hits", "Better woods and Smithing last longer; enemies x the enemies' multiplier" },
				{ "WeaponWear", "fBowPerShot", T::kFloat, &bowPerShot, 0, 5, "Your bow: wear per shot", "Every arrow or bolt you let go, hit or miss (about 330 shots for a steel bow). 0 = per arrow that hits, as for the others" },
				{ "WeaponWear", "bBowString", T::kBool, &bowString, 0, 1, "Snapped bow: no string", "The string is no longer drawn. Untick it if the game crashes with a snapped bow" },
				{ "Feel", "bHangingParts", T::kBool, &hangingParts, 0, 1, "Pauldrons hang before they fall", "A strap gives first: the pauldron or tasset hangs askew. Only parts that are separate in the model" },
				{ "Feel", "fHangFrom", T::kFloat, &hangFrom, 10, 99, "They hang from wear", "The part falls at 100" },
				{ "Feel", "bMaterialSounds", T::kBool, &materialSounds, 0, 1, "Sounds by material", "What breaks off and lands: metal, wood, leather, cloth. The sound of the blow itself is left to the game and your other mods" },
				{ "Feel", "fCreakAt", T::kFloat, &creakAt, 0, 99, "Warning creak at this wear", "A piece of yours or a follower's that passes this wear gives a low creak of its material: it will break soon. 0 = never" },
				{ "Feel", "bFlyingBits", T::kBool, &flyingBits, 0, 1, "Sparks, splinters and dust", "Where a piece breaks off" },
				{ "Dents", "bDents", T::kBool, &dents, 0, 1, "Dents where blows land", "Metal and leather: the mesh is pressed in. No Community Shaders needed" },
				{ "Dents", "fDepth", T::kFloat, &meshDentDepth, 0, 3, "Dent depth", "Game units, metal (leather: half)" },
				{ "Dents", "fRadius", T::kFloat, &meshDentRadius, 2, 15, "Dent size", "Game units" },
				{ "Dents", "fShade", T::kFloat, &dentShade, 0, 4, "Dent shading", "How much the light shows the hollow" },
				{ "Dents", "iMaxDents", T::kInt, &maxDents, 1, 64, "Dents per piece", "The oldest goes" },
				{ "Dents", "bGameDecals", T::kBool, &gameDecals, 0, 1, "Also the game's impact marks", "Experimental: the attacker weapon's own impact effect is played on the bone hit, on metal" },

				{ "Tears", "bTears", T::kBool, &tears, 0, 1, "Cloth and leather tear", "Holes where blows land, only where something is under them (skin, another layer)" },
				{ "Tears", "fFrom", T::kFloat, &tearFrom, 0, 100, "Tears start at piece damage", "" },
				{ "Tears", "fRadius", T::kFloat, &tearRadius, 1, 10, "Tear size", "Game units; twice as big when the piece is about to break" },
				{ "Tears", "fMaxShare", T::kFloat, &tearMaxShare, 0.05f, 1, "Tears: at most this share of a part", "Further tears are not shown; parts smaller than the minimum part size are never torn" },
				{ "Chips", "bChips", T::kBool, &chips, 0, 1, "Small pieces get knocked off", "Visor bands, horns, trims: a small separate piece near the blow" },
				{ "Chips", "fEvery", T::kFloat, &chipEvery, 5, 100, "One chip every", "piece damage" },
				{ "Pieces", "bStateInName", T::kBool, &showStateInName, 0, 1, "State in the item's name", "\"(damaged)\", \"(destroyed)\" on your and your followers' pieces; the name is kept in the save (it would stay if the mod were removed)" },
				{ "Pieces", "bHandOverLooping", T::kBool, &handOverLooping, 0, 1, "Hand over looping pieces", "A destroyed piece a follower (or their framework, NFF) keeps putting on is given to you after 3 times in 30 s" },
				{ "General", "iHitSource", T::kInt, &hitSource, 0, 2, "Where blows are read", "0 = Core Impact Framework if loaded, else the game; 1 = always the game (no extra damage on bare zones); 2 = CIF only. Read at each blow" },
				{ "Break", "bGroundRayCast", T::kBool, &groundRayCast, 0, 1, "Fallen parts land on the real ground", "The game's ray cast finds the ground under them (slopes, stairs); off: the actor's feet" },
				{ "Dents", "bDull", T::kBool, &dullWorn, 0, 1, "Worn pieces lose their shine", "Past 50. Pieces with PBR textures keep theirs" },
				{ "Weapons", "fParryWindow", T::kFloat, &parryWindow, 0, 1, "Perfect parry window (s)", "A blow you block this soon after raising your guard does no wear; 0 = off" },
				{ "General", "bGameHitsExtraDamage", T::kBool, &gameHitsExtraDamage, 0, 1, "Game hits: extra damage on bare zones", "With iHitSource reading the game: the extra damage on bare or worn zones, taken right after the blow" },
				{ "Dents", "bGrow", T::kBool, &dentsGrow, 0, 1, "Dents deepen with wear", "Twice as deep when the piece is about to be destroyed" },
				{ "Repair", "bField", T::kBool, &fieldRepair, 0, 1, "Patch up in the field", "Menu button (or key): half the material, destroyed -> damaged, damaged -> 25" },
				{ "Repair", "iFieldKey", T::kKey, &fieldRepairKey, 0, 255, "Key: patch up in the field", "DirectX code, 0 = menu only" },
				{ "Repair", "bKit", T::kBool, &kit, 0, 1, "Repair kit: kneel and work", "Click the kit in the inventory (or drop it), then activate it: you kneel before its small anvil and mend the piece you choose. A blow or a fight stops it. Off: mended at once" },
				{ "Repair", "bKitCost", T::kBool, &kitCost, 0, 1, "Repair kit: takes materials", "The piece's own material, as at the armour table: more when it is destroyed, nothing when it is only a little worn. One leather strips when it has no recipe. The kit itself is never used up" },
				{ "Repair", "iKitTurns", T::kInt, &kitTurns, 1, 5, "Repair kit: how long", "Turns of 6 seconds for each piece you mend" },
				{ "Repair", "bSmith", T::kBool, &smithRepair, 0, 1, "Repair by a blacksmith", "Menu button: a blacksmith near you mends everything for gold" },
				{ "Repair", "fSmithPrice", T::kFloat, &smithPrice, 0, 2, "Blacksmith: price", "x the piece's value, by its wear (+10 % of it per part that came off)" },
				{ "Repair", "fSmithRange", T::kFloat, &smithRange, 50, 3000, "Blacksmith: within", "Game units" },
				{ "Repair", "fSmithMax", T::kFloat, &smithMax, 0, 5000, "Blacksmith: at most per piece", "Gold; 0 = no cap. Enchantments do not count in the price" },
				{ "Repair", "iSmithKey", T::kKey, &smithKey, 0, 255, "Blacksmith: key to ask for a repair", "Off by default: ask them in their dialogue (ProceduralArmorDestruction.esp). Or a key while looking at them (DirectX code, 0 = off); SkyPrompt shows it when installed" },
				{ "Pieces", "bBeastShred", T::kBool, &beastShred, 0, 1, "Werewolf / vampire lord: armour torn to shreds", "The worn pieces are damaged as the change begins; they stay so when you turn back" },
				{ "Pieces", "fBeastDamage", T::kFloat, &beastDamage, 0, 100, "Werewolf / vampire lord: damage to each piece", "100: destroyed or in ruins" },
				{ "Pieces", "bBeastShield", T::kBool, &beastShield, 0, 1, "Werewolf / vampire lord: the shield too", "" },
				{ "React", "bReact", T::kBool, &react, 0, 1, "People comment on your armour", "Guards, blacksmiths, merchants, followers and others, by its state" },
				{ "React", "fRange", T::kFloat, &reactRange, 100, 1500, "Reactions: within", "Game units" },
				{ "React", "fEvery", T::kFloat, &reactEvery, 5, 600, "Reactions: seconds between two", "" },
				{ "React", "fSamePerson", T::kFloat, &reactSame, 30, 3600, "Reactions: seconds before the same person again", "" },
				{ "React", "bVoice", T::kBool, &reactVoice, 0, 1, "Reactions: voice files", "Played when the voice pack is installed; else subtitles only" },
				{ "React", "bCombat", T::kBool, &reactCombat, 0, 1, "Reactions in combat", "Enemies and followers speak when a piece of armour breaks" },
				{ "React", "fCombatEvery", T::kFloat, &reactCombatEvery, 3, 120, "Reactions in combat: seconds between two", "" },
				{ "React", "bUnkind", T::kBool, &reactUnkind, 0, 1, "Reactions: unkind remarks too", "Off: only kind and teasing ones" },
				{ "React", "bGreet", T::kBool, &reactGreet, 0, 1, "Reactions: when you start talking", "The person you start a conversation with may first say a line about your armour (once their greeting is over; never in a quest's own dialogue)" },
				{ "React", "fVolume", T::kFloat, &reactVolume, 0, 2, "Reactions: volume", "" },
				{ "Weapons", "fBluntVsMetal", T::kFloat, &bluntVsMetal, 0.5f, 3, "Maces and hammers on metal", "x damage to the piece" },
				{ "Weapons", "fBladeVsSoft", T::kFloat, &bladeVsSoft, 0.5f, 3, "Blades and claws on leather and cloth", "x damage to the piece" },
				{ "Weapons", "fPierceMult", T::kFloat, &pierceMult, 0.1f, 3, "Arrows and bolts", "x damage to the piece" },
				{ "Weapons", "fPierceTearSize", T::kFloat, &pierceTearSize, 0.2f, 2, "Arrows and bolts: tear size", "x the tear size" },
				{ "Legendary", "bEnabled", T::kBool, &legendary, 0, 1, "Legendary pieces are protected", "Daedric artifacts, quest items (keywords in [Legendary] sKeywords) and the pieces of sArmors" },
				{ "Legendary", "fWearMult", T::kFloat, &legendaryWearMult, 0, 1, "Legendary: wear", "x damage to the piece (0 = never wears)" },
				{ "Legendary", "bNeverDestroyed", T::kBool, &legendaryNeverDestroyed, 0, 1, "Legendary: never destroyed", "They stop at 99" },
				{ "Chips", "fMaxShare", T::kFloat, &chipMaxShare, 0.02f, 0.5f, "Chip: largest share of a mesh", "" },
				{ "Chips", "fMaxSize", T::kFloat, &chipMaxSize, 2, 40, "Chip: largest size", "Game units across" },

				{ "Marks", "fHitRadius", T::kFloat, &hitRadius, 1, 30, "Mark size", "Community Shaders only" },
				{ "Marks", "fDentDepth", T::kFloat, &dentDepth, 0, 3, "Dent depth", "" },
				{ "Marks", "fScratch", T::kFloat, &scratch, 0, 3, "Scratches", "" },
				{ "Marks", "fGrime", T::kFloat, &grime, 0, 3, "Grime", "" },
				{ "Marks", "fNoiseScale", T::kFloat, &noiseScale, 0.05f, 2, "Noise scale", "" },
			};
		}

		// VR edition: what its first version leaves off unless the INI asks for it: everything beyond wear, holes, falling pieces, the body under
		// them and the mending; and the places of the game not proven in VR
		void ForVr()
		{
			if (!REL::Module::IsVR())
				return;
			shaderInject = priceByWear = repairByImprove = helmetHair = weaponWear = react = dullWorn = scorchMarks = blowGrime = false;
		}

		static Settings& Get()
		{
			static Settings s;
			return s;
		}

		static constexpr auto kPath = "Data\\SKSE\\Plugins\\ProceduralArmorDestruction.ini";

		// step 23: one-click profiles over the built-in values: 0 light, 1 balanced (the defaults), 2 brutal, 3 modest PC
		void ApplyProfile(int a_profile)
		{
			const Settings d;  // the built-in values
			if (a_profile == 4) {
				// 0.15.5 "More damage": every part wears 2.5 x faster, pieces come off in about 2 blows on
				// the same place instead of 5, bigger, tears and chips much sooner; the cost settings are left as they are
				for (int k = 0; k < kKindCount; ++k)
					perHit[k] = d.perHit[k] * 2.5f;
				zoneDamagePerHit = d.zoneDamagePerHit * 2.5f;
				bareDamageMult = 1.4f;
				wornProtectionLoss = 0.3f;
				tearFrom = 15.0f;
				chipEvery = 10.0f;
				destroyBody = d.destroyBody;
				localToughness = 0.4f;
				localChunk = 1.5f;
				return;
			}
			const float    wear = a_profile == 0 ? 0.5f : a_profile == 2 ? 1.6f : 1.0f;
			if (a_profile != 3) {
				for (int k = 0; k < kKindCount; ++k)
					perHit[k] = d.perHit[k] * wear;
				zoneDamagePerHit = d.zoneDamagePerHit * wear;
				bareDamageMult = a_profile == 0 ? 1.1f : a_profile == 2 ? 1.4f : d.bareDamageMult;
				wornProtectionLoss = a_profile == 0 ? 0.1f : a_profile == 2 ? 0.3f : d.wornProtectionLoss;
				tearFrom = a_profile == 0 ? 60.0f : a_profile == 2 ? 25.0f : d.tearFrom;
				chipEvery = a_profile == 0 ? 35.0f : a_profile == 2 ? 15.0f : d.chipEvery;
				destroyBody = a_profile != 0 ? d.destroyBody : false;
			}
			// the cost side: balanced and the others keep the defaults; a modest PC does less of it
			cutDistance = a_profile == 3 ? 1200.0f : d.cutDistance;
			maxCutActors = a_profile == 3 ? 5 : d.maxCutActors;
			frameBudgetMs = a_profile == 3 ? 2.0f : d.frameBudgetMs;
			maxDents = a_profile == 3 ? 12 : d.maxDents;
			localMaxBlows = a_profile == 3 ? 24 : d.localMaxBlows;
			if (a_profile != 3)
				localToughness = a_profile == 0 ? 1.6f : a_profile == 2 ? 0.6f : d.localToughness;
		}

		void Load()
		{
			ForVr();  // before the INI: a setting it does not give stays off
			for (auto& e : Table()) {
				char buf[64]{};
				GetPrivateProfileStringA(e.section, e.key, "", buf, sizeof(buf), kPath);
				if (!buf[0])
					continue;
				switch (e.type) {
				case Type::kBool:
					*static_cast<bool*>(e.ptr) = std::strtol(buf, nullptr, 0) != 0;
					break;
				case Type::kInt:
				case Type::kKey:
					*static_cast<int*>(e.ptr) = static_cast<int>(std::strtol(buf, nullptr, 0));  // decimal or 0x hexadecimal
					break;
				case Type::kFloat:
					*static_cast<float*>(e.ptr) = std::strtof(buf, nullptr);
					break;
				}
			}
			char lang[64]{};
			GetPrivateProfileStringA("General", "sLanguage", "", lang, sizeof(lang), kPath);
			language = lang;
			while (!language.empty() && (language.back() == ' ' || language.back() == '\t'))
				language.pop_back();
			// 0.32.7: an INI of the 0.32.3 to 0.32.6 (iOwnBodyWay of 2 or 3, bWholeBody=1), when iBodyUnder has never been written
			if (char probe[8]{}; GetPrivateProfileStringA("Break", "iBodyUnder", "", probe, sizeof(probe), kPath) == 0 &&
								 (GetPrivateProfileIntA("Break", "iOwnBodyWay", 1, kPath) >= 2 || GetPrivateProfileIntA("Break", "bWholeBody", 0, kPath) == 1))
				bodyUnder = 2;
			bodyUnder = bodyUnder == 2 ? 2 : 1;
			// 0.36.1: an INI of the 0.32.5 to 0.36.0 (bOwnBodyBounce=1), when iBodyBounce has never been written
			if (char probe[8]{}; GetPrivateProfileStringA("Break", "iBodyBounce", "", probe, sizeof(probe), kPath) == 0 && GetPrivateProfileIntA("Break", "bOwnBodyBounce", 0, kPath) == 1)
				bodyBounce = 2;
			bodyBounce = bodyBounce == 2 || bodyBounce == 3 ? bodyBounce : 1;
			for (auto [key, out] : { std::pair{ "sOwnBodyFemaleModel", &ownBodyFemaleModel }, std::pair{ "sOwnBodyMaleModel", &ownBodyMaleModel } }) {
				char path[260]{};
				GetPrivateProfileStringA("Break", key, "", path, sizeof(path), kPath);
				*out = path;
				while (!out->empty() && (out->back() == ' ' || out->back() == '\t'))
					out->pop_back();
			}
		}

		// the menu's values into the INI (comments in the file are kept: only the values change)
		bool Save()
		{
			bool ok = true;
			for (auto& e : Table()) {
				std::string v;
				switch (e.type) {
				case Type::kBool:
					v = *static_cast<bool*>(e.ptr) ? "1" : "0";
					break;
				case Type::kInt:
					v = std::to_string(*static_cast<int*>(e.ptr));
					break;
				case Type::kKey:
					v = std::format("0x{:02X}", *static_cast<int*>(e.ptr));
					break;
				case Type::kFloat:
					v = std::format("{:.3g}", *static_cast<float*>(e.ptr));
					break;
				}
				ok = WritePrivateProfileStringA(e.section, e.key, v.c_str(), kPath) && ok;
			}
			ok = WritePrivateProfileStringA("General", "sLanguage", language.c_str(), kPath) && ok;
			return ok;
		}
	};
}
