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

## 2026-12-22 — Version 1.0.6 : update-check opt-in, version par tags, CI commune et sources rangées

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
