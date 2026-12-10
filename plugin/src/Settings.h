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
		bool  shaderInject = true;
		bool  keepFollowers = true;      // co-save: the player's pieces always, followers' too if set
		bool  notifyFollowers = true;    // a message when a follower's piece breaks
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
		float cutDistance = 2500.0f;     // enemies farther than this are cut when they come closer (0 = always)
		int   maxCutActors = 12;         // at most this many enemies cut at once (player and followers always; 0 = no limit)
		float frameBudgetMs = 4.0f;      // cuts shown again each second: at most this much work, the rest waits a second
		bool  excludeHairJewellery = true;  // hair, amulets, rings, circlets, ears never wear down or break
		bool  preloadWorn = true;           // the worn meshes of the player and followers are read in advance
		bool  firstPersonFollows = true;  // first person takes off only the zones that came off in third person
		bool  firstPersonWelded = true;   // 0.8.8: in first person, a plate gone in third person with no separate part there is cut welded
		bool  cutPhysicsParts = true;      // HDT-SMP / FSMP armours are cut and dented too (0 = wear and destruction only)
		bool  remorphKeepOriginal = true;  // a new partition from another mod (body morphs): keep our triangles, take its vertices
		float coverRadius = 6.0f;        // a part comes off only with something under it: within this distance (units)
		float coverMin = 0.5f;           // ... for this share of its vertices
		bool  weldedPlates = true;       // 0.9.2: a pauldron welded to the rest is cut out where skin is right under it
		bool  ownBody = true;            // 0.9.4: where the armour has no skin, the actor's own body is shown in place of the part
		bool  underBody = false;         // option: a one-layer gauntlet/boot side comes off and the actor's own hand/foot shows
		// [Pieces] the whole piece: damaged at 50, destroyed at 100
		bool  destroyPieces = true;
		bool  destroyBody = true;        // the cuirass too (else it stops at "damaged")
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
		float elementWear = 1.0f;        // x the wear fire, frost and lightning do to pieces
		float hotColdMult = 1.35f;       // x the force of blows on metal heated, or metal and leather frozen, in the last 8 s
		bool  scorchMarks = false;       // darkened marks: needs vertex colours added to most models (off until seen in game)
		// [Enchanted] 0.15.2
		bool  enchantWard = true;        // a piece's resistances protect the piece itself from spells
		float enchantFloor = 0.5f;       // share of them it keeps for itself just before it is destroyed
		float enchantCap = 0.85f;        // never more than this is stopped
		float enchantPersonal = 0.25f;   // share of the wearer's other resistances that counts for the piece
		float enchantSturdier = 0.2f;    // any enchanted piece suffers this much less
		float withLocationalDamage = 1.0f;  // with Locational Damage AE loaded: our extra damage is scaled by this (stacking)
		bool  locationalDamageFound = false;  // set at start-up, not in the INI
		// [Repair]
		bool  repairAtArmorTable = true;
		bool  repairAtForge = true;
		int   materialPerBroken = 2;     // a broken-off pauldron
		int   materialPerDamaged = 1;    // a damaged pauldron (50 and more)
		int   materialPerDestroyed = 3;  // a destroyed piece
		int   materialPerDamagedPiece = 1;  // a damaged piece (50 and more)
		bool  repairFollowers = true;    // followers near the bench too (the player pays)
		float repairFollowerRange = 1500.0f;
		// [Wear] / [Marks]: the fine marks, Community Shaders only
		float powerMult = 1.8f;
		float blockedMult = 0.3f;
		float wearPerHit = 0.06f;
		float hitRadius = 7.0f;
		float dentDepth = 0.6f;
		float scratch = 1.0f;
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
		float localDepth = 2.0f;       // units, the deepest dent
		float localToughness = 1.0f;   // x the blows a place takes before a piece comes off
		float localChunk = 1.0f;       // x the size of what comes off
		float localWholeMult = 0.4f;   // the whole piece wears down this much as fast as without local damage
		float localZoneMult = 0.5f;    // ... and whole parts (pauldrons, tassets)
		float localMaxGone = 0.45f;    // destroyed when this share of its surface is off
		int   localMaxBlows = 48;      // remembered per piece; beyond, the nearest two become one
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
		// [Feel] 0.14.0
		bool  hangingParts = true;     // pauldrons and tassets hang askew before they fall
		float hangFrom = 60.0f;        // their wear from which they do
		bool  materialSounds = true;   // what breaks and lands sounds like its material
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
		float smithPrice = 0.3f;      // x the piece's value, by its wear
		float smithRange = 400.0f;    // the blacksmith within this distance (units)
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
				{ "General", "bShaderInject", T::kBool, &shaderInject, 0, 1, "Fine marks (Community Shaders)", "Read at start-up only. Ignored without Community Shaders." },

				{ "Pieces", "bDestroyPieces", T::kBool, &destroyPieces, 0, 1, "Pieces can be destroyed", "At 100 a piece falls off and cannot be worn until repaired" },
				{ "Pieces", "bDestroyBody", T::kBool, &destroyBody, 0, 1, "The cuirass can be destroyed too", "Off: the cuirass stops at 'damaged'" },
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
				{ "Break", "bExcludeHairJewellery", T::kBool, &excludeHairJewellery, 0, 1, "Hair and jewellery never break", "Pieces worn only on hair, amulet, ring, circlet or ear slots: no wear, no cut, no tear, no chip" },
				{ "Break", "bPreloadWorn", T::kBool, &preloadWorn, 0, 1, "Read worn meshes in advance", "What you and your followers wear is read outside combat, two meshes a second, so the first blow costs less" },
				{ "Break", "bFirstPersonFollows", T::kBool, &firstPersonFollows, 0, 1, "First person follows third person", "In first person, a zone comes off only if it really came off on the third-person piece" },
				{ "Break", "bFirstPersonWelded", T::kBool, &firstPersonWelded, 0, 1, "First person: welded plates too", "In first person, a pauldron or arm plate gone in third person but welded to the first-person mesh is cut out with a jagged edge (else it stays on your arms)" },
				{ "Break", "bCutPhysicsParts", T::kBool, &cutPhysicsParts, 0, 1, "Physics armours (HDT-SMP) break too", "Off: armours with HDT-SMP/FSMP physics only wear down and get destroyed, nothing comes off or gets dented" },
				{ "Break", "bRemorphKeepOriginal", T::kBool, &remorphKeepOriginal, 0, 1, "Body morphs: keep our complete original", "When RaceMenu/OBody gives a cut piece a new shape: take its shape, keep our triangles and take our dents out (else the repair could not bring the part back)" },
				{ "Break", "fCoverRadius", T::kFloat, &coverRadius, 1, 20, "Part: something under it within", "Advanced, game units. A part with nothing under it never comes off (the hand would vanish)" },
				{ "Break", "fCoverMin", T::kFloat, &coverMin, 0, 1, "Part: share of it covered", "Advanced" },
				{ "Break", "bOwnBody", T::kBool, &ownBody, 0, 1, "Show the real body where the armour has none", "Sleeves, greaves and pauldrons with nothing under them can come off: the arm or leg of the wearer is added" },
				{ "Break", "bUnderBody", T::kBool, &underBody, 0, 1, "Show the hand / foot under a broken gauntlet / boot", "Experimental: the actor's own hands or feet (its skin) are shown, so one side of a one-layer gauntlet or boot can break off" },
				{ "Break", "bWeldedPlates", T::kBool, &weldedPlates, 0, 1, "Also break welded pauldrons", "Metal and leather: a pauldron that is one with the rest of the mesh is cut out, only where the skin is right under it" },

				{ "Protection", "fBareDamageMult", T::kFloat, &bareDamageMult, 1, 3, "Bare shoulder: damage taken", "x damage on a shoulder whose pauldron broke off. Stacks with locational damage mods" },
				{ "Protection", "fWithLocationalDamage", T::kFloat, &withLocationalDamage, 0, 1, "With Locational Damage AE: our extra damage x", "Its head x2 / limbs x0.75 stack with ours. 1 = keep ours whole, 0 = leave the extra damage to it" },
				{ "Protection", "fRatingLoss", T::kFloat, &ratingLoss, 0, 1, "Worn pieces lose armour rating", "The number shown in the inventory goes down with their wear: this share of it just before they are destroyed. Nothing is kept in the save. 0 = off" },
				{ "Enchanted", "bWard", T::kBool, &enchantWard, 0, 1, "Resistances protect the piece", "A piece enchanted against fire burns less, and so on (frost, lightning, poison for acid, magic for all)" },
				{ "Enchanted", "fWardFloor", T::kFloat, &enchantFloor, 0, 1, "Resistance kept when worn out", "The more worn the piece, the less it protects itself; never under this share. What it gives you stays whole" },
				{ "Enchanted", "fWardCap", T::kFloat, &enchantCap, 0, 1, "Stopped at most", "0.85 = 15 % of a spell always gets to the piece" },
				{ "Enchanted", "fPersonal", T::kFloat, &enchantPersonal, 0, 1, "Your own resistance counts", "Race, potions, other pieces: this share of it" },
				{ "Enchanted", "fSturdier", T::kFloat, &enchantSturdier, 0, 0.9f, "Enchanted pieces are sturdier", "This much less from every blow and spell" },
				{ "Magic", "bSpells", T::kBool, &spells, 0, 1, "Spells damage armour", "Fire burns holes in cloth, fur and leather; acid eats everything, metal too; stone strikes as a mace; hot metal dents more easily, frozen metal and leather break sooner, for 8 seconds" },
				{ "Magic", "fElementWear", T::kFloat, &elementWear, 0, 5, "Spells: wear", "x. A spell alone never destroys a piece" },
				{ "Magic", "fHotColdMult", T::kFloat, &hotColdMult, 1, 3, "Hot or frozen armour: blows", "x the force of blows" },
				{ "Magic", "bScorchMarks", T::kBool, &scorchMarks, 0, 1, "Scorch marks", "Trial: blackened cloth, browned metal, marks of lightning. Colours are added to the models" },
				{ "Protection", "fWornProtectionLoss", T::kFloat, &wornProtectionLoss, 0, 1, "Worn-down piece: extra damage", "Only if the armour rating above is off or not followed by the game. Blows on a piece do up to this much more as it wears down (0.2 = +20% just before it breaks). 0 = off" },

				{ "Repair", "bAtArmorTable", T::kBool, &repairAtArmorTable, 0, 1, "Repair at the armour table", "Pays with the armour's own material" },
				{ "Repair", "bAtForge", T::kBool, &repairAtForge, 0, 1, "Repair at the forge", "" },
				{ "Repair", "iMaterialPerBroken", T::kInt, &materialPerBroken, 0, 10, "Broken pauldron costs", "units of material" },
				{ "Repair", "iMaterialPerDamaged", T::kInt, &materialPerDamaged, 0, 10, "Damaged pauldron costs", "" },
				{ "Repair", "iMaterialPerDestroyed", T::kInt, &materialPerDestroyed, 0, 10, "Destroyed piece costs", "" },
				{ "Repair", "iMaterialPerDamagedPiece", T::kInt, &materialPerDamagedPiece, 0, 10, "Damaged piece costs", "" },
				{ "Repair", "bFollowers", T::kBool, &repairFollowers, 0, 1, "Repair followers' pieces too", "Followers near the bench; you pay. A destroyed piece is put back on" },
				{ "Repair", "fFollowerRange", T::kFloat, &repairFollowerRange, 200, 5000, "Followers within", "Game units from you" },

				{ "Wear", "fPowerAttackMult", T::kFloat, &powerMult, 1, 5, "Power attacks do", "x damage to armour" },
				{ "Wear", "fBlockedMult", T::kFloat, &blockedMult, 0, 1, "Blocked blows do", "x damage to armour" },
				{ "Wear", "fWearPerHit", T::kFloat, &wearPerHit, 0, 0.5f, "Fine marks: wear per blow", "Community Shaders only" },

				{ "Local", "bEnabled", T::kBool, &localDamage, 0, 1, "Damage where the blow lands", "Only the place struck suffers: metal is dented, split, then a piece comes off; cloth and leather are cut and torn. Off: the dents and tears of 0.9" },
				{ "Local", "fDepth", T::kFloat, &localDepth, 0, 4, "Dents: depth", "Game units, metal" },
				{ "Local", "fToughness", T::kFloat, &localToughness, 0.2f, 5, "Blows before a piece comes off", "x; 1 = about 5 plain blows on the same place of a metal plate, 3 on cloth" },
				{ "Local", "fPieceSize", T::kFloat, &localChunk, 0.3f, 2, "Size of what comes off", "x" },
				{ "Local", "fWholeMult", T::kFloat, &localWholeMult, 0, 1, "Whole piece: wear", "x; the piece as a whole wears down slower, since it breaks place by place" },
				{ "Local", "fPartMult", T::kFloat, &localZoneMult, 0, 1, "Whole parts (pauldrons...): wear", "x" },
				{ "Local", "fMaxGone", T::kFloat, &localMaxGone, 0.05f, 1, "Destroyed when this share is gone", "Of the piece's surface" },
				{ "Local", "iMaxBlows", T::kInt, &localMaxBlows, 8, 128, "Blows remembered per piece", "Beyond, the two nearest become one" },
				{ "Local", "iTestWeapon", T::kInt, &testWeapon, 0, 8, "Test key strikes with", "0 = six blows of each in turn, 1 = mace, 2 = blade, 3 = arrow, 4 = fire, 5 = frost, 6 = lightning, 7 = acid, 8 = stone" },
				{ "WeaponWear", "bWeapons", T::kBool, &weaponWear, 0, 1, "Weapons wear down", "Melee weapons: nicks on the edge, by what they strike. Never artifacts, unique, quest or bound weapons" },
				{ "WeaponWear", "bSnap", T::kBool, &weaponBreak, 0, 1, "Weapons can snap", "At 100: the far end falls, the rest stays in hand, weaker, until a forge mends it. The item is never lost" },
				{ "WeaponWear", "bEnemyWeapons", T::kBool, &weaponEnemies, 0, 1, "Enemies' weapons too", "Looted, they are whole" },
				{ "WeaponWear", "fWeaponPerHit", T::kFloat, &weaponPerHit, 0, 5, "Wear per blow given", "x1.5 on plate, x1.8 on a shield or a weapon, x0.5 on leather, x0.2 or less on cloth and skin. Better metals and Smithing last longer" },
				{ "WeaponWear", "fEnemyMult", T::kFloat, &weaponEnemyMult, 0, 10, "Enemies' weapons: wear", "x" },
				{ "WeaponWear", "fWornLoss", T::kFloat, &weaponWornLoss, 0, 0.9f, "Worn weapon: damage lost", "Just before it snaps. Not applied with Simple Degradation, which already does it" },
				{ "WeaponWear", "fSnappedDamage", T::kFloat, &weaponBrokenDamage, 0.05f, 1, "Snapped weapon: damage left", "x. Needs Core Impact Framework" },
				{ "WeaponWear", "iMaterialWorn", T::kInt, &weaponMaterialWorn, 0, 10, "Worn weapon costs", "units of material, at the grindstone or the forge; free under 50" },
				{ "WeaponWear", "iMaterialSnapped", T::kInt, &weaponMaterialBroken, 0, 10, "Snapped weapon costs", "units of material, at the forge" },
				{ "Feel", "bHangingParts", T::kBool, &hangingParts, 0, 1, "Pauldrons hang before they fall", "A strap gives first: the pauldron or tasset hangs askew. Only parts that are separate in the model" },
				{ "Feel", "fHangFrom", T::kFloat, &hangFrom, 10, 99, "They hang from wear", "The part falls at 100" },
				{ "Feel", "bMaterialSounds", T::kBool, &materialSounds, 0, 1, "Sounds by material", "What breaks off and lands: metal, wood, leather, cloth. The sound of the blow itself is left to the game and your other mods" },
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
				{ "Repair", "bSmith", T::kBool, &smithRepair, 0, 1, "Repair by a blacksmith", "Menu button: a blacksmith near you mends everything for gold" },
				{ "Repair", "fSmithPrice", T::kFloat, &smithPrice, 0, 2, "Blacksmith: price", "x the piece's value, by its wear (+10 % of it per part that came off)" },
				{ "Repair", "fSmithRange", T::kFloat, &smithRange, 50, 3000, "Blacksmith: within", "Game units" },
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
				// 0.15.5 "More damage" (his wish, 10/12): every part wears 2.5 x faster, pieces come off in about 2 blows on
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
			return ok;
		}
	};
}
