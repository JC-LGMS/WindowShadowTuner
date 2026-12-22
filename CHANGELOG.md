# Changelog — WindowShadowTuner

**Français** | [English](CHANGELOG.en.md)

Toutes les dates sont au format AAAA-MM-JJ.

> **Convention** : dans chaque version, la rubrique **« Erreurs et
> problèmes »** apparaît en premier et signale ce qui a cassé, régressé ou
> reste limité (✅ corrigé, ⚠️ limite ouverte, ❌ non testé).

## ⚠️ Problèmes connus (état actuel)

- ❌ **Non testé** : redémarrage complet de Windows (tâche `autostart` validée
  par `schtasks /Run` et lecture du XML), autre compte utilisateur.
- ⚠️ **Dépendance de build uDWM** : le payload cible exactement `uDWM.dll`
  10.0.26100.9949 (Windows 11 26H2, build 26300.10253) ; avec un autre build,
  le payload refuse de s'accrocher sans crash et l'auto-contrôle complet
  s'arrête avec le code 3 (les contrôles purs restent disponibles avec
  `--logic-only`).
- ⚠️ **Injection dans `dwm.exe`** : processus critique du bureau ; antivirus/EDR
  possible, et un crash de DWM fait clignoter l'écran.
- ⚠️ **update-check** : nécessite le réseau ; en l'absence de release publiée
  sur le dépôt GitHub (HTTP 404), la commande/bouton affiche une erreur propre
  (code 1), sans téléchargement ni exécution automatique.
- ⚠️ **Version locale** : sans tag exact sur HEAD, le binaire local affiche
  `X.Y.Z-dev-dirty` ; la CI injecte la version propre du tag.

## 2026-12-23 — Version 1.0.3 : panneau À propos utilisable au clavier

### Corrections

- **Panneau À propos** : navigation clavier complète — Tab/Maj+Tab entre le
  lien du dépôt, le lien de release (quand il est présent), « Vérifier les
  mises à jour » et « Fermer », Entrée/Espace pour activer, Échap pour fermer,
  anneau de focus visible ; focus initial sur **Fermer**, qui ignore le lien de
  release absent et le bouton de vérification pendant la vérification.

### Tests

- `build.cmd` OK ; `tests\smoke-gui.ps1` étendu (Tab ne ferme pas, Échap et
  Entrée sur **Fermer** ferment le panneau) OK ; vérification visuelle de
  l'anneau de focus.

## 2026-12-22 — Version 1.0.2 : corrections de l'audit (tâche protégée, injection, repli, tests et CI)

### ⚠️ Erreurs et problèmes

- ✅ **Tâche élevée sur un exécutable modifiable** : `autostart on` copie
  désormais `WindowShadowTuner.exe` et sa DLL dans
  `%ProgramData%\WindowShadowTuner\task` (dossier protégé : écriture réservée
  aux administrateurs et à `SYSTEM`) et la tâche lance cette copie. Le dossier
  du projet peut être déplacé ou modifié sans donner de droits administrateur.
  Relancer `autostart on` après une mise à jour pour rafraîchir la copie ; la
  copie protégée reste après `autostart off`.
- ✅ **Timeout d'injection** : `InjectDll` ne libère le chemin DLL distant que
  si le thread `LoadLibraryW` est terminé (`WAIT_OBJECT_0`) ; en cas de timeout,
  le petit bloc reste alloué pour éviter un use-after-free dans `dwm.exe`.
- ✅ **Repli `schtasks`** : `QueryTaskState` retombe sur
  `QueryTaskStateViaSchtasks` si le fichier de tâche est vide ou illisible
  après ouverture (et plus seulement si `CreateFileW` échoue).
- ✅ **Message partagé** : `ReadRuntime` de l'interface lit `shared->message`
  avec `wcsnlen` et une copie bornée (`wmemcpy_s` + terminateur) au lieu de
  `wcsncpy_s(..., _TRUNCATE)` sur un tampon non garanti terminé.
- ✅ **Timeout du CLI élevé** : `RunCliElevated` signale désormais un timeout
  distinct ; l'interface affiche « toujours en cours » au lieu d'un faux succès
  et laisse le timer resynchroniser l'état.
- ✅ **CI** : les pushes sur `main` touchant `tests/**`, `tools/**` ou le
  workflow déclenchent aussi build et tests ; la release patch automatique
  n'est créée que si `src/**` ou `build.cmd` a changé.
- ✅ **Propriétaire et URL du dépôt** : une seule constante partagée
  (`src\common\UpdateCheck.h`) est utilisée par l'API GitHub, les liens de
  release et la page À propos.
- ✅ **Lancement caché** : `RunHidden` délègue à `RunHiddenCapture` (une seule
  implémentation de création/attente/timeout de processus).
- ✅ **Tâche protégée vérifiée sur ce poste** : après acceptation de l'UAC,
  `autostart on` a créé `%ProgramData%\WindowShadowTuner\task\WindowShadowTuner.exe`
  et sa DLL (hashes identiques à `bin\`, DACL lecture/exécution pour
  `Everyone`, contrôle total pour Administrateurs et `SYSTEM`), la tâche
  pointe ce chemin protégé (`schtasks /Run` → dernier résultat 0) et
  `autostart status` répond « activé ».

### Tests

- `build.cmd` OK ; `WindowShadowTuner.exe selfcheck` OK (dont
  `ResetConfigValues`, `RunHiddenCapture`, `RunHidden` et
  `QueryTaskStateViaSchtasks` sur tâche absente) ; `tools\selfcheck.cmd
  --logic-only` OK ; `tools\selfcheck.cmd` complet arrêté proprement (code 2)
  car un payload actif tournait déjà dans `dwm.exe`.
- `tests\smoke-cli.ps1` OK sous Windows PowerShell 5.1 et PowerShell 7 ;
  `tests\smoke-gui.ps1` OK (session graphique).
- `reset` CLI revérifié activé (100 %/100 % appliqués) et désactivé (100 %/100 %
  enregistrés, `Enabled=0` conservé, aucune invite UAC) ; réglage 50 %/50 %
  activé restauré.
- `update-check` et `about` vérifiés : URL et lien de release construits depuis
  la constante partagée.

## 2026-12-22 — Version 1.0.1 : réinitialisation, `status --json`, repli `schtasks` XML et test de fumée GUI

### ⚠️ Erreurs et problèmes

- ✅ **Repli `schtasks /Query`** : quand le fichier XML interne de la tâche
  était illisible, le repli comptait comme activée toute tâche présente, même
  désactivée ou pointant vers un autre chemin. Il interroge désormais
  `schtasks /Query /TN … /XML` et analyse la sortie avec le même parseur
  (absente, activée, désactivée, périmée) ; la sortie console est décodée en
  UTF-16/UTF-8 avec repli page OEM.
- ⚠️ **Test de fumée GUI** : manuel uniquement (bureau interactif requis, non
  exécuté par la CI) ; le contrôle visuel du thème, du DPI et de
  l'application en direct du bouton **Réinitialiser** reste manuel.

### Nouveautés

- **Réinitialisation** : bouton **Réinitialiser** dans le pied de l'interface
  et commande `WindowShadowTuner.exe reset` ; remet `Intensity` et `Size` à
  100 % (ombre d'origine) sans changer `Enabled`. Si le réglage est activé, il
  est réappliqué immédiatement (sans UAC si le payload est prêt) ; s'il est
  désactivé, seules les valeurs par défaut sont enregistrées, sans UAC.
- **`status --json`** : même état que `status` en JSON UTF-8 à clés stables en
  anglais (`version`, `enabled`, `intensity`, `size`, `autostart`,
  `udwmVersion`, `payload` avec `present`, `state`, `message`, `outdated`,
  `applied`, `appliedEnabled`, `appliedIntensity`, `appliedSize`,
  `requestSeq`, `appliedSeq`, `pending`). Aide `help` et auto-contrôle mis à
  jour (`JsonEscape`, clés d'état de tâche, décodage console).
- **Test de fumée de l'interface** (`tests\smoke-gui.ps1`, manuel et documenté
  dans les README) : lance l'interface, vérifie les contrôles (dont
  **À propos** et **Réinitialiser**), ouvre/ferme le panneau **À propos** puis
  ferme l'interface ; refuse de s'exécuter si l'interface est déjà ouverte et
  ne modifie pas les réglages.
- **CI** : le workflow existant exécute désormais aussi le test de fumée CLI
  étendu (`help` avec `reset`/`--json`, `status --json` valide et complet,
  option inconnue → code 2).

### Tests

- `build.cmd` OK (version locale `1.0.0-dirty`, prochaine release CI `v1.0.1`) ;
  `WindowShadowTuner.exe selfcheck` OK (nouveaux contrôles JSON, clés d'état,
  décodage console) ; `tools\selfcheck.cmd --logic-only` OK ;
  `tools\selfcheck.cmd` complet arrêté proprement (code 2) parce qu'un payload
  actif tournait déjà dans `dwm.exe` (réglage non perturbé).
- `tests\smoke-cli.ps1` OK (`help` avec `reset` et `--json`, `status --json`
  valide et complet, option inconnue → code 2).
- `tests\smoke-gui.ps1` OK sur session graphique ; capture visuelle du pied de
  fenêtre (bouton **Réinitialiser** à droite, version centrée, pas de
  chevauchement).
- Bouton **Réinitialiser** de l'interface vérifié : 50 %/50 % → 100 %/100 %
  avec `Enabled=1` conservé et application en direct (`appliedIntensity=100`,
  `appliedSize=100`) ; réglage 50 %/50 % restauré ensuite par le CLI.
- `reset` CLI vérifié activé (100 %/100 % appliqués) et désactivé (100 %/100 %
  enregistrés, `Enabled=0`, aucune invite UAC, payload cohérent) ; réglage
  50 %/50 % activé restauré.
- Repli `schtasks /Query /XML` vérifié par un programme de test temporaire
  (`RunHiddenCapture` + `DecodeConsoleText` + `QueryTaskStateViaSchtasks`) :
  XML récupéré (1 450 octets) et état `enabled` reconnu comme par la lecture
  directe du fichier de tâche.
- CI : workflow existant complété par le `smoke-cli` étendu (déclenché au
  push sur `main` et sur les pull requests).

## 2026-12-22 — Version 1.0.0 : update-check opt-in, version par tags, CI commune et sources rangées

### ⚠️ Erreurs et problèmes

- ⚠️ **Réseau requis pour `update-check`** : appel WinHTTP sur action explicite
  uniquement ; aucun appel automatique, aucun téléchargement. Le dépôt n'ayant
  pas encore de release publiée testable en ligne, le chemin 404 a été vérifié
  (code 1 et message explicite) et le parsing/comparaison par auto-tests hors
  ligne.
- ⚠️ **Auto-contrôle payload complet** : il reste lié à `uDWM.dll` local et
  refuse de s'exécuter si un payload tourne déjà ; la CI exécute
  `tools\selfcheck.cmd --logic-only` et ignore le code 3 (uDWM différent) du
  mode complet.
- ⚠️ **Non testé** : redémarrage complet de Windows, autre compte utilisateur ;
  panneau À propos agrandi non comparé sur d'autres thèmes/DPI.

### Nouveautés

- **Vérification opt-in des mises à jour** (`src\common\UpdateCheck.cpp/.h`) :
  `WindowShadowTuner.exe update-check` et bouton « Vérifier les mises à jour »
  dans le panneau À propos (thread asynchrone, résultat dans le panneau),
  messages FR/EN, timeouts WinHTTP, limite de taille, extraction du `tag_name`,
  comparaison sémantique (une version finale est plus récente qu'une `-dev`).
- **Version par tags Git** : `tools\version.ps1` génère
  `build\Version.generated.h` (`APP_VERSION` en CI, sinon dernier tag avec
  suffixe `-dev`/`-dirty`). Fini le `1.0.<nombre de commits>` ; `src\common\Version.h`,
  les ressources `.rc`, le CLI et la GUI consomment l'en-tête généré.
- **CI commune** (`.github\workflows\release.yml`, `.github\dependabot.yml`)
  reprise du modèle KeyBacklightSync : pull requests → build + selfchecks +
  smoke test sans release ; push sur `main` touchant `src/**` ou `build.cmd`
  (et lancement manuel) → calcul du patch suivant, build avec `APP_VERSION`,
  vérification que `version` correspond au tag, auto-contrôles (`selfcheck`,
  `--logic-only`, payload si uDWM correspond), smoke test, `SHA256SUMS.txt`,
  archive portable `WindowShadowTuner-vX.Y.Z.zip` (binaires + payload +
  README/CHANGELOG FR/EN + LICENSE) et release `gh release create --target <sha>`,
  actions épinglées SHA.
- **C++** : `build.cmd` sélectionne `/std:c++23` (ou `/std:c++23preview`) sur
  MSVC récent et retombe sur `/std:c++20` sur Visual Studio 2019 Build Tools.
- **Sources et tests** : en-têtes partagés déplacés dans `src\common\`
  (`AppCommon.h`, `WindowShadowShared.h`, `Version.h`, `UpdateCheck.*`),
  suppression du `vc140.pdb` non suivi ; nouveau `tests\smoke-cli.ps1` hors réseau ;
  `selfcheck` CLI étendu (version générée, comparaison, extraction du tag) ;
  `tools\selfcheck.cmd` reçoit `--logic-only` et le code de skip 3 ;
  `tools\selfcheck.cmd` utilise la même détection C++ que `build.cmd`.
- **Documentation** : `README.en.md`, `CHANGELOG.md`, `CHANGELOG.en.md` et
  `AGENTS.md` créés ; `README.md` mis à jour (update-check, version par tags,
  CI, C++, auto-contrôles, fichiers).
- **Panneau À propos harmonisé** avec KeyBacklight Sync et TraySlim : fenêtre
  480 × 470 (au lieu de 460 × 450), coins arrondis, bouton **Fermer** accentué,
  bouton « Vérifier les mises à jour » grisé pendant la vérification, lien
  cliquable vers la release
  (`https://github.com/JC-LGMS/WindowShadowTuner/releases/tag/v<version>`)
  quand une version plus récente est trouvée (également affiché par la CLI
  `update-check`).

### Tests

- `build.cmd` OK ; `WindowShadowTuner.exe selfcheck` OK (dont version,
  comparaison de versions, extraction du tag) ; `tests\smoke-cli.ps1` OK ;
  `tools\selfcheck.cmd --logic-only` OK ; `update-check` vérifié hors ligne
  (HTTP 404 → code 1, message explicite) ; vérification visuelle du panneau
  À propos (DPI 125 %, thème sombre).
