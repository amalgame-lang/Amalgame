# AMM phase 4 — note de reprise (pour la phase 5)

Branche `feature/amm` (worktree `C:\Users\eiffage\dev\amalgame-wt-amm`),
poussée. Rien sur develop / main, aucun paquet modifié, aucune PR.

## Fait

- Fusion d'`origin/develop` (v0.9.3, correctif `amc fmt` des `new
  List<T>()`).
- `amc fmt` garde `region {`, `setup {`, `@amm` / `@gc` (le parseur marque
  les blocs : `BLOCK.Str3 = "__region__"` / `"__setup__"`).
- Blocs de région de 16 Kio par défaut (`runtime/amc_region.h`).
- Mode mémoire : `@amm` / `@gc` en tête de fichier (`Program.Str4`),
  `[memory] mode` dans `amalgame.toml` (`PackageRegistry.MemoryModeOf`),
  `amc --memory=gc|amm`. Clé du cache des `.o` des paquets
  (`PackageRegistry.PrecompileCacheDir`, `PackageMemoryMode`).
- Génération de code (`src/generator/c_gen.am`, méthodes `Amm*`) :
  `region { }` contrôlé d'un fichier `@amm` → `amc_region_acquire` +
  `try/finally amc_region_release` ; allocations du bloc par pointeur de
  région explicite. Détails, garanties, limites : `amm-phase4.md`.
- Contrôle (`src/typechecker.am`) : corps des `region { }` typés,
  constructeur qui garde `this`, `+` numérique, retour scalaire,
  `.copy()` (voir `amm-phase4.md` §3).
- Tests : `amm_codegen.am`, `amm_region_exits.am`, `fmt_amm.am`,
  cas ajoutés à `amm_escape_bad.am` ; `tools/amm-check/asan.sh`
  (UBSan + debug avec bdwgc, ASan + UBSan + debug avec le shim, témoin
  d'utilisation après libération) ; `tools/amm-check/bench.am`.
- Dernier run : suite **810 PASS / 0 FAIL / 8 SKIP**, golden-c 15/15,
  `tests/region/run.sh` vert, `asan.sh` vert, mode rapport 0 `[error]`.

## Reste à faire (dans l'ordre proposé)

1. **`.copy()` générée** (copie profonde au GC, par classe, avec table
   des objets déjà copiés pour les cycles) ; ou retirer `.copy()` des
   messages d'erreur tant qu'elle n'existe pas. Aujourd'hui : erreur amc
   « not generated yet ».
2. **Région de requête** (phase 5) : Mosaic ouvre la région autour d'un
   handler `@amm` ; il faudra alors `amc_region_enter` + allocation par
   région courante dans les méthodes appelées, ce qui demande les résumés
   inter-procéduraux (une méthode `@amm` qui range un objet dans une
   statique ne doit pas allouer en région courante). Ne pas brancher
   `AMC_ALLOC` sans cette analyse.
3. **`@lifetime(.call / .loop / .request)` à l'exécution** : contrôlés,
   mais leurs initialiseurs vont au GC (`EmitStmt` met `AmmNoRegion`).
4. **Coût du `setjmp`** par `region { }` : sans `throw` possible dans le
   bloc ni appel qui peut lever, libérer sans `try`.
5. **`await` / `async fn`** : régions désactivées (GC) ; à revoir avec
   le branchement des régions dans amalgame-async (sauvegarde de la
   région courante au changement de fibre, prototype de la phase 2) et
   le comportement de `try` à travers une fibre.
6. **Windows** : TLS de `amc_region.h` non `weak` sous Windows (symbole en
   double si deux unités `@amm` sont liées) ; tester Windows et macOS.
7. Précision du contrôle (résumés récursifs, méthodes d'instance) :
   inchangée depuis la phase 3 (`amm-phase3-reprise.md`, point 3).

## Reconstruire et tester (WSL Debian, utilisateur bmouget)

Scripts (fins de ligne LF) dans
`C:\Users\eiffage\AppData\Local\Temp\claude\s\838719042821\scratchpad\amm4\`
(répertoire temporaire, peut disparaître ; ils sont courts à refaire) :

- `build.sh [full]` : copie le worktree dans `~/ammphase4`, bootstrap
  `~/.local/bin/amc`, `./build_amc.sh` deux fois ; `full` ajoute la suite
  et golden-c.
- `full.sh` : suite (sous `flock /tmp/amc-suite.lock`) + golden-c.
- `step3.sh` : exemples `@amm` + `tools/amm-check/asan.sh`
  (`CLANG=~/tools/llvm/bin/clang`).
- `sweep.sh` : mode rapport sur les exemples et les sources des paquets
  clonés dans `~/ammphase4-pk/` ; sorties dans `~/ammphase4-sweep/`.
- `cdiff.sh` : compare le C de tous les exemples sans AMM entre
  `~/.local/bin/amc` (0.9.3) et l'amc de la branche.
- `emb.sh` : même comparaison pour `--target=cortex-m3`.
- `bench.sh` : `tools/amm-check/bench.am` en `--memory=gc` et `amm`.

```
MSYS_NO_PATHCONV=1 wsl.exe -d Debian -u bmouget -e bash /mnt/c/Users/eiffage/AppData/Local/Temp/claude/s/838719042821/scratchpad/amm4/build.sh full
```

Répertoires WSL (tous reconstructibles) : `~/ammphase4`,
`~/ammphase4-pk`, `~/ammphase4-sweep`, `~/ammphase4-cdiff`,
`~/ammphase4-emb`, `~/ammphase4-mode`, `~/ammphase4-suite.log`.
