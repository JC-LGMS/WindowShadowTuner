**Français** | [English](README.en.md)

# WindowShadowTuner

Règle la **taille/le flou** et l'**intensité** des ombres natives des fenêtres de
Windows, sans outil tiers comme Windhawk : un CLI (`WindowShadowTuner.exe`), une
interface graphique native (`WindowShadowTunerGui.exe`) et un petit payload
injecté dans `dwm.exe` (`WindowShadowTunerPayload.dll`).

Windows ne propose qu'un interrupteur global « Afficher les ombres sous les
fenêtres » (Options de performances). Le réglage fin des ombres est calculé
dans `uDWM.dll` par `CWindowBorder::GetShadowParameters` ; le payload accroche
cette fonction et met à l'échelle ses sorties. C'est le même principe que le mod
Windhawk « Windows Shadows Tuner » de HaVeN80, mais tout le code est ici et
l'outil ne dépend d'aucun logiciel externe.

## Fonctionnalités

- Intensité de l'ombre : **0 à 300 %** (100 % = ombre d'origine de Windows,
  50 % = plus discrète, 0 % = invisible).
- Taille et flou de l'ombre : **0 à 150 %** (100 % = origine ; à 0 %, les
  rayons sont nuls et l'ombre n'est plus dessinée).
- Désactivation (`off`) : restaure immédiatement les ombres d'origine.
- **Réinitialisation** (`reset` ou bouton **Réinitialiser**) : remet intensité
  et taille/flou à 100 % (ombre d'origine) sans changer l'état
  activé/désactivé.
- Réglage appliqué aux fenêtres déjà ouvertes (bascule interne du réglage
  système, sans écriture dans le profil).
- **Interface graphique native Win32/GDI+** reprenant les principes de
  BacklightSync / SoundIconHider : cartes arrondies, interrupteur et boutons
  pas-à-pas dessinés en owner-draw, thème `Auto` / `Clair` / `Sombre` avec
  couleur d'accentuation Windows et barre de titre accordée, adaptation aux DPI
  par moniteur, mémorisation de la position de la fenêtre (`GuiX`/`GuiY`),
  instance unique, navigation clavier (Tab, Espace/Entrée), réglages par
  utilisateur dans `HKCU`.
- **Démarrage avec Windows** (optionnel) : tâche planifiée `WindowShadowTuner`
  qui exécute `WindowShadowTuner.exe resume` à l'ouverture de session avec les
  privilèges les plus élevés (sans invite UAC, même sur batterie) pour
  réinjecter le payload dans le nouveau `dwm.exe` — uniquement si le réglage
  enregistré est activé. L'exécutable et la DLL sont copiés dans un dossier
  protégé (`%ProgramData%\WindowShadowTuner\task`, écriture réservée aux
  administrateurs) pour que la tâche ne lance pas un fichier modifiable par
  l'utilisateur. Aucun service, aucun processus résident ; aucun réglage
  Windows existant n'est modifié durablement.
- **Mise à jour du payload à chaud** : si `bin\WindowShadowTunerPayload.dll`
  diffère de la copie chargée dans `dwm.exe`, `status` l'indique, `on`/`apply`
  avertissent et l'interface affiche `À recharger` ; `WindowShadowTuner.exe
  reload` (administrateur) redémarre `dwm.exe` puis réinjecte la nouvelle DLL.
- **Vérification opt-in des mises à jour** : bouton « Vérifier les mises à
  jour » dans le panneau À propos ou commande `update-check` (API GitHub
  Releases via WinHTTP, délais et limite de taille ; aucun appel automatique,
  aucun téléchargement ni exécution).

## Téléchargement

Les versions publiées sont disponibles dans les
[releases GitHub](https://github.com/JC-LGMS/WindowShadowTuner/releases)
(archive `WindowShadowTuner-vX.Y.Z.zip` avec les exécutables, la DLL payload,
la licence et la documentation). Un push sur `main` touchant `src/`, `build.cmd`,
`tests/`, `tools/` ou le workflow déclenche la compilation et les tests ; la
release patch suivante `vX.Y.Z` n'est publiée que si `src/` ou `build.cmd` a
changé.

## Utilisation

### Interface graphique

```powershell
cd bin
.\WindowShadowTunerGui.exe
```

- **Ombres des fenêtres** : l'interrupteur active/désactive le réglage.
  - Payload déjà chargé dans `dwm.exe` : l'activation et la désactivation sont
    immédiates, **sans élévation**.
  - Payload absent (démarrage de Windows, redémarrage de DWM) : l'activation
    enregistre le réglage puis lance `WindowShadowTuner.exe on` élevé (invite
    UAC) ; c'est le seul chemin qui peut injecter dans `dwm.exe`. Refuser
    l'UAC annule l'activation (l'interrupteur revient à désactivé).
  - Payload refusé (uDWM inconnue) : la fenêtre affiche le motif du refus.
- **Intensité** (0 à 300 %) et **Taille et flou** (0 à 150 %) : boutons − / +,
  pas de 5, appliqués en direct au payload quand il est actif.
- **Réinitialiser** (pied de fenêtre) : remet intensité et taille/flou à
  100 % (ombre d'origine), sans changer l'état activé/désactivé ; appliqué en
  direct si le payload est prêt, sans UAC.
- **Thème** : `Auto` (suit Windows), `Clair`, `Sombre` — mémorisé dans
  `GuiTheme`, avec la couleur d'accentuation Windows.
- **Langue** : `Auto` (suit la langue d'affichage de Windows), `FR`, `EN` —
  mémorisé dans `Language` (0 auto, 1 français, 2 anglais). Le changement est
  immédiat dans l'interface (titre, cartes, libellés, noms d'accessibilité,
  messages d'erreur) et le CLI suit le même réglage ; une modification faite
  par `WindowShadowTuner.exe language` pendant que la fenêtre est ouverte est
  reprise à la seconde suivante.
- **Démarrer avec Windows** : l'interrupteur installe/retire la tâche planifiée
  en lançant `WindowShadowTuner.exe autostart on|off` élevé (invite UAC au
  changement). `autostart on` copie l'exécutable et sa DLL dans
  `%ProgramData%\WindowShadowTuner\task` (dossier protégé) et la tâche lance
  cette copie ; relancer `autostart on` après une mise à jour rafraîchit la
  copie. Activée, la tâche réapplique le réglage enregistré à chaque ouverture
  de session, sans UAC ; si le réglage est désactivé au moment du logon, elle
  ne fait rien. L'état est relu à l'activation de la fenêtre et toutes les 10 s
  à partir du XML de la tâche (sans lancer de processus) : une tâche désactivée
  ou pointant vers un autre chemin n'est pas comptée comme active ; réactiver
  l'interrupteur la réenregistre.
- **Carte État** : réglage actif/inactif, intensité, taille et flou, état du
  payload dans `dwm.exe` (`Absent`, `Démarrage`, `Hooks installés`, `Refusé`,
  `À recharger` si `bin\WindowShadowTunerPayload.dll` diffère de la copie
  chargée), réglage appliqué oui/non, version `uDWM` prise en charge.
- **Pied de fenêtre** : bouton **À propos** (panneau modal harmonisé avec
  KeyBacklight Sync et TraySlim : nom, version, description, licence
  GPL-3.0-or-later, copyright, lien cliquable vers le dépôt GitHub et vers la
  release si une version plus récente est trouvée, remerciements, statut de
  mise à jour, bouton « Vérifier les mises à jour » grisé pendant la
  vérification et bouton **Fermer** accentué, fenêtre 480 × 470), panneau
  utilisable au clavier (Tab/Maj+Tab entre les liens et boutons, Entrée/Espace
  pour activer, Échap pour fermer, anneau de focus visible, focus initial sur
  **Fermer**), bouton **Réinitialiser** à droite et numéro de version centré
  (`vX.Y.Z`).
- Fermer la fenêtre quitte l'interface ; le payload continue de régler les
  ombres dans `dwm.exe`. Une deuxième exécution de l'interface ramène la
  fenêtre existante au premier plan. Les modifications faites par le CLI
  pendant que l'interface est ouverte sont reprises dans la seconde.

### Ligne de commande

```powershell
cd bin

.\WindowShadowTuner.exe status
.\WindowShadowTuner.exe status --json             # même état en JSON (clés stables en anglais)
.\WindowShadowTuner.exe apply --size 120            # taille/flou à 120 %, intensité inchangée
.\WindowShadowTuner.exe apply --intensity 80        # intensité à 80 %
.\WindowShadowTuner.exe apply --size 110 --intensity=90
.\WindowShadowTuner.exe reset                       # intensité et taille/flou à 100 % (état inchangé)
.\WindowShadowTuner.exe on                          # réapplique le réglage enregistré
.\WindowShadowTuner.exe off                         # restaure les ombres d'origine
.\WindowShadowTuner.exe resume                      # réapplique le réglage s'il est activé, sans le modifier (tâche d'ouverture de session)
.\WindowShadowTuner.exe autostart on                # installe la tâche planifiée d'ouverture de session (administrateur)
.\WindowShadowTuner.exe autostart off               # retire la tâche planifiée (administrateur)
.\WindowShadowTuner.exe autostart status            # état de la tâche planifiée
.\WindowShadowTuner.exe language                    # langue courante et langue effective
.\WindowShadowTuner.exe language auto               # suit la langue d'affichage de Windows
.\WindowShadowTuner.exe language fr                 # force le français (interface + CLI)
.\WindowShadowTuner.exe language en                 # force l'anglais (UI + CLI)
.\WindowShadowTuner.exe theme                       # thème de l'interface (auto/light/dark)
.\WindowShadowTuner.exe theme dark                  # force le thème sombre (ou light, auto)
.\WindowShadowTuner.exe version                     # version (alias : --version, -v)
.\WindowShadowTuner.exe about                       # informations sur l'application
.\WindowShadowTuner.exe update-check                # vérifie si une nouvelle version est publiée (opt-in, réseau)
.\WindowShadowTuner.exe reload                      # remplace le payload chargé par la version de bin\ (redémarre dwm.exe ; administrateur)
.\WindowShadowTuner.exe selfcheck                   # auto-contrôle du CLI (sans dwm.exe ni registre)
.\WindowShadowTuner.exe help                        # aide (aussi --help, -h, /?)
```

- La langue (0 auto, 1 français, 2 anglais) est enregistrée dans
  `HKCU\Software\WindowShadowTuner\Language` (défaut : auto). En mode auto, la
  langue est le français si la langue d'affichage de Windows est le français,
  l'anglais sinon. `language` sans argument affiche le mode et la langue
  effective ; la sortie du CLI (y compris `help`, erreurs, `status`,
  `autostart`) suit la langue courante.
- Le thème de l'interface (0 auto, 1 clair, 2 sombre) est enregistré dans
  `HKCU\Software\WindowShadowTuner\GuiTheme` ; `theme` sans argument l'affiche,
  `theme auto|light|dark|status` (ou `clair`/`sombre`) le règle. L'interface
  ouverte le reprend au plus tard 10 s après (ou à la prochaine activation).
- **Version par tags Git** : `build.cmd` appelle `tools\version.ps1`, qui génère
  `build\Version.generated.h` à partir des tags `vX.Y.Z` (en CI, depuis
  `APP_VERSION` calculé à partir du dernier tag ; en local, dernier tag avec
  suffixe `-dev`/`-dirty` si HEAD n'est pas exactement sur un tag). Aucun
  numéro à modifier ni fichier de version à commiter. Elle est affichée en pied
  d'interface, dans le panneau À propos, dans `status`, `version`, `about` et
  dans les propriétés Windows des exécutables (`FileVersion`/`ProductVersion`,
  ressource `.rc`). Un clone superficiel doit contenir l'historique complet
  (`fetch-depth: 0`) pour un numéro exact. CI (`.github\workflows\release.yml`) :
  push sur `main` touchant `src/**` ou `build.cmd` (et lancement manuel) →
  build, auto-contrôles, smoke test, tag patch suivant `vX.Y.Z` et release
  (binaires, payload, README et CHANGELOG FR/EN, `LICENSE`, `SHA256SUMS.txt`,
  zip portable) une fois la version du binaire vérifiée égale au tag ; les
  pull requests exécutent build et tests sans release ; actions épinglées SHA
  et Dependabot actif. Un push sur `main` touchant `tests/`, `tools/` ou le
  workflow exécute aussi build et tests, mais ne crée pas de release si
  `src/` et `build.cmd` n'ont pas changé.
- `update-check` est strictement opt-in : appel WinHTTP uniquement sur demande
  explicite (CLI ou bouton), timeouts, limite de taille, aucun téléchargement
  automatique ; code 0 si à jour ou version plus récente trouvée, 1 en cas
  d'erreur réseau/HTTP (par exemple dépôt sans release publiée).
- Les réglages (`Enabled`, `Intensity`, `Size`) sont enregistrés dans
  `HKCU\Software\WindowShadowTuner`. `apply` active le réglage ; `apply` sans
  option équivaut à `on`.
- `reset` remet `Intensity` et `Size` à 100 % (ombre d'origine) sans changer
  `Enabled` : si le réglage est activé, il est réappliqué (même chemin que
  `apply`, donc UAC seulement si le payload est absent) ; s'il est désactivé,
  seules les valeurs par défaut sont enregistrées, sans UAC.
- `status --json` écrit un objet JSON (UTF-8) à clés stables en anglais :
  `version`, `enabled`, `intensity`, `size`, `autostart`
  (`enabled`/`disabled`/`stale`/`absent`), `udwmVersion` et `payload`
  (`present`, `state` parmi `absent`/`initializing`/`refused`/`ready`, puis
  `message`, `outdated`, `applied`, `appliedEnabled`, `appliedIntensity`,
  `appliedSize`, `requestSeq`, `appliedSeq`, `pending` quand le payload est
  prêt). Le code de sortie reste 0 ; une option inconnue renvoie 2.
- **L'injection dans `dwm.exe` exige les droits administrateur**
  (`SeDebugPrivilege`). Au premier `on`/`apply`, ouvrez un terminal
  « Exécuter en tant qu'administrateur ». Si l'élévation manque, le réglage est
  enregistré mais pas appliqué (message explicite, code de sortie 1).
- Une fois le payload chargé, `status`, `apply`, `on` et `off` fonctionnent
  **sans élévation** tant que `dwm.exe` tourne.
- Le payload reste chargé dans `dwm.exe` jusqu'à son prochain démarrage
  (redémarrage de Windows, changement de session ou crash de DWM). Pour qu'il
  soit réinjecté automatiquement à chaque ouverture de session, activer
  `autostart on` (ou l'interrupteur « Démarrer avec Windows » de l'interface) :
  la tâche planifiée `WindowShadowTuner` exécute `WindowShadowTuner.exe resume`
  au logon avec les privilèges les plus élevés, sans invite UAC, et seulement
  si `Enabled=1`. Sans cette tâche, relancer `on`/`apply` en administrateur ou
  rouvrir l'interface et réactiver (invite UAC). `resume` est la commande
  utilisée par la tâche : elle réapplique le réglage enregistré sans le
  modifier et ne fait rien si `Enabled=0`.
- `on` et `apply` ne remplacent jamais une DLL déjà chargée dans `dwm.exe` :
  si `bin\WindowShadowTunerPayload.dll` diffère de la copie chargée (déposée
  dans `%ProgramData%\WindowShadowTuner`), ils affichent un avertissement et
  `reload` (administrateur) redémarre `dwm.exe` puis réinjecte la nouvelle
  version. Sans `reload`, une nouvelle DLL n'est prise en compte qu'au
  prochain démarrage de DWM ou de Windows.
- `autostart status` distingue une tâche absente, activée, désactivée ou
  périmée (chemin d'action différent de
  `%ProgramData%\WindowShadowTuner\task\WindowShadowTuner.exe`).

`status` affiche le réglage enregistré, l'état détaillé de la tâche de
démarrage avec Windows, l'état du payload (absent, en cours, hooks installés,
refusé), un éventuel binaire obsolète, et le cas échéant la requête non encore
appliquée.

## Fonctionnement

1. Le CLI crée une section de mémoire partagée de session
   (`Local\WindowShadowTunerShared`), un événement auto-reset
   (`Local\WindowShadowTunerEvent`) et un mutex de publication
   (`Local\WindowShadowTunerRequest`), tous avec une DACL `Everyone` car
   `dwm.exe` tourne dans le compte `DWM-1`, pas le nôtre. Toute publication
   (CLI ou interface) prend le mutex, écrit la requête (`enabled`, `intensity`,
   `size`), incrémente un numéro de séquence, signale l'événement puis attend
   `appliedSeq >= seq` : deux publications concurrentes sont sérialisées et la
   plus récente gagne.
2. S'il n'y a aucun payload en vie, le CLI s'élève, active `SeDebugPrivilege`,
   trouve le `dwm.exe` de la session, copie le payload dans
   `%ProgramData%\WindowShadowTuner\WindowShadowTunerPayload.dll` puis l'y
   injecte par `CreateRemoteThread` + `LoadLibraryW`. La copie est nécessaire
   car `dwm.exe` tourne dans le compte `DWM-1`, qui n'a pas accès aux dossiers
   personnels (ex. `C:\Perso`) ; ce dossier de dépôt donne la lecture à
   `Everyone` et l'écriture uniquement aux administrateurs et à `SYSTEM`. S'il
   existe déjà, son propriétaire doit être Administrateurs, SYSTEM ou
   l'utilisateur courant, et ce ne doit pas être un lien ou une jonction ;
   sinon le dépôt échoue (erreur 5).
3. Le payload charge `uDWM.dll`, vérifie que le build correspond exactement
   (horodatage, `SizeOfImage`, prologues des deux fonctions) puis installe
   deux hooks MinHook :
   - `CWindowBorder::GetShadowParameters` : multiplie `radius1`/`radius2` par
     l'échelle de taille et `alpha1`/`alpha2` par l'échelle d'intensité
     (bornés à 1) ;
   - `CWindowBorder::CCachedBorderBrush::GetBorderBrush` : DWM met les pinceaux
     de bordure en cache par rayon, DPI, couleur et styles, sans inclure les
     paramètres d'ombre. Pour éviter qu'un pinceau déjà en cache (notamment
     pour les barres de titre sombres) ne soit resservi avec d'anciennes
     valeurs, le hook glisse dans les bits de mantisse de la couleur une clé
     de 16 bits propre au réglage (écart visuel négligeable). Chaque réglage a
     ainsi sa propre entrée de cache ; à 100 %/100 % ou désactivé, la clé est
     nulle et la couleur d'origine est transmise telle quelle.
4. Pour appliquer le réglage aux fenêtres existantes, le processus appelant
   (CLI, interface ou auto-test), après l'acquittement du payload, bascule
   `SPI_SETDROPSHADOW` (FALSE puis TRUE après 300 ms, sans `fWinIni`, donc
   sans écrire dans le profil) si `refreshSeq` a changé : DWM reconstruit ses
   ombres et redemande ses pinceaux, qui retombent sur la clé du réglage
   courant. La bascule n'est pas faite dans `dwm.exe` : un `reload` ou un
   crash de DWM ne peut donc plus laisser « Afficher les ombres sous les
   fenêtres » désactivé.
5. Le payload répond dans la section (état prêt, séquence appliquée, message
   ou motif de refus). Entre deux réglages il est endormi
   (`WaitForSingleObject` sur l'événement) : aucun réveil périodique dans
   `dwm.exe`. À chaque réveil il applique les échelles, incrémente `refreshSeq`
   si les valeurs effectives changent, puis publie `appliedSeq`. Chaque
   publication (réglage et `appliedSeq`) est atomique (une seule valeur 64 bits
   pour `enabled`/`intensité`/`taille`), donc pas de lecture déchirée entre
   CLI et interface. Repli si l'événement est absent : interrogation toutes
   les 100 ms.
6. `off` met `enabled = 0` : le hook laisse passer les valeurs d'origine, la
   clé de cache redevient nulle et DWM reconstruit les ombres normales. Les
   hooks restent posés jusqu'au redémarrage de DWM, sans effet.
7. L'interface graphique lit les mêmes valeurs HKCU et ouvre la section en
   lecture/écriture : quand le payload est prêt (`ready = 1`), elle publie
   directement les requêtes (interrupteur, −/+, désactivation) sans élévation.
   Si la section est absente, la seule action qui en crée une est l'injection :
   l'interface enregistre `Enabled=1` puis exécute le CLI `on` via
   `ShellExecuteEx` (`runas`), attend sa fin et relit l'état ; si le CLI échoue
   alors que le payload est en fait actif, l'interface resynchronise `Enabled=1`
   au lieu de désactiver le réglage. Un timer d'une seconde recharge HKCU, la
   section et la langue ; l'état du binaire chargé est revérifié toutes les
   10 s (comme le thème et l'état de la tâche planifiée, lu dans le XML de la
   tâche) et sur activation de fenêtre ; la position de la fenêtre est
   enregistrée à la fermeture. L'interface n'est pas résidente : sa fermeture
   ne retire pas le payload.
8. Démarrage avec Windows : `autostart on` copie (une fois élevé)
   `WindowShadowTuner.exe` et `WindowShadowTunerPayload.dll` dans
   `%ProgramData%\WindowShadowTuner\task`, dossier protégé par la même DACL que
   le dépôt du payload (lecture/exécution pour `Everyone`, écriture pour les
   administrateurs et `SYSTEM`), puis enregistre via les cmdlets
   `ScheduledTasks` de PowerShell une tâche planifiée `WindowShadowTuner`
   déclenchée à l'ouverture de session de l'utilisateur courant, en jeton
   interactif avec le niveau `HighestAvailable`, action
   `"%ProgramData%\WindowShadowTuner\task\WindowShadowTuner.exe" resume`,
   démarrage autorisé sur batterie et sans arrêt au passage sur batterie. Au
   logon, `resume` ne fait rien si `Enabled=0` ; sinon il crée la section,
   dépose le payload dans `%ProgramData%\WindowShadowTuner` puis l'injecte dans
   le `dwm.exe` de la session (déjà élevé, donc sans UAC) et applique le
   réglage. La tâche ne peut donc pas exécuter un binaire modifié par
   l'utilisateur. `autostart off` supprime la tâche via `schtasks /Delete` (la
   copie protégée reste sur le disque) ; `autostart status` et l'interface
   lisent le XML interne de la tâche
   (`%SystemRoot%\System32\Tasks\WindowShadowTuner`, repli
   `schtasks /Query /TN … /XML` analysé par le même parseur) et distinguent une
   tâche activée, désactivée, périmée (autre chemin) ou absente.
9. Optimisations : le payload ne se réveille plus 10 fois par seconde dans
   `dwm.exe` (aucun réveil au repos, réveil par événement) ; l'interface fait
   la bascule `SPI_SETDROPSHADOW` (≈ 300 ms) dans un thread de fond, donc les
   clics −/+ ne bloquent pas pendant cette reconstruction ; le CLI, lui,
   attend la fin de la bascule avant de rendre la main ; l'interface ne lance
   plus de processus pour suivre l'état de la tâche planifiée (lecture directe
   du XML local) ; CLI et interface sondent les séquences toutes les 5 ms au
   lieu de 25 ms. Mesure avant optimisation : 150 à 220 ms de blocage par
   clic −/+.
10. Mise à jour du payload : `status`, `on`/`apply` et l'interface comparent
    `bin\WindowShadowTunerPayload.dll` à la copie de `%ProgramData%` réellement
    chargée par `dwm.exe` (comparaison octet par octet). En cas de différence,
    avertissement et mention `À recharger` ; `reload` (élevé) arrête `dwm.exe`
    (Windows le relance aussitôt), attend le nouveau processus puis réinjecte la
    DLL de `bin\`. Le payload patiente jusqu'à 5 s si `uDWM.dll` n'est pas
    encore chargé dans le nouveau `dwm.exe`.

## Compilation

```bat
build.cmd
```

Prérequis :

- Visual Studio 2019 Build Tools ou version ultérieure avec la charge de
  travail C++ x64 (détection via `vswhere.exe`, repli sur Visual Studio 2019
  Build Tools) ; dernière norme C++ supportée par le compilateur
  (`/std:c++23` ou `/std:c++23preview` sur un Visual Studio récent, repli
  `/std:c++20`) ; Windows SDK avec WinHTTP (`winhttp.lib`) ;
- MinHook 1.3.3 vendorisé dans `third_party\minhook` (BSD 2-Clause, copié du
  projet SoundIconHider).

Sorties dans `bin\` : `WindowShadowTuner.exe` (CLI), `WindowShadowTunerGui.exe`
(interface graphique, icône incluse) et `WindowShadowTunerPayload.dll`.

L'icône (`src\WindowShadowTuner.ico`, `assets\appicon.png`) se régénère avec
`python tools\make_icon.py` (Pillow).

Le payload est chargé par `dwm.exe` depuis sa copie dans
`%ProgramData%\WindowShadowTuner` : `bin\WindowShadowTunerPayload.dll` n'est
donc pas verrouillé et `build.cmd` peut toujours le remplacer. Une DLL déjà
chargée dans `dwm.exe` n'est jamais déchargée à chaud : après une
reconstruction, `WindowShadowTuner.exe status` le signale
(`Payload binaire : obsolète`), l'interface affiche `À recharger`, et
`WindowShadowTuner.exe reload` en administrateur redémarre `dwm.exe` pour
charger la nouvelle version.

### Auto-vérification (sans toucher à dwm.exe)

```bat
tools\selfcheck.cmd --logic-only   rem  contrôles purs, sans uDWM ni payload
tools\selfcheck.cmd                rem  contrôles complets si uDWM correspond
```

Le test charge `uDWM.dll` et le payload dans son propre processus, vérifie que
`uDWM.dll` correspond aux constantes partagées de `src\common\WindowShadowShared.h`
(horodatage, taille d'image et prologues de `GetShadowParameters` et
`GetBorderBrush`), contrôle la clé de cache (nulle pour l'ombre d'origine,
unique sur 16 bits pour tous les réglages), la couleur codée (distincte de
l'entrée, écart visuel négligeable, entrée jamais modifiée) et l'aller-retour
`PackRequest`/`UnpackRequest`, crée la section et l'événement de réveil, pilote
la section comme le CLI (en signalant l'événement à chaque requête) et appelle
`GetShadowParameters` pour vérifier les valeurs mises à l'échelle (50 %/120 %,
désactivé, 0 %/50 %, 300 %/150 %, 300 %/0 % avec opacités bornées à 1). Il
contrôle aussi que MinHook a bien remplacé le début des deux fonctions ciblées.
Il refuse de s'exécuter si un payload tourne déjà dans la session (section déjà
créée). Pour chaque requête, il effectue lui-même la bascule
`SPI_SETDROPSHADOW` de façon synchrone (comme le CLI), sans laisser de bascule
en cours à sa sortie. Avec `--logic-only`, seuls les contrôles purs (clé de
cache, couleur codée, `PackRequest`/`UnpackRequest`) sont exécutés, sans
toucher à `uDWM.dll` ni à la section partagée ; si `uDWM.dll` ne correspond pas
à la cible, le mode complet s'arrête avec le code 3 (ignoré explicitement par
la CI) et laisse le réglage en cours intact.

Le CLI a son propre auto-contrôle, sans toucher à `dwm.exe` ni au registre :

```powershell
.\bin\WindowShadowTuner.exe selfcheck
```

Il vérifie l'analyse des nombres (`ParseDword`), les bornes d'intensité et de
taille/flou, la normalisation et la réinitialisation de la configuration
(`ResetConfigValues` garde l'état activé/désactivé), la résolution de langue
(`fr`, `en`, mode invalide), l'analyse du thème (`auto`, `light`, `dark`,
`clair`, `sombre`, invalide), l'échappement PowerShell (`PsSingleQuote`), la
lecture du XML d'une tâche planifiée (activée, désactivée, périmée, absente,
entités XML), les clés JSON de l'état de tâche, l'échappement JSON
(`JsonEscape`), le décodage de la sortie console (UTF-8 avec BOM, ASCII,
repli OEM), la capture de sortie et l'attente d'une commande cachée
(`RunHiddenCapture`, `RunHidden`), le repli `schtasks` sur une tâche absente
(`QueryTaskStateViaSchtasks`), la version générée non vide, la comparaison de
versions et l'extraction du `tag_name` de release GitHub. Un test de fumée CLI
hors réseau
(`tests\smoke-cli.ps1`) vérifie `version`, `help` (dont `reset` et
`--json`), `about`, `selfcheck`, `status --json` (JSON valide et champs
attendus) et le code 2 d'une commande ou d'une option inconnue ; il est
exécuté par la CI.

### Test de fumée de l'interface (manuel)

L'interface ne peut pas être testée en CI (bureau interactif requis). Sur un
poste Windows avec session graphique, interface fermée au préalable :

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tests\smoke-gui.ps1
```

Le script lance `WindowShadowTunerGui.exe`, vérifie la fenêtre principale et
les contrôles importants (interrupteur, bouton **À propos**, bouton
**Réinitialiser**), ouvre le panneau **À propos** par clic, vérifie son titre,
le pilote au clavier (Tab, Échap, Entrée sur **Fermer**, fermeture par
WM_CLOSE), puis ferme l'interface et contrôle que le processus se termine. Il
refuse de s'exécuter si l'interface est déjà ouverte et n'arrête aucun
processus existant ; il ne modifie ni le réglage des ombres, ni le thème, ni
la langue, ni la tâche planifiée (seule la position de fenêtre courante est
réenregistrée à la fermeture). Le contrôle visuel du thème, du DPI et du
comportement du bouton **Réinitialiser** (passage à 100 %/100 % en direct)
reste manuel.

## Compatibilité

Constantes ciblées (définies une seule fois dans `src\common\WindowShadowShared.h` et
utilisées par le payload, l'interface et les auto-tests) :

| Élément | Valeur |
|---|---|
| `uDWM.dll` | `C:\Windows\System32\uDWM.dll`, version 10.0.26100.9949 (Windows 11 26H2, build 26300.10253) |
| `TimeDateStamp` PE | `0xD38D6597` |
| `SizeOfImage` | `0x150000` |
| RVA `CWindowBorder::GetShadowParameters` | `0x1723C` |
| Prologue attendu (24 octets) | `4C 8B 54 24 28 33 C0 4C 8B 5C 24 30 41 89 00 41 89 01 41 89 02 41 89 03` |
| RVA `CWindowBorder::CCachedBorderBrush::GetBorderBrush` | `0x1B590` |
| Prologue attendu (24 octets) | `48 8B C4 48 89 58 08 48 89 70 10 48 89 78 18 55 41 54 41 55 41 56 41 57` |

Si `uDWM.dll` ne correspond pas exactement (mise à jour Windows, autre build),
le payload **refuse de s'accrocher** (aucun crash) et le CLI affiche par exemple
`Refus du payload : uDWM.dll: unsupported build (timestamp 0x…, image 0x…)`.

### Mettre à jour après une mise à jour Windows

1. Compiler `tools\resolve-symbol.cpp` (une fois, depuis un terminal
   développeur ouvert par `vcvars64.bat`) :

   ```bat
   cl /nologo /O2 /std:c++17 /EHsc /MT /utf-8 /DUNICODE /D_UNICODE ^
      tools\resolve-symbol.cpp /Fe:build\resolve-symbol.exe /link dbghelp.lib
   ```

2. Lui faire lire `uDWM.dll` : il imprime l'horodatage, `SizeOfImage`, le nom
   du PDB et l'URL du serveur de symboles Microsoft (même si le PDB manque) :

   ```powershell
   .\build\resolve-symbol.exe C:\Windows\System32\uDWM.dll "$env:TEMP\sym" GetShadowParameters
   .\build\resolve-symbol.exe C:\Windows\System32\uDWM.dll "$env:TEMP\sym" GetBorderBrush
   ```

3. Télécharger le PDB à l'emplacement attendu
   (`<dossier>\uDWM.pdb\<clé>\uDWM.pdb`, clé et URL données à l'étape 2) :

   ```powershell
   $key = '443E26FB847C8E10823D10D17DA992891'   # clé imprimée à l'étape 2
   $dir = "$env:TEMP\sym\uDWM.pdb\$key"
   New-Item -ItemType Directory -Force $dir | Out-Null
   Invoke-WebRequest "https://msdl.microsoft.com/download/symbols/uDWM.pdb/$key/uDWM.pdb" -OutFile "$dir\uDWM.pdb"
   ```

4. Relancer les deux commandes de l'étape 2 : elles impriment la RVA et les
   24 premiers octets (prologue) de `CWindowBorder::GetShadowParameters` et de
   `CWindowBorder::CCachedBorderBrush::GetBorderBrush`.
5. Reporter `kUdwmTimeDateStamp`, `kUdwmSizeOfImage`,
   `kUdwmGetShadowParametersRva`, `kUdwmExpectedPrologue`,
   `kUdwmGetBorderBrushRva`, `kUdwmExpectedBorderBrushPrologue` et
   `kUdwmVersion` dans `src\common\WindowShadowShared.h` (seul fichier à modifier :
   payload, interface et auto-tests les lisent), puis recompiler
   (`build.cmd`), lancer `tools\selfcheck.cmd` (payload non chargé) et
   `WindowShadowTuner.exe selfcheck`.

## Limites et risques

- **Injection dans `dwm.exe`**, processus critique du bureau. Un plantage de
  DWM fait clignoter l'écran et redémarrer le compositeur ; les constantes
  strictes et le prologue vérifié limitent le risque de cibler du code
  différent, sans l'éliminer. Une mise à jour Windows peut invalider le hook.
- **Fonctionnement réel dans `dwm.exe` validé sur ce poste** (Windows 11 26H2,
  build 26300.10253, uDWM 10.0.26100.9949) : injection élevée réussie depuis
  la copie `%ProgramData%\WindowShadowTuner` (une première tentative avait
  échoué : `dwm.exe`, compte `DWM-1`, n'a pas accès à `C:\Perso`), hooks
  installés, `150 %/150 %`, `70 %/80 %`, `off`/`on` sans élévation confirmés,
  `dwm.exe` toujours répondant. Le rendu a été mesuré au pixel près sur fond
  sombre (profil de luminance sous une fenêtre à barre de titre sombre) :
  les clics −/+ de l'interface et les commandes `apply`/`off` modifient
  visiblement l'ombre (intensité 0 % : plus d'ombre ; 50 % : ombre affaiblie ;
  100 % : ombre d'origine ; 300 %/150 % : ombre nettement plus marquée et plus
  large).
- Sans la tâche « Démarrer avec Windows » (`autostart on`), pas de persistance
  automatique : après un redémarrage de Windows ou de DWM, relancer
  `on`/`apply` en administrateur, ou rouvrir l'interface et réactiver (invite
  UAC). Avec la tâche, le réglage est réappliqué au logon ; non testé par un
  redémarrage réel de Windows (tâche validée par `schtasks /Run`, résultat 0,
  et XML contrôlé : `HighestAvailable`, `InteractiveToken`, démarrage sur
  batterie autorisé, action `WindowShadowTuner.exe resume`). La tâche pointe la
  copie protégée `%ProgramData%\WindowShadowTuner\task\WindowShadowTuner.exe` :
  déplacer ou supprimer le dossier du projet ne l'empêche pas de fonctionner ;
  relancer `autostart on` après une mise à jour pour rafraîchir la copie. Une
  tâche désactivée dans le Planificateur est aussi signalée et réactivée en
  réenregistrant. Elle est liée au compte utilisateur courant.
- Le dossier `%ProgramData%\WindowShadowTuner` (créé à la première injection)
  et ses copies du payload et de la tâche (`task\`) restent sur le disque après
  `off` ou `autostart off` ; ils peuvent être supprimés à la main quand aucun
  payload n'est actif et la tâche retirée. Si le dossier existe déjà, son
  propriétaire (Administrateurs, SYSTEM ou utilisateur courant) et l'absence
  de lien/jonction sont vérifiés avant tout dépôt ; son écriture est réservée
  aux administrateurs et à `SYSTEM`.
- La section partagée, l'événement de réveil et le mutex de publication sont
  en `Local\` avec une DACL `Everyone` : tout processus de la session peut
  lire/modifier la requête, signaler l'événement ou prendre le mutex pendant
  que le payload tourne (réglage purement cosmétique).
- Auto-contrôles : `WindowShadowTuner.exe selfcheck` couvre l'analyse des
  arguments, les bornes, la normalisation, la réinitialisation, la langue, le
  thème, `PsSingleQuote`, la lecture du XML de tâche, le repli `schtasks`,
  `RunHiddenCapture`/`RunHidden`, la version, la comparaison de versions et
  l'extraction du tag de release ; `tools\selfcheck.cmd` couvre
  les deux hooks (prologues et début des fonctions remplacé par MinHook), les
  échelles, la clé de cache, la couleur codée et `PackRequest`/`UnpackRequest`
  (`--logic-only` pour les seuls contrôles purs ; il refuse si un payload
  tourne). Ni l'injection réelle, ni `reload`, ni la création de la tâche via
  PowerShell ne sont couvertes automatiquement (testées à la main).
- Mise à l'échelle seulement ; pas de décalage directionnel, pas d'ombres
  dynamiques selon la position de la fenêtre, pas de réglage par application.
- Interface graphique : pas d'icône de zone de notification ni de fermeture
  vers le tray ; l'interface ne se relance pas au logon (seule la tâche
  planifiée réapplique le réglage). Fermer l'interface n'arrête pas le payload.
- Le chemin « interface → CLI élevé (`runas`) » a été exercé pour
  l'interrupteur « Démarrer avec Windows » (création de la tâche après UAC),
  mais pas pour l'activation du réglage quand le payload est absent (le payload
  était déjà chargé pendant les tests de l'interface) ; le CLI `on` élevé, lui,
  a été validé.
- Multilingue : français et anglais pour l'interface et le CLI, réglage
  `Language` (0 auto, 1 fr, 2 en) dans HKCU ; les segments de l'interface et
  `language fr|en|auto` pilotent le même réglage. En mode auto, la langue est
  choisie d'après la langue d'affichage de Windows (testé sur un Windows en
  français) ; l'anglais forcé a été testé (interface et CLI). Les messages de
  diagnostic techniques du payload (`uDWM.dll: unsupported build…`,
  `MinHook: …`) restent en anglais. Documentation bilingue : `README.md` /
  `README.en.md` et `CHANGELOG.md` / `CHANGELOG.en.md` (le français fait foi).
- L'injection de DLL peut être signalée par un antivirus/EDR.
- Pendant chaque application, « Afficher les ombres sous les fenêtres » est
  brièvement désactivé puis réactivé (≈ 300 ms) par le processus appelant (CLI
  ou interface, ou auto-test de façon synchrone) pour forcer la reconstruction
  des ombres ; seul un arrêt forcé de ce processus appelant pendant ces 300 ms
  pourrait laisser le réglage désactivé (il suffit de le réactiver dans les
  options de performances). La mort de `dwm.exe` (`reload`, crash) n'interrompt
  plus cette bascule puisqu'elle n'est plus exécutée dans `dwm.exe`.
- Le contournement du cache DWM repose sur `CCachedBorderBrush::GetBorderBrush`
  et sur le fait que la couleur fait partie de la clé de cache (vérifié par
  désassemblage sur l'uDWM ciblée, et protégé par la vérification de prologue).
  Si une future mise à jour Windows change cette fonction, le payload refuse
  de s'accrocher au lieu de produire un rendu incohérent.

## Fichiers

```
build.cmd                                    compilation (CLI, GUI, payload)
tools\version.ps1                            génère build\Version.generated.h depuis les tags Git / APP_VERSION
.github\workflows\release.yml                CI GitHub Actions (build/tests sur PR ; release patch automatique sur main)
.github\dependabot.yml                       mises à jour hebdomadaires des GitHub Actions
src\common\WindowShadowShared.h              état partagé, constantes uDWM (source unique)
src\common\Version.h / build\Version.generated.h  version générée (tools\version.ps1)
src\common\AppCommon.h                       aides partagées CLI/interface (HKCU, langue, tâche, section)
src\common\UpdateCheck.cpp/.h                vérification opt-in des mises à jour (WinHTTP)
src\payload\WindowShadowTunerPayload.cpp     DLL injectée (hook uDWM)
src\injector\WindowShadowTuner.cpp           CLI (réglage, injection, statut, reload, selfcheck)
src\gui\WindowShadowTunerGui.cpp             interface graphique Win32/GDI+
src\WindowShadowTuner.rc / .ico              icône et version des exécutables
assets\appicon.png                           source 1024 px de l'icône
tools\make_icon.py                           régénère l'icône (Pillow)
tools\selfcheck.cpp / tools\selfcheck.cmd    auto-vérification du hook (--logic-only, skip code 3 si uDWM diffère)
tools\resolve-symbol.cpp                     résolution PDB/RVA/prologue (DbgHelp)
tests\smoke-cli.ps1                          test de fumée CLI hors réseau (CI)
tests\smoke-gui.ps1                          test de fumée de l'interface (manuel, hors CI)
third_party\minhook\                         MinHook 1.3.3 (BSD 2-Clause)
LICENSE                                      GPL-3.0
AGENTS.md                                    consignes du projet (français uniquement)
README.md                                    README français (ce fichier)
README.en.md                                 README anglais
CHANGELOG.md / CHANGELOG.en.md               historique des versions et erreurs/problèmes FR/EN
```

## Licence

Copyright © 2026 Jean-Cyril Poiraud <jclgms@gmail.com>.

GPL-3.0-or-later (`LICENSE`). La logique d'accroche de
`CWindowBorder::GetShadowParameters`, de mise à l'échelle des rayons/opacités et
de rafraîchissement par bascule `SPI_SETDROPSHADOW` est adaptée du mod Windhawk
« Windows Shadows Tuner » de HaVeN80
(https://github.com/ramensoftware/windhawk-mods, GPL-3.0). MinHook est
distribué sous BSD 2-Clause (`third_party\minhook\LICENSE.txt`).
