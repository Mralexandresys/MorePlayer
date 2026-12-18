# MorePlayer : plan (plus de 4 joueurs sur serveur dédié)

Date : 2026-12-10. Complète `coop_max_players_analysis.md` (hôte co-op).
**Validé en jeu le 2026-12-18 sur CL 131596 (serveur réel) : 5 joueurs, skin, déplacement et arme OK.** Détail des patches finaux : section 7. Documentation de livraison : `README.md`, `DEVELOPERS.md`.

## 1. Analyse : ce qui bloque à 4

| # | Verrou | Constat | Solution | Nécessité |
|---|---|---|---|---|
| A | Refus de connexion | `ACrGameModeBase::PreLogin` : `GetNumPlayers() + GetNumSpectators()` comparé à `4` en dur (`cmp ebx, 4`, octets `83 FB 04`) | Patcher l'octet `04` avec `MaxPlayers` | Obligatoire |
| B | **Crash au 5e joueur** | `GetProfessionForNewPlayer` (appelé par `RestartPlayer`) part des 4 métiers, retire ceux déjà pris, puis fait `rand() % nb` (`idiv ecx`) sans tester `nb == 0` : division par zéro | Détour de la fonction | Obligatoire (absent de la 1re analyse) |
| C | Limite moteur | `AGameSession::AtCapacity` : CVar `net.MaxPlayersOverride`, sinon `MaxPlayers` de la config | `net.MaxPlayersOverride N` via `Console->ExecuteWithEngine` | 1 ligne, par sécurité |
| D | Places annoncées | `UCrExperienceDefinition::SessionMaxPlayerCount` (= 4) copié dans `NumPublicConnections` à la création de session (aussi en dédié) | Écrire `N` avant `ServerCreateSessionAutomatized` | Probable (rejoindre par la session) |

Appui côté loader : `ACrGameModeBase::PreLogin` et `ACrGameModeBase::GetProfessionForNewPlayer` sont déjà des clés de la table serveur
(`version_map.server.h`, CL 127004, mesurées sur le PDB serveur). Aucune adresse en dur ni motif de fonction à écrire.

Aucun mod existant trouvé qui lève la limite (recherche web du 2026-12-10).

## 2. Choix techniques

- **Serveur dédié uniquement** : configurations `Server Debug` / `Server Release`. Les clients n'installent rien (à confirmer au test).
- **Dossier** : `/home/alex/StarRupture-ModLoader/MorePlayer_Plugin/`, à côté de MapExtension, donc hors de son git.
  Le dossier parent est lui-même un dépôt : ajouter `MorePlayer_Plugin/` à son `.gitignore`.
- **Config** : `Enabled` (true), `MaxPlayers` (8, borné de 4 à 16). La limite technique du patch est 127.
- **`PLUGIN_MAP_MIGRATED`** (le serveur réel est en CL 131596, les en-têtes en 127004) : adresses des deux fonctions et champ `SessionMaxPlayerCount` pris dans la table du loader ; l'octet de `PreLogin` est trouvé par motif unique et refusé si le code diffère.
- **Patch A** : adresse de `PreLogin` par clé, recherche de `83 FB 04` dans le début de la fonction, exactement 1 occurrence sinon rien. Restaurer `04` à l'arrêt.
- **Détour B** : appeler l'original sous `__try/__except (EXCEPTION_INT_DIVIDE_BY_ZERO)` et renvoyer `rand() % 4` dans l'except.
  Raccourci assumé : les deux petits tableaux de la fonction ne sont pas libérés à chaque spawn concerné. Si ça gêne : compter les métiers pris avant d'appeler l'original.
- **B avant A** : si le détour B ne s'installe pas, ne pas appliquer A (sinon le 5e joueur fait tomber le serveur).

## 3. Arborescence

```
MorePlayer_Plugin/
  .git/  .gitignore  .gitattributes (*.sh eol=lf)
  README.md  AGENTS.md  LICENSE
  build.sh  summarize_build.sh
  MorePlayer_Plugin.sln  MorePlayer_Plugin.vcxproj
  src/  dllmain.cpp  plugin.cpp  plugin.h  plugin_config.h  plugin_helpers.h
  StarRupture-Plugin-SDK/   (clone local, ignoré par git)
```

Sorties : `build/Server Release/Plugins/MorePlayer_Plugin.dll`.

## 4. Étapes

### Phase 0 : prérequis
- [ ] Installer le serveur dédié StarRupture (introuvable sur ce PC) ou donner le chemin de son `.exe`.
- [ ] Vérifier que son CL est celui du SDK serveur (127004).
- [ ] Installer le ModLoader serveur à jour (le zip dans `Downloads` est en v1.14.4, date de juin 2026 : trop ancien probablement).
- [ ] Vérifier dans l'exe serveur : `83 FB 04` dans `PreLogin` et `idiv` non gardé dans `GetProfessionForNewPlayer`.
  Le registre peut différer du client : adapter les octets cherchés.

### Phase 1 : projet
- [ ] Créer le dossier, `git init`, `.gitignore`, ligne dans le `.gitignore` parent.
- [ ] Cloner `StarRupture-Plugin-SDK` dedans (même ref que MapExtension).
- [ ] `.sln` et `.vcxproj` depuis ceux de MapExtension, réduits au serveur ; importer `PluginGameBuild.props`.
- [ ] `build.sh` et `summarize_build.sh` repris et réduits.
- [ ] Squelette depuis `ExamplePlugin` ; premier build vide qui passe.
- [ ] Copier ce plan dans le nouveau dépôt, premier commit.

### Phase 2 : code
- [x] Config `Enabled`, `MaxPlayers`.
- [x] `OnPluginLoadHooks` : déclarer la fonctionnalité avec les deux clés.
- [x] Détour B.
- [x] Patch A.
- [x] CVar C.
- [x] Écriture D sur les `UCrExperienceDefinition` chargées, au démarrage puis à chaque début de monde. Journaliser l'ancienne et la nouvelle valeur.
- [x] `PluginShutdown` : retirer le détour, restaurer l'octet.

### Phase 3 : tests en jeu (serveur dédié)
- [ ] Log de démarrage : clés résolues, patch appliqué, D écrit **avant** la création de session. Sinon, intercepter `CreateHostingRequest`.
- [ ] 1 à 4 joueurs : aucune régression.
- [ ] 5e joueur : connexion, apparition, métier attribué, pas de crash.
- [ ] 5e joueur sans le mod côté client.
- [ ] Interface : liste des joueurs, choix du métier, couleurs, marqueurs.
- [ ] Mort et réapparition, déconnexion et reconnexion à plus de 4.
- [ ] Sauvegarde, redémarrage du serveur, rechargement avec plus de 4 personnages.
- [ ] `N + 1` refusé proprement.
- [ ] Avec `KeepTicking` (son faux joueur peut occuper une place ou un métier) et `ServerUtility`.
- [ ] Charge : tick serveur et bande passante à 6, 8 joueurs.

### Phase 4 : livraison
- [ ] README (installation, config, limites connues).
- [ ] Release GitHub, seulement si tu veux le publier (modèle `templates/release.yml` du SDK).

## 5. Risques

- Il faut au moins 5 clients réels pour valider : le principal obstacle pratique.
- Contenu Blueprint non visible dans le dump (UI, points d'apparition, sauvegarde) : peut supposer 4 joueurs.
- Deux joueurs auront le même métier au-delà de 4 ; effets inconnus.
- Chaque mise à jour du serveur demande un rebuild et de nouvelles lignes dans la table du loader.

## 6. Résultats de l'analyse IDA / SDK (CL 127004 client, 2026-12-18)

Rien d'autre qu'un `4` bloquant trouvé dans le code natif des classes joueur / session / sauvegarde.
Le jeu modélise 4 **métiers** (Engineer, Soldier, Medic, Scientist ; `NONE = 4`), un métier = un joueur :

| Endroit | Effet au 5e joueur |
|---|---|
| `ACrGameStateBase` (ctor) crée 4 emplacements `FCrPlayerProfessionState` (métier, PlayerId, possédé) | `SetPlayerSelectedProfession` ne trouve aucun emplacement libre et sort sans erreur : le joueur n'a pas de métier enregistré (`GetProfessionForPlayerId` rend `NONE`) |
| `ACrCharacterPlayerBase::SetProfession` refuse (rend false) si un autre joueur a déjà ce métier | le 5e joueur garde le métier par défaut de son pion, pas celui que renvoie notre détour |
| `CopyPlayerCharacterDataToReplicatedArray` boucle sur les 4 métiers (données de survie répliquées) | les joueurs au-delà de 4 ne sont pas dans ce tableau : sans doute absents des indicateurs d'équipe de l'interface |
| Sauvegarde des personnages `AllPlayersSaveData` | clé = identifiant réseau du joueur : pas de limite à 4 |
| `GetProfessionForNewPlayer` : `rand() % (métiers libres)` | division par zéro à 4 joueurs, traitée par notre détour |
| `ProfessionColors`, cosmétiques, menu de choix du métier (Blueprint) | non visibles dans le dump : à voir en jeu |

Aucune clé de configuration serveur pour le nombre de joueurs (`ParseSettings` / `InitFromSettings` n'en lisent pas).
Donc rien de plus à configurer côté plugin ; les risques restants sont fonctionnels (métier du 5e joueur, interface), pas des plantages connus.

## 7. Résultat final (2026-12-18, CL 131596)

Le 5e joueur ne se contentait pas de passer `PreLogin` : il fallait aussi.

| Patch | Pourquoi |
|---|---|
| E : `PlayerProfessionStates` agrandi à `4 + 4*(MaxPlayers-4)` entrées | `SetPlayerSelectedProfession` sortait sans rien enregistrer faute d'emplacement libre |
| F1 : `je` de `SetProfession` retiré (0x146EB0B34) | refus d'un métier déjà tenu par un autre pion |
| F2 : `jne` de `CanBePossessed` retiré (0x146E76D73) | idem pour la prise de possession |
| F3 : écriture du propriétaire retirée dans `SetPlayerSelectedProfession` (0x146EF5667) | les clients lisent le tableau répliqué : un métier « pris » est grisé dans leur menu |
| B bis : `GetProfessionForNewPlayer` renvoyant NONE (4) remplacé par un métier en rotation | `SetProfession(4)` est sans effet sur un pion déjà à 4 : pas de skin, arme figée |

Cause du « pas de skin » : métier du pion resté à 4 (NONE), vu avec le diagnostic `Pawns:`. Après correction, le log montre `returned 4, using a duplicate instead` puis `prof=0` puis le choix du joueur.

Écarts avec la section 1 : pas de crash par division par zéro observé (le jeu renvoie 4 avant), et les clients n'ont rien à installer.

Reste à faire : test à 6 joueurs et plus, test avec sauvegarde / rechargement, charge serveur. Chaque nouveau CL du jeu demande de revérifier les trois motifs d'octets (section 7 de `DEVELOPERS.md`).
