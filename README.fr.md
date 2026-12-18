# MorePlayer_Plugin

README anglais : `README.md`

`MorePlayer_Plugin` est un plugin du Mod Loader StarRupture pour le **serveur dédié**. Il lève la limite de 4 joueurs du jeu (8 par défaut, jusqu'à 16) et rend le 5e joueur et les suivants pleinement jouables : personnage, skin, déplacement, arme.

Seul le serveur l'installe. Les joueurs jouent avec le jeu normal, avec ou sans Mod Loader.

## Ce qu'il fait

Le jeu lie le nombre de joueurs à ses 4 métiers (Ingénieur, Soldat, Médecin, Scientifique), un joueur par métier. Le plugin lève chaque endroit où cela se voit :

| Quoi | Comment |
| --- | --- |
| Connexion refusée à 4 joueurs | la limite comparée dans `ACrGameModeBase::PreLogin` est remplacée par `MaxPlayers` |
| Plantage du serveur au 5e joueur | `GetProfessionForNewPlayer` divisait par zéro quand aucun métier n'était libre ; il donne maintenant un métier en rotation (un doublon) |
| 5e joueur sans skin, invisible, arme figée | le jeu renvoyait « aucun métier » ; tout nouveau joueur reçoit maintenant un vrai métier |
| Le menu refuse un métier déjà pris | les contrôles qui refusent un métier pris (`SetProfession`, `CanBePossessed`) sont retirés, et le propriétaire n'est plus écrit dans les emplacements de métier répliqués : les clients normaux voient chaque métier comme libre |
| Pas assez d'emplacements de métier | `PlayerProfessionStates` passe de 4 à `4 * (MaxPlayers - 3)` entrées |
| Limites moteur et session | `net.MaxPlayersOverride` et `UCrExperienceDefinition::SessionMaxPlayerCount` valent `MaxPlayers` |

Conséquence : **plusieurs joueurs peuvent avoir le même métier**, y compris les quatre premiers. La règle « un joueur par métier » du jeu disparaît tant que le plugin est actif.

Le plugin n'observe rien d'autre, n'ouvre aucun port réseau et ne modifie pas les sauvegardes.

## Prérequis

- Un **serveur dédié** StarRupture.
- [Mod Loader d'AlienX](https://github.com/AlienXAXS/StarRupture-ModLoader) **1.28.1 ou plus récent** sur le serveur (version serveur du Mod Loader).
- Rien chez les joueurs.

## Installation

1. Copier le contenu du dossier `Plugins/` de l'archive dans `StarRupture/Binaries/Win64/ModLoader/Plugins/` du serveur.
2. Redémarrer le serveur. Les patches ne sont posés qu'au démarrage : un serveur déjà lancé doit être redémarré.
3. Chercher `MorePlayer active, MaxPlayers=8` dans `modloader.log`.

`MorePlayer_Plugin.json` est le fichier de mise à jour du Mod Loader. Son seul champ est `manifest_url`, qui pointe vers le manifeste `latest/download` de la release. Tant qu'il est présent, le Mod Loader cherche une version plus récente au démarrage et remplace lui-même la DLL. Installer seulement la DLL seule désactive les mises à jour automatiques. On peut les désactiver pour tout le Mod Loader avec `[AutoUpdate] Enabled=0` dans `modloader.ini`.

## Configuration

Le plugin crée `ModLoader/Plugins/config/MorePlayer_Plugin.ini` :

```ini
[General]
Enabled=true
MaxPlayers=8
```

- `General.Enabled` : `false` désactive le plugin sans le retirer (défaut `true`).
- `General.MaxPlayers` : nombre maximal de joueurs, borné à 4..16 (défaut `8`). Seuls 5 joueurs ont été testés.

## Après une mise à jour du jeu

Les adresses du jeu (`PreLogin`, `GetProfessionForNewPlayer`, les décalages de membres) sont demandées au Mod Loader par leur nom : la même DLL suit les mises à jour tant que la table de versions du Mod Loader couvre la nouvelle version. Trois petits patches de code sont, eux, repérés par motif d'octets dans l'exécutable :

- le refus dans `SetProfession`,
- le contrôle dans `CanBePossessed`,
- l'écriture du propriétaire dans `SetPlayerSelectedProfession`.

Si un motif ne correspond plus après une mise à jour, le plugin le journalise et saute ce patch (le 5e joueur peut alors se voir refuser un métier ou rester sans skin) ; rien d'autre n'est touché. Vérifié sur la version CL 131596 du jeu. Signaler un écart avec les lignes `MorePlayer_Plugin` de `modloader.log`.

## Limites connues

- Testé à 5 joueurs sur CL 131596 ; 6 à 16 ne sont pas testés.
- Les joueurs au-delà de 4 ne sont pas dans les données de survie répliquées par métier (`CopyPlayerCharacterDataToReplicatedArray` boucle sur 4 métiers) : les indicateurs d'équipe de l'interface peuvent les omettre.
- Le code Blueprint (menus, cosmétiques, points d'apparition) n'est pas visible dans le dump du jeu et peut supposer 4 joueurs.
- Un autre mod qui ajoute un faux joueur au serveur (par exemple un mod anti-inactivité) occupe une place.

## Diagnostic

Le plugin journalise `GetProfessionForNewPlayer -> N` à chaque arrivée, et une liste `Pawns:` (pion, métier, propriétaire, contrôleur) quand un pion de joueur apparaît, change ou disparaît. Joindre ces lignes à tout rapport de bug.

## Compilation (WSL + Visual Studio Windows, toolset v143)

```bash
git clone <ce dépôt>
cd MorePlayer_Plugin
# le Plugin SDK n'est pas suivi ici : le cloner à côté des sources (son Game SDK est un sous-module, Server/ est utilisé)
git clone --recurse-submodules https://github.com/AlienXAXS/StarRupture-Plugin-SDK.git
./build.sh release --summary
```

Sortie : `build/Server Release/Plugins/MorePlayer_Plugin.dll`. Voir `DEVELOPERS.md` pour l'organisation et le workflow de release.

## Licence

Le code de `MorePlayer_Plugin` est distribué sous licence MIT. Voir `LICENSE`. Les composants et références tiers sont dans `THIRD_PARTY_NOTICES.md`.
