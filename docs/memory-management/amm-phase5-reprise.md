# AMM phase 5 — note de reprise (pour la suite)

Branche `feature/amm` (worktree `C:\Users\eiffage\dev\amalgame-wt-amm`),
poussée. Paquet modifié : amalgame-net-http, branche `feature/amm-proto`
seulement (worktree `C:\Users\eiffage\dev\amalgame-net-http-wt-amm`),
poussée. amalgame-web (Mosaic) : aucun changement nécessaire, pas de
branche. Rien sur develop / main, aucune PR, aucun tag.

## Fait

- Décision « pas de `.copy()` » appliquée : messages AMM003 / AMM010 /
  AMM011, erreur `x.copy()`, tests, docs (`amm-spec.md`,
  `amm-escape.md`, `memory-mode.md`).
- `tests/region/run.sh` : test de cohabitation avec le GC rendu fiable
  (pointeurs cachés `~p`, nettoyage de pile non éliminable par le
  compilateur, vérification déterministe « aucun mot des blocs rendus au
  pool ne pointe vers un objet », 3 tentatives) ; 300 runs sans échec en
  normal et en debug.
- `amc_region.h` sous Windows : TLS `selectany` (plusieurs unités `@amm`
  liées ensemble), compilé et testé avec MSYS2 ucrt64 gcc (deux unités) ;
  le test de cohabitation se bloque sous Windows (thread pthread non
  enregistré auprès de Boehm, non investigué).
- `@lifetime(.call / .loop / .request)` à l'exécution, unités de requête,
  fournisseur de région de requête (net-http), corrections du contrôle :
  `amm-phase5.md`.
- Tests : `amm_lifetime.am` (13), `amm_request.am` (20, dont 18 cas
  adversariaux), 2 erreurs de plus dans `amm_escape_bad.am` ;
  `tools/amm-check/asan.sh` les lance.
- Mesures sur le serveur de référence : `amm-phase5.md` §6 ;
  `tools/amm-proto/build5.sh`.

## Reste à faire (ordre proposé)

1. **Faire entrer les appelés dans la région de requête** : c'est là
   qu'est presque toute l'allocation d'une requête (Mosaic, net-http,
   JSON, PostgreSQL). Il faut des résumés inter-procéduraux qui disent
   « le résultat de cette méthode est frais et ne garde rien »
   (phase 7, `@borrow` / `@stores`, ou résumés inférés), puis passer la
   région en paramètre caché (variante `__amm` des méthodes, comme les
   constructeurs de la phase 4). Ne jamais utiliser la région courante du
   thread (décision 1).
2. **Retours de valeurs de requête** : aujourd'hui une valeur retournée
   va au GC même si l'appelant est lui-même une unité de requête. Avec
   des variantes `__amm`, l'appelant pourrait recevoir le résultat dans
   sa région.
3. **Coût du `setjmp`** (`.call`, `.loop`, `region { }`) : libérer sans
   `try` quand le corps ne contient ni `throw` ni appel qui peut lever.
   Non fait.
4. **Fournisseur** : HTTPS, HTTP/2, `ServeMt` (un thread par connexion :
   `amc_region_request_current` + `enter/leave` suffirait), et une
   exception non rattrapée dans un gestionnaire (la région n'est alors
   jamais rendue : fuite, pas d'utilisation après libération).
5. **Mosaic** : la région de requête « officielle » (fin du prototype) :
   publier le fournisseur dans net-http derrière une option, documenter
   `@amm` pour les applications.
6. **Windows** : cohabitation GC / pool de régions sous Windows à
   comprendre (test bloqué) ; macOS non testé.
7. **Bugs vus en route, hors AMM** : `s += t` sur des chaînes est généré
   comme une addition de pointeurs (`s += (concat)`) ; les champs
   statiques (`public static X: T = ...`) sont acceptés par le contrôle
   mais pas générés ; un type de retour `Closure<A, R>` sur une méthode
   est mal lu (vu dans `amm_request.am`, contourné) ; une instance de
   sous-classe n'est pas acceptée là où la classe de base est attendue
   (variable typée ou paramètre). À vérifier avant d'ouvrir des tickets.

## Reconstruire et tester (WSL Debian, utilisateur bmouget)

Scripts (LF) dans
`C:\Users\eiffage\AppData\Local\Temp\claude\s\838719042821\scratchpad\amm5\`
(temporaire) :

- `build.sh [full]` : copie le worktree dans `~/ammphase5`, construit amc
  deux fois avec `AMC_SKIP_LOCAL_INSTALL=1` (garde `~/.local/bin/amc` =
  0.9.3) ; `full` : suite + golden-c.
- `all2.sh` : `build.sh full`, `tools/amm-check/cdiff.sh` (hébergé et
  `--target=cortex-m3`, référence `~/.local/bin/amc`), `emb.sh`,
  `tools/amm-check/asan.sh`, `sweep.sh` (mode rapport), `reg.sh`.
- `b5all.sh` : serveur de référence (`b5build.sh` ≈
  `tools/amm-proto/build5.sh`), compteurs de région (`b5stats.sh`),
  `battery.sh` et `check.sh` (`b5check.sh`), benchmark (`b5bench.sh`).
  PostgreSQL : socket Unix (`PGHOST=/var/run/postgresql`, authentification
  `peer`), base `ammrefapp2`.

Répertoires WSL (reconstructibles) : `~/ammphase5`, `~/ammphase5-bench`,
`~/ammphase5-sweep`, `~/ammphase5-cdiff`, `~/ammphase5-emb`,
`~/ammphase5-suite.log`.
