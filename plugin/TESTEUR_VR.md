# Procedural Armor Destruction, édition VR 0.3.1 : premier essai

**Personne n'a encore vu cette version en VR.** Elle a seulement été construite et essayée hors du jeu. Elle peut planter ou ne rien faire. Prends un profil à part et une sauvegarde que tu peux perdre, et ne continue pas ta partie dessus.

## Il faut
- Skyrim VR 1.4.15 avec SKSEVR
- VR Address Library for SKSEVR, dernière version (sans elle, le jeu s'arrête au démarrage)
- Core Impact Framework : conseillé, mais fais l'essai 10 sans lui
- Un mod qui écrit un rapport de plantage et marche en VR : très conseillé
- Pas nécessaires : Community Shaders, SKSE Menu Framework, VRIK, HIGGS, PLANCK. Si tu les as, dis-le.

Installe le zip avec ton gestionnaire de mods et active `ProceduralArmorDestruction.esp`. N'installe pas la version SE/AE du mod en même temps. Tous les réglages sont dans `Data\SKSE\Plugins\ProceduralArmorDestruction.ini`.

## Ce que fait cette version
L'armure des ennemis et des compagnons s'use, se troue, perd des pièces et montre le corps dessous. **Ta propre armure s'use et se répare, mais les trous n'y sont pas dessinés** (`[VR] bPlayerMesh=0`). **Nouveau dans la 0.3 : le kit répare la pièce que tu choisis** (voir plus bas). Sont éteints : les marques fines, les cheveux sous le casque, l'usure des armes, les phrases dites par les gens et le prix selon l'usure.

## Le kit de réparation en VR
1. En avoir un : fabrique « Field Repair Kit » à une forge (3 lingots de fer, 1 cuir, 2 lanières de cuir, 1 bois de chauffage), ou dans la console : `help "field repair kit" 4`, puis `player.additem <numéro> 1`. Prends celui de la ligne MISC, pas l'ancien « (old) ».
2. Le poser : clique dessus dans l'inventaire (Divers), ou dépose-le. Il se déplie au sol devant toi.
3. L'activer, comme un coffre. Il demande : réparer une pièce, reprendre, laisser.
4. « Réparer une pièce » : choisis Armures ou Vêtements, puis le numéro de la pièce dans la liste, puis « La réparer ». Elle est réparée **aussitôt**, pour son propre matériau, comme à un établi (lingot de fer pour le fer, lanières pour le cuir…) ; rien si elle est peu usée. Pas d'agenouillement, pas de changement de vue, tes mains restent libres. Les armes n'y sont pas : leur usure est éteinte dans cette version.
5. Le déplacer : reprends-le, puis pose-le ailleurs.

**Essai, éteint au départ :** avec `[VR] bKitHands=1`, tu répares toi-même : choisis une pièce et « La réparer », puis frappe la petite enclume avec ta main, un marteau ou n'importe quelle arme. Chaque coup sonne et fait des étincelles ; le 6e répare (`iKitBlows`).

## Les essais (environ 30 minutes ; arrête quand tu veux)
Note pour chacun : bon, mauvais ou plantage.
1. Le jeu arrive au menu principal, et ta sauvegarde se charge. Si le mod ne fait ensuite rien du tout, cherche « does NOT load » dans son journal : ta VR Address Library est trop ancienne. Envoie-nous ce journal.
2. Près de quelqu'un en armure, regarde-le et appuie plusieurs fois sur **F8** au clavier (fenêtre du jeu active). Des trous apparaissent-ils, puis une pièce tombe-t-elle ?
3. **Ferme un œil, puis l'autre.** Le trou et le corps dessous sont-ils au même endroit dans les deux yeux ? Est-ce que ça clignote ?
4. Le corps sous le trou est-il bon (couleur de peau, place, rien d'invisible) ?
5. Frappe un bandit en armure, une dizaine de fois sur la même épaule. Les dégâts sont-ils là où tu frappes ?
6. Pareil à l'arc, puis avec un sort. Si quelqu'un porte une tenue en plusieurs pièces (jupe, bas ou manches à part), frappe aussi une de ces pièces : s'ouvre-t-elle sur la peau, sans vide derrière ?
7. Ramasse une pièce tombée. Est-elle posée normalement au sol ?
8. Laisse un ennemi te frapper, puis va à un établi d'armure ou une forge. Ton armure est-elle réparée, et le matériau payé ? **Maj + F8** répare gratuitement tout ce que tu portes.
9. Kit de réparation, avec ton armure abîmée :
   - a. Clique dessus dans l'inventaire. Est-il bien à plat au sol, **devant toi**, visible dans les deux yeux ?
   - b. Reprends-le, puis dépose-le à la place. Même résultat ?
   - c. Active-le. La question s'affiche-t-elle, et peux-tu répondre avec tes manettes ? Si ça plante ou si tu ne peux pas répondre, mets `[VR] bKitMenu=0` et recommence.
   - d. Avec deux pièces abîmées ou plus, choisis-en une. **Peux-tu lire toute la liste dans le casque, et atteindre chaque numéro et « Retour » ?** Seule cette pièce est-elle réparée, et son matériau payé ? La liste revient-elle ? Reprends ensuite le kit.
   - e. Mets `[VR] bKitHands=1`, relance, abîme ton armure, répare. Frappe l'enclume doucement, puis vivement ; à main nue, puis avec une arme. Chaque coup compte-t-il une seule fois ? Trop dur, trop facile ? L'enclume est-elle trop basse ?
10. Désactive Core Impact Framework et refais l'essai 5.
11. Sauvegarde, quitte, recharge : le kit est-il resté où tu l'as posé ? L'armure abîmée d'un compagnon l'est-elle toujours ?
12. Bats-toi contre cinq personnes ou plus : le jeu ralentit-il ?
13. En dernier, seulement si tout va bien : mets `[VR] bPlayerMesh=1`, relance, regarde tes bras et ton corps pendant qu'on te frappe. Dis si tu as VRIK.
14. Si tu as RaceMenu ou OBody : change le corps d'un **compagnon** dont l'armure est abîmée. Un plantage ? Si le journal dit « the shape RaceMenu keeps is too short », mets `[VR] bFitKeptShape=1` et recommence.
15. Seulement avec le réglage de l'essai 13, et si tu as RaceMenu : avec une armure abîmée, ouvre RaceMenu (`showracemenu` dans la console), change de race ou de corps, puis ferme-le. Ça ne devrait plus planter ; personne ne l'a encore vérifié en jeu.

## Ce qu'il faut renvoyer
Depuis `Documents\My Games\Skyrim VR\SKSE\` :
- `ProceduralArmorDestruction.log`, et `ProceduralArmorDestruction.1.log` à `.4.log` s'ils existent
- `ProceduralArmorDestruction_diagnostic.txt` s'il existe
- `sksevr.log`
- le rapport de plantage si le jeu a planté

Ajoute tes réponses, ton casque, ta liste de mods, et une image de chaque œil si quelque chose est faux. Les journaux peuvent contenir ton nom d'utilisateur Windows dans les chemins : enlève-le avant de les publier.
