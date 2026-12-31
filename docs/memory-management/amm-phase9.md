# AMM phase 9 — reprise : json et pilote PostgreSQL en région, RSS sous forte concurrence

> Statut : **fait (prototype mesuré)**, branche `feature/amm`,
> 2026-12-31. Reprise après la pause du 24/12 (`amm-roadmap.md`), sur
> les points 3 et 4 de la recommandation de `amm-phase7b.md` §6 :
> variantes en région du chemin d'analyse de json, région pour les
> résultats du pilote PostgreSQL, puis RSS sous 128 connexions.
> Résumé : fusion de develop et de main sans régression (C identique
> à develop pour le code sans `@amm`, suite complète verte). Prototype à la
> main, comme en 7b : arbre JSON du corps et résultats PostgreSQL dans la
> région de la requête. Allocations GC par requête : lecture 59 → **2**,
> écriture 101 → **25** (dont 24 pour la session) ; collections ÷ 24 en
> lecture. CPU et débit : **pas de différence mesurable**. RSS à 128
> connexions : plus haut que `gc` avec les blocs de 16 Kio, **égal** avec
> des blocs de 4 Kio (étape 4) ; −30 % à 20 connexions. Le compilateur
> n'est pas modifié (hors une correction de fusion) : conception et
> décisions demandées aux §4.3, §5.3 et §10.
> Contexte : `amm-phase7b.md` (contrat « durée de la requête »),
> `amm-phase7a-validation.md` (variantes), `amm-spec.md` §4.2
> (`@borrow`).

Dans le code des prototypes, cette étape s'appelle « AMM phase 9
prototype ». Ce n'est pas la « phase 9 — Publication » de la feuille de
route : le nom suit les répertoires de travail (`~/ammphase9*`).

## 1. Avant de commencer : fusion de develop et de main

`origin/develop` (48 commits, jusqu'à v0.9.12 : #748 répartition
virtuelle et disposition des classes en trois niveaux, #776 gestionnaire
d'exceptions partagé entre unités, #785 objets de paquets volatils par
projet, ordre d'évaluation des concaténations, …) fusionné dans
`feature/amm` (commit `bc9fbb0`). Quatre conflits :

- `c_gen.am`, concaténations : develop évalue l'opérande gauche dans un
  temporaire quand l'autre peut avoir un effet de bord (`ConcatC`, et la
  même règle dans les interpolations) ; la branche choisit l'ouverture
  de l'appel (`code_string_concat(` ou `amc_region_concat_opt(r, `).
  `ConcatC` prend maintenant l'ouverture en paramètre ; sur le GC, le C
  est celui de develop.
- `c_gen.am`, `throw` : `_am_throw_cur` de develop (#776), avec le
  compteur « pas de région » de la branche.
- `main.am` : clé des objets volatils de develop (#785) plus le suffixe
  `-amm` du mode mémoire ; `--memory=` passé à la précompilation.
- `package_registry.am`, `core_test.am` : les deux côtés gardés (le test
  « upcast with incompatible layout rejected » a été retiré par develop,
  la disposition en trois niveaux l'accepte maintenant).

Une correction après la fusion (`1cac2c8`) : depuis #748 l'appel d'une
méthode redéfinie commence par le nom de son répartiteur
(`<C>_<M>__vcall(`) ; l'appel de la variante coupait les arguments après
le nom de la méthode et donnait du C invalide pour `amm_variant.am`
(28 cas). La coupe se fait après le nom réellement émis.

Paquets (`feature/amm-proto`) : `origin/main` fusionné sans conflit dans
amalgame-net-http (v0.38.0, `cd5eedf`), amalgame-web (v0.45.0,
`5f9b115`) et amalgame-database-postgresql (v0.6.0, `a2f9919`). Un ajout
au prototype de Mosaic (`9c46064`) : les routes WebSocket de v0.45.0
(`WsRoute.Run`) gardent la connexion au-delà de la requête ; comme SSE,
elles tournent avec la région de la requête suspendue (`serveConn` et
les deux chemins de `MosaicServer`).

Banc : les paquets du banc de la phase 7b (net-http v0.34.2, web v0.44.0,
postgresql v0.5.2) sont remplacés par les branches fusionnées (cache
`~/ammphase9-pkgs`) : **les nombres de base ont changé** (§2) et les
comparaisons de cette étape se font contre une nouvelle base mesurée
avec les mêmes paquets, pas contre les tableaux de la phase 7b.

## 2. Nouvelle base (après les fusions)

Allocations GC par requête (`allocsurv`, une requête à la fois, 2 000
requêtes mesurées) :

| route | gc | amm | ammc (contrat 7b) |
|---|---|---|---|
| lecture | 59 (2 904 o) — 7b : 62 | 54 (2 706 o) — 7b : 57 | **13 (806 o)** — 7b : 16 |
| écriture | 101 (5 564 o) — 7b : 132 | 100 (5 550 o) — 7b : 131 | **50 (3 486 o)** — 7b : 81 |

L'écriture a perdu ≈ 30 allocations, pour l'essentiel avec #798 dans
develop (`Json.Parse` lit les octets de la source en C, listes d'une
case au lieu de 64 : 20 fois moins d'allocations), et
`Json.EscapeString` n'apparaît plus en lecture. Ce qui reste au GC dans
`ammc` :

- lecture (13) : `PostgreSQL_Query` 9 (le jeu de résultats : structure,
  noms de colonnes, cellules), la liste `Args1` 2, `dispatch` 1,
  `String_FromInt` de `NoteJson` 1 ;
- écriture (50) : l'arbre JSON du corps **17** (`JsonValue` ×3 avec
  leurs trois listes, l'analyseur, `JsonResult`, `JsonError`, les deux
  chaînes), la session à cookie signé ≈ 24, `PostgreSQL_Query` 5, la
  liste `Args2` 2, `Result.Ok` 1, `dispatch` 1.

L'estimation « ≈ 48 allocations pour l'arbre JSON » de la phase 7b est
donc dépassée : json en fait 17 aujourd'hui.

## 3. Méthode de cette étape

Comme en phase 7b, chaque point est d'abord **prototypé à la main** sur
le serveur de référence (ce que le compilateur générerait, écrit dans le
C de l'application ou dans l'en-tête du paquet), mesuré, et seulement
ensuite conçu pour le compilateur (règle de `amm-phase7a-validation.md`
§7 : « chacune validée d'abord par un prototype écrit à la main »). Le
compilateur n'est pas modifié dans cette étape (seule la correction du
§1) : la conception est au §4.3 et au §5.3, les décisions au §10.

Builds (`tools/amm-proto/build9.sh`, sur la base `ammc` de la phase 7b) :

| build | contenu |
|---|---|
| `gc` | l'application telle quelle |
| `ammc` | `@amm` + contrat « durée de la requête » (phase 7b) |
| `ammcj` | `ammc` + chemin d'analyse de json en région (étape 2, §4) |
| `ammcjp` | `ammcj` + résultats et listes d'arguments de PostgreSQL en région (étape 3, §5) |
| `ammcjp4` | `ammcjp` + blocs de région de 4 Kio et fenêtre du pool de 8 192 libérations (étape 4, §6) |
| `ammcjpd` | `ammcjp` + `AMC_REGION_DEBUG` (0xDD) et compteurs |

Mesures : `allocsurv` (une requête à la fois) ; `bench.sh` (un worker,
`wrk` 15 s après 5 s de chauffe, à 128 connexions `-t4 -c128` et à une
connexion `-t1 -c1`), 5 runs par build, route et nombre de connexions,
**médianes** ; `rss.sh` (10 minutes, les quatre serveurs en même temps,
charge mixte 80/20 à 20 connexions). Correction : `battery.sh` et
`check.sh` (§7).

## 4. Étape 2 — json en région

### 4.1 Le chemin d'analyse de json est fermé

`Json.Parse(source)` (`src/stdlib/json.am`) construit un analyseur
(`JsonParser`), un arbre de `JsonValue` et un `JsonResult`. Lu méthode par
méthode (`Parse`, `ParseTopLevel`, `ParseValue`, `ParseObject`,
`ParseArray`, `ParseString`, `ParseStringText`, `ParseNumber`,
`ParseBool`, `ParseNull`, `Fail`, les lecteurs `Peek` / `Advance` /
`SkipWs`, les constructeurs, `SetX`, `AppendItem`, `AppendEntry`) :

- toute écriture de champ ou ajout à une liste vise un objet **créé
  pendant l'appel** (l'analyseur, un `JsonValue` neuf ou ses listes) ;
- rien n'est rangé dans une statique ni dans un objet reçu en
  paramètre ; `source` est seulement lu (et rangé dans l'analyseur, qui
  est neuf et que le résultat ne référence pas) ;
- les trois blocs `@c` (`NewValueList`, `NewKeyList`, `ParseStringText`)
  ne font qu'allouer (`GC_MALLOC`, `GC_MALLOC_ATOMIC`) et remplir ;
- fonctions du runtime appelées : lecture de caractères (table des
  chaînes d'un caractère, déjà rendue au GC par le prototype, phase 2),
  `String_Substring` / `String_FromInt` / concaténations des messages
  d'erreur, croissance des listes : des allocations neuves.

Donc tout ce que l'appel alloue est soit mort à son retour, soit
atteignable seulement depuis son résultat : un « graphe d'appel fermé ».
Une variante `Json.Parse__amm(r, source)` qui alloue **tout** dans `r`
est sûre si l'appelant traite son résultat comme une valeur de sa
région (règle des variantes de la phase 7a). Même chose pour
`Result.Ok` / `Result.Err` (`src/stdlib/result.am` : un constructeur).

### 4.2 Prototype

`AMM_IN(r, e)` (`amm_proto.h`) évalue `e` avec la région `r` comme cible
d'allocation (dans le build prototype, `GC_MALLOC` de tout le programme,
bibliothèque standard comprise, va à la région courante) : c'est la
variante fermée, écrite à la main. `phase9_app_patch.sh j` :

- dans `Api.Field__amm` (variante 7a, qui existait déjà mais appelait
  `Json.Parse` au GC) : `AMM_IN(_amm_q, Json_Parse(body))` ;
- les gestionnaires `POST` et `PUT /api/notes` appellent
  `Api.Field__amm(amc_region_request(), ...)` : la chaîne `body` est
  consommée dans la requête (elle part vers PostgreSQL, dont les
  fonctions de requête lisent leurs paramètres sans les garder, §5.1).

Ce que le compilateur ferait de plus, et que le prototype ne fait pas :
`Field` en variante aussi pour le champ `name` de `/api/register` (`pw`
part dans `Password.Hash`, paquet inconnu : GC). Ces routes ne sont pas
mesurées.

### 4.3 Ce qu'il faudrait dans le compilateur

Le mécanisme de la phase 7a ne suffit pas : il ne résume que les
méthodes du fichier `@amm` compilé, exclut les corps avec `@c`, les
classes génériques, et refuse toute écriture dans un champ de `this` ou
d'un paramètre (or `AppendEntry`, `SetString`, le constructeur de
`JsonValue` écrivent dans `this`). Conception proposée, sans syntaxe
nouvelle :

1. **Variantes fermées de code externe** : pour une méthode d'un fichier
   attaché (bibliothèque standard, façade `.am` d'un paquet), amc calcule
   un résumé « graphe fermé » par une analyse de provenance à quatre
   valeurs (N : pas de pointeur ou statique ; R : alloué dans `r` ; U :
   d'origine inconnue ; M = R ou U), avec une classe par champ
   `(classe, champ)` et par paramètre, au point fixe sur le graphe
   d'appel. Contraintes : jamais une valeur R ou M écrite dans un objet U
   ou M, une statique, une collection U ou M, une capture, un autre fil
   ou un `throw` ; un appel hors du graphe ne reçoit une valeur R ou M que
   si l'appelé est dans la liste « lecture seule » du runtime. Le
   récepteur d'une variante d'instance doit être R (les appels sur
   `this` dans le graphe le sont si le premier l'est).
2. **`@c` de confiance** : les blocs `@c` ne sont pas analysables ; une
   liste interne d'amc (comme les listes de noms du runtime de la phase
   3) déclare ceux de `json.am` « allocation seulement ». Dans la copie
   en région, `GC_MALLOC` / `GC_MALLOC_ATOMIC` y sont redirigés vers
   `amc_region_alloc_opt(_amm_q, n)` par `#define` locaux.
3. **Génération** : les variantes sont émises **dans le C du programme
   `@amm` qui les appelle**, en fonctions `static` (le `.o` de la
   bibliothèque standard et le C de `json.am` ne changent pas : le code
   sans `@amm` reste identique) ; toutes leurs allocations vont à
   `_amm_q`, constructeurs compris (une copie `C_new__amm` dont le corps
   alloue aussi dans la région, ce que les constructeurs de la phase 4 ne
   font pas : leurs champs restent au GC).
4. À l'appel, dans une unité `@amm` : résultat de niveau 1 (frais ou alias
   des arguments), arguments acceptés (le graphe ne les garde pas).

Ordre de grandeur : une analyse de la taille de celle de la phase 7a
(typechecker) plus la copie des corps externes (génération), et les
tests (`json`, `Result`, cas négatifs : écriture dans un paramètre,
statique, `@c` non listé). Sans le §5 (arguments de PostgreSQL), le
résultat de `Api.Field` part vers un paquet inconnu et la variante n'est
jamais appelée sur le serveur de référence : **l'étape 2 seule ne donne
rien** dans le compilateur ; le prototype mesure les deux ensemble par
paliers.

## 5. Étape 3 — le pilote PostgreSQL en région

### 5.1 Lecture du pilote

`PostgreSQL.Query(db, sql, params)` (`runtime/Amalgame_Database_PostgreSQL.h`,
C) : construit le tableau des paramètres sur la pile (ou `malloc`),
appelle libpq (qui copie les paramètres dans son tampon de sortie),
copie le `PGresult` dans un `AmalgamePgRows` neuf (structure, noms de
colonnes, cellules), `PQclear`. Il ne garde **rien** des paramètres ni de
`sql`. Il range dans la connexion (`db->last_error`, durée de vie du
pool) une chaîne d'erreur allouée en cas d'échec, `""` (statique) en cas
de succès. Les accesseurs (`GetString`, `GetInt`, `RowsError`…) lisent
le résultat ; `GetString` rend une cellule du résultat (même durée de
vie que lui) ; une erreur d'accesseur est rangée dans le résultat.

Donc : `sql` et `params` sont **empruntés** (`@borrow`), le résultat est
**frais**, et la seule chose qui sort de l'appel est la chaîne d'erreur
rangée dans la connexion, qui doit rester au GC.

### 5.2 Prototype

Dans l'en-tête du pilote (amalgame-database-postgresql
`feature/amm-proto`, `bff5323`, ajout seulement) :
`Query__amm(r, db, sql, params)` et `PoolQuery__amm(r, pool, sql,
params)`, copies de `Query` / `PoolQuery` dont le jeu de résultats est
alloué dans `r` (`amc_region_alloc_opt` : le GC si `r` est `NULL`), les
chaînes d'erreur de la connexion restant au GC. `phase9_app_patch.sh p` :
`BenchNote__amm` et `CreateNote__amm` appellent `PoolQuery__amm` avec
leur région et la liste d'arguments en variante (`Args1__amm`,
`Args2__amm`, variantes 7a existantes) ; `Result.Ok` / `Err` en région
(§4.1) ; le gestionnaire `POST /api/notes` appelle `CreateNote__amm`.

### 5.3 Ce qu'il faudrait dans le compilateur, et la décision

Côté amc, le contrôle sait déjà utiliser un résumé « paramètre non
gardé » (`AmmUserParamSafe`, `AmmBorrowCall` pour les listes de noms du
runtime) et « résultat frais » (variantes, étiquette 6). Il manque
**l'endroit où déclarer ces résumés pour une fonction C d'un paquet** :
`amm-spec.md` §4.2 définit `@borrow` / `@stores` comme balises de
paramètre **dans le source Amalgame**, vérifiées contre le corps
(AMM013) ; une fonction C déclarée dans `amalgame.toml` n'a ni source
Amalgame ni corps vérifiable. C'est une **décision de syntaxe** (hors de
la spécification), donc pas implémentée ici. Options :

- **A. Clé du manifeste** dans `[stdlib.functions]`, à côté du type de
  retour déjà déclaré : `Query = { returns = "AmalgamePgRows*", borrow
  = ["sql", "params"], amm = "fresh" }` ; `amm = "fresh"` promet une
  fonction `<nom>__amm(AmcRegion*, ...)` dans l'en-tête. Déclaratif,
  local au paquet, rien dans le langage ; promesse non vérifiée (comme
  tout le C).
- **B. Façade `.am`** du paquet qui déclare les fonctions avec `@borrow`
  sur les paramètres et un corps `@c` ; règle à ajouter : un `@borrow`
  sur une méthode à corps `@c` est une promesse de l'auteur (non
  vérifiée, comme `@unsafe`). Réutilise la balise de la spécification,
  mais ajoute une façade à des paquets qui n'en ont pas et une
  exception à AMM013.
- **C. Convention de nom seule** : amc appelle `<nom>__amm` si l'en-tête
  le définit. Rien à déclarer, mais aucune promesse écrite sur les
  paramètres : à écarter.

Recommandation : **A** (le manifeste décrit déjà les fonctions C ; la
balise `@borrow` reste celle du source Amalgame, avec sa vérification).
Il faudrait aussi rendre `AmmParamLeaks` interprocédural pour les appels
qualifiés (`Store.Args2(userId, body)` passé directement à un paramètre
emprunté), aujourd'hui une fuite par défaut : sans cela, `body` part au
GC même avec A.

### 5.4 Allocations (étapes 2 et 3)

Allocations GC par requête (`allocsurv`) :

| route | gc | ammc | ammcj (+ json) | ammcjp (+ PostgreSQL) |
|---|---|---|---|---|
| lecture | 59 (2 904 o) | 13 (806 o) | 13 (806 o) | **2 (128 o)** : −97 % contre gc, −85 % contre ammc |
| écriture | 101 (5 564 o) | 50 (3 486 o) | **33 (2 944 o)** | **25 (2 333 o)** : −75 % contre gc, −50 % contre ammc |

- json (étape 2) : les 17 allocations de l'arbre du corps partent en
  région (écriture 50 → 33).
- PostgreSQL (étape 3) : lecture 13 → 2 (le jeu de résultats 9, la liste
  d'arguments 2) ; écriture 33 → 25 (résultat 5, liste 2, `Result.Ok` 1).
- Reste au GC : en lecture `dispatch` 1 (Mosaic, objet suspendu) et
  `String_FromInt` 1 (runtime, pas de version en région) ; en écriture,
  la session à cookie signé, **24 sur 25** (règle de la phase 7b : la
  session reste au GC tant qu'elle peut vivre plus longtemps que la
  requête), et `dispatch` 1.
- Région, `ammcjpd` en charge mixte 80/20 : 46 allocations en région par
  requête (2,1 Ko), 6,6 au GC.

## 6. Étape 4 — RSS sous forte concurrence

### 6.1 Ce qui a été essayé

Phase 7b : sous 128 connexions, 128 régions en vol de 16 Kio chacune
(2 Mio non collectables, parcourus à chaque collection et comptés dans
le tas en usage) font grandir le tas de Boehm : +7 à +12 Mo de RSS. Une
région de requête utilise en moyenne 2,1 Ko (§5.4) : le premier bloc est
8 fois trop grand. Et le pool de blocs oscille à faible débit (962 blocs
pris au GC, 954 rendus en 10 minutes en 7b).

`ammcjp4` : `ammcjp` construit avec `-DAMC_REGION_BLOCK_SIZE=4096
-DAMC_REGION_LARGE_THRESHOLD=2048 -DAMC_REGION_TRIM_PERIOD=8192`
(options de compilation existantes de `amc_region.h` : rien n'est
modifié dans le runtime). Une requête tient dans un bloc de 4 Kio (le
plus haut niveau du pool reste 20 blocs à 20 connexions, 128 à 128).

### 6.2 Ce qui n'a pas été fait, et pourquoi

Un « premier bloc plus petit pour les régions de requête seulement »
demande soit une taille par région (un champ de plus dans `AmcRegion` :
disposition changée), soit un second pool et des fonctions
`acquire` / `release` de plus ; une hystérésis du pool demande de
changer `amc_region_block_put_`. La règle de la branche (le runtime ne
change que par ajouts ; aucune déclaration, disposition ou sémantique
d'une fonction `static inline` existante ne change) l'interdit sans
décision, même si `amc_region.h` n'est pas encore publié : les objets
précompilés des paquets `feature/amm-proto` l'incluent. La mesure se
fait donc avec les options de compilation, qui donnent la même
information (§10).

## 7. Correction

| test | résultat |
|---|---|
| `battery.sh` (toutes les routes, erreurs, keep-alive, pipeline), bases clonées : `amm`, `ammc`, `ammcd`, `ammcj`, `ammcjp`, `ammcjpd`, `ammcjp4` contre `gc` | réponses identiques, hors la durée cumulée de `/metrics` (et sa `Content-Length`) et, pour `ammcjp`, la `Content-Length` de deux réponses dont l'horodatage `created_at` (masqué) a un chiffre de moins |
| `check.sh` (charge mixte 80/20, chaque réponse vérifiée), c20 et c128 pipeline 4, 20 s chacun : `ammc`, `ammcd`, `ammcj`, `ammcjp`, `ammcjpd` (0xDD), `ammcjp4` | **2,47 M de requêtes, 0 réponse fausse**, serveurs vivants ; régions acquises = libérées |
| `allocsurv` | 0 survivant en lecture et en écriture pour tous les builds |

Pas de build quarantaine : ce qui passe en région ici (arbre JSON,
résultats PostgreSQL, listes d'arguments, `Result`) était déjà en
région dans la phase 2, validée par la quarantaine ; 0xDD et `check.sh`
couvrent le reste.

## 8. Mesures

Toutes les séries : un worker, base `ammphase9` (8,9 M de notes, lecture
d'identifiants 1–10 000), médiane de 5 runs. Cette machine (portable,
Windows et WSL) varie beaucoup : deux runs du même binaire vont de
14 000 à 27 000 req/s en lecture à 128 connexions. Une première série à
ordre fixe (`gc` toujours en premier) donnait `gc` 18 % plus rapide :
c'était la position (le premier run après une période calme profite de
la fréquence d'horloge). La série à 128 connexions a donc été refaite
avec l'ordre tourné à chaque run (`series9.sh`) ; ce sont ses nombres
ci-dessous. Les nombres à une connexion viennent de la première série
(serveur non saturé, peu sensible à la position). Brut :
`tools/amm-proto/results/phase9.txt`.

### 8.1 128 connexions (`wrk -t4 -c128`, ordre tourné)

| lecture | gc | ammc | ammcj | ammcjp | ammcjp4 |
|---|---|---|---|---|---|
| req/s | 23 394 | 24 602 | 23 655 | 24 099 | 24 961 |
| CPU serveur / requête | 42,7 µs | 40,6 µs | 42,2 µs | 41,4 µs | 40,0 µs |
| p99 | 8,20 ms | 7,96 ms | 8,20 ms | 9,37 ms | 6,52 ms |
| collections / 1 000 requêtes | 0,194 | 0,041 | 0,041 | **0,008** | 0,008 |
| temps de collection en 15 s | 139 ms | 37 ms | 34 ms | **5 ms** | 5 ms |
| RSS à la fin (médiane, min–max) | 43,5 (42,6–46,5) Mo | 50,5 (49,3–54,7) | 51,9 (50,5–55,1) | 54,5 (50,7–54,6) | **46,4 (46,3–46,4)** |

| écriture | gc | ammc | ammcj | ammcjp | ammcjp4 |
|---|---|---|---|---|---|
| req/s | 4 231 | 4 021 | 4 614 | 3 843 | 4 304 |
| CPU serveur / requête | 77,6 µs | 83,1 µs | 61,5 µs | 91,1 µs | 75,8 µs |
| p99 | 43,3 ms | 46,1 ms | 36,4 ms | 45,8 ms | 39,8 ms |
| collections / 1 000 requêtes | 0,479 | 0,359 | 0,303 | **0,260** | 0,268 |
| temps de collection en 15 s | 70 ms | 67 ms | 48 ms | 48 ms | 40 ms |
| RSS à la fin | 37,9 (37,8–46,2) Mo | 37,7 (37,7–37,9) | 37,5 (37,4–37,8) | 36,6 (36,5–36,7) | 35,5 (29,1–37,7) |

Série à ordre fixe, pour le RSS (robuste à l'ordre) : lecture gc 43,4,
ammc 53,4, ammcj 51,2, ammcjp 53,1, **ammcjp4 43,2** Mo ; écriture gc
37,9, ammcjp 36,7, ammcjp4 35,1 Mo.

### 8.2 Une connexion (`wrk -t1 -c1`)

| | gc | ammc | ammcj | ammcjp | ammcjp4 |
|---|---|---|---|---|---|
| lecture req/s | 6 287 | 6 436 | 6 440 | 6 509 | 6 378 |
| lecture CPU / requête | 49,7 µs | 47,3 µs | 47,5 µs | 46,8 µs | 47,3 µs |
| lecture p99 | 0,64 ms | 0,56 ms | 0,57 ms | 0,51 ms | 0,64 ms |
| lecture collections / 1 000 | 2,46 | 0,69 | 0,67 | **0,10** | 0,11 |
| écriture req/s | 888 | 871 | 888 | 877 | 883 |
| écriture CPU / requête | 95,3 µs | 97,2 µs | 94,6 µs | 97,2 µs | 94,5 µs |
| écriture collections / 1 000 | 4,33 | 2,99 | 2,31 | **1,82** | 1,81 |
| RSS à la fin | 13,4–13,7 Mo pour tous les builds, lecture et écriture |

### 8.3 RSS sur 10 minutes (`rss.sh`, quatre serveurs en même temps, 20 connexions, 80/20, ≈ 1,08 M de requêtes chacun)

| | gc | ammc | ammcjp | ammcjp4 |
|---|---|---|---|---|
| RSS de t = 10 s à 600 s, et 30 s après l'arrêt | 20,9–21,2 Mo | 16,9 Mo | 17,0 Mo | **14,8 Mo** |
| tas du GC à la fin | 8 188 Kio | 4 092 Kio | 4 092 Kio | 2 044 Kio |
| collections en 10 min | 740 | 782 | **337 (−54 %)** | 2 098 (× 2,8) |
| p99 | 4,84 ms | 4,82 ms | 4,82 ms | 4,81 ms |
| pool : blocs pris au GC / rendus | — | 860 / 849 | 870 / 861 | **161 / 150** |

Aucune fuite (régions acquises = libérées). L'écart de `gc` (21 Mo,
18 Mo en 7b) tient au tas de Boehm, qui grandit par paliers : 8 Mio ici,
4 Mio en 7b.

### 8.4 Lecture des résultats

- **Le GC presque à l'arrêt en lecture** : 2 allocations par requête au
  lieu de 59, collections ÷ 24 contre `gc`, ÷ 5 contre `ammc`. En
  écriture, ce qui reste est la session (24 sur 25) : collections −46 %
  contre `gc`, −28 % contre `ammc`.
- **CPU et débit : pas de différence mesurable.** Tous les écarts
  (lecture : 40,0 à 42,7 µs par requête ; écriture : 61 à 91 µs) sont
  dans la variance de la machine (un même binaire varie de 14 000 à
  27 000 req/s). Le temps de collection économisé est de 134 ms sur 15 s
  en lecture à 128 connexions, soit ≈ 0,4 µs par requête sur ≈ 42 µs
  (1 %) : invisible ici. Le GC ne fixe pas le débit de ce serveur.
- **Mémoire** : avec des blocs de 16 Kio, le RSS sous 128 connexions
  reste **plus haut** que `gc` (+7 à +11 Mo en lecture), comme en 7b ;
  il ne baisse qu'à faible concurrence (10 minutes à 20 connexions :
  −19 % contre `gc`). Avec des blocs de 4 Kio (étape 4), le RSS à 128
  connexions revient au niveau de `gc` (43 à 46 Mo) et baisse de 30 % à
  20 connexions (14,8 contre 21,2 Mo) ; en écriture, il est 2 à 3 Mo
  sous `gc`.
- **Le prix des petits blocs** : le tas du GC tombe à 2 Mio, et Boehm
  collecte plus souvent (2 098 collections en 10 minutes au lieu de 337
  avec 16 Kio, et 740 pour `gc`), sans effet visible sur le p99
  (4,81 ms) ni le CPU. À 128 connexions, pas de différence de
  collections (0,008 / 1 000). Et le pool n'oscille presque plus avec
  une fenêtre de 8 192 libérations (150 blocs rendus en 10 minutes au
  lieu de 861).
- **Comparé à l'objectif « mémoire divisée par deux »** : atteint
  seulement à faible concurrence et contre un tas `gc` qui a doublé
  (−30 %, pas −50 %) ; à 128 connexions, égal. Le RSS de ce serveur
  est fait pour l'essentiel d'autre chose que le tas du GC (≈ 13,5 Mo à
  une connexion pour tous les builds : code, bibliothèques, PostgreSQL,
  piles des fibres).

## 9. Tests de non-régression (amc)

Après la fusion, et à nouveau à la fin (le compilateur et le runtime
n'ont pas changé depuis `1cac2c8` ; seuls les outils du prototype) :

| test | résultat |
|---|---|
| `tests/run_all_tests.sh` | **1 054 PASS / 0 FAIL / 8 SKIP** ; develop (`b1b9474`, construit dans `~/ammphase9-dev`) : 952 PASS / 0 FAIL / 8 SKIP. Les 952 tests réussis de develop réussissent tous sur la branche ; les 102 de plus sont les tests AMM |
| `tools/golden-c/golden-c.sh` | 15/15 |
| `tools/amm-check/cdiff.sh`, référence = amc de develop | **0 différent** : hébergé 135 identiques, `--target=cortex-m3` 128 identiques (les exemples que ni l'un ni l'autre ne compile seul, et les `@amm`, sont hors comparaison comme avant) |
| `tests/region/run.sh` | normal, debug + UBSan, ASan + UBSan (+ debug) : verts |
| `tools/amm-check/asan.sh` | gcc + bdwgc + debug + UBSan, clang + ASan + UBSan + debug : verts, témoin d'utilisation après libération détecté |
| serveur prototype reconstruit (`build7b.sh`), `battery.sh` + `check.sh` | réponses identiques à `gc`, 705 000 réponses vérifiées pour `ammc` / `ammcd`, 0 fausse |

## 10. Recommandation et décisions

1. **Ce que ce prototype établit** : avec le contrat de la phase 7b, des
   variantes en région du chemin d'analyse de json et un pilote
   PostgreSQL qui alloue ses résultats dans la région de l'appelant, le
   GC est presque à l'arrêt en lecture (2 allocations par requête) et
   ne sert plus en écriture qu'à la session. C'est le plafond de la
   phase 2 pour les collections. **Pas de gain de CPU ni de débit
   mesurable** sur ce serveur ; **mémoire** : égale à 128 connexions
   (blocs de 4 Kio), −30 % à 20 connexions.
2. **Le compilateur n'a pas été modifié** (hors correction de fusion).
   Chaque morceau a sa conception (§4.3, §5.3) ; aucun n'apporte quelque
   chose seul (json sans le pilote : la chaîne extraite part vers un
   paquet inconnu ; le pilote sans le contrat : les réponses restent
   au GC).

Décisions demandées :

- **Engager la version compilateur de ces trois morceaux** (variantes
  fermées de code externe §4.3, résumés des fonctions C §5.3, contrat
  vérifié 7b §4), sachant que le gain mesuré est sur les collections et
  la mémoire à faible concurrence, pas sur le débit ; ou garder la
  pause (décision du 24/12) avec ces nombres comme référence.
- **Déclaration des fonctions C** (§5.3) : clé du manifeste
  `borrow = [...]`, `amm = "fresh"` (recommandé), façade `.am` avec
  `@borrow` sur un corps `@c`, ou convention de nom.
- **Blocs de région des requêtes** (§6) : passer le bloc par défaut de
  `amc_region.h` à 4 Kio (et la fenêtre du pool à 8 192) — un
  changement de comportement d'un en-tête non publié, mais inclus par
  les objets des paquets `feature/amm-proto` — ou ajouter un pool de
  petits premiers blocs pour les seules régions de requête (ajout
  seulement), ou ne rien changer. Mesure : 4 Kio rend le RSS de `gc` à
  128 connexions et −30 % à 20, au prix de collections plus fréquentes
  sur un tas plus petit.
- Toujours ouvertes depuis 7b : chaîne de la requête passée à du code
  inconnu sous le contrat (erreur ou copie), `Session.Detach`. Nouveau
  côté Mosaic (prototype) : les routes WebSocket suspendent la région
  de la requête comme SSE.

## 11. Reprise

- amc, `feature/amm` : fusion de develop `bc9fbb0`, correction
  `1cac2c8`, outils (`f37e090`, `214e094` et suivants : `amm_proto.h`
  `AMM_IN`, `phase9_app_patch.sh`, `build9.sh`, `series9.sh`,
  `median9.sh`, `bench.sh` `CONNS`, `check.sh` / `battery.sh` `PORT`,
  `results/phase9.txt`), ce document.
- amalgame-net-http `feature/amm-proto` : fusion de main `cd5eedf`.
- amalgame-web `feature/amm-proto` : fusion de main `5f9b115`, routes
  WebSocket `9c46064`.
- amalgame-database-postgresql `feature/amm-proto` : fusion de main
  `a2f9919`, `Query__amm` / `PoolQuery__amm` `bff5323`.

Reconstruire (WSL Debian) : amc de la branche construit dans un arbre
(`AMC_SKIP_LOCAL_INSTALL=1 ./build_amc.sh`) ; un cache de paquets dont
net-http, web et postgresql sont les branches `feature/amm-proto`
(`~/ammphase9-pkgs`, copie de `~/ammphase2/gc/pkgs` dont les trois
répertoires sont remplacés) ; puis `tools/amm-proto/build9.sh`
(`AMC_TREE`, `W`, `APP_SRC_DIR`, `GC_PKGS`, `NETHTTP_H`, `PG_H`,
`MOSAIC_DIR`), `battery.sh` / `check.sh` (`PORT`), `series9.sh` +
`median9.sh`, `rss.sh`, `tools/amm-measure/run.sh survive`. Base :
`ammphase9` (clone de `ammrefapp2`). Répertoires WSL de cette étape
(reconstructibles) : `~/ammphase9` (amc de la branche),
`~/ammphase9-dev` (amc de develop, référence de `cdiff`),
`~/ammphase9-bench`, `~/ammphase9-pkgs`, `~/ammphase9-series`,
`~/ammphase9-rss`, `~/ammphase9-surv`, `~/ammphase9-logs`.
