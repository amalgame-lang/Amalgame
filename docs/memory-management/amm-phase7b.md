# AMM phase 7b — coût fixe de la requête et contrat « durée de la requête »

> Statut : **fait (mesure et prototype)**, branche `feature/amm`,
> 2026-12-24. Suite des recommandations de `amm-phase7a-validation.md`
> §7 (points 1 et 2). Étape 1 : le coût fixe de 2–3 µs par requête
> mesuré en phase 5 / 7a **n'existe pas** (≈ 0,2 µs, le reste était la
> variance de la machine) ; rien à corriger. Étape 2 : prototype écrit à
> la main du contrat « durée de la requête » entre Mosaic, net-http et
> l'application : GC −74 % d'allocations en lecture, collections ÷ 4,6,
> CPU −2 à −4 % (au bord du bruit), RSS inchangé à charge modérée et
> **plus haut** sous 128 connexions. La version vérifiée par le
> compilateur **n'est pas faite** : décision demandée (§6).
> Contexte : `amm-phase5.md` (région de requête), `amm-phase7a-validation.md`
> (variantes), `amm-measure.md` §7 (phase 2, plafond).

Dans le code des prototypes (amalgame-web, amalgame-net-http,
`tools/amm-proto`), cette étape s'appelle « AMM phase 7b prototype ». La
« phase 8 » de la feuille de route (analyse d'échappement vers la pile)
n'est pas concernée.

## 1. Avant de commencer : fusion de develop (v0.9.4)

`origin/develop` (v0.9.4 : champs statiques, `s += t` sur les chaînes,
type de retour `Closure<A, R>`, sous-classe acceptée là où la classe de
base est attendue) fusionné dans `feature/amm` (commit de fusion
`294571a`). Deux conflits, résolus en gardant les deux côtés
(`TypeChecker.Check`, groupes de `core_test.am`). `src/amc_lib.c` et
`snapshot/` : ceux de develop (la branche ne les a jamais modifiés ; ils
sont régénérés aux versions).

Un test a dû changer : depuis #748, appeler une méthode redéfinie à
travers une référence de la classe de base est refusé ; le cas
« overridden method (no variant) » d'`amm_variant.am` appelait
`Maker.Make` ainsi. Il appelle maintenant une méthode non redéfinie
d'une classe qui a une sous-classe (`Maker.Base`, toujours sans
variante) : « method of a class with a subclass (no variant) ».

Comparaison du C généré (`tools/amm-check/cdiff.sh`) : contre amc
0.9.3 (`~/.local/bin/amc`), 2 exemples diffèrent, `static_fields` et
`string_plus_assign` — exactement deux corrections de 0.9.4 (#746 et
#745 : 0.9.3 ne générait pas les champs statiques et faisait une
addition de pointeurs pour `s += t`) ; trois exemples nouveaux de
0.9.4 ne compilent pas avec 0.9.3. **Contre un amc 0.9.4 construit
depuis develop : 0 différent** (122 identiques en hébergé, 115 en
`--target=cortex-m3`).

## 2. Étape 1 — le coût fixe de `@amm` (2–3 µs par lecture)

### 2.1 Mesures

- **Runs alternés, 6 paires** (`gc` = l'application telle quelle,
  `amm` = `@amm` sur `main.am`, amc de la branche ; un worker, `wrk
  -t4 -c128`, lecture `GET /bench/note/:id`) : gc **28 575** req/s
  (25 977–32 226), amm **28 322** (26 473–32 547) ; CPU par requête
  35,0 contre 35,3 µs. Une seconde série de 5 paires, machine plus
  calme : gc **30 170** (27 390–33 024), amm **30 594** (30 112–32 055),
  CPU 33,2 contre **32,7** µs.
- **perf** (`perf record -e cpu-clock`, échantillons utilisateur, deux
  runs par build) : les symboles du mécanisme (`amc_region_release`,
  `amalgame_h1_amm_provider`, `amc_region_block_get_`,
  `amc_region_alloc_slow_`) font **0,5 %** des échantillons du build
  `amm`, soit ≈ 0,15–0,2 µs par requête. Le reste du profil est le même
  (swapcontext 8 %, `GC_malloc_kind` 5–6 %, PostgreSQL, parseur HTTP).
- **Micro-benchmark** (`tools/amm-proto/micro7b.c`, gcc -O2) : obtenir
  la région, y faire 5 allocations et la libérer coûte **15–17 ns** ;
  les mêmes 5 allocations sur le GC, 65–72 ns ; acquisition +
  libération seules, 5 ns ; appel du fournisseur, 1 ns (le fournisseur
  de net-http ajoute une recherche dans une table par fibre : 0,07–0,09 %
  des échantillons).

### 2.2 Conclusion

Il n'y a pas de coût fixe de 2–3 µs. Le mécanisme de la phase 5 coûte
≈ 0,2 µs par requête et économise à peu près autant d'allocations GC.
L'écart des phases 5 et 7a venait de la variance de la machine : deux
runs du même binaire diffèrent ici de 10 à 20 % (des runs à 26 000 et à
32 000 req/s pour chaque build, Windows et d'autres programmes
partagent la machine). Trois runs par build ne suffisaient pas.

Rien n'a donc été changé dans le mécanisme (pas de `setjmp` sur le
chemin de lecture : aucun `.call` ni `region { }` ; une seule lecture du
fournisseur par requête, dans `NoteJson`). Les pistes envisagées
(région gardée avec son premier bloc, fournisseur sans table) gagneraient
au mieux ≈ 0,1 µs pour un risque de compatibilité (`.o` de paquets
compilés contre l'ancien en-tête) : pas fait.

## 3. Étape 2 — le contrat « durée de la requête » (prototype à la main)

### 3.1 Le contrat

> Le framework garantit que la requête, la réponse, le contexte et tout
> ce qui n'est atteignable que par eux ne survivent pas à la requête :
> ils sont abandonnés quand la réponse est entièrement écrite. Pendant
> ce temps, ils peuvent vivre dans la région de la requête.

C'est ce qui ouvre les ≈ 40 allocations du framework par lecture
(`amm-phase7a-validation.md` §5.4) que l'inférence ne peut pas prouver
(elles traversent la fermeture du gestionnaire).

### 3.2 Ce qui a été écrit

Comme en phase 2, par un en-tête imposé à toute la compilation
(`tools/amm-proto/amm_proto.h` : `GC_MALLOC` va à la « région
courante » s'il y en a une), mais la région courante n'est plus active
pendant toute la requête : seulement pendant le code du framework qui
respecte le contrat. C'est un **substitut de mesure** du pointeur de
région explicite (décision 1 de la phase 5, inchangée pour la version
finale) : les allocations faites dans ces portions sont celles qu'un
framework écrit avec un pointeur explicite mettrait en région.

- **net-http** (`feature/amm-proto`, `5807165`) : la boucle de requête
  ouvre une région par requête (`AMM_REQUEST_BEGIN`, active avant
  l'analyse) et le fournisseur de la phase 5 donne **cette même région**
  au code `@amm` (`amalgame_h1_amm_adopt`) : le framework et
  l'application partagent une seule région, libérée par la boucle après
  l'écriture de la réponse et `ResetForReuse`. Sans les crochets du
  prototype, rien ne change.
- **Mosaic** (amalgame-web, nouvelle branche `feature/amm-proto`,
  `6a537e8`) : `AMM_FW_SUSPEND` / `AMM_FW_RESUME` (vides hors prototype)
  rendent la main au GC autour de tout ce qui peut garder une valeur
  au-delà de la requête ou qui n'a pas été audité : garde d'hôte, limite
  de débit, CORS, CSRF, fichiers statiques, authentification, **session**
  (création différée, chargement, sauvegarde : les sessions vivent
  longtemps), nonce CSP, journal d'accès, compression, SSE, et **le
  gestionnaire de la route** (code de l'application : le code `@amm` y
  alloue par pointeur explicite, le reste va au GC). Restent en région :
  `HttpRequest` (`FromH1Conn`, en-têtes, chemin décodé, requête), analyse
  HTTP (net-http, C), routeur (`Match`, `SplitPath`, paramètres),
  `WebContext`, `Observability` (compteurs entiers, réponses de
  `/healthz` `/metrics`), `PoweredBy`, `SecurityHeaders`, `HEAD`,
  écriture de la réponse (`WriteToH1Conn`, bloc d'en-têtes).
  Audit : le routeur ne garde rien (`RouteMatch` pointe vers la route,
  objet du GC : région → GC est permis) ; une session différée jamais
  utilisée pointait vers la requête : `Session.Detach()` en fin de
  `dispatch` efface ce pointeur (une utilisation ultérieure charge une
  session vide).
- **Application** (`tools/amm-proto/contract_app_patch.sh`, C généré
  modifié à la main) : ce que le compilateur générerait sous le contrat.
  `HttpResponse.New().Json(j)` : `j` est passé à une méthode d'un objet
  de durée « requête », il peut donc être en région ; `BenchNote` est
  appelée en variante `__amm` (7a), son JSON est construit dans la
  région ; les appels de réponse (`New`, `Status`, `Json`, `Text`) se
  font dans la région (`AMM_FW_IN`). Écart assumé : dans la route
  d'écriture, `String_FromInt` de l'identifiant passe aussi en région
  (une allocation ; le compilateur la laisserait au GC). La route qui
  liste les notes n'est pas modifiée (son argument exécute du code de
  l'application avec PostgreSQL).
- **Runtime amc** : `amc_region.h` définit ses fonctions pour le code
  généré (`amc_region_concat_opt`, `amc_region_list_new_opt`, …) même
  quand il est inclus une première fois avant `_runtime.h` (cas d'un
  en-tête imposé) : les deux parties qui dépendent du runtime et des
  collections ont leurs propres gardes, hors de la garde principale.
  Mêmes fonctions, même contenu ; aucun symbole ni structure ne change.

Builds (`tools/amm-proto/build7b.sh`) : `gc`, `amm`, `ammc` (contrat),
`ammcd` (`ammc` avec `AMC_REGION_DEBUG` : mémoire libérée remplie de
0xDD, et compteurs).

### 3.3 Correction

| test | résultat |
|---|---|
| `battery.sh` (toutes les routes, erreurs, keep-alive, pipeline), bases clonées : `amm`, `ammc`, `ammcd` contre `gc` | réponses identiques, hors la durée cumulée de `/metrics` (et sa `Content-Length` 470 / 471) |
| `check.sh` (charge mixte 80/20, chaque réponse vérifiée), `ammc` et `ammcd`, c20 et c128 pipeline 4, 20 s chacun | **1,22 M de requêtes, 0 réponse fausse**, serveur vivant ; le pool de régions s'arrête à 20 blocs (c20) et 128 (c128) |
| `allocsurv` (une requête de lecture / d'écriture à la fois, 1 000 requêtes) | 0 survivant en lecture et en écriture pour `ammc` |

Pas de build « quarantaine » (pages rendues inaccessibles après la
requête) pour ce prototype : la couverture en région est un
sous-ensemble de celle de la phase 2, qui avait été validée ainsi ; les
ajouts (valeurs de l'application, session détachée) sont couverts par
0xDD et `check.sh`.

### 3.4 Ce qui va en région, ce qui reste au GC

Allocations GC par requête (`allocsurv`) :

| route | gc | amm | ammc |
|---|---|---|---|
| lecture | 62 (2 910 o) | 57 (2 712 o) | **16 (812 o), −74 %** |
| écriture | 132 (15 494 o) | 131 (15 480 o) | **81 (13 416 o), −39 %** |

En région (`ammcd`) : ≈ 46 allocations du framework par lecture
(1,9 Ko) plus les ≈ 5 du code `@amm` ; ≈ 56 par écriture.

Reste au GC en lecture (16) : `PostgreSQL_Query` 9 (pilote C, non
couvert par le contrat), `Json.EscapeString` 3 (paquet json), la liste
des arguments `Args1` 2 (passée au pilote), la session différée 1,
`String_FromInt` 1. En écriture (81) : l'arbre JSON du corps ≈ 48
(`Api.Field` → paquet json), la session à cookie signé ≈ 20 (décodage,
`Split` du cookie, réencodage : la session reste au GC par règle), 
PostgreSQL 5, arguments 2.

### 3.5 Mesures (lecture, machine calme, 5 runs alternés)

| lecture | gc | amm | ammc (contrat) |
|---|---|---|---|
| req/s (moyenne, min–max) | 30 170 (27 390–33 024) | 30 594 (30 112–32 055) | **31 370** (29 611–33 971) |
| CPU serveur / requête | 33,2 µs | 32,7 µs | **31,9 µs** (−4 %) |
| p99 (médiane) | 6,30 ms | 6,29 ms | 6,05 ms |
| collections / 1 000 requêtes | 0,197 | 0,183 | **0,043 (÷ 4,6)** |
| temps de collection en 15 s | 166 ms | 155 ms | **42 ms (−75 %)** |
| RSS à la fin (c128) | 36,7–37,6 Mo | 36,5–40,8 Mo | **44,0–49,3 Mo (+7 à +12)** |

Série précédente, machine chargée (charge 3,5 à 4,8, débits de 11 000 à
29 000 req/s pour le même binaire) : mêmes rapports de collections en
lecture (0,197 / 0,178 / 0,046) ; écriture : collections 0,781 / 0,852 /
**0,630** par 1 000 requêtes (−19 %), temps de collection 157 / 171 /
145 ms, débit et CPU noyés dans le bruit (3 569 / 3 645 / 3 578 req/s ;
le débit d'écriture est fixé par PostgreSQL), RSS 42,9–46,8 / 42,1–44,2
/ 48,8–49,5 Mo.

**RSS sur 10 minutes** (`rss.sh` : les trois serveurs en même temps,
`wrk -t2 -c20`, 10 ms entre deux requêtes, 80 % lectures / 20 %
écritures avec session, ≈ 1,08 M de requêtes chacun) :

| | gc | amm | ammc |
|---|---|---|---|
| RSS de t = 10 s à t = 600 s, et 30 s après l'arrêt | 18 176 Ko, constant | 17 560 Ko, constant | 17 724–17 728 Ko, constant |
| collections en 10 min | 1 131 | 1 184 | **749 (−34 %)** |
| p99 | 4,57 ms | 4,53 ms | 4,61 ms |

Aucune fuite (régions acquises = libérées, 1 079 867). Le pool de
régions reprend et rend des blocs (962 blocs pris au GC, 954 rendus en
10 min, 20 au plus en usage) : la politique de rétention de
`amc_region.h` oscille à faible débit ; coût négligeable ici (un bloc
toutes les ≈ 1 100 requêtes), à revoir si on garde les régions.

### 3.6 Lecture des résultats

- **Le contrat déplace bien ce qu'il doit** : −74 % d'allocations GC en
  lecture, collections ÷ 4,6, temps de GC −75 %. Comparé à la phase 7a
  (5 allocations en région par lecture), c'est le saut attendu.
- **Mais le gain visible est petit** : CPU −2,4 % contre `amm` et −4 %
  contre `gc`, p99 −0,25 ms, dans la plage de bruit de cette machine. Le
  GC ne fixait pas le débit (phase 2 : plafond −4 à −9 % de CPU avec
  *tout* en région).
- **La mémoire ne s'améliore pas, elle empire sous forte concurrence.**
  Phase 2 : −26 à −31 % de RSS, parce que presque rien n'allait au GC.
  Ici le GC alloue encore 16 à 81 objets par requête ; sous 128
  connexions, les 128 blocs de région en vol (2 Mio, non collectables,
  donc parcourus à chaque collection et comptés dans le tas en usage :
  10,8 Mo contre 8,9) font que Boehm laisse plus d'allocation entre deux
  collections et agrandit son tas (36–41 Mo contre 29–33) : +7 à +12 Mo
  de RSS. À 20 connexions, RSS égal.
- **Comparé au plafond de la phase 2** (collections ÷ 50 à 500, RSS −26
  à −47 %) : on obtient le quart des collections évitées et rien en
  mémoire, parce que ce qui reste au GC (pilote PostgreSQL, JSON,
  session) suffit à faire tourner le GC.

## 4. Version vérifiée par le compilateur : conception (non implémentée)

Ce qu'il faudrait, pour mémoire et pour la décision (§6) :

1. **Marqueur de classe** dans les paquets, `@request` (ex.
   `@request public class HttpResponse`) : promesse de l'auteur du
   paquet, vérifiée à la main et par les tests 0xDD / quarantaine, que
   (a) une instance est abandonnée par le framework à la fin de la
   requête, (b) ses méthodes ne rangent leurs arguments que dans
   l'objet lui-même ou dans d'autres objets `@request` atteignables
   depuis lui, (c) ce qui n'est atteignable que par elle peut vivre en
   région. Candidats : `HttpRequest`, `HttpResponse`, `WebContext`,
   `RouteMatch`.
2. **Contrôle dans le code `@amm`** : une valeur d'un type `@request`,
   ou lue dans un objet `@request` (champ, résultat de méthode de type
   pointeur : `ctx.Body`, `ctx.Param("id")`, `req.Headers`), est de niveau
   « requête » ; un argument d'une méthode appelée sur un receveur
   `@request` (ou d'une méthode statique d'une classe `@request`) peut
   être une valeur de région ; une unité (gestionnaire, méthode) peut
   retourner une valeur dont le type est `@request`. Toute autre sortie
   d'une valeur de niveau « requête » (statique, champ d'un objet non
   `@request`, collection, paquet inconnu, autre fibre, capture gardée)
   ne peut pas être renvoyée au GC (c'est le framework qui l'a allouée) :
   **erreur** pour un objet, et pour une chaîne soit une erreur, soit
   une **copie vers le GC insérée par le compilateur** (sûre pour une
   chaîne, immuable ; ce n'est pas `.copy()` côté utilisateur, mais
   c'est à décider).
3. **Verrou au niveau du programme** : le framework n'utilise la région
   pour ses objets `@request` que si amc a contrôlé **tous** les fichiers
   du programme (`@amm` partout) et l'indique par un symbole faible
   (`amc_amm_request_contract`), lu au démarrage par net-http et Mosaic.
   Sans lui, tout reste au GC comme aujourd'hui (un fichier sans `@amm`
   pourrait ranger `ctx.Body` dans un cache).
4. **Côté framework, pointeurs explicites** au lieu de la région
   courante du prototype : constructeurs des classes `@request` alloués
   dans la région de la requête (par le fournisseur, si le verrou est
   mis), analyseur HTTP de net-http avec le pointeur de la boucle,
   fonctions du runtime en région pour les tables et chaînes de la
   requête (`String_Substring`, `AmalgameMap_set` d'une table de
   région). Le prototype a mis en région tout ce qu'appelle une portion
   auditée, runtime compris ; une version à pointeurs explicites en
   couvrira moins sans versions en région des fonctions du runtime.
5. **Audit des portions** de Mosaic et net-http (le prototype l'a fait
   pour la configuration du serveur de référence : session à cookie
   signé, observabilité ; les autres middlewares sont suspendus).

Ordre de grandeur : marqueur et règles du contrôle (typechecker, comme
7a), verrou (génération), fonctions du runtime en région, et un
passage sur Mosaic et net-http avec leurs tests ; plusieurs étapes de la
taille de la 7a.

## 5. Tests de non-régression de cette étape (amc)

| test | résultat |
|---|---|
| `tests/run_all_tests.sh` | **901 PASS / 0 FAIL / 8 SKIP** (après fusion de develop ; 873 avant) |
| `tools/golden-c/golden-c.sh` | 15/15 |
| `tools/amm-check/cdiff.sh` contre amc 0.9.4 de develop | **0 différent** (hébergé 122 identiques, cortex-m3 115) ; contre 0.9.3 : 2 différents expliqués (§1) |
| embarqué (`amm_codegen.am` avec / sans `@amm`, cortex-m3) | même C |
| `tools/amm-check/asan.sh` (gcc + bdwgc + debug + UBSan ; clang + ASan + UBSan + debug) | vert, témoin d'utilisation après libération détecté |
| mode rapport (`AMC_AMM_CHECK_REPORT=1`) | paquets 782 lignes, 0 `[error]` ; exemples 576 lignes, 2 `[error]` (les mêmes qu'en 7a, `MessageOf(e)` d'une variable de `catch`) |
| `tests/region/run.sh` | 20 runs complets verts |
| exemples `@amm` | `amm_variant` 28, `amm_request` 20, `amm_lifetime` 13, `amm_codegen` 7, `amm_region_exits` 5 : PASS |

Pas testé : macOS, Windows ; un build quarantaine du prototype ;
HTTPS / HTTP/2 / `ServeMt` (le fournisseur n'y répond pas : GC) ; les
middlewares suspendus (leurs allocations restent au GC, sans
vérification de plus) ; une application qui garde `ctx.Session` après
la requête avec le prototype (`Session.Detach`, lu, non exercé).

## 6. Recommandation et décisions

1. **Étape 1 : close.** Pas de coût fixe ; à l'avenir, 5 runs alternés au
   minimum et un profil avant de conclure à un écart de quelques %.
2. **Contrat vérifié par le compilateur : pas maintenant (décision du
   mainteneur).** Le plafond mesuré avec le contrat est : collections
   ÷ 4 à 5 en lecture, −19 à −34 % en charge mixte, CPU −2 à −4 %, RSS
   égal ou pire. Le travail (§4) est important et touche trois dépôts.
   Il ne vaut la peine qu'avec ce qui fait encore tourner le GC :
3. **Ce qui ferait la différence, par taille** : en écriture, l'arbre
   JSON du corps (≈ 48 sur 81 : variantes `__amm` du paquet json, déjà
   en Amalgame, et `Api.Field` qui consomme l'arbre localement) ; en
   lecture, le pilote PostgreSQL (9 sur 16 : annotation `@borrow` des
   fonctions C, lignes consommées dans l'application) ; puis la session
   (≈ 20 en écriture : à laisser au GC tant qu'elle vit longtemps). Ce
   sont les points 3 et 4 de la recommandation de 7a. Le contrat (§4)
   ne devient intéressant qu'une fois ceux-là faits : alors seulement on
   approche du plafond de la phase 2 (GC presque à l'arrêt, −26 à −47 %
   de RSS).
4. **Avant de remettre des régions en production, régler l'effet sur
   le RSS sous forte concurrence** (premier bloc plus petit pour une
   région de requête, ou blocs non parcourus par le GC quand le contrôle
   prouve qu'ils ne pointent pas vers le GC), et la politique de
   rétention du pool qui oscille à faible débit.

Décisions demandées :

- engager ou non la version vérifiée du contrat (§4), et si oui, après
  les annotations / variantes de paquets (recommandé) ou avant ;
- sous le contrat, chaîne de la requête qui sort vers du code inconnu :
  erreur, ou copie vers le GC insérée par le compilateur ;
- `Session.Detach` (amalgame-web `feature/amm-proto`) : une session
  différée jamais utilisée ne pointe plus vers la requête après
  `dispatch` ; une utilisation après la requête charge une session vide
  (avant : la session du cookie de la requête). Acceptable pour une
  publication future ?

## 7. Reprise

- amc, `feature/amm` : fusion de develop, `amc_region.h` (gardes des
  fonctions du code généré), `tools/amm-proto/` (`amm_proto.h` :
  `AMM_FW_SUSPEND` / `RESUME` / `IN` ; `build.sh` : `MOSAIC_DIR`,
  `APP_PATCH` ; `build7b.sh`, `contract_app_patch.sh`, `micro7b.c`,
  `results/phase7b.txt`), ce document.
- amalgame-net-http, `feature/amm-proto` : `5807165`.
- amalgame-web, `feature/amm-proto` (nouvelle, depuis `main` v0.44.0) :
  `6a537e8`.

Reconstruire (WSL Debian) : amc de la branche construit dans un arbre
(`AMC_SKIP_LOCAL_INSTALL=1 ./build_amc.sh`), puis
`tools/amm-proto/build7b.sh` (variables en tête du script), `bench.sh`
(argument `AMM_REGIONS` = 1 pour `ammc`), `check.sh`, `battery.sh`,
`rss.sh`, `tools/amm-measure/run.sh survive`. Répertoires WSL de cette
étape (reconstructibles) : `~/ammphase8`, `~/ammphase8-dev` (amc 0.9.4 de
develop, référence de `cdiff`), `~/ammphase8-bench`.
