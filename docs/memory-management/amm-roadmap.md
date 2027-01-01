# AMM — Roadmap d'implémentation
## Pour la spécification v0.5 (`amm-spec.md`)

> Principe : **chaque phase se mesure avant de passer à la suivante.**
> On prouve le gain (phase 2) avant d'écrire le gros du compilateur
> (phases 3 et suivantes). Le code `@gc` ne change jamais de
> comportement. Côté runtime, uniquement des **ajouts** (aucune
> déclaration C existante modifiée : le cache des `.o` précompilés en
> dépend).

---

## Décision du 24/12/2026 : AMM en pause

Après la phase 7b (`amm-phase7b.md`), sur le serveur de référence Mosaic :
pas de gain mémoire (RSS égal, voire +7 à 12 Mo à 128 connexions),
CPU −4 % au mieux, collections du GC ÷ 4 à 5. L'objectif « mémoire
réduite de moitié » n'est pas atteint, car les allocations viennent
surtout du framework, de json et du pilote PostgreSQL.

- **Pause** : pas de version vérifiée du contrat « durée de la
  requête » tant qu'aucun utilisateur réel ne souffre du GC.
- **Gardé** : les blocs `region { }` explicites avec le contrôle
  d'échappement, outil avancé pour les traitements en lot ;
  fusion dans develop à décider plus tard.
- **Si le contrat reprend** : une chaîne de la requête passée à du
  code inconnu est une **erreur** (pas de copie implicite vers le
  GC) ; `Session.Detach` (session différée vide après la requête)
  seulement avec un avertissement au développeur.
- **Avant le contrat** : variantes `__amm` du paquet json et
  `@borrow` sur le pilote PostgreSQL, qui portent l'essentiel des
  allocations restantes.

### Reprise du 31/12/2026 (`amm-phase9.md`)

- [x] Fusion de develop (v0.9.12) et de main des trois paquets ; C
      identique à develop sans `@amm`, suite complète verte
- [x] json et pilote PostgreSQL en région, **prototype à la main**
      mesuré : allocations GC par requête lecture 59 → 2, écriture
      101 → 25 (dont 24 pour la session), collections ÷ 24 en lecture ;
      CPU et débit sans différence mesurable
- [x] RSS sous 128 connexions : égal à `gc` avec des blocs de 4 Kio
      (au lieu de +7 à +11 Mo avec 16 Kio), −30 % à 20 connexions
- [ ] Version compilateur (variantes fermées de code externe, résumés
      des fonctions C, taille des blocs) : décisions demandées,
      `amm-phase9.md` §10

### Décisions du mainteneur du 31/12/2026 (sur `amm-phase9.md` §10)

1. **AMM reste en pause.** Pas de version compilateur pour l'instant :
   le gain mesuré porte sur les collections du GC et la mémoire à
   faible concurrence, pas sur le CPU ni le débit. Les chiffres de la
   phase 9 servent de référence.
2. **Si AMM reprend, les fonctions C se déclarent dans le manifeste
   (option A)** : clé de `[stdlib.functions]`, par exemple
   `Query = { returns = "AmalgamePgRows*", borrow = ["sql", "params"],
   amm = "fresh" }`. C'est une promesse de l'auteur du paquet, non
   vérifiée, comme tout le C. `@borrow` reste la balise du source
   Amalgame, vérifiée (AMM013).
3. **Si AMM reprend, les blocs de région passent à 4 Kio** (fenêtre du
   pool 8 192). Mesure : le RSS revient à celui de `gc` à
   128 connexions, −30 % à 20.
4. **Les décisions du 24/12 sont confirmées** : sous le contrat, une
   chaîne de la requête passée à du code inconnu est une erreur ;
   `Session.Detach` est accepté avec un avertissement au développeur.
5. **Les routes WebSocket suspendent la région de la requête**, comme
   SSE (amalgame-web `feature/amm-proto` `9c46064`) : une session vit
   plus longtemps que la requête qui l'ouvre, ses allocations vont
   au GC.

### Nouvelle mesure et pause confirmée (01/01/2027)

La raison de reprendre AMM était la mémoire : la démo amalgame-vs-go
consommait 2,5 à 3,5 fois plus que le même service en Go. L'écart est
comblé sans AMM :

- il venait pour une part d'un double comptage (somme des RSS de
  processus forkés) et pour l'autre des piles de fibres allouées dans le
  tas du GC (64 Kio par connexion) ;
- `amalgame-async` 0.6.0 à 0.6.2 : piles hors du tas, plancher de
  collection 2 Mio, diviseur d'espace libre 6 ;
- démo, PSS après les trois charges : 12 Mo contre 23 pour Go à
  1 worker, 27 contre 33 à 4 workers ; débit à égalité
  (`amalgame-vs-go`, `bench/results/2027-01-01-wsl2-csv1pass-12t`).

Plafond d'AMM sur cette démo (1 worker, 128 connexions, compteur
`LD_PRELOAD` des `GC_malloc*` et `GC_PRINT_STATS`) :

| Route | Allocations GC / requête | Temps en collection | Allocation + collection |
|---|---|---|---|
| lecture d'une note | 92 (5,8 Kio) | 4,6 % | 8 à 12 % |
| liste paginée | 392 (47 Kio) | 3,1 % | ≈ 9 % |
| création | 128 (7,7 Kio) | 0,2 % | ≈ 1 % |

Même sans aucune allocation GC, le gain serait au plus de 5 à 10 % de
débit en lecture, presque nul en écriture, et nul en mémoire (tas de
2 Mio). **AMM reste en pause.** L'effort va à la réduction des
allocations dans les paquets (net-http, web, postgresql), sans
changement du langage ; premier chantier : la session d'amalgame-web,
re-sérialisée à chaque requête pour détecter une modification.

---

## Vue d'ensemble

```mermaid
graph LR
    P0["0. Mesure"] --> P1["1. Runtime régions"]
    P1 --> P2["2. Prototype Mosaic\n(gain prouvé ?)"]
    P2 -->|oui| P3["3. Contrôle d'échappement"]
    P3 --> P4["4. @amm + codegen"]
    P4 --> P5["5. @lifetime niveaux"]
    P5 --> P6["6. @lifetime(objet)"]
    P6 --> P7["7. @borrow / @stores"]
    P7 --> P8["8. Pile"]
    P8 --> P9["9. Publication"]
    P2 -->|non| STOP["Analyser ce qui s'échappe\navant d'aller plus loin"]
```

---

## Phase 0 — Mesure

Sur le serveur de référence (routes lecture et écriture, un worker,
régime établi) : allocations GC par requête, part (objets et octets)
**morte à la fin de la requête**, sites qui survivent et pourquoi, part
du CPU dans le GC.

- [x] Outil `tools/amm-measure/` (LD_PRELOAD sur bdwgc, liens
      disparaissants, collecte forcée en fin de requête)
- [x] Résultats dans `amm-measure.md` (et remesure après les correctifs v0.9.2)

**Critère de passage :** plus de 90 % des objets morts en fin de
requête. Sinon, traiter d'abord les sites qui s'échappent (caches,
pools) et remesurer.

---

## Phase 1 — Runtime des régions (hébergé)

Nouveau header `runtime/amc_region.h`. Il n'est **inclus par rien**
pour l'instant : `_runtime.h`, les autres headers et le compilateur sont
inchangés (C généré identique, §1 bis). La phase 4 l'inclura pour le
code `@amm`. API et cohabitation avec le GC : `amm-runtime.md`.

- [x] `AmcRegion` : liste de blocs de 64 KiB (16 KiB depuis la phase 4), allocation *bump*
      (alignement 16 octets, bloc dédié au-delà de 16 KiB)
- [x] Blocs en `GC_MALLOC_UNCOLLECTABLE` (parcourus par Boehm),
      remis à zéro à la libération ; blocs en trop rendus au GC
      (politique de plus haut niveau, fenêtre de 1 024 libérations)
- [x] Pool de régions par thread (donc par worker) ; aucun appel
      système en régime établi
- [x] « Région courante » par thread ; `amc_region_current_get/set`
      pour la sauvegarder / restaurer au changement de fibre.
      Le branchement dans amalgame-async est décrit dans
      `amm-runtime.md` et fait en phase 2
- [x] `amc_region_acquire / enter / leave / release` (+ `reset` pour
      `.loop`, `persist_begin / end` pour `persist(...)`)
- [x] Macro `AMC_ALLOC(n)` (et `AMC_ALLOC_ATOMIC`) : région courante si
      active, sinon `GC_MALLOC` / `GC_MALLOC_ATOMIC`
- [x] Mode debug `-DAMC_REGION_DEBUG` (poison 0xDD, contrôles, stats) ;
      empoisonnement ASan de la mémoire libérée
- [x] Tests `tests/region/run.sh` : normal, debug + UBSan, ASan + UBSan
- [x] Le mode mémoire entre dans la clé du cache des `.o` précompilés
      (fait en phase 4 : `build/<plateforme>-amm/`, `amm-phase4.md` §4)

**Critère :** micro-benchmark allocation + libération d'une région au
moins 10× plus rapide que les mêmes allocations GC ; tests sous
ASan/UBSan (allocations hors GC).

**Résultat (2026-12-23, `amm-runtime.md`) :** tests verts dans les
quatre builds (normal, debug + UBSan, ASan + UBSan avec et sans debug).
Allocation seule : 1,2 à 3 ns, 14 à 35× moins que `GC_MALLOC`.
Allocation + libération : **21 à 25×** pour une région de la taille
d'une requête avec un tas GC vivant, 8,6 à 11,5× avec un tas GC vide,
**6 à 9× seulement pour un lot de 1 Mo** (la remise à zéro domine).
Critère atteint pour la région de requête, pas pour les gros lots.
golden-c et `run_all_tests.sh` identiques à develop (757 PASS, 0 FAIL,
8 SKIP des deux côtés).

---

## Phase 2 — Prototype dans Mosaic (sans contrôle)

Mosaic ouvre une région autour du handler, derrière un drapeau
**expérimental** (variable d'environnement), sur le serveur de
référence seulement. Pas de contrôle d'échappement : c'est une mesure,
pas une fonctionnalité.

- [x] Région par requête dans le worker HTTP/1.1 (et la fibre async) :
      boucle keep-alive du serveur à fibres de net-http (branche
      `feature/amm-proto`, non publiée), région sauvée / restaurée autour
      de chaque `swapcontext`, drapeau `AMM_REGIONS=1`
- [x] Chaînes et objets du handler alloués via `AMC_ALLOC` (build du
      serveur de référence en mode AMM : `tools/amm-proto`, en-tête
      forcé, aucun changement du générateur ni du runtime)
- [x] Sites qui s'échappent passés en `persist` : trouvés par un build
      « quarantaine » (pages des requêtes terminées rendues inaccessibles) ;
      6 sites recensés, 3 traités (`amm-measure.md` §7.3)
- [x] Benchmark avant / après : req/s, p99, CPU GC, RSS en charge longue
      (`amm-measure.md` §7.4–7.5)

**Critère de passage :** gain net et publiable (CPU GC divisé par
plusieurs, p99 et RSS meilleurs). Sinon, on s'arrête et on documente
pourquoi.

**Résultat (2026-12-23, `amm-measure.md` §7) : franchi en partie.**
CPU du GC : collections ÷ 50 à 500, part de libgc dans le profil ÷ 10
(13,9 → 1,2 % en lecture, 25,7 → 2,7 % en écriture). RSS : −21 à −29 %
sous 128 connexions, −26 à −31 % en charge longue (21,2 → 15,7 Mo, 14,6
Mo avec des blocs de 16 Kio), −47 % à configuration du GC identique.
p99 et débit : inchangés au bruit près (le GC n'était pas le goulot).
1,64 million de requêtes validées, 0 réponse fausse. Le critère p99
n'est pas tenu : passage en phase 3 à décider par le mainteneur.

---

## Phase 3 — Contrôle d'échappement (hébergé)

Généraliser le contrôle *arena ↛ persistent* de l'embarqué
(`typechecker.am`) : origine connue × destination connue.

- [~] Origine : région (et laquelle), GC, inconnue — fait pour
      `region { }` et `@lifetime(.call|.loop|.request|.app)` (niveaux,
      `amm-escape.md` §1-2) ; `@lifetime(objet)` (phase 6) et région de
      requête implicite d'un fichier `@amm` (phase 4) à faire
      (région de requête implicite : faite en phase 5)
- [x] Destinations longues : statique, champ d'objet GC, collection GC,
      lambda stockée, autre thread, `return` hors d'un `region {}` — toutes
      contrôlées pour `region { }` et `@lifetime`
- [x] Erreurs AMM003, AMM004, AMM010, AMM011
- [x] Zéro faux positif sur la suite de tests et les paquets officiels (dans
      le modèle de la phase 3, `amm-escape.md` §4)
      : **0 `[error]`** en mode rapport (`AMC_AMM_CHECK_REPORT=1`) sur les
      125 exemples de la suite et les 40 sources `.am` des paquets
      officiels (`amm-escape.md` §6) ; 5 des 6 échappements de la phase 2
      sont en C, hors de portée du contrôle (`amm-escape.md` §5)

---

## Phase 4 — `@amm` / `@gc` et génération de code

- [x] `[memory] mode` dans `amalgame.toml`, `@amm` / `@gc` par fichier,
      `amc --memory=gc|amm` ; ignoré sur cible embarquée ; `amc fmt` les garde
- [x] Le mode mémoire dans la clé du cache des `.o` des paquets
- [~] c_gen : allocation en région dans les fichiers `@amm` (new, listes,
      Map / Set, concaténations et interpolations) — **seulement dans un
      `region { }` contrôlé**, par pointeur de région explicite (pas
      `AMC_ALLOC` / région courante : voir `amm-phase4.md` §2). Boxing
      générique : rien à allouer sur 64 bits. Méthodes appelées : GC
      (phase 7)
- [x] `region { }` hébergé (`acquire` / `release`) et `persist(...)`
      (allocations de l'argument au GC) dans les fichiers `@amm`
- [x] `.copy()` — **non générée, par décision** (phase 5) : `x.copy()`
      est une erreur amc claire, les messages proposent `persist(...)`
- [x] Libération sur toutes les sorties (même `try/finally` que `defer` :
      fin de bloc, `return`, `break`, `continue`, exception)
- [x] Région de requête implicite d'un fichier `@amm` (fait en phase 5)

**Résultat (2026-12-24, `amm-phase4.md`) :** suite 810 PASS / 0 FAIL /
8 SKIP, golden-c 15/15, C identique à amc 0.9.3 pour les 118 exemples
sans AMM et pour la cible embarquée ; exemples `@amm` verts sous ASan +
UBSan + `-DAMC_REGION_DEBUG` (`tools/amm-check/asan.sh`) ; mode rapport :
0 `[error]`. Micro-benchmark : −44 % de temps, collections du GC ÷ 5,6.
Taille de bloc par défaut passée à 16 Kio.

---

## Phase 5 — `@lifetime(.call / .loop / .request / .app)`

- [x] Parseur de la balise (phase 3, `ParseLifetimeDecl` ; niveau sur
      `VAR_DECL.Str4`, ignoré par la génération de code)
- [x] Règle d'ordre `.call < .loop < .request < objet < .app` dans le
      contrôle d'échappement (phase 3, sauf `objet` : refusé jusqu'à la
      phase 6 ; `amm-escape.md` §1)
- [x] `@lifetime(.call)` à l'exécution : une région par appel, libérée sur
      toutes les sorties (`amm-phase5.md` §2.1)
- [x] `@lifetime(.loop)` : une région par boucle, remise à zéro à chaque
      tour (§2.2)
- [x] `@lifetime(.request)` et région de requête implicite : méthodes et
      lambdas d'un fichier `@amm`, seulement ce que le contrôle prouve ne
      pas survivre à l'appel, par pointeur explicite ; le reste au GC
      (§2.3-2.4)
- [x] Fournisseur de région de requête dans net-http (`ServeAsync`,
      branche `feature/amm-proto`, non publiée) ; Mosaic inchangé (§3)
- [ ] Méthodes appelées dans la région de requête (variantes `__amm`,
      résumés « résultat frais, ne garde rien ») — sans elles, pas de gain
      mesurable (§6)
- [ ] Libération sans `setjmp` quand rien ne peut lever
- [ ] Mosaic : la région de requête devient officielle (fin du drapeau
      expérimental)

**Résultat (2026-12-24, `amm-phase5.md`) :** suite 845 PASS / 0 FAIL /
8 SKIP, golden-c 15/15, C identique à amc 0.9.3 sans `@amm` (hébergé et
embarqué), exemples `@amm` verts sous ASan + UBSan ; serveur de
référence : réponses identiques au build GC, 2,7 M de requêtes vérifiées.
Mesure : 5 allocations sur ≈ 62 en région en lecture, 1 sur ≈ 132 en
écriture ; **pas de gain mesurable** (collections −3 % par requête,
débit −3 % en lecture dans le bruit). Le gain de la phase 2 demande que
les méthodes appelées allouent aussi dans la région.

---

## Phase 6 — `@lifetime(objet)`

- [ ] Propriétaire local ou paramètre : libération en fin de portée
- [ ] Propriétaire `using` : libération au `Dispose()`
- [ ] Propriétaire `IDisposable` long (session) : table objet → région
      dans le runtime, libération au `Dispose()`
- [ ] AMM012

---

## Phase 7 — `@borrow` / `@stores`

> 7a (validation courte, 2026-12-24) : `amm-phase7a-validation.md`.
> Résumés inférés et variantes `__amm` des méthodes d'un fichier `@amm` :
> faits, sûrs dans les tests ; aucun gain sur le serveur de référence
> (les valeurs de l'application partent dans les paquets). Suite
> recommandée : coût fixe de la phase 5, contrat à la frontière du
> framework, annotations des fonctions C, puis variantes des paquets.

> 7b (2026-12-24) : `amm-phase7b.md`. Pas de coût fixe de `@amm` par
> requête (≈ 0,2 µs ; l'écart des phases 5 / 7a était du bruit).
> Contrat « durée de la requête » prototypé à la main (Mosaic, net-http,
> C de l'application) : −74 % d'allocations GC en lecture, collections
> ÷ 4,6, CPU −2 à −4 %, RSS égal (c20) ou plus haut (c128). Version
> vérifiée par le compilateur : conçue, non faite, décision demandée.

> Reprise du 31/12/2026 : `amm-phase9.md`. Variantes en région du
> paquet json et du pilote PostgreSQL prototypées à la main : lecture
> 2 allocations GC par requête (59 avec `@gc`), écriture 25 (101) ;
> CPU et débit dans le bruit ; RSS à 128 connexions égal à `@gc` avec
> des blocs de 4 Kio. Syntaxe des résumés de fonctions C : options
> A / B / C, décision demandée (§10).

- [ ] Balises de paramètre, vérifiées contre le corps (AMM013)
- [x] Résumés inter-procéduraux dans un même module (7a : inférés, un
      fichier `@amm`, variantes `__amm`)
- [ ] Contrat « durée de la requête » sur les gestionnaires (fermetures)
      du framework (7b : prototype mesuré, conception de la version
      vérifiée dans `amm-phase7b.md` §4)
- [ ] Versions en région des fonctions du runtime qui allouent
      (phase 9 : `Query__amm` du pilote PostgreSQL en C additif,
      variantes json en C du prototype ; version compilateur à faire)
- [x] Mesure : part des allocations « dans le doute » envoyées au GC,
      avant / après (7a, §5)

---

## Phase 8 — Analyse d'échappement vers la pile

- [ ] Petits objets de taille fixe qui ne sortent pas de la méthode
- [ ] Tableaux de taille fixe

---

## Phase 9 — Publication

- [ ] Benchmarks publiés dans `amalgame-lang/benchmarks`
- [ ] Guide utilisateur (`memory-mode.md`) mis à jour
- [ ] Notes de version

---

## Plus tard (si les mesures le justifient)

| Sujet | Déclencheur |
|-------|-------------|
| `shared` / `weak` | Données longues partagées qui pèsent encore sur le GC |
| Mode sans GC par fichier | GC résiduel négligeable mesuré |
| Inférence de `@borrow` / `@stores` | Annotations manuelles fréquentes |
| `amc migrate mm` (assistant de migration) | Adoption réelle de `@amm` |
