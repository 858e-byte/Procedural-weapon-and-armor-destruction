# Procedural Armor Destruction 0.37.1 — version de test

(Documentation complète du projet : `DOCUMENTATION.md` à la racine du dossier du projet.)

Les coups sur une épaule usent l'épaulière ; à 100 elle **casse et tombe au sol**. Ça marche **sans Community Shaders** : le plugin retire les triangles de la plaque sur l'armure portée, pour n'importe quelle armure.
**Depuis la 0.9.5** : jamais de membre invisible ; si une partie n'a rien dessous, ton vrai bras ou ta vraie jambe est montré à sa place. **Depuis la 0.9.2** : les épaulières soudées (armure de peau, fourrure) sont découpées. **Touches** : F8 = coup d'essai, zone après zone ; Maj + F8 = tout réparer.
Cases cochées `[x]` : vues bonnes en jeu par toi.
Avec Community Shaders, en plus (facultatif) : des marques fines là où tombent les coups.
**Nouveau en 0.7.1** : les **réglages du menu en français** ; la main/le pied du corps de dessous a la **teinte de peau** de l'acteur ; un **éclat** qui part tombe au sol, fait son bruit et est annoncé (« Casque de fer : un morceau s'en détache ! ») ; **compatibilité** : on ne touche plus jamais au mesh d'un mort (Flesh and Steel coupe les cadavres), Locational Damage AE est détecté (réglage `fWithLocationalDamage`) ; la réparation suit les recettes de **CCOR** (vérifié hors du jeu : `plugin\work\reparation_ccor.md`).
**Déjà en 0.7** (points 13 à 21) : vue à la **première personne** (casse et bosses aussi sur tes bras en vue subjective) ; ta pièce détruite (et celle d'un compagnon) **tombe au sol en vrai objet**, à ramasser puis réparer ; **son** de la pièce quand elle casse ; l'usure tient compte aussi de l'**indice d'armure** de la pièce et du **niveau** du porteur ; **déchirures** du tissu et du cuir (trous là où il y a la peau dessous) ; **éclats** (bandes de visière, cornes, ornements) ; messages et menu **en français** ; deux essais désactivés par défaut : **corps de dessous** (main/pied sous un gantelet/une botte cassé·e d'un côté) et **decals du jeu**.
**Déjà en 0.6.1** : l'établi répare aussi les pièces des **compagnons** proches (tu paies ; une pièce détruite est remise sur eux) ; la lecture des meshes est gardée en mémoire (un coup coûte moins) et le journal dit combien de millisecondes prend chaque mise à jour ; les ennemis qui ne sont plus autour de toi sont oubliés.
**Déjà en 0.6** : **toutes les parties** peuvent casser seules, à gauche et à droite : épaulières, plaques de bras, tassettes, genouillères et plaques de jambes — à condition qu'il reste quelque chose dessous dans la même armure (sinon la main, le pied ou le bras disparaîtraient : un gantelet qui EST la main reste entier, il se détruit d'un bloc). **Bosses** sans Community Shaders : le mesh est enfoncé là où tombent les coups (métal, cuir moitié moins, jamais le tissu), gardées dans la sauvegarde. (Épaulières soudées : voir 0.9.2.) Aperçus de tout ça sur tes armures, hors du jeu : `plugin\work\preview\*.png`.
**Déjà en 0.5** : les **boucliers** s'usent quand ils parent (la compétence Parade les protège) et tombent quand ils sont détruits ; une **pièce usée protège moins** là où elle couvre (jusqu'à +20 % de dégâts juste avant de casser). Un coup paré au bouclier n'use plus l'armure derrière.
**Déjà en 0.4** : **toutes les pièces** (cuirasse, casque, gantelets, bottes) s'usent sous les coups : à 50 « damaged », à 100 **détruite** — elle tombe au sol et ne peut plus être portée avant réparation (celle d'un ennemi disparaît : rien à piller). L'usure dépend du coup, du matériau (tissu > cuir > métal) et de la compétence d'armure du porteur. **Menu en jeu** avec SKSE Menu Framework : état de tes pièces, coups de test, tous les réglages, bouton pour les enregistrer.
**Déjà en 0.3** : l'état est **gardé dans la sauvegarde** (joueur et compagnons ; les ennemis sont oubliés) ; un coup sur une **épaule nue** fait plus de dégâts (×1,25 par défaut) ; l'**établi d'armurier** ou la **forge** répare, en payant avec le matériau de l'armure (lingot de fer pour le fer…).

## Il faut
- SKSE, Address Library
- Core Impact Framework (pour les coups en combat ; sans lui, seules les touches de test marchent)
- Community Shaders : **non** (seulement pour les marques fines)
- SKSE Menu Framework : facultatif (sans lui, tout se règle dans l'INI) — tu l'as (3.5)

## Installation
Installer le zip avec Vortex (à la place de l'ancienne version) ; **écraser l'INI** (il a de nouvelles sections). Si tu as Community Shaders et veux les marques fines : vider son cache de shaders.

## Essai 0.37.1 — les tenues en plusieurs pièces se percent
1. TIWOBA Dawnguard complète, tout réparé : feu, puis coups d'épée. Abs Long s'ouvre et montre la peau ou la pièce dessous.
2. Apprentice complète : Stockings, Skirt, Sleeves et Corset s'ouvrent aussi. Les gants peuvent rester fermés.
3. Regarder de face et de côté : aucun trou sur le vide, aucune peau en double.
4. Enlever la pièce du corps, puis la remettre : les trous restent corrects.
5. Une armure d'un seul bloc : comme avant.
Si quelque chose cloche : le journal avant de relancer le jeu, lignes « under: » et « local: ».

## Essai 0.37.0 — le kit répare la pièce choisie
1. Abîmer une armure, un vêtement et une arme. Activer le kit, « Réparer une pièce » : les trois catégories sont là, avec le bon nombre.
2. Choisir une pièce : son usure et son prix s'affichent. La réparer : elle seule est réparée, le matériau est pris, puis la liste revient.
3. Sans le matériau : la fenêtre le dit et ne propose que « Retour ».
4. Plus de 5 pièces abîmées : le bouton « Suite » montre les autres. Tout le texte tient dans la fenêtre.
Si quelque chose cloche : le journal, lignes « kit: ».

## Essai 0.36.4 — RaceMenu, OBody et le cou
1. Abîmer le Fur Kilt jusqu'à la ruine, puis essayer plusieurs corps dans OBody, vite : le jeu ne plante pas, l'armure reste abîmée et suit le corps.
2. Homme au poids 0,75, armure en ruine : plus de trait au cou.

## Essai 0.36.3 — armures à physique, et TrueArmor avec Equipment Durability
1. Case « Armures à physique (HDT-SMP) : elles cassent aussi » décochée : porter Dawnguard Abs Long A, prendre des coups. Elle ne se troue pas ; à 100, elle tombe entière.
2. La recocher : elle s'abîme comme avant.

## Essai 0.36.2 — le kit se place
1. Inventaire, Divers : cliquer sur le kit. Il apparaît devant toi ; Activer (E) le pose, Dégainer (R) le remet dans le sac.
2. Ou le déposer : il se déplie devant toi quand l'inventaire se ferme.
3. L'activer : Réparer, Déplacer, Reprendre.

## Essai 0.36.1 — le rebond du corps
1. Menu, « Rebond du corps sous l'armure » (« Body bounce under the armour ») : choisir 3. Ou dans l'INI : `iBodyBounce=3`.
2. Abîmer une armure de torse, courir et sauter : le corps bouge dans les trous et ne traverse plus les plaques qui restent.
3. Au départ c'est 1 : rien ne change.

## Essai 0.36.0 — le kit au sol
1. Charger la partie : les anciens kits deviennent des nouveaux, rangés dans Divers.
2. Sol plat : déposer le kit. Il apparaît devant toi. L'activer : Réparer, Déplacer, Reprendre, Laisser.

## Essai 0.35.5 — le kit ne refuse plus
Utiliser le kit sur un sol plat : tu t'agenouilles. Ensuite, l'essai de la 0.35.4 ci-dessous.

## Essai 0.35.4 — ton vrai bouclier et ta vraie arme
Porter un bouclier et une épée abîmés, puis utiliser le kit : ce sont eux, avec leurs trous, qu'on voit sur l'enclume. Voix : pack 0.35.0.

## Essai 0.35.3 — bouclier et épée brisée bien posés
Même essai que la 0.35.2 ci-dessous. En plus : la main gauche tient le bois du bouclier, pas sa bosse.

## Essai 0.35.2 — épée et bouclier
Abîmer un bouclier et une épée, puis utiliser le kit : le marteau sur le bouclier, puis la pierre sur l'épée, sans se relever. Le bouclier quitte le bras pendant le travail et revient après. Voix : pack 0.35.0.

## Essai 0.35.1 — le kit agrandi
Enclume une fois et demie plus grande, gestes refaits. Même essai que la 0.35.0 ci-dessous ; regarder en plus que les mains arrivent bien sur l'enclume. Voix : garder le pack 0.35.0.

## Essai 0.35.0 — le kit de réparation
Installer tout le zip (DLL, .esp, modèles, textures, animations). Il faut Open Animation Replacer pour nos gestes. Pas de cache de shaders à vider.
1. Fabriquer un « Field Repair Kit » à une forge (3 lingots de fer, 1 cuir, 2 lanières, 1 bois), ou utiliser une ancienne poudre : elle est devenue un kit.
2. S'abîmer avec F8, garder un lingot de fer et une lanière, se mettre sur un sol plat, utiliser le kit depuis l'inventaire.
3. Regarder : l'outil est-il dans la main, tombe-t-il sur la pièce, les étincelles et le bruit viennent-ils au bon moment, le kit est-il bien devant toi ?
4. Se faire frapper pendant le travail : il s'arrête, rien n'est payé.
Si quelque chose cloche : le journal, lignes « kit: ». Pour revenir à la réparation immédiate : menu, « Repair kit: kneel and work » décoché. Détail : `DOCUMENTATION.md` section 109.

## Essai 0.34.0 — les bandits parlent de ce que tu leur casses
1. Contre des bandits : casse un casque, une épaulière, un bouclier ou une arme. Celui qui la perd en parle. Au plus une phrase toutes les 15 secondes (menu, réactions, « Reactions in combat: seconds between two »).
2. Leurs voix sont dans le nouveau zip de voix (section 109).
Installer tout le zip (le fichier .esp a changé). Pas de cache de shaders à vider. Détail : `DOCUMENTATION.md` section 108.

## Essai 0.33.1 — changer de corps dans RaceMenu
Armure abîmée sur toi, passer du corps UBE au corps 3BA, puis revenir : pas de plantage, et le bon corps dans les trous. Le reste : essai 0.33.0.

## Essai 0.33.0 — bandits déjà usés, bouts isolés, RaceMenu
1. Fur, Hide ou Leather Armor en ruine : plus de petits bouts seuls au milieu de la peau.
2. `showracemenu` avec l'armure abîmée : le corps reste visible dans le menu.
3. Une armure mise en ruine : le chiffre d'armure baisse tout de suite dans l'inventaire.
4. Menu, réglages des armures, « Bandits à l'armure déjà abîmée » à 100, puis un camp de bandits. 0 = aucun (au départ).
Écraser l'INI ; pas de cache de shaders à vider. Détail : `DOCUMENTATION.md` section 106.

## Essai 0.32.7 — le corps reste, et il n'y en a qu'un
Menu « Settings: armour », section « Parts », liste « Body under the armour » : 1 (là où une partie manque) ou 2 (le corps entier).
1. Hide Armor puis Dragonplate Armor abîmées, avec la 1 puis la 2 : mettre et ôter le casque et les gants. Le corps revient tout seul en une seconde au plus.
2. `showracemenu` avec l'armure abîmée, puis le fermer : le corps est là.
3. Avec la 1 : une seule poitrine, plus de bout translucide.
Écraser l'INI ; pas de cache de shaders à vider. Détail : `DOCUMENTATION.md` section 104.

## Essai 0.32.6 — Dynamic Helmet Hair, sa version de test
Avec « Dynamic Helmet Hair v1.3.8_Test2 ». Le journal dit « asked for each actor (DHH_IsHandlingActor) » au premier casque abîmé.
1. Casque ouvert usé jusqu'à se fendre, sur toi : les cheveux se réajustent (« left to Dynamic Helmet Hair »), sans la ligne « told to fit the hair again ». Réparé : cheveux rangés.
2. Un compagnon, PNJ désactivés dans son mod : c'est le nôtre qui range les cheveux (« tucked »). Réactiver en pleine partie : « left to Dynamic Helmet Hair » en une ou deux secondes, cheveux normaux.
3. Un casque fermé fendu : toujours le nôtre (« tucked »).
En cas de défaut : garder `DynamicHelmetHair.log` avec notre journal, et une capture.

## Essai 0.32.5 — corps entier stable
Menu « Settings: armour », section « Parts » : cocher « Whole body, the armour's own body hidden » (le zip remet l'INI à 0). Puis Dragonplate, Steel, Hide, Fur Armor abîmées : le corps ne disparaît plus (plus besoin de déséquiper) et ne ralentit pas à chaque coup. Facultatif : « Real body bounces under armours that do not » sur une armure du jeu de base. Détail : `DOCUMENTATION.md` section 102.

## Essai 0.32.4 — le cou avec la 3
« How the real body is shown » sur 3 : l'Iron Reinforced Armor abîmée, regardée d'en bas et de profil : le cou rejoint la tête, plus de tête qui flotte ; l'Ebony Armor abîmée : le visage reste. Écraser l'INI suffit. Détail : `DOCUMENTATION.md` section 100.

## Essai 0.32.3 — trois façons de montrer le corps
Menu, page « Settings: armour », section « Parts », réglage « How the real body is shown » : 1, 2 ou 3 (« Show the real body where the armour has none » coché). Pour chaque valeur : Shift+F8, puis F8 sur la poitrine, et regarder en marchant et en sautant. 1 : la copie là où une partie est partie, le corps de l'armure reste. 2 : un corps porté façon KSAB, sans le corps de l'armure (UBE compris). 3 : la copie de tout ton corps, sans le corps de l'armure. Écraser l'INI suffit. Détail : `DOCUMENTATION.md` section 99.

## Essai 0.32.2 — plus de vides sur UBE
La Fur Kilt et la robe noble impériale UBE abîmées avec F8, puis en marchant et en sautant : la peau montrée dans les trous reste entière, sans vide, et bouge avec la tenue. Écraser l'INI suffit (l'ESP ne change pas). Détail : `DOCUMENTATION.md` section 98.

## Essai 0.32.1 — les pièces tombent de nouveau
Écraser l'INI (`bOwnBody=1`). Abîmer avec F8 l'Iron Reinforced Armor, puis une autre armure lourde : des plaques partent et ton corps se voit dessous, au lieu d'un plastron écrasé. La Fur Kilt sur 3BA : ses pièces partent aussi, un seul corps, qui bouge comme la fourrure (sans rebond, comme elle). Détail : `DOCUMENTATION.md` section 97.

## Essai 0.32.0 — les 15 améliorations
Écraser l'INI **et** `ProceduralArmorDestruction.esp` (deux enregistrements de plus). Pas de cache de Community Shaders à vider. Les cases : section 9 de `LISTE_DE_TESTS.md` (créatures, hache et dague, grincement, réparation à l'établi, réplique en conversation, cheveux sous un casque fendu, rapport ; le corps porté `iOwnBodyWay=2` en facultatif). Détail : `DOCUMENTATION.md` section 96.

## Essai 0.31.3 — mains restées, corps qui ne suit pas la physique
Cases 2.17 (des gants cassés ôtés : aucune main de trop sous les suivants) et 2.18 (avec `bOwnBody=1` : la Fur Kilt garde ses pièces là où le corps rebondirait). Détail : `DOCUMENTATION.md` section 95.

## Essai 0.31.2 — plus de corps ajouté
Installer le zip 0.31.2 (garder le pack de voix 0.31.1) et **écraser l'INI** (`bOwnBody=0`). Le journal dit « 0.31.2 loaded » et ne dit plus « own body: shown ». Case 2.16 de `LISTE_DE_TESTS.md`.

## Essai 0.31.1 — retours de deux joueurs
Cases 2.13 à 2.15 de `LISTE_DE_TESTS.md`.

## Essai 0.31.0 — les gens parlent de ce qui t'est arrivé
Installer les zips 0.31.2 (le mod et les voix) à la place des anciens ; écraser l'INI. Le journal dit « 0.31.2 loaded », « 1480 line(s) read », « 64 situation(s) of 64 ». À essayer : section 8 de `LISTE_DE_TESTS.md`.

## Essai 0.30.11 — les voix en une archive
1. Dans Vortex, **enlever le pack de voix 0.30.1**, puis installer les deux zips 0.30.11 (le mod et les voix). L'`.esp` doit rester activé. Le journal dit « 0.30.11 loaded ».
2. Armure abîmée près d'un garde, d'un marchand ou d'un compagnon : la voix s'entend et les lèvres bougent, comme avant. Le forgeron aussi.

## Essai 0.30.10 — le deuxième corps
1. **Deux corps** : OVR Rogue Asgard Main trouée, puis ôtée ou remplacée : il ne reste rien sur le personnage nu.
2. **Poignet** : un gantelet cassé, puis changer d'autres pièces : l'avant-bras reste là.
3. **Corps généreux** : Vin Armageddon trouée : moins de peau qui traverse aux hanches et aux fesses.
4. **SK Shinobi UBE** : elle continue de se déchirer après beaucoup de coups.

## Essai 0.30.9 — toutes les armures étudiées
1. **UBE** : une armure en ruine (daédrique, dorée…) : la peau est lisse partout, pas tirée à l'entrejambe.
2. **Casque de mod** à mèches, plumes ou ornements qui bougent : quand il se fend, la moitié part en entier, ornements compris.

## Essai 0.30.8 — forgeron et bouts invisibles
1. **Forgeron** : armure abîmée, assez d'or, la ligne de dialogue : l'or part, l'armure est réparée. Journal : « smith repair: … mended ».
2. **Bouts invisibles** : une armure en ruine, regardée de côté, d'en bas et de derrière : du corps partout, jamais le décor au travers.
3. **Poignet** : un gantelet cassé, puis changer une autre pièce : l'avant-bras reste là.

## Essai 0.30.7 — le corps en double avec la physique
Une armure légère trouée à la poitrine, sur un personnage 3BA avec physique : sauter et courir. Un seul corps se voit, il bouge avec le tissu. Journal : « own body: … bone(s) taken from the armour's own ».

## Essai 0.30.6 — Armour Zones 2.0.4
Seulement si ce mod est installé (une seule des deux archives, avec Precision ; avec TrueArmor : « Mesh Only »). « Mesh Only » ne change aucun dégât tel que livré : mettre `DamageGap = 1.5` dans `MaterialSystemArmory.ini` pour voir l'effet. Le journal dit « compat: Armour Zones found (its interface answers) », puis « read whole by it ». Frapper dans un trou : « struck in a hole of ». Frapper la peau nue d'une armure légère : l'armure ne s'use pas.

## Essai 0.30.5 — Dynamic Helmet Hair
Seulement si ce mod est installé. Un casque ouvert (qui laisse voir le visage) usé jusqu'à se fendre : les cheveux reviennent du côté ouvert en une ou deux secondes. Journal : « Dynamic Helmet Hair told to fit the hair again ». Réparé : les cheveux sont de nouveau rangés dessous.

## Essai 0.30.4 — griffes, fléaux et fouets
**Installe seulement le zip 0.31.2** (il contient tout). Écraser l'INI. Le journal dit « 0.31.2 loaded », puis « boned: … » quand une de ces armes s'use.
1. Une **griffe** (Animated Armoury) : des ébréchures sur la lame ; à 100, le bout tombe.
2. Un **fléau** (Flailin Around) : la tête s'ébrèche ; à 100, la chaîne casse et la tête tombe.
3. Un **fouet** : à 100, la lanière casse. Après, rien de bizarre qui flotte ou s'étire.
4. Réparer à la forge : l'arme est entière de nouveau.

## Essai 0.30.3 — le torse sous un plastron fendu
Installe le zip 0.30.3 à la place de la 0.30.2, écrase l'INI. Le journal dit « 0.30.3 loaded ».
1. Iron Reinforced Armor (homme), l'user jusqu'à la ruine : la moitié du plastron tombe et le torse est entier dessous, sans tache noire ni vide.
2. SK Shinobi 3BA : toujours bon.
3. Une **hache de guerre d'acier** ou un **marteau daédrique**, usé en frappant : des ébréchures se voient. Le journal dit « its model is made … times its size ».

## Essai 0.30.2 — la peau ne perce plus le tissu
**Installe seulement le zip 0.30.2** (il contient la 0.30.1 et la 0.30.0) et garde le pack de voix 0.30.1. Écraser l'INI. Le journal dit « 0.30.2 loaded ».
1. Une armure faite pour un corps 3BA (Somewhere in Between : l'armure de cuir), une vingtaine de coups : la peau se voit dans les trous seulement, pas d'éclats de peau ailleurs ni de lambeaux isolés.
   Et **ELLE SK Shinobi (3BA)**, celle du joueur à la vidéo : coups dans le dos (short), puis courir : rien ne dépasse du short aux fesses.
2. Dans ces trous : de la peau, pas du vide.
3. Une armure du jeu de base (fer, acier) : comme avant.

## Essai 0.30.1 — la bonne pièce à l'établi, mods compatibles
À faire en même temps que l'essai 0.30.0 juste en dessous : **installe seulement le zip 0.30.2**, il contient tout. Écraser l'INI, activer l'`.esp`. Le journal dit « 0.30.2 loaded ».
1. **Deux pièces pareilles** : avoir deux fois la même armure, les deux portées puis abîmées (F8), une plus que l'autre. À l'établi, choisir la ligne de celle que tu **ne portes pas** → « Améliorer » : c'est elle qui est réparée, pas l'autre. Pareil à la meule avec deux épées.
2. **Une abîmée, une neuve** : choisir la neuve → le jeu l'améliore, sans réparer l'abîmée.
3. **Une seule pièce abîmée** : « Améliorer » la répare comme avant.
4. **Accuracy et Accurate Projectile Collision** (installés chez toi) : le journal dit « compat: Accuracy found… Accurate Projectile Collision found ». Tirer quelques flèches : les marques arrivent là où la flèche touche.
5. **Le regard** : quand quelqu'un fait une remarque sur ton armure, il tourne la tête vers toi.
Si tu ne veux pas installer TrueArmor ni EquipmentDurabilitySystem, rien à essayer pour eux.

## Essai 0.30.0 — réactions des gens, offre du forgeron, poudre de réparation, lambeaux de loup-garou
Construite le 18/12 vers 03 h 59, pendant ton sommeil ; rien n'est vu en jeu. Installer `plugin\dist\ProceduralArmorDestruction_0.30.1.zip` avec « Replace » et **écraser l'INI** (nouvelles sections `[React]`, réglages `[Pieces]` et `[Repair]`). Le zip contient maintenant **`ProceduralArmorDestruction.esp`** (petit, marqué ESL : aucune place dans l'ordre de chargement) : l'activer dans Vortex. Pas de cache de shaders à vider (shader inchangé depuis la 0.29.5). Le journal dit « 0.30.1 loaded » et une ligne « react: SkyPrompt answered… » (tu as SkyPrompt).
1. **Prix du forgeron** : abîmer une pièce enchantée (F8), aller voir un forgeron, menu → « Faire réparer par un forgeron ». Le prix ne compte plus l'enchantement et ne passe pas 300 pièces d'or par pièce (`fSmithMax`).
2. **Le forgeron par dialogue** (0.30.1, à la place de la touche G) : armure abîmée, parler à un forgeron. Une ligne « Peux-tu réparer mon armure ? (N pièces d'or) » (en anglais si le jeu est en anglais). La choisir : il répond, l'or part, tout est réparé. Sans assez d'or : il dit de revenir. Rien d'abîmé : pas de ligne. Journal : « react: ProceduralArmorDestruction.esp: the line at blacksmiths found, 30 reaction(s) of 30 », puis « … was asked to mend by dialogue ».
3. **Réactions** : armure abîmée à plus de la moitié, ou une partie arrachée, ou en ruine ; passer près de gardes, d'un forgeron, d'un marchand, de ton compagnon, de gens en ville. Une phrase s'affiche avec leur nom (au plus une toutes les 45 s, la même personne pas avant 10 min). Réglages : page « Settings: general », section « Reactions of the people around ». Journal : « react: <nom> (<rôle>) - React_… » si « Log every blow » est coché.
4. **Voix** (faites) : installe `plugin\dist\Procedural Weapon and Armor Destruction - Voices 0.30.1.zip` avec Vortex. Les gardes, forgerons, marchands et compagnons parlent alors (4 voix ; les autres types de voix empruntent la plus proche ; les enfants restent écrits ; les lèvres ne bougent pas). Sans le pack : les phrases restent écrites. Pour essayer le chemin du son : mettre n'importe quel `.wav` court dans `Data\Sound\PAD\Voice\Default\Male\react_guard_worn_1.wav` (ou `Female`) et se faire remarquer par un garde ; le journal dit « react: voice … » ou « … found but the game would not play it ».
5. **Poudre de réparation** : à une forge (catégorie des divers), 1 lingot de fer + 1 lanières de cuir + 1 poudre d'os → 2 « Repair Powder ». L'utiliser depuis l'inventaire (comme une potion) : tout ton équipement est réparé, message « La poudre de réparation remet en état… ». Elle soigne aussi 1 point de vie (le jeu veut un effet pour qu'on puisse la boire).
6. **Loup-garou / seigneur vampire** : avec une armure portée, se transformer. Au début de la transformation, chaque pièce portée prend 100 de dégâts : des parties s'arrachent et tombent, ou la pièce reste en ruine / tombe (« … part en lambeaux ! »). Au retour, elle reste abîmée : à réparer. Réglages : `bBeastShred`, `fBeastDamage`, `bBeastShield`. Journal : « beast: … changes - N worn piece(s) torn ».
7. **Corps sous les trous avec la physique** (joueur avec FSMP + 3BA : la peau dépassait du short abîmé) : un personnage 3BA avec physique, un vêtement troué aux fesses ou à la poitrine, courir. La peau sous le trou doit bouger avec le vêtement. Journal : « own body: … bone(s) taken from the armour's own » si la physique a ses propres os.
8. **TAWOBA** (si tu l'installes) : une pièce TAWOBA, quelques coups (F8) : l'armure se cabosse, la peau autour doit rester lisse. Si des bosses se voient sur la peau, une capture et dis-moi si Community Shaders est actif.
À me dire : ce qui marche ou pas, et le journal si quelque chose cloche (surtout 2, 5 et 6 : les trois touchent à des choses du jeu que je ne peux pas essayer hors du jeu).

## Essai 0.29.5 — Open Shaders et Rogue Shaders
Rien de neuf avec Community Shaders 2.0.6 : le journal dit « 0.29.5 loaded ». Open Shaders 2.27 : le journal dit « … Open Shaders' calibrated colour » ; vider son cache **depuis son menu en jeu** et désactiver « Enable Async ». Rogue Shaders 1.5.0 : rien à faire de spécial. Compilé hors du jeu : 60 variantes sur 60 sur cinq familles.

## Essai 0.29.4 — choisir la langue des textes
Écraser l'INI et le fichier FRENCH (nouvelles lignes). Le journal dit « 0.29.4 loaded » puis « text: language ENGLISH (the game's) ».
- Menu, page « Settings: general » : en haut, **« Language of the texts »**. Choisir **FRENCH** : les messages et les réglages passent en français tout de suite, et c'est enregistré (`sLanguage=FRENCH` dans l'INI). Les noms des pages changent au prochain lancement. Revenir à « The game's (ENGLISH) » remet l'anglais.
- Sans le menu : `sLanguage=FRENCH` dans `[General]` de l'INI donne la même chose au lancement.
- La première page du menu, « Status », se traduit aussi (« État »). Un « / » dans le nom d'une page devient « - » (SKSE Menu Framework en faisait un sous-menu).
- Caractères non latins dans le menu : activer la police dans SKSE Menu Framework (`[Fonts]` de `SKSEMenuFramework.ini` : `EnableCyrillic`, `EnableChinese` + `PrimaryFont = Futura Condensed (CN)`). Essayé le 16/12 : russe et chinois affichés.
- Demandé par un joueur chinois : la plupart gardent le jeu en anglais avec un patch de traduction, donc la langue du jeu ne dit pas quel fichier prendre.
- Le fichier de langue est lu par le mod lui-même : il marche aussi enregistré avec une marque d'octets (BOM) sur la ligne `[Text]`, ou en UTF-16 (avant, il était ignoré ou les caractères non latins perdus).

## Essai 0.29.3 — Bottled Shaders et Community Shaders Lite revérifiés
Rien à essayer de ton côté avec Community Shaders 2.0.6 : il ne change rien chez toi. Écraser l'INI si tu l'installes ; le journal dit « 0.29.3 loaded ».
- Community Shaders Lite : son Linear Lighting est un interrupteur du jeu, toujours « défini » pour le shader. La conversion des couleurs de la 0.28.0 s'y faisait donc toujours, même Linear Lighting éteint (marques trop claires dans ce cas). Elle suit maintenant son interrupteur, avec ses propres réglages (`colorGamma`, `vanillaDiffuseColorMult`). Le journal dit « Linear Lighting switched in game » sur Lite.
- Compilé hors du jeu sur Community Shaders 2.0.6, Bottled Shaders 2.0.14 et Community Shaders Lite : 12 variantes chacun, 36 sur 36, marques dans toutes les variantes d'armure, aucune dans le terrain et le visage.

## Essai 0.29.2 — chaque matière casse à sa façon
Écraser l'INI (le shader ne change pas depuis la 0.29.1 : si tu as déjà vidé le cache pour elle, inutile de recommencer). Le journal dit « 0.29.2 loaded ». Contient la 0.29.1, la 0.29.0 et la 0.28.2, jamais essayées. Cases : `LISTE_DE_TESTS.md`.
- Armes de verre, de stalhrim ou d'os : une fois et demie plus d'ébréchures, plus petites ; elles ne se tordent jamais ; à 100 la cassure est déchiquetée et le bout tombe en 3 éclats.
- Armes de bois : à 100 une cassure longue et en biais, avec des échardes.
- Ébonite, daédrique : un tiers d'ébréchures en moins, la lame ne se tord qu'à partir de 80 d'usure (55 pour l'acier).
- Elfique, argent, or : la lame se tord dès 35 d'usure, et plus fort.
- Boucliers de verre, de stalhrim ou d'os : à 100 ils volent en 4 ou 5 éclats autour du point brisé, chacun part de son côté ; les autres se fendent toujours en deux. Le journal dit « shattered ».
- Vérifié hors du jeu : les 11 épées vanilla passent les contrôles de `weapon --check` avec chacune des 5 façons de casser (rien de perdu, la poignée reste en main, même résultat à chaque fois) ; les éclats des boucliers : `plugin\work\v029\eclats_0292.png`.

## Essai 0.29.1 — se briser et fondre selon la matière
Écraser l'INI, **puis vider le cache de Community Shaders** (le shader change un peu). Le journal dit « 0.29.1 loaded ». Contient la 0.29.0 et la 0.28.2, jamais essayées. Cases : `LISTE_DE_TESTS.md`.
- La forme des dégâts suit maintenant la matière, plus seulement leur dessin. Le verre et le stalhrim éclatent comme l'os : des morceaux plus petits et plus nombreux, des fissures, rien qui plie. Un bouclier de verre frappé à la masse perd une fois et demie plus d'éclats que s'il était d'acier.
- Fonte au feu : l'elfique, l'or et l'argent s'affaissent et fondent plus tôt que l'acier ; l'ébonite (près de 2 fois plus tard) et le daédrique (plus de 2 fois) résistent ; le stalhrim ne fond jamais, ne brûle pas, et le feu le noircit à peine.
- Sous les coups, l'ébonite et le daédrique perdent bien moins de morceaux (deux à trois fois moins dans l'essai) ; le fer et l'elfique un peu plus que l'acier.
- Un mot-clé « dragon plate » posé par l'auteur sur une armure d'acier (pour la trempe) ne la fait plus passer pour de l'os.
- Vu hors du jeu sur 6 boucliers vanilla, chacun comparé à lui-même traité comme de l'acier (`plugin\work\v029\casse_fonte_0291.png`, coups 2,5 fois plus forts que d'habitude pour bien voir).
- Pas encore : une arme de verre ou d'os qui se brise en plusieurs éclats (elle casse en deux comme une autre), un bouclier de verre à 100 qui vole en éclats (il se fend en deux).
- D'après des sources réelles : le verre se fissure d'abord en rayons, puis en anneaux entre eux ; la foudre fait fondre le métal en petits cratères ; le froid rend l'acier cassant (déjà fait depuis la 0.19.0).

## Essai 0.29.0 — chaque matière s'abîme à sa façon
Écraser l'INI, **puis vider le cache de Community Shaders** (le shader change). Le journal dit « 0.29.0 loaded ». Contient la 0.28.2, jamais essayée. Cases : `LISTE_DE_TESTS.md`.
- Armures, boucliers et armes savent maintenant de quoi ils sont faits : fer, acier, ébonite, daédrique, verre, dwemer, os (os de dragon, ossature, chitine, Falmer), stalhrim, bois, elfique, argent, orque, nordique ancien ; et pour le cuir : cuir, fourrure, écailles. Le journal le dit une fois par pièce (« matter: »).
- Ce qui apparaît sous une rayure : gris clair sur l'acier, plus sombre sur le fer, doré sur l'elfique, bronze sur le dwemer, ivoire sur l'os, vert laiteux sur le verre, blanc bleuté sur le stalhrim, rouge braise très sombre sur le daédrique, bois clair sur le bois.
- Comment ça cède : l'acier et le fer se cabossent (le fer davantage) ; le verre, l'os et le stalhrim se cabossent à peine et se fissurent en étoile sous une masse ; le bois et la fourrure s'effilochent le long d'une entaille.
- Ce qui ronge : le fer et le nordique ancien rouillent le plus ; le dwemer prend du vert-de-gris, l'elfique et l'argent se ternissent ; le verre, l'os, le stalhrim, l'ébonite et le daédrique ne rouillent jamais. L'usure fait craqueler le verre et l'os, et grisonner et fendre le bois.
- Feu : l'os et le bois charbonnent comme le cuir au lieu de prendre les couleurs de chauffe de l'acier. Givre : le verre, l'os et le stalhrim se craquellent de fines lignes blanches.
- Vu hors du jeu sur 11 boucliers et 11 épées vanilla (`plugin\work\v029\boucliers_0290.png`, `epees_0290.png`). Sur les armes, la différence se voit moins : une arme ne garde pas chaque coup, seulement son usure.

## Essai 0.28.2 — le plastron se fend
Écraser l'INI (nouveau réglage `bChestSplit`, pas de cache à vider). Le journal dit « 0.28.2 loaded ». Cases : `LISTE_DE_TESTS.md`.
- Une cuirasse de métal ou de cuir arrivée en ruine (usure 100) se fend maintenant sur le devant : la moitié du plastron du côté frappé tombe, avec un bord déchiqueté au milieu. Le dos, l'autre moitié, la jupe, le col et les bras restent. Dessous, le vrai corps de celui qui la porte. Si le corps ne peut pas être montré, le plastron reste entier (pas de trou sur du vide). Le journal le dit dans la ligne « ruin: ». Réglage : « Les plastrons se fendent ».
- Ça marche sur toutes les cuirasses de métal et de cuir de ton modlist (vérifié hors du jeu sur les 499 fichiers de l'étude), même celles sans os du cou ou du dos. Sur un haut court (bikini, brassière, harnais), c'est un morceau plus petit qui tombe, pas la moitié.
- Tout peut se détruire : une pièce où rien ne peut casser là où elle est portée (aucune partie qui tombe, pas de fente, pas de trou possible : la Fluted Armor, faite à une autre taille) tombe entière au lieu de rester intacte. Le journal dit « it falls whole ».
- Ton essai de la 0.28.1 : sur l'armure nordique du chef bandit, l'épaulière gauche et la tassette droite sont bien tombées. Les trous étaient minuscules parce que 104 de tes 125 coups étaient donnés à la pioche (5 de dégâts). Hors du jeu, la même cuirasse a 32 trous après 40 coups d'arme ordinaire.

## Essai 0.28.1 — des effets plus naturels, et l'étude de 450 armures
Écraser l'INI, **puis vider le cache de Community Shaders** (le shader change). Le journal dit « 0.28.1 loaded ». Cases : `LISTE_DE_TESTS.md`. Contient aussi la 0.28.0, jamais essayée.
- Feu sur l'acier : une suie brun-noir irrégulière où l'acier se voit, et des couleurs de chauffe douces (plus de bords violets et bleus de néon).
- Givre : un voile froid léger et quelques aiguilles blanches ; moins sur le cuir, la fourrure et le tissu.
- Acide sur l'acier : un gris terne rongé (plus de vert) ; la rouille vient par plaques et coulures, sans couvrir toute l'armure.
- Rayures : moins nombreuses, un peu plus claires que le métal (plus de traits blanc craie).
- Le premier coup sur une armure faite de beaucoup de parties (jusqu'à 4 s dans l'étude) est préparé à l'avance, hors combat, pour toi et tes compagnons.
- `log_read.py` dit, dans « Ce que le mod coûte au jeu », laquelle des quatre sous-étapes de la vérification coûte.
- Les armures dont une partie est faite dans un autre repère que les autres (19 sur 450 dans l'étude, dont la cuirasse Bonemold de Dragonborn et les Chevaliers des Neuf) : cette partie n'était jamais touchée. Elle est maintenant ramenée dans le repère commun pour le calcul, puis remise à sa place. Vérifié hors du jeu : une partie de la Wind Ruler décalée de 120 unités donne les mêmes trous, la même part arrachée et les mêmes sommets (à 0,0003 unité près) ; sans la correction, elle n'était presque jamais touchée (1 % arraché au lieu de 6,6 %).
- L'étude de 450 armures (225 d'homme, 225 de femme) : `ETUDE_ARMURES_0280.md`.

## Essai 0.28.0 — les vraies couleurs avec Linear Lighting
Écraser l'INI, **puis vider le cache de Community Shaders** (le shader change). Le journal dit « 0.28.0 loaded ». Cases : `LISTE_DE_TESTS.md`.
- Avec le Linear Lighting de Community Shaders 2, les marques étaient dessinées sur une couleur déjà linéaire : rayures blanc craie, acier blanchi, rouille orange plate, givre bleu néon, armes rouge vif. Elles sont maintenant dessinées comme le jeu les voit, puis rendues : les mêmes couleurs avec ou sans Linear Lighting.
- L'armure nordique (et toute armure avec des parties vides) : sa copie partageait encore la liste de triangles de l'original. Elle a la sienne : l'armure se découpe, et plus de risque de mémoire libérée deux fois.

## Essai 0.27.9 — les trous à temps
Écraser l'INI (nouveau réglage `bEaseUnderLoad`, pas de cache à vider). Le journal dit « 0.27.9 loaded ». Cases : `LISTE_DE_TESTS.md`.
- Le calcul des trous d'une pièce très frappée est 3 à 4 fois plus rapide (même résultat, vérifié hors du jeu sur ta Wind Ruler) : les trous arrivent moins en retard.
- Les armes des ennemis sont recalculées par paliers plus grands : moins d'attente pour les trous.
- Sous 45 images par seconde en combat, le mod s'allège tout seul : moins de détail sur les ennemis, 3 ennemis découpés à la fois au plus, leurs armes attendent. Retour au plein détail dès 52. Le journal le dit (« strain »). Réglage : « Alléger quand les images chutent ».

## Essai 0.27.8 — les images en combat
Écraser l'INI (pas de cache à vider). Le journal dit « 0.27.8 loaded ». Cases : `LISTE_DE_TESTS.md`.
- Moins de saccades dans les gros combats : le mod ne refait plus sa vérification après chaque coup (5 à 10 fois par seconde, 12 à 21 ms chaque fois), mais au plus 4 fois par seconde. Une partie qui casse ou une pièce détruite se voit toujours tout de suite.
- L'armure nordique et le pagne de fourrure se découpent : leurs parties vides ne bloquent plus la copie.
- `log_read.py` dit ce que le mod coûte au jeu, où va ce temps, et la mémoire de la carte prise par ses copies.

## Essai 0.27.7 — tes retours de la 0.27.6
Écraser l'INI (pas de cache à vider). Le journal dit « 0.27.7 loaded ». Cases : `LISTE_DE_TESTS.md`.
- Quand une armure refuse d'être découpée (l'armure nordique d'un chef bandit, dans ton essai), le journal dit maintenant pourquoi.
- Les nouveaux essais sont espacés de 2 secondes : la 0.27.6 en faisait trois dans la même seconde, puis abandonnait.

## Essai 0.27.6 — tes shaders
Écraser l'INI, **puis vider le cache de Community Shaders** (son menu, ou supprimer `Data\ShaderCache`). Le journal dit « 0.27.6 loaded ». Cases : `LISTE_DE_TESTS.md`.
- Les marques fines (rayures, rouille, sang, brûlures) reviennent avec ton Community Shaders 2.0.6 : la 0.27.5 n'y arrivait plus.
- Marche aussi avec Community Shaders Lite et Bottled Shaders (vérifié hors du jeu).

## Essai 0.27.5 — tes retours de la 0.27.4
Écraser l'INI (pas de cache à vider). Le journal dit « 0.27.5 loaded ». Cases : `LISTE_DE_TESTS.md`.
- Plus de plantage quand du sang du jeu est sur un personnage dont un gantelet est tombé.
- Les armes ont « (damaged) » et « (brisée) » dans leur nom, comme les armures.
- La peau continue un peu sous la plaque autour d'un trou : moins de vide vu de biais.

## Essai 0.27.4 — la réparation relue
Écraser l'INI (pas de cache à vider). Le journal dit « 0.27.4 loaded ». Cases : `LISTE_DE_TESTS.md`.
- Ce que le menu « Améliorer » ne montre pas (pièces de tes compagnons, pièces enchantées sans l'atout Forge arcanique, armures sans recette d'amélioration) est réparé dès que tu t'assois.
- Après une réparation, la liste du menu est redessinée : « (damaged) » disparaît tout de suite.

## Essai 0.27.3 — tes retours de la 0.27.2
Écraser l'INI (pas de cache à vider). Le journal dit « 0.27.3 loaded ». Cases : `LISTE_DE_TESTS.md`.
- « Améliorer » répare une pièce abîmée (la 0.27.2 lisait mal la ligne choisie).
- Un casque très frappé n'est plus écrasé.
- La peau vue dans un trou a la couleur du personnage.

## Essai 0.27.2 — tes retours de la 0.27.1
Écraser l'INI (pas de cache à vider). Le journal dit « 0.27.2 loaded ». Cases : `LISTE_DE_TESTS.md`.
- « Améliorer » répare enfin une pièce abîmée, à l'établi comme à la meule (le sang compris).
- La main et l'avant-bras d'une compagne sans gantelet ont sa peau.
- La rouille prend aussi une pièce intacte de fer ou d'acier sous la pluie.
- L'étude de 200 de tes armures : `ETUDE_ARMURES_0272.md`.

## Essai 0.27.1 — tes retours de la 0.27.0
Écraser l'INI (pas de cache à vider). Le journal dit « 0.27.1 loaded ». Cases : `LISTE_DE_TESTS.md`.
- « Améliorer » répare enfin (la 0.27.0 écoutait le mauvais bouton) ; « (damaged) » dès 10 d'usure.
- Le sang se voit tout de suite et reste ; l'usure des armes se voit plus tôt.
- Le menu a six pages ; « Who wears armour down » est en haut de « Réglages : armures ».
- Nos calculs gênent moins le jeu ; les compagnons rafistolent avec ton matériau s'ils n'en ont pas.

## Essai 0.27.0 — réparer à la main
Écraser l'INI (le cache de shaders n'a pas à être vidé : le shader n'a pas changé). Le journal dit « 0.27.0 loaded ». Cases : `LISTE_DE_TESTS.md`, section 5.
- À l'établi d'armure ou à la meule, « Améliorer » sur une pièce abîmée la répare ; une fois réparée, « Améliorer » l'améliore. Rien n'est réparé en s'asseyant.
- Moins de trous sombres : là où ta peau est derrière, on la voit au lieu d'un intérieur noir.

## Essai 0.26.0 — idées 18 à 25
Écraser l'INI, **vider le cache de shaders**. Le journal dit « 0.26.0 loaded ». Cases : `LISTE_DE_TESTS.md` (section 4 pour le nouveau).
- Les marques arrivent plus vite sur une pièce très frappée ; elles sont les mêmes qu'avant.
- Tes pièces passent avant celles des ennemis quand plusieurs attendent leur calcul.
- Le journal note les réglages changés dans le menu et les images par seconde en combat : plus rien à noter à la main.
- L'usure se voit sur l'arme (éraflures, fini terne qui s'écaille), et le sang y reste jusqu'à la meule. Community Shaders.

## Essai 0.25.0 — tes retours de la 0.24.0
Écraser l'INI, **vider le cache de shaders**. Le journal dit « 0.25.0 loaded ». Cases : `LISTE_DE_TESTS.md`.
- La peau dans les trous n'est plus étirée : torse, bras, jambes, hommes et femmes. L'armure abîmée garde la forme de ton corps.
- Menu, **Who wears armour down** : 0 toi, 1 toi et tes compagnons, 2 tout le monde.
- Moins de travail pour la carte graphique et le processeur.

## Essai 0.24.0 — tes retours de la 0.23.0
Écraser l'INI, **vider le cache de shaders**. Le journal dit « 0.24.0 loaded ». Cases : `LISTE_DE_TESTS.md`. Images de ce qui est attendu : `apercu_*.png`, à la racine du projet.
- Les coups tombent sur toute l'armure ; bosses, entailles, flèches et rayures plus visibles et variées.
- Le feu calcine le cuir et la fourrure, le poison les fait pourrir, l'acide rouille le métal.
- Le casque se fend à 97 et tombe à 100.
- La peau sous l'armure n'est plus étirée ; l'avant-bras se voit quand un gantelet tombe.
- Le cache de shaders doit se refaire nettement plus vite (27 minutes avant).

## Essai 0.23.0 — tes retours de la 0.22.0
Écraser l'INI, **vider le cache de shaders**. Le journal dit « 0.23.0 loaded ». Cases : `LISTE_DE_TESTS.md`.

## Essai 0.22.0 — toute la coiffure sous le casque fendu
Contient la 0.21.0. Écraser l'INI, **vider le cache de shaders**. Le journal dit « 0.22.0 loaded ». Cases 1.14 à 1.18 de `LISTE_DE_TESTS.md`.

## Essai 0.21.0 — tes retours de la 0.20.1, et les armes face aux sorts
Écraser l'INI, **vider le cache de shaders**. Le journal dit « 0.21.0 loaded ». La liste complète : `LISTE_DE_TESTS.md`.

## Essai 0.20.1 — tes retours de la 0.20.0
Écraser l'INI, **vider le cache de shaders**. Le journal dit « 0.20.1 loaded ».
- [ ] **Visage** sous le casque fendu : il se voit. Journal « hair: ».
- [ ] **Corps** : plus de décor visible au coude, dans les manches, sous une robe trouée.
- [ ] **OBody** : cuirasse abîmée, changer de preset : neuve un instant, puis ses dégâts reviennent. Journal « remorph: ».
- [ ] **Bosses, rayures, sorts** : plus marqués. Trop, assez ?
- [ ] **Draugr à l'arme brisée** : il attaque encore.
- [ ] **Usure des armes** : brèches visibles, messages à 30, 60 et 85.

## Essai 0.20.0 — chaque objet a sa propre usure (contient la 0.18.0 et la 0.19.0 : faire aussi leurs cases, juste en dessous)
**Copier ta sauvegarde avant** (fichiers `.ess` et `.skse` ensemble) : cette version change ce que le mod y range. Écraser l'INI, vider le cache de shaders. Le journal dit « 0.20.0 loaded ».
- [ ] **Deux armures identiques** : abîmer la première, l'ôter, mettre la seconde : elle est intacte. Remettre la première : ses dégâts reviennent. Journal « copy: … wears another … ».
- [ ] **Deux armes identiques**, une dans chaque main : chacune sa barre dans Status.
- [ ] **Coffre** : ranger une pièce abîmée, la reprendre : toujours abîmée. Journal « copy: number … is now … ».
- [ ] **Au sol** : jeter une pièce abîmée, la ramasser : toujours abîmée.
- [ ] **Butin** : tuer un bandit à l'armure abîmée, la prendre et la porter : elle garde ses dégâts. Pareil pour son arme.
- [ ] **Prix** : deux pièces identiques, une usée : la valeur affichée est plus basse. Chez un marchand aussi. Journal, au lancement : « price: worn copies are worth less » ; sinon « prices stay whole », me donner cette ligne.
- [ ] **Forge** : les pièces abîmées du sac sont réparées aussi, pas seulement celles portées.
- [ ] **Sauvegarder, quitter, recharger** : chaque pièce garde la sienne.
- [ ] **Simple Degradation** : Status dit s'il est actif. Actif : ton indice d'armure ne baisse plus avec l'usure (sauf en ruine). Case « Laisser les chiffres à Simple Degradation » pour choisir.
- [ ] En cas de souci : décocher « Chaque objet a sa propre usure » (menu, Pièces) : comme avant.

## Essai 0.19.0 — os et magie (contient la 0.18.0 et la 0.18.1 : faire aussi les cases de l'essai 0.18.0, juste en dessous)
**Vider le cache de shaders de Community Shaders**, écraser l'INI. Le journal dit « 0.19.0 loaded ».
Pour essayer vite : menu, Local, « La touche d'essai frappe avec » : 4 feu, 5 froid, 6 foudre, 7 acide, 9 poison, 10 ombre, 11 arcane, 12 vent, 13 eau, 14 soleil ; puis F8 plusieurs fois.
- [ ] **Os** (os ou écailles de dragon, moule d'os, chitine) : des fissures en étoile là où tombe chaque coup, presque pas de bosse, puis un morceau part. Bruit d'os.
- [ ] **Feu** sur du métal : il brunit, s'affaisse, coule, puis se perce ; lueur rouge pendant dix secondes. Tissu et cuir brûlent.
- [ ] **Froid** : fines fissures dans le métal, givre blanc dix secondes ; frapper ensuite au même endroit : ça casse plus vite.
- [ ] **Foudre** sur de l'acier, de l'argent ou du dwemer : points fondus, aussi ailleurs sur la pièce. Sur du verre ou du cuir : presque rien. Journal : « material x1.35 ».
- [ ] **Poison et acide** : le métal se corrode, des trous s'ouvrent à la longue.
- [ ] **Sorts de tes mods** (Venomancy, Arcanum, Abyss, Natura, Aero...) : ils abîment l'armure. Un sort mal compris : me donner sa ligne « spells: ».
- [ ] **Bouclier levé** face au mage : c'est lui qui prend le sort. Journal « caught on ».
- [ ] Trop fort ou trop faible : menu, Magie, un curseur par élément.

## Essai 0.18.1 — os (dans la 0.19.0)
Voir l'essai 0.19.0.

## Essai 0.18.0 — rayures, visage, bosses, PNJ, chute des morceaux
**Avant tout : vider le cache de shaders de Community Shaders** (son menu, ou supprimer `Data\ShaderCache`) puis relancer. Le format des marques a changé ; tant que l'ancien cache est là, le mod n'affiche aucune marque fine et le dit en jeu.
- [ ] Le journal dit « 0.18.0 loaded ». INI écrasée.
- [ ] **Rayures** : courtes, autour du point touché, dans le sens du coup. Le casque garde sa couleur. Journal : « swing (x y z) measured » ou « from the blade » à la fin des lignes « blow ».
- [ ] **Bosses** : plus nombreuses et plus marquées. Trop ou pas assez : menu, Local, « Bosses : profondeur », « creux tout autour », « petites à côté ».
- [ ] **PNJ** : frapper un bandit en armure de métal : bosses et rayures visibles avant sa mort.
- [ ] **Casque à 100** : ton visage et tes cheveux du côté tombé. Journal : lignes « hair: … '<forme>': 130 off … ». Ôter le casque : visage normal.
- [ ] **Deux armes** (masse à droite, dague à gauche) : dix coups de la main gauche ; barre de la dague dans Status. Journal : « strike: your left hand… counted: … ». Le bouton « User mon arme » use maintenant les deux.
- [ ] **Bottes et OBody** : bottes abîmées, changer de preset OBody : elles suivent, sans les ôter.
- [ ] **Bouclier à 100** : les deux moitiés tombent vraiment et se couchent au sol (avant : elles restaient en l'air).
- [ ] **Gantelets à 100** : un seul part, ta main se voit (case maintenant cochée).
- [ ] **Lambeaux** : des lames sur du cuir ou du tissu : des languettes pendent sous les grands trous.
- [ ] **Ramasser** : hors combat, se tourner vers un morceau au sol, rien sous le viseur, touche Activer ; au 3e, un lingot.
- [ ] **Rouille** : armure de fer ou d'acier usée, sous la pluie ou dans l'eau : taches brunes (Status : « Rouille : N % »). Pour aller vite : menu, « Rouille : vitesse » à 10.
- [ ] **Arbalète à 100** : son arc disparaît. Sinon, me donner les lignes « bow: ».
- [ ] Sauvegarder, recharger : usure et rouille gardées.
Essais décochés, un à la fois :
- [ ] « Les enchantements faiblissent avec l'usure » : le bonus d'une pièce baisse, puis revient entier à la forge. Journal « enchantment: … ».
- [ ] « Aussi les automates et les morts-vivants » : bosses sur une araignée dwemer.

## Essai 0.17.7 — après ton essai de la 0.17.6
- [ ] **Vider le cache de shaders de Community Shaders** (son menu : Clear Shader Cache, ou supprimer `Data\ShaderCache`), puis relancer le jeu. Sinon aucune marque fine ne se voit (bosses fines, rayures, brûlures) ; le mod le dit maintenant par un message en chargeant la partie.
- [ ] Le journal dit « 0.17.7 loaded ».
- [ ] Casque à 100 : du côté de la moitié tombée, **ton visage et tes cheveux** se voient (journal « hair: … way A, N shape(s) were hidden »). Ôter le casque : visage normal. Forge : le casque entier les recouvre.
- [ ] Une arme dans chaque main : les coups de la main gauche usent l'arme de gauche (barre dans Status).
- [ ] Puis seulement : « Scorch marks » sous le feu des mages.

## Essai 0.17.6 — cheveux sous le casque fendu (essai ; la liste à suivre reste `LISTE_DE_TESTS_PLAN_2.md`)
- [ ] Le journal dit « 0.17.6 loaded ».
- [ ] Après avoir lu ta ligne « hair: » : cocher « Casque fendu : les cheveux se voient » ; casque à 100 : du côté de la moitié tombée, tes cheveux se voient ; ils ne traversent pas la moitié restée (journal « hair: … way A » ou « way B »). Forge : le casque entier les recouvre de nouveau.

## Essai 0.17.5 — bâtons (installer la 0.17.5 ; la liste à suivre reste `LISTE_DE_TESTS_PLAN_2.md`)
- [ ] Le journal dit « 0.17.5 loaded ».
- [ ] Un bâton en main (pas un artefact daedrique) : lancer des sorts avec ; sa barre monte dans Status. Menu → « Wear down my weapon » jusqu'à 100 : le manche casse, le bâton quitte ta main ; la forge le répare.

## Essai 0.17.4 — bouclier fendu, lambeaux (installer la 0.17.4 ; la liste à suivre reste `LISTE_DE_TESTS_PLAN_2.md`)
- [ ] Le journal dit « 0.17.4 loaded ».
- [ ] Bouclier à 100 : il se fend, les deux moitiés tombent ; il reste dans ton sac, le reprendre est refusé jusqu'à la forge (journal « rigid: … split in two »).
- [ ] Essai, décoché : « Lambeaux qui pendent » ; des lames sur une tunique ou un cuir : une bande pend du haut des grands trous. Me dire si ça vaut la peine.

## Essai 0.17.3 — LA LISTE À SUIVRE : `LISTE_DE_TESTS_PLAN_2.md` (racine du projet)
Elle reprend dans l'ordre tout ce qui est en dessous (0.16.2 à 0.17.3), plus les diagnostics à me donner.
- [ ] Le journal dit « 0.17.3 loaded ».
- [ ] Après quelques coups sur toi : les lignes « instance: » (affichées par `plugin\tools\log_read.py`) : me les donner.

## Essai 0.17.2 — silhouette, coût, compagnons au repos (installer la 0.17.2, écraser l'INI ; contient 0.17.0 et 0.17.1)
- [ ] Le journal dit « 0.17.2 loaded ».
- [ ] Page Status : une silhouette en couleurs en haut (vert, jaune, rouge selon l'usure ; une épaulière tombée en gris bordé de rouge).
- [ ] Sous une pièce abîmée : « À la forge : N x … » ; à la forge, c'est bien ce qui est pris.
- [ ] Un compagnon à l'armure usée, avec le matériau dans son sac (lingot de fer pour du fer) : dormir à côté ; au réveil, message « … : rafistolée pendant ton sommeil », l'usure baisse de 25.
- [ ] Plus tard, après « Scorch marks » : cocher « Salissure là où tombent les coups » (`bGrime`) : des taches sombres là où l'armure est frappée.

## Essai 0.17.1 — armes brisées inutilisables, arc usé à chaque tir (installer la 0.17.1, écraser l'INI ; contient la 0.17.0)
- [ ] Le journal dit « 0.17.1 loaded ».
- [ ] Épée en main, menu → « Wear down my weapon » jusqu'à 100 : le bout tombe, puis **l'épée quitte ta main** ; message « … : brisée, elle ne peut plus servir avant d'être réparée à une forge ». La reprendre dans l'inventaire : refusé, même message. Forge : réparée, elle se reprend.
- [ ] Arc : tirer 10 flèches dans le vide : l'usure monte dans Status (barre de l'arc) même sans toucher (journal « weapon: shot with … »).
- [ ] Page Status : une barre par arme.
- [ ] Un ennemi dont l'arme casse : il la range, prend une autre arme ou se bat à mains nues (pas de plantage).
- [ ] Un bouclier de mod à os (si tu en as un) : les coups parés y laissent des marques.

## Essai 0.17.0 — armure en ruine, casque fendu, gantelets un côté à la fois, coups partout (installer la 0.17.0, écraser l'INI)
Faire d'abord les cases de la 0.16.2 et de la 0.16.3 (la 0.17.0 les contient). Avant de jouer : lire le journal de la partie d'avant avec `py plugin\tools\log_read.py` (le jeu l'efface au lancement).
- [ ] Le journal dit « 0.17.0 loaded ».
- [ ] **Cuirasse à 100** (menu → bouton Cuirasse, ou Maj + F8 pour revenir) : elle **reste sur toi**, message « … est en ruine ! », les épaulières et tassettes tombent, de grands trous s'ouvrent devant et derrière, ton corps se voit dedans, les sangles et bordures restent (journal « ruin: … stays on in ruins »).
- [ ] La page Status dit « en ruine (une forge la répare) » ; le chiffre d'armure de la pièce tombe presque à zéro.
- [ ] Sauvegarder, recharger : toujours en ruine. Forge : réparée, entière.
- [ ] **Casque à 100** : il se fend en deux, la moitié du côté frappé tombe (message « … se fend en deux ! »). Note ce qu'on voit dessous. **Donne-moi la ligne « hair: » du journal** (elle dit comment remontrer les cheveux).
- [ ] **Gantelets à 100** : sans rien cocher, ils restent sur toi, en ruine (rien ne disparaît). Puis cocher « Montrer la main / le pied sous un gantelet / une botte cassé » (`bUnderBody`) et refaire : un seul gant part, ta main se voit, l'autre reste (journal « pair: … came off alone ») ; à 100 de nouveau, l'autre.
- [ ] **En combat sans CIF** (ou si le journal dit « hits: the game kept no place… ») : les coups abîment aussi les avant-bras, les mollets, les mains, les pieds et le casque, pas seulement le torse et les cuisses.
- [ ] **Sorts** (feu sur toi) : les brûlures tombent aussi sur les bras et les jambes.
- [ ] Ne te plaît pas : décocher « Les pièces détruites restent portées, en ruine » (`bRuin`) rend l'éjection.

## Essai 0.16.3 — arcs qui s'usent, corde qui lâche (installer la 0.16.3, écraser l'INI)
Faire d'abord les cases de la 0.16.2 juste dessous (la 0.16.3 les contient).
- [ ] Le journal dit « 0.16.3 loaded ».
- [ ] Un arc en main droite, menu → « Wear down my weapon » (usure de l'arme) jusqu'à 100 : message « … : la corde a lâché ! », la **corde n'est plus dessinée**, en 3e personne et en vue subjective (journal : « bow: the string of … hidden »).
- [ ] Rengainer, dégainer, sauvegarder et recharger : l'arc reste sans corde. Maj + F8 (ou la forge) : la corde revient.
- [ ] En combat avec un arc : la page Status montre son usure qui monte doucement (une flèche qui touche = 0,5).
- [ ] S'il plante avec un arc brisé : décocher « Arc brisé : plus de corde » (`bBowString`) et me donner le journal.
- [ ] Plus tard, seulement si les cases RaceMenu de la 0.16.1 sont bonnes : cocher « Le vrai corps suit OBody / RaceMenu » (`bOwnBodyMorphs`), faire tomber une épaulière sans rien dessous, changer de preset OBody : le bras montré prend la forme du corps.

## 10/12 nuit — rien de neuf à installer (dépassé par la 0.16.3)
Les restes de la liste ont été revus un par un (épaulières soudées sans peau, corde d'arc, mailles, casques…) : aucun n'a donné mieux sur les images, donc **pas de nouvelle version**. La 0.16.2 reste celle à essayer, avec les cases ci-dessous.
- [ ] Avant d'installer (quand tu ne joues pas) : laisser tourner `plugin\tools\verify_release.ps1` (≈ 15 min, prend de la mémoire) ; il doit finir par « VERDICT: OK ».
- [ ] Une cotte de mailles (Ragnar, par exemple) qui se déchire « en étoile » comme une plaque : me le dire ; en attendant, une ligne « ragnar = mail » dans `ProceduralArmorDestruction_Materials.ini` corrige.

## Essai 0.16.2 — Core Impact Framework de nouveau utilisé
- [ ] Voir la case juste dessous : « Core Impact Framework API … » dans le journal.

## Essai 0.16.1 — combat et RaceMenu (à faire en premier)
- [ ] Le journal dit « 0.16.2 loaded » et « Core Impact Framework API … » (CIF utilisé de nouveau).
- [ ] Te battre contre des bandits : ton armure s'abîme sous **leurs** coups (journal : lignes « blow (game) », peut-être « hits: the game kept no place… »).
- [ ] Armure abîmée (Wind Ruler), puis forge / établi, changer de preset OBody ou passer par RaceMenu : **pas de plantage**. S'il replante : ne relance pas le jeu, envoie le rapport.

## Essai 0.16.0 — sans Core Impact Framework, lame qui se courbe
- [ ] Le journal dit « 0.16.0 loaded » et « built without Core Impact Framework (no GPL code): blows are read from the game ». CIF peut rester installé.
- [ ] En combat : les armures s'abîment toujours là où les coups tombent, les boucliers quand on pare, ton arme s'use en frappant.
- [ ] « Wear down my weapon » avec une épée jusqu'à 80-90 : la lame se **courbe un peu** vers la pointe (vue de côté) ; puis elle se brise comme avant.
- [ ] Frappé sur une épaule nue : un peu plus de dégâts (journal « protection (game hits) »), jamais mortels à eux seuls.

## Essai 0.15.5 — profil « Plus de dégâts »
- [ ] Menu, page Settings, en haut : bouton **Plus de dégâts**. Puis en combat ou F8 : les morceaux partent en 2 coups environ au même endroit, plus gros ; les pièces s'usent bien plus vite. « Enregistrer dans l'INI » pour le garder. Trop fort : bouton Brutal ou Équilibré.

## Essai 0.15.4 — objets du corps (à faire avant la liste 0.15.3)
- [ ] Installer la 0.15.4, écraser l'INI. Charger la partie où « HDTSMPObjectBase - destroyed » apparaissait : le journal dit « body object: … put back on », la physique du corps (GT Softbody) revient.
- [ ] Page Status : plus de ligne HDTSMPObjectBase ni TNG GenitalCover.
- [ ] Une armure de Drémora (non jouable) portée par un Drémora : elle s'abîme toujours en combat.

## Essai 0.15.3 — LA LISTE À SUIVRE
Elle remplace toutes les listes plus bas, gardées pour le détail. **Sauvegarder avant**, dans un emplacement à part. S'arrêter à la première étape qui ne va pas : la suite dépend d'elle.
Menu : SKSE Menu Framework, « Procedural Armor Destruction ». F8 = coup là où la caméra regarde. Maj + F8 = tout réparer. « Test key strikes with » : 1 masse, 2 lame, 3 flèche, 4 feu, 7 acide.

### Étape 1 — cinq minutes, l'essentiel
- [ ] Installer la 0.15.3 avec Vortex, écraser l'INI. Le jeu démarre.
- [ ] Armure de plaques (Iron Reinforced, ébène ou Wind Ruler), « Test key strikes with » = 1, caméra **face au torse**, F8 sans bouger : une bosse, puis une fissure, puis un bout qui part et tombe. Le premier coup peut mettre une seconde à se voir.
- [ ] Dans le trou : la peau, de la bonne couleur.
- [ ] Caméra vers **une épaule**, F8 : l'épaulière pend de travers, puis tombe.
- [ ] Maj + F8 : tout redevient neuf.
- [ ] Refaire quelques dégâts, sauvegarder, recharger : les mêmes dégâts, rien ne retombe.

### Étape 2 — boucliers, armes, chiffre d'armure
- [ ] Page Status, « Shield (block) » : marque, puis trou ; **le morceau qui tombe est visible**.
- [ ] « Wear down my weapon », épée ordinaire en main droite : ébréchures, puis la lame se brise ; **le bout qui tombe est visible**.
- [ ] Ranger et ressortir l'arme, puis le bouclier : un seul de chaque, toujours abîmé.
- [ ] Chiffre d'armure de l'inventaire : il baisse après plusieurs « Chest », revient après Maj + F8.
- [ ] Vue subjective : bras, bouclier et arme corrects.

### Étape 3 — en vrai
- [ ] Un combat contre des bandits : leurs armures s'abîment où tu frappes, pas d'à-coups.
- [ ] Vêtement, « Test key strikes with » = 4 (feu) : trous brûlés. Puis 7 (acide) sur du métal : trou rongé.
- [ ] Deux ou trois de tes armures moddées préférées : noter celles qui rendent mal.
- [ ] Charger une sauvegarde plus ancienne : armure, bouclier et arme sont comme dans cette sauvegarde.
- [ ] **En dernier** : cocher « Scorch marks », refaire le feu. Si l'armure devient noire ou invisible : décocher, Maj + F8.

### À me dire
Ce qui marche, ce qui est laid (une capture suffit), et si les bouts partent trop tôt, trop tard ou trop gros. **Après un plantage ou un défaut, ne pas relancer le jeu** avant que j'aie lu le journal : il s'efface à chaque lancement.
Revenir en arrière : décocher « Damage where the blow lands » rend le fonctionnement de la 0.9. Pour réinstaller la 0.9.4 ou la 0.9.5, reprendre la sauvegarde faite avant.

## Essai 0.15.2 — armures enchantées
Ce zip contient tout ; faire d'abord les essais plus anciens, plus bas.
- [ ] Deux vêtements semblables, l'un enchanté contre le feu. « Test key strikes with » = 4, F8 le même nombre de fois sur chacun : l'enchanté est **nettement moins brûlé**, mais un peu quand même.
- [ ] Le journal a des lignes « ward: » avec le bon pourcentage (je peux les lire pour toi).
- [ ] Pièce enchantée abîmée puis réparée : l'enchantement est toujours là.
- [ ] Pièce enchantée détruite, ramassée, réparée à la forge : l'enchantement est toujours là.

## Essai 0.15.1 — sorts des mods, acide, pierre
Ce zip contient tout ; faire d'abord les essais plus anciens, plus bas.
- [ ] « Test key strikes with » = 7 (acide), armure de plaques, F8 une dizaine de fois : un trou rongé, rien ne tombe.
- [ ] = 8 (pierre) : une bosse, comme avec une masse.
- [ ] Un sort d'acide de Venomancy, ou de pierre de Natura, reçu ou lancé sur un ennemi en armure : le même effet.
- [ ] Deux ou trois de tes sorts bizarres : noter ceux qui font quelque chose d'absurde, ou rien alors qu'ils devraient. Une ligne dans `ProceduralArmorDestruction_Spells.ini` les corrige.

## Essai 0.15.0 — chiffre d'armure et sorts
Ce zip contient tout. **Faire d'abord « D'abord, l'essentiel » de l'essai 0.10.0**, puis les essais 0.13.0 et 0.14.0, puis :
- [ ] Noter le chiffre d'armure dans l'inventaire. Page Status, « Chest » une dizaine de fois : **le chiffre baisse**. Maj + F8 : il revient exactement comme avant.
- [ ] Sauvegarder avec une armure usée, recharger : même chiffre, pas plus bas.
- [ ] Robe ou vêtement, « Test key strikes with » = 4 (feu), F8 plusieurs fois : des **trous brûlés**, rien ne tombe.
- [ ] Armure de plaques, feu : pas de trou ni de bosse.
- [ ] Un vrai mage ou un dragon : le tissu brûle, pas d'à-coups pendant un jet de flammes.
- [ ] **En dernier, après une sauvegarde** : cocher « Scorch marks », refaire le feu (4) et la foudre (6). Traces noires ou brunes à l'endroit. Si l'armure devient noire, invisible ou bizarre : décocher, Maj + F8, et me le dire.

## Essai 0.14.0 — épaulière qui pend, sons, éclats, vue subjective
Ce zip contient tout. **Faire d'abord « D'abord, l'essentiel » de l'essai 0.10.0 et l'essai 0.13.0**, plus bas, puis :
- [ ] Iron Reinforced Armor ou Wind Ruler, caméra vers une épaule, F8 au même endroit : vers le cinquième coup, « is coming loose » et l'épaulière **pend de travers** ; quelques coups plus tard elle tombe.
- [ ] Marcher, lever l'arme avec l'épaulière qui pend : elle suit le bras, ne s'étire pas, ne traverse pas trop le corps.
- [ ] Un bout qui se détache : son de métal, de bois ou de tissu selon la matière, étincelles ou poussière, puis un bruit quand il touche le sol.
- [ ] Pas de son en double gênant avec Dynamic Impact ou MIF.
- [ ] Vue subjective, après avoir perdu une manche ou une épaulière (Sombrage, Wind Ruler) : on voit le bras nu, entier, de la bonne couleur.
- [ ] Maj + F8 : l'épaulière revient droite, le bras ajouté disparaît.

## Essai 0.13.0 — casse réaliste
Ce zip contient tout : armures, boucliers, armes. **Commencer par « D'abord, l'essentiel » de l'essai 0.10.0**, plus bas, puis :
- [ ] Armure de plaques (ébène, Wind Ruler), masse (« Test key strikes with » = 1), F8 au même endroit : bosse, puis **fissure**, puis un bout qui part **jusqu'au bord de la plaque**, pas un trou rond.
- [ ] Le trou ne se referme jamais en continuant à frapper.
- [ ] Pas de peau qui ressort au milieu d'une bosse.
- [ ] Par le trou, on voit la peau ou l'intérieur de l'armure, pas le décor.
- [ ] Bouclier impérial ou de fer, « Shield (block) » : un **bout de planche** part, la ferrure reste.
- [ ] Deux ou trois de tes armures moddées préférées : rien d'étiré, rien de laid. Noter leurs noms sinon.
- [ ] À dire : les bouts partent-ils trop tôt, trop tard, trop gros ? (réglages « Blows before a piece comes off » et « Size of what comes off »)

## Essai 0.12.0 — armes
Ce zip contient aussi les essais 0.10.0 (armures) et 0.11.0 (boucliers) ci-dessous. **Commencer par « D'abord, l'essentiel » de la 0.10.0.**
- [ ] Épée de fer ou d'acier ordinaire en main droite, menu du mod, page Status, bouton « Wear down my weapon » plusieurs fois : des ébréchures sur la lame.
- [ ] Au neuvième appui environ : la lame **se brise**, le bout tombe, le moignon reste en main.
- [ ] Même chose avec une hache ou une masse : le manche casse.
- [ ] Ranger puis sortir l'arme brisée : toujours brisée, une seule arme visible.
- [ ] Sauvegarder, recharger : toujours brisée, le bout ne retombe pas.
- [ ] Meule : « only a forge can mend it ». Forge, avec 2 lingots : réparée.
- [ ] Maj + F8 : réparée aussi.
- [ ] Artefact ou arme unique : le bouton dit qu'elle ne s'use jamais.
- [ ] En combat, une arme brisée fait bien moins mal.
- [ ] Vue subjective : la lame est abîmée aussi.

## Essai 0.11.0 — boucliers
Ce zip contient aussi tout l'essai 0.10.0 ci-dessous : **faire la partie « D'abord, l'essentiel » de la 0.10.0 avant celle-ci**.
- [ ] Bouclier de fer en main, menu du mod, page Status, bouton « Shield (block) » : une marque au centre, puis un trou après quelques coups ; le morceau tombe.
- [ ] Bouclier de bois et de métal (impérial, fer) : le bois éclate, la ferrure reste.
- [ ] Maj + F8 : le bouclier est de nouveau entier.
- [ ] Ranger, sortir, enlever puis remettre le bouclier : les marques sont toujours là, une seule fois (pas deux boucliers superposés).
- [ ] Parer un vrai bandit : la marque apparaît à peu près là où il a frappé.
- [ ] Vue subjective : le bouclier est marqué aussi.

## Essai 0.10.0 — dégâts à l'endroit du coup
**Sauvegarder avant.** F8 frappe maintenant **là où la caméra regarde** : toi (tourne la caméra autour de toi, monte ou descends), ou la personne que tu vises. Six coups de masse, puis six de lame, puis six de flèche ; le menu permet d'en choisir une (« Test key strikes with », section « Damage where the blow lands »). Maj + F8 répare. Le tout premier coup sur une armure peut mettre une seconde à se voir.

**D'abord, l'essentiel**
- [ ] Le journal dit « 0.15.2 loaded » (ou le numéro du zip installé), et pas de plantage au premier F8.
- [ ] Iron Reinforced Armor, caméra face au torse, F8 sans bouger : une **bosse visible** à cet endroit, qui se creuse.
- [ ] Encore quelques coups au même endroit : **un bout part et tombe**, on voit la peau dans le trou, le reste du torse est intact.
- [ ] Caméra dans le dos : les coups marquent le dos, pas le devant.
- [ ] Maj + F8 : tout redevient neuf.
- [ ] Sauvegarder, recharger : les mêmes dégâts au même endroit, rien ne retombe.

**Les matières**
- [ ] Vêtement ou robe, lame : une **fente**, puis un morceau part ; jamais de bosse.
- [ ] Vêtement, masse : presque rien.
- [ ] Hide Armor ou Sombrage : le cuir et la fourrure s'entaillent, le métal se bosselle.
- [ ] Flèche sur du métal : petit creux, puis petit trou.

**En combat**
- [ ] Les armures des bandits s'abîment là où tu frappes ; pas d'à-coups.
- [ ] Une sauvegarde faite avec la 0.9 se charge normalement.
- [ ] Vue subjective, F8 : les avant-bras sont marqués, rien d'étiré.

**Si quelque chose ne va pas** : décocher « Damage where the blow lands » dans le menu rend le fonctionnement de la 0.9. Pour revenir au zip 0.9.5, reprendre la sauvegarde faite avant.

## Essai 0.9.5
Déjà validé avec la 0.9.4 : fer renforcé, ébène, peau, sauvegarde, vue subjective, Maj + F8.
- [ ] Le journal dit « 0.9.5 loaded ».
- [ ] **Wind Ruler**, F8 jusqu'au bout : les morceaux partent, **aucune partie du corps invisible**, la peau des bras apparaît.
- [ ] Armure Sombrage : les manches partent, le bras est entier.
- [ ] Armure en os de dragon : épaulières et jambières partent, bras et jambes visibles.
- [ ] La peau ajoutée a la bonne couleur et la bonne épaisseur ; elle ne traverse pas l'armure en courant.
- [ ] Changer d'armure : la peau ajoutée disparaît avec elle.
- [ ] Iron Reinforced Armor et ébène marchent toujours comme avant.

## Essai 0.9.4
**D'abord, sans rien changer aux réglages :**
- [ ] F8 plusieurs fois : les coups passent d'une épaule à l'autre, puis aux bras, cuisses et jambes si l'armure les couvre ; « rien ne peut se détacher ici » quand c'est le cas.
- [ ] Armure de métal au-delà de 50 d'usure : elle brille moins ; Maj + F8 lui rend son éclat ; un PNJ qui porte la même armure garde le sien.

**Ensuite, sauvegarder, puis cocher « Montrer le vrai corps là où l'armure n'en a pas » dans le menu :**
- [ ] Pas de plantage.
- [ ] Armure Sombrage, F8 : les manches partent, le bras est entier.
- [ ] Armure en os de dragon, F8 : épaulières et jambières partent, bras et jambes visibles.
- [ ] La peau ajoutée a la même couleur que le reste ; pas de marche visible entre les deux.
- [ ] En courant et en attaquant, la peau ne traverse pas l'armure.
- [ ] Changer d'armure : le bout de corps ajouté disparaît avec elle.

## Essai 0.9.3
- [x] **Maj + F8** répare tout ; **F7** ne fait plus rien dans ce mod.
- [x] (vu sur Hide Armor) Vêtement ou armure de cuir, F8 une quinzaine de fois : des déchirures sur la peau ou la couche du dessous ; jamais de trou où l'on voit le décor à travers le corps.
- [ ] Armure de métal, boutons du menu (Casque, Cuirasse) : les petits morceaux qui partent ne laissent pas de trou.

## Essai 0.9.2 (après « Essai 0.9.1 » ci-dessous)
- [x] **Armure de peau (Hide Armor)**, F8 ×10 : l'épaulière soudée est découpée et tombe ; la peau de l'épaule est visible, sans trou.
- [ ] **Armure de fourrure de bandit (Fur Armor)** : pareil.
- [ ] **Armure Sombrage** et **Kitsune** : rien ne part aux manches (normal), aucun bras qui flotte ou disparaît.
- [ ] Le morceau découpé, au sol, ressemble à l'épaulière.
- [ ] Pas d'à-coup au moment où l'épaulière casse (journal : « rule: … (N ms) »).

## Essai 0.9.1 (à faire en premier)
Corrigé : les bandes étirées jusqu'à l'horizon, et les épaulières qui ne cassaient jamais (même cause).
- [x] **Iron Reinforced Armor** (celle qui a les épaulières ; « Iron Armor » simple n'en a pas), 3e personne, F8 une dizaine de fois : une épaulière disparaît et tombe au sol, puis l'autre.
- [x] Aucune bande étirée, sous aucun angle.
- [ ] **Iron Armor** simple, F8 ×10 : des bosses aux épaules, aucune bande (pas d'épaulière à perdre, c'est normal).
- [x] **Ebony Armor**, F8 ×10 : les épaulières partent.
- [x] Maj + F8 : tout revient.
- [x] Casser une épaulière, sauvegarder, recharger : elle est toujours partie.
- [x] Vue subjective après une casse : l'épaulière est partie aussi, rien d'étiré.

## Essai 0.2 (casse)
- [ ] Le jeu démarre ; `Documents\My Games\Skyrim Special Edition\SKSE\ProceduralArmorDestruction.log` dit « 0.9.5 loaded » et « text: language FRENCH » et « menu: added to SKSE Menu Framework ».
- [ ] Mettre l'**armure de fer** (la lourde, celle qui a l'épaulière), vue à la 3e personne.
- [ ] **F8** = un coup de test sur une épaule (gauche ou droite au hasard). Vers le 2e coup sur la même épaule : « Épaulière gauche/droite : en mauvais état ».
- [ ] Vers le 4e coup : « Épaulière gauche/droite se détache ! » — l'épaulière disparaît de l'armure et **un morceau tombe au sol** à côté.
- [ ] Le reste de l'armure et le corps sont intacts (pas de trou ailleurs).
- [ ] On bouge, on court : l'armure garde l'épaule nue ; le morceau reste au sol (60 s).
- [ ] Changer d'armure puis remettre la fer : l'épaulière est toujours cassée.
- [ ] **Maj + F8** = réparer : l'épaulière revient.
- [ ] En combat (bandits en armure de fer) : leurs épaulières cassent aussi.
- [ ] Une autre armure avec épaulières (acier, ébène…) : F8 casse-t-il les épaulières ? Le journal dit pour chaque morceau ce qu'il a trouvé (« cut: ... pauldron: N piece(s) » ou « no separate plate »).

## Essai 0.3 (sauvegarde, protection, réparation)
- [ ] Casser une épaulière (F8), **sauvegarder**, quitter, recharger : l'épaulière est toujours cassée (le journal dit « load: N piece(s) restored »).
- [ ] Recharger une sauvegarde **d'avant** la casse : l'armure est entière.
- [ ] Un compagnon dont l'épaulière a cassé en combat : toujours cassée après sauvegarde et rechargement.
- [ ] Se faire frapper sur l'épaule nue : le journal dit « bare shoulder: ... x1.25 » (les dégâts sont un peu plus forts).
- [ ] S'asseoir à l'**établi d'armurier** (celui pour améliorer) **sans** lingot de fer : message « ... Iron Ingot needed to repair (0 carried) ».
- [ ] Avec 2 lingots de fer : « Iron Armor repaired (2 Iron Ingot) », l'épaulière revient, les lingots sont retirés.
- [ ] Même chose à la **forge**.
- [ ] Une épaulière seulement « damaged » (2 coups) coûte 1 lingot.

## Essai 0.4 (toutes les pièces, menu)
- [ ] Ouvrir SKSE Menu Framework : une section **Procedural Armor Destruction** avec « Status » et « Settings ».
- [ ] Status : chaque pièce portée a sa barre (0 / 100) ; la cuirasse a en plus ses deux épaulières.
- [ ] Bouton **Helmet** (coup puissant de test, sans dégâts pour toi) plusieurs fois : la barre monte ; vers 50 « Your ... is damaged » ; à 100 « ... is destroyed and falls off! » — le casque tombe au sol et n'est plus porté.
- [ ] Remettre le casque depuis l'inventaire : il se retire tout de suite, message « ... is broken: repair it at an armour table or a forge ».
- [ ] Le casque détruit apparaît dans Status en rouge « destroyed (carried) ».
- [ ] Établi d'armurier avec 3 unités du matériau (lingots de fer pour un casque de fer) : réparé, on peut le remettre.
- [ ] Même essai avec **Gauntlets**, **Boots**, **Chest** (la cuirasse résiste plus longtemps : environ 15 coups puissants).
- [ ] Sauvegarder avec une pièce détruite, recharger : toujours détruite (et toujours dans l'inventaire).
- [ ] En combat : un bandit dont le casque est détruit le perd (rien à piller) ; ton compagnon garde le sien, inutilisable, et un message te prévient.
- [ ] Settings : changer « Helmet: damage per blow », l'effet est immédiat ; « Save to the INI » écrit le fichier.
- [ ] La compétence compte : avec Armure lourde à 100, une pièce lourde prend moitié moins (journal : « piece N »).

## Essai 0.5 (bouclier, protection)
- [ ] Un bouclier en main, bouton **Shield (block)** du menu plusieurs fois : la barre du bouclier monte ; à 100 il tombe au sol (morceau rigide qui roule) et n'est plus porté ; le remettre : refusé tant qu'il n'est pas réparé.
- [ ] En combat, parer au bouclier : le journal dit « block: ... shield N » ; la cuirasse ne s'use pas sur ces coups-là.
- [ ] Une pièce très usée (barre vers 80-90) : les coups dessus font un peu plus mal ; journal « protection: ... takes x1.1x ».
- [ ] Réparer le bouclier à l'établi d'armurier (matériau de sa recette).

## Essai 0.6 (toutes les parties, bosses)
- [ ] Bouton **Chest** plusieurs fois avec une armure qui a des bosses visibles : la cuirasse se cabosse là où tombent les coups (creux visibles à la lumière), sans trou.
- [ ] Sauvegarder, recharger : les bosses sont toujours là. Réparer à l'établi : elles disparaissent.
- [ ] Armure de cuir : bosses moitié moins profondes ; vêtement : aucune.
- [ ] En combat, des coups sur les cuisses d'une armure à tassettes (fer CC, Dominion, AURIDON) : « Your left tasset has broken off! », la tassette tombe, la jambe dessous reste.
- [ ] Des coups sur les avant-bras / mollets : si la pièce n'a pas de couche dessous, le menu Status dit « 100 (nothing that can come off) » et rien ne disparaît (pas de main ni de pied invisible).
- [ ] Menu Settings, section « Dents » : régler profondeur et ombrage, l'effet vaut pour les coups suivants.
- [ ] Performance : beaucoup d'ennemis en armure qui se battent ; noter si ça saccade au moment des coups (chaque coup refait une copie de la pièce touchée).

## Essai 0.6.1 (compagnons, coût)
- [ ] Un compagnon dont une pièce est détruite (ou abîmée) près de toi, s'asseoir à l'établi : « Lydia's Iron Helmet repaired (3 Iron Ingot) », les lingots sont pris chez toi, il remet la pièce.
- [ ] Journal : les lignes « cut: ... shown in N ms » — me dire les plus grandes valeurs (en combat surtout). Au-delà de 5 ms par coup, c'est à alléger.

## Essai 0.7
- [ ] Les messages sont en français (« Épaulière gauche se détache ! », « Casque de fer : en mauvais état ») ; les **accents** s'affichent bien en haut à gauche (sinon : me le dire, c'est l'encodage). Menu Status en français.
- [ ] Vue à la **première personne** : une plaque de bras cassée a disparu aussi de tes bras en vue subjective ; les bosses aussi.
- [ ] Un **son** de métal (ou de cuir) quand une partie se détache ou qu'une pièce est détruite.
- [ ] Ton casque détruit (bouton Helmet) **tombe au sol** comme objet ; le ramasser : il est dans l'inventaire, « détruit », refusé à l'équipement ; réparé à l'établi, il se remet. Pareil pour un compagnon.
- [ ] `fPieceSeconds=0` : une épaulière détachée reste au sol tant que tu restes dans la zone.
- [ ] Une **robe** ou une armure de cuir très usée : des **trous** apparaissent là où tu prends les coups, la peau se voit dessous, jamais de trou dans le vide.
- [ ] Un casque avec bandes/cornes : des **éclats** partent au fil des coups (« : un morceau s'en détache ! »).
- [ ] Usure : une pièce de haut niveau (ébène, daedrique) s'use moins vite qu'une pièce de fer, à compétence égale.
- [ ] (Essai) `bUnderBody=1` : casser un côté d'un gantelet d'une seule couche (fer CC) : la vraie main apparaît (peut-être d'une teinte trop claire). Si la main n'apparaît pas ou que ça plante : le dire, je laisse l'option désactivée.
- [ ] (Essai) `bGameDecals=1` : le journal dit « decal: ... played / refused » ; regarder si des marques apparaissent sur l'armure.

## Essai 0.7.1
- [ ] Menu, page Settings : titres, réglages et aides au survol en français.
- [ ] Journal : la ligne « compat: Locational Damage AE found … Flesh and Steel found ».
- [ ] Un casque à bandes/cornes, frappé jusqu'à 25, 50, 75 : un morceau saute, tombe, cliquette, et le message le dit ; si rien de petit n'est près du coup, aucun message.
- [ ] **Flesh and Steel** : tuer un bandit dont l'épaulière est cassée ou l'armure cabossée, d'un coup qui le coupe : sa coupe reste (elle n'est pas remplacée une seconde après par la nôtre) ; pas de plantage.
- [ ] **CCOR** : réparer une armure de bandit → plaque de fourrure ; armure des Lames → lingot de corindon (ce que dit `reparation_ccor.md`).
- [ ] **Simple Degradation** : l'affûtage de tes pièces continue de baisser comme avant, indépendamment de notre usure.
- [ ] (Essai `bUnderBody=1`) la main montrée a la couleur de ta peau.

## Essai 0.7.2 (nuit du 09/12 : armures du jeu de base, taille minimale)
- [ ] **Armure impériale** (garde, légionnaire), F8 sur les épaules jusqu'à 100 : plus aucun petit anneau ne tombe (avant : un anneau de la sangle partait comme « épaulière ») ; l'épaulière impériale, soudée, ne part pas, la cuirasse s'use et se détruit.
- [ ] **Fer homme** (jeu de base) : l'épaulière gauche part avec la sangle en travers de la poitrine (même morceau du mesh) — dis-moi si ça te gêne.
- [ ] **Sombrage** : les manches partent comme « épaulières », le bras nu apparaît.
- [ ] **Acier, Guilde des voleurs** : épaulières, tassettes (et genouillères des voleurs) partent proprement.
- [ ] Menu, Settings, section Break : « Partie : taille minimale » (8) et « Partie : part minimale de son mesh » (0,15).

## Essai 0.7.3 (morphs du corps : RaceMenu, OBody)
- [ ] Casser une épaulière (F8) et faire quelques bosses, puis **changer la forme du corps** du personnage (RaceMenu : un curseur de corps, ou le poids ; ou OBody : un autre preset). Le journal peut dire « remorph: … built from our copy / built from a clean base ». La pièce prend la nouvelle forme, l'épaulière reste partie, les bosses restent **à la même profondeur** (pas plus creuses).
- [ ] Après ce changement de forme : **Maj + F8** (réparer) → l'épaulière revient, les bosses disparaissent. Avant la 0.7.3, la réparation pouvait ne rien remettre jusqu'au prochain rechargement.
- [ ] Même essai sur un PNJ du corps 3BA/UBE : chargement d'une zone, pièce cassée en combat, la forme du corps reste la sienne (pas de retour à la forme de base).
- [ ] Si quelque chose cloche : `bRemorphKeepOriginal=0` dans l'INI (ancien comportement) et envoie-moi le journal.

## Essai 0.7.4 (armures à physique HDT-SMP / FSMP)
- [ ] Une armure à physique (Lost Ark, BDOR Black Knight, Kitsune Hunter, Corsair…) : le journal dit « physics: … cut anyway ». Casser une épaulière (F8) : elle part, **pas de plantage**, le tissu/la cape continue de bouger.
- [ ] Le tissu physique peut encore « buter » contre la plaque partie, invisible, jusqu'à ce que l'armure soit remise : dis-moi si ça se voit.
- [ ] Réparer (Maj + F8), enlever et remettre l'armure, `smp reset` dans la console : pas de plantage.
- [ ] Au moindre plantage avec une armure physique : `bCutPhysicsParts=0` et envoie-moi le journal (+ le rapport de plantage).

## Essai 0.7.5 (coût)
- [ ] Après une dizaine de coups sur la même pièce (bosses) : les lignes « cut: … shown in N ms » du journal restent sous 5 ms pour une armure (hors cheveux) ; sinon, envoie-moi les lignes et le nom de l'armure.

## Essai 0.7.6 (première personne)
- [ ] Casser une épaulière ou une plaque de bras (F8), passer en vue subjective : ce qui est parti en 3e personne est parti sur tes bras, et **rien d'autre** ne disparaît en 1re personne.
- [ ] Une armure dont les plaques sont soudées en 1re personne : corrigé en 0.8.8 pour la plupart des épaulières (voir « Essai 0.8.8 ») ; certaines plaques de bras restent visibles en vue subjective (connu).

## Essai 0.7.7 (déchirures et éclats plus mesurés)
- [ ] Une robe ou une armure de cuir frappée jusqu'à 100 (menu : boutons de test) : elle est en lambeaux, mais **au plus un tiers** de chaque morceau part ; aucune sangle ni boucle ne disparaît entière par déchirure.
- [ ] Un casque à ornements frappé jusqu'à 100 : les éclats sont de **petits** morceaux (garnitures, rivets, cornes fines), pas une grosse partie du casque.

## Essai 0.7.8 (sauvegarde)
- [ ] Un compagnon avec une pièce abîmée d'un mod A, toi avec une pièce cabossée d'un mod B ; sauvegarder ; **désactiver le mod A** ; recharger : le journal dit « 1 dropped (plugin gone) », et **ta** pièce a toujours ses bosses et son usure (avant la 0.7.8, elle pouvait revenir fausse).
- [ ] Une sauvegarde faite avec une ancienne version (0.3 à 0.7.7) se recharge sans message d'erreur.

## Essai 0.7.9 (cheveux et bijoux, lecture d'avance)
- [ ] Une perruque ou des cheveux portés comme armure (BDOR, KS Hairdos…), une amulette, un diadème : les coups ne les usent pas, rien ne s'en détache, rien ne se déchire (menu Status : pas de barre qui monte pour eux).
- [ ] Au chargement d'une partie et en changeant d'armure : le journal dit « preload: … part(s) read in N ms » pour toi et tes compagnons, une ou deux lignes par seconde au plus.
- [ ] Premier coup en combat avec une armure lourde : la ligne « cut: … shown in N ms » est plus basse qu'avant (la lecture est déjà faite).

## Essai 0.8.0 (exclusions, sécurité, diagnostic)
- [ ] INI, section `[Exclusions]` : mettre `sPlugins=` le nom du .esp d'une de tes armures, recharger l'INI depuis le menu : cette armure ne s'use plus et rien ne s'en détache. Avec `bNoWear=0` : elle s'use et se détruit, mais rien ne s'en détache.
- [ ] `sArmors=ArmorIronCuirass` (nom d'éditeur, il faut powerofthree's Tweaks — tu l'as) : même chose pour la cuirasse de fer seule.
- [ ] Menu, page Status : bouton **Rapport de diagnostic** → message « diagnostic report written » ; le fichier `ProceduralArmorDestruction_diagnostic.txt` est à côté du journal (mods liés cochés, réglages changés, tes pièces, derniers avertissements).
- [ ] Si un jour une armure fait échouer la copie deux fois : le journal dit « safety: … cutting switched off for this session », elle continue de s'user sans rien perdre ; le rapport de diagnostic la nomme.

## Essai 0.8.1 (peaux, transformations, budget)
- [ ] Frapper une créature (loup, draugr sans armure), un PNJ nu, te transformer en **loup-garou** ou en **seigneur vampire** et te faire frapper : rien ne s'use (le journal peut dire « ignored - not a piece worn from the inventory »), aucune peau ne disparaît. Après la transformation, ton armure remise a toujours son état.
- [ ] Un combat contre beaucoup d'ennemis (plus de 12) : seuls les 12 premiers sont coupés ; les autres s'usent quand même. Un ennemi loin (archer à plus de 2 500 u) est coupé quand il s'approche.
- [ ] Après un chargement avec beaucoup de pièces abîmées autour : pas d'à-coup, les coupes reviennent en une ou deux secondes.

## Essai 0.8.2 (armes, pièces de légende)
- [ ] Un bandit à la **masse** contre ton armure de métal use plus vite qu'un bandit à l'épée (journal : « piece N » plus haut) ; une **épée** use plus vite une armure de **cuir** ; des **flèches** usent moins et leurs déchirures sont plus petites.
- [ ] Une pièce de légende (Armure d'ébène — Ebony Mail —, Peau du sauveur, ou une pièce d'une quête) : elle s'use environ 4 fois moins vite et s'arrête à 99 (jamais détruite) ; ses parties peuvent quand même se détacher.
- [ ] Menu : sections **Armes** et **Pièces de légende** en français.

## Essai 0.8.3 (bosses qui se creusent, ce qui peut casser, réparations)
- [ ] Frapper une pièce de métal jusqu'à ~90 : ses bosses sont nettement plus creuses qu'à ~20.
- [ ] Menu, page Status, **Ce qui peut casser** → « Regarder ce que je porte » : pour chaque pièce, les zones qui partent (« comes off »), celles qui restent faute de dessous, ou « no separate part ».
- [ ] **Rafistoler sur le terrain** (menu) avec la moitié du matériau : une pièce détruite redevient portable (50), une abîmée passe à 25 ; une épaulière tombée **ne revient pas** (forge). Sans matériau : le message dit ce qu'il faut. (Touche possible : `iFieldKey` dans `[Repair]`.)
- [ ] Près d'un **forgeron** (Adrianne, Eorlund, Balimund…, à moins de 400 u) : « Faire réparer par le forgeron » → il répare tout contre de l'or (le message donne le prix ; l'or va au forgeron). Loin de tout forgeron : « Aucun forgeron à proximité ». Pas assez d'or : le message donne le prix et ce que tu as.

## Essai 0.8.4 (nom de la pièce, profils, NFF)
- [ ] (Option `bStateInName=1`, désactivée par défaut) une pièce à 50 s'appelle « Cuirasse de fer (abîmée) » dans l'inventaire, « (détruite) » à 100 ; réparée, elle reprend son nom. Une pièce que tu as renommée ou enchantée garde son nom.
- [ ] Menu, page Settings, en haut : **Profil : Léger / Équilibré / Brutal / PC modeste** ; un clic change les réglages d'usure (ou de coût pour PC modeste) ; « Enregistrer dans l'INI » les garde.
- [ ] Un compagnon NFF avec une tenue définie, dont une pièce est détruite (essai avec `bDropRealItem=0` pour qu'elle reste dans son inventaire) : NFF la lui remet, on la lui retire ; au 3e essai en 30 s elle **t'est confiée** avec un message, et elle garde son état (à réparer).

## Essai 0.8.5 (morceaux sur le vrai sol)
- [ ] Casser une épaulière (F8) **en haut d'un escalier** ou **sur une pente** : le morceau tombe jusqu'au sol réel sous lui (plus bas que tes pieds s'il roule vers le bas), fait un petit rebond, puis reste posé — il ne flotte plus en l'air et ne traverse plus les marches.
- [ ] Sur un sol plat : même chose qu'avant (un petit rebond en plus).

## Essai 0.8.6 (coups lus sans Core Impact Framework)
- [ ] Par défaut (`iHitSource=0`, CIF installé) : rien ne change, le journal dit « hits: from Core Impact Framework ».
- [ ] `iHitSource=1` dans `[General]` : le journal dit « hits: read from the game » ; en combat, les pièces s'usent et cassent comme avant (lignes « blow (game) ») ; un coup paré au bouclier use le bouclier ; **chaque coup ne compte qu'une fois** (pas de ligne « blow (CIF) » en plus).
- [ ] Avec `iHitSource=1` : pas de dégâts en plus sur une épaule nue (normal : il faut CIF pour ça).

## Essai 0.8.7 (parade parfaite, masques, zone nue sans CIF, essai « terne »)
- [ ] **Parade parfaite** : lever ta garde (arme ou bouclier) juste avant le coup (moins d'un quart de seconde) : le journal dit « perfect parry - no wear », rien ne s'use. Garde levée longtemps avant : le coup paré use comme avant (réduit). Fenêtre : `[Weapons] fParryWindow`.
- [ ] Un **masque de prêtre dragon** (ou un masque de Miraak) : il s'use environ 4 fois moins vite et s'arrête à 99, comme les autres pièces de légende.
- [ ] Avec `iHitSource=1` : frappé sur une épaule nue, le journal dit « protection (game hits): … takes N more » et tu perds un peu plus de santé.
- [ ] (Essai, `[Dents] bDull=1`) une pièce de métal au-delà de 50 brille moins ; réparée, elle rebrille. **Vérifie qu'un bandit qui porte la même armure ne devient pas terne lui aussi** (sinon : remettre `bDull=0` et me le dire).

## Essai 0.8.8 (plaques soudées en vue subjective)
- [ ] En **vue subjective**, avec une cuirasse d'acier (ou de fer du Creation Club, de Fer nordique, d'os de dragon…) : fais partir une épaulière (F8 ou menu). Avant la 0.8.8, elle restait sur ton bras en vue subjective alors qu'elle était tombée en 3e personne ; maintenant elle disparaît aussi, avec un bord déchiqueté. Le journal dit « cut: '…' left shoulder: welded: N triangles ».
- [ ] Le bord découpé ne laisse **pas de trou sur le vide** (on voit ton bras ou une autre couche dessous). Sinon : `[Break] bFirstPersonWelded=0` et me le dire, avec le nom de l'armure.
- [ ] Réparer (Maj + F8 ou à l'établi) : la plaque revient aussi en vue subjective.

## Essai 0.8.9 (relecture du code : 4 défauts corrigés)
- [ ] Une pièce **enchantée ou améliorée par toi** (établi, enchanteur) détruite en combat : c'est bien **elle** qui tombe au sol, et ramassée elle a gardé son enchantement et son amélioration (avant, le jeu pouvait lâcher un autre exemplaire, sans eux).
- [ ] Avec `iHitSource=1` : un mage qui te lance une boule de feu ou un éclair n'use plus ton armure (le journal n'écrit pas de ligne « blow (game) » pour un sort) ; un coup d'arme **enchantée** ne compte qu'une fois (une seule ligne « blow (game) » par coup).
- [ ] Avec `iHitSource=1` : un ennemi presque mort, frappé sur une épaule nue, meurt par **ton** coup (tu as l'expérience, la prime s'il y en a une) ; nos dégâts en plus ne tuent jamais seuls.
- [ ] Une plaque qui tombe se pose **au sol**, jamais en l'air à hauteur d'épaule.

## Essai 0.9.0 (plaques sur les pentes)
- [ ] Fais tomber une épaulière **sur une pente** (colline, rampe, escalier) : la plaque se pose **le long de la pente**, plus à plat comme sur une table. Sur un sol plat, rien ne change.
- [ ] Contre un mur ou un rocher très raide (plus de 60°), la plaque reste à plat, au pied.

## Si quelque chose ne va pas
- Envoie-moi `ProceduralArmorDestruction.log` (les lignes « blow », « break », « cut », « piece »).
- Couper la chute du morceau : `bDropPiece=0` dans `SKSE\Plugins\ProceduralArmorDestruction.ini`.
- Trop rapide ou trop lent : menu Settings, ou `[Pieces]` dans l'INI. Plus de destruction : `bDestroyPieces=0`. Garder la cuirasse : `bDestroyBody=0`.
- Plus ou moins de dégâts sur l'épaule nue : `fBareDamageMult` (1.0 = aucun effet). Coût de la réparation : `iMaterialPerBroken`, `iMaterialPerDamaged`.
