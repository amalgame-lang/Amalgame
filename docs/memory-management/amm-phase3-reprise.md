# AMM phase 3 — note de reprise

Branche `feature/amm` (worktree `C:\Users\eiffage\dev\amalgame-wt-amm`),
poussée. Rien sur develop / main, aucun paquet modifié.

## Fait

- Fusion de `origin/develop` (defccf1, correctif try/volatile #741) dans
  `feature/amm`.
- Contrôle d'échappement hébergé pour `region { }` dans
  `src/typechecker.am` (méthodes `Amm*`, appelé depuis `CheckMethod`
  seulement si la méthode contient un `region { }`). Codes AMM003, AMM004,
  AMM010, AMM011. Modèle, règles et décisions : `amm-escape.md`.
- Mode rapport `AMC_AMM_CHECK_REPORT=1` (lu dans `src/main.am`, champ
  `tc.AmmReport`) : analyse tout comme si c'était `@amm`, écrit
  `amm-report: ...` sur stderr, ne fait jamais échouer le build.
- Tests : `tests/samples/amm_region_ok.am` (groupe `amm_region_ok`, 3 cas)
  et `tests/samples/amm_escape_bad.am` (10 `RunCheckFail`) dans
  `tests/core_bundle/core_test.am`.
- Dernier run complet : suite **782 PASS / 0 FAIL / 8 SKIP** (769 + 13
  nouveaux), golden-c **15/15** identiques. Mode rapport : **0 `[error]`**
  sur les 125 exemples et les 40 sources `.am` des paquets.
- Docs : `amm-spec.md` §3.6 (exemple `persist` corrigé en `.copy()`),
  §6.1, §9, §10 ; `amm-roadmap.md` phase 3 ; `amm-escape.md` (nouveau).

## Reste à faire (prochaines étapes, dans l'ordre)

1. **`@lifetime(.call / .loop / .request)` devant `let` / `var`** : le
   parseur ne le connaît pas (un `@` en position d'instruction est une
   erreur aujourd'hui). Le ranger sur le `VAR_DECL` (champ libre à
   vérifier, `Str2` est utilisé ailleurs) et dans `AmmStmt` ouvrir un
   niveau pour la portée concernée (`.call` : fin de méthode, `.loop` :
   corps de la boucle englobante, `.request` : plus long que la méthode,
   donc `return` permis mais pas les champs de paramètres / `this`).
   Le code généré doit rester identique (golden-c).
2. **Modèle `.request` réel** (§4 de `amm-escape.md`) : paramètres et
   `this` d'âge inconnu. Il faut des durées de vie d'objets (phase 6) ou
   `@stores` (phase 7) ; ne pas l'inventer en phase 3.
3. **Précision** : les `[routed]` du mode rapport viennent surtout des
   appels de méthodes d'instance (non analysées : redéfinition possible)
   et des méthodes statiques qui passent leur paramètre à un autre appel
   (résumé non récursif). Piste : résumé récursif avec marqueur `visiting`
   et analyse des redéfinitions dans le programme (`FindMethodInPrograms`
   par classe dérivée).
4. **`await` dans un `region { }`** : à refuser (une région de bloc ne
   doit pas traverser un changement de fibre) ; pas encore contrôlé.
5. Phase 4 : allocation réelle (`AMC_ALLOC`), `persist` / `.copy()`
   générés, et le `throw` routé au GC (décision phase 3 n° 1).

## Reconstruire et tester (WSL Debian, utilisateur bmouget)

Scripts (fins de ligne LF) dans
`C:\Users\eiffage\PERSO\RunAmalgame\day3\amm\s5\` :

- `build2.sh` : copie le worktree dans `~/amm3`, `cp
  ~/amalgame-baseline/amc ./amc`, `./build_amc.sh` deux fois, suite
  complète sous `flock /tmp/amc-suite.lock`, golden-c.
- `sweep.sh` : mode rapport sur `tests/samples/*.am` et sur les sources
  `.am` des paquets clonés dans `~/pk736/amalgame-*` (lecture seule) ;
  résultats dans `~/amm3-sweep/` (`samples.txt`, `packages.txt`).
- `quick.sh` : recopie les deux exemples AMM dans `~/amm3` et les lance.

```
MSYS_NO_PATHCONV=1 wsl.exe -d Debian -u bmouget -e bash /mnt/c/Users/eiffage/PERSO/RunAmalgame/day3/amm/s5/build2.sh
MSYS_NO_PATHCONV=1 wsl.exe -d Debian -u bmouget -e bash /mnt/c/Users/eiffage/PERSO/RunAmalgame/day3/amm/s5/sweep.sh
```

Répertoires temporaires WSL (tous reconstructibles par les scripts, rien
d'unique) : `~/amm3` (copie de build), `~/amm3-sweep` (sorties du mode
rapport), `/tmp/amm3_*.log`, `/tmp/amm_ok*`.
