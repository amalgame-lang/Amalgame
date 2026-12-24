# AMM phase 7a — validation courte : variantes en région des méthodes appelées

> Statut : **fait** (branche `feature/amm`, 2026-12-24). Étape de
> validation de l'« option A » choisie après la phase 5 : des résumés par
> méthode et des variantes `__amm` qui reçoivent la région, pour savoir si
> l'approche vaut d'être étendue aux paquets. Mécanisme : fait et testé.
> Mesure sur le serveur de référence : **aucun gain**, pour une raison
> structurelle (§5). Recommandation : §7.
> Contexte : `amm-phase5.md` (unités de requête), `amm-escape.md`
> (contrôle), `amm-phase4.md` (génération), `amm-measure.md` §7 (phase 2,
> plafond de gain sur ce serveur).

## 1. Le problème laissé par la phase 5

En phase 5, une méthode d'un fichier `@amm` met dans la région de la
requête ce qu'elle alloue et qui ne survit pas à l'appel. Mais tout ce
qu'elle **retourne** va au GC (règle « rien ne sort d'une unité »), et
ce qu'alloue une méthode **appelée** est jugé par cette méthode seule.
Sur le serveur de référence, 5 allocations sur 62 (lecture) et 1 sur 132
(écriture) allaient en région, sans gain mesurable.

L'étape 7a fait entrer dans la région de l'appelant le résultat des
méthodes appelées, toujours par un pointeur de région explicite
(décision 1 de la phase 5, inchangée : jamais de région « courante »
pour du code non prouvé, pas de `.copy()`).

## 2. Conception

### 2.1 Résumé d'une méthode

Pour chaque méthode d'un fichier `@amm` (du programme seulement, pas des
paquets), le contrôle calcule un résumé conservateur :

> « le résultat est frais (alloué par cet appel ou par les variantes des
> méthodes qu'il appelle) ou un alias des arguments, et la méthode ne
> garde rien de la région ».

Il l'obtient en contrôlant le corps comme une unité dont la région est
**celle de l'appelant** : niveau 1 = la région `r` reçue, un `return` de
niveau 1 est permis (l'appelant le contrôle comme sa propre valeur de
région), tout le reste est interdit comme en phase 5 : rangement dans une
statique, un champ ou une collection d'un paramètre ou de `this`, capture
par une lambda, envoi à un autre thread ou une autre fibre, `throw`
(aussi interdit ici, alors que `return` est permis), appel d'une méthode
inconnue (paquet, runtime hors liste, fermeture, interface, `@c`) qui
recevrait une valeur de région. Chaque valeur qui s'échapperait est
renvoyée au GC (même mécanique d'étiquettes et de passes que la phase 5,
dans un second champ de l'AST, `Amm2`, pour ne pas toucher aux
étiquettes de la version normale). Si le contrôle converge, la méthode a
une variante.

Les paramètres sont, comme avant, vérifiés **à chaque appel** :
une valeur de région passée en argument n'est acceptée que si le résumé
syntaxique du paramètre (`AmmParamLeaks`) dit qu'il n'est ni gardé ni
transmis à du code inconnu. Correction faite en route : une lecture
scalaire à travers le paramètre (`String_FromInt(p.Id)`, `p.Items.Count()`)
n'est plus une « utilisation » de `p`, pour les méthodes du fichier
contrôlé (dont les types d'expression sont connus) ; une lambda qui lit
`p.Id` capture toujours `p`.

### 2.2 Candidats

Une méthode est candidate si : sa classe est une classe simple du fichier
(ni interface, ni générique) dont aucune classe du programme n'hérite
(une méthode redéfinie n'est jamais résumée : l'appel virtuel pourrait
exécuter un autre corps) ; elle n'est ni constructeur ni `async` ; elle
retourne un pointeur (une variante d'une méthode qui retourne un entier
n'apporte rien : la version normale met déjà ses temporaires dans la
région de la requête) ; son corps n'a ni `@c { }`, ni `region { }` /
`@lifetime`, ni lambda, ni `await` ; pas de paramètre variadique ; un
seul `fn` de ce nom dans la classe.

### 2.3 Récursion : point fixe optimiste

Toutes les candidates commencent avec une variante. Chaque tour contrôle
toutes celles qui en ont encore une ; une candidate dont le contrôle
échoue la perd. On recommence jusqu'à un tour sans perte. Chaque tour
recontrôle tout avec l'ensemble courant (étiquettes effacées), donc au
dernier tour chaque variante a été prouvée avec l'ensemble final, et
chaque appel de variante vise une variante qui existe. La terminaison
est garantie (on ne fait que retirer). Récursion simple et mutuelle :
testées (§4).

Les unités de requête (versions normales) d'un fichier `@amm` sont
maintenant contrôlées à la fin du fichier, une fois les variantes
connues (avant : pendant le parcours des méthodes) ; les variables
locales du typage en vigueur à ce moment-là sont conservées pour elles.

### 2.4 Appel

Dans une unité (de requête ou variante), l'appel `Cls.M(...)`,
`this.M(...)` ou `x.M(...)` d'une méthode qui a une variante, avec le
bon nombre d'arguments, donne un résultat de niveau 1 (étiquette 6 sur
l'appel). S'il s'échappe de l'unité, il est renvoyé au GC (étiquette 2) :
l'appel se fait alors à la fonction normale. Les appels non qualifiés
(`M(...)`) et à travers `?.` ne sont pas concernés.

### 2.5 Ce qui est généré (fichiers `@amm` seulement)

```c
code_string RefApp_Store_NoteJson__amm(AmcRegion* _amm_q, AmalgamePgRows* rows, i64 i);
...
/* dans une unité : le résultat ne sort pas */
code_string s1 = AmmVariant_Program_Fresh__amm(_amm_q, 1LL);
/* le résultat sort : fonction normale */
AmalgameList_add(k->Strs, AMALGAME_BOX(AmmVariant_Program_Fresh(3LL)));
```

- La variante a le corps de la méthode, émis une seconde fois avec les
  étiquettes `Amm2` et la région reçue `_amm_q` ; elle ne lit jamais le
  fournisseur. Ses allocations passent par les fonctions `_opt` du
  runtime et `C_new__amm` (phase 4-5) : **avec `_amm_q == NULL`, tout va
  au GC** (pas de requête, autre thread, unité appelée hors requête).
- Une méthode privée a une variante `static __attribute__((unused))`.
- Le générateur n'appelle une variante que si l'appel porte l'étiquette 6
  **et** que la fonction appelée en a une (liste des noms C) ; sinon
  l'appel normal, qui est toujours sûr.
- Aucune modification du runtime (ni ajout) dans cette étape.
- Code sans `@amm` : rien ne change (vérifié, §4).

Journal : `AMC_AMM_UNITS=1` imprime en plus une ligne `amm-variant:` par
candidate (variante ou non, nombre de tours).

### 2.6 Garanties (ce sur quoi repose la sûreté)

- Une valeur allouée dans `r` par une variante est soit morte à son
  retour, soit atteignable seulement depuis son résultat ; l'appelant
  compte ce résultat comme une valeur de **sa** région et le contrôle
  comme tel (il ne peut ni le retourner — unité de requête —, ni le
  ranger hors de l'unité). Toutes les unités d'une requête reçoivent la
  même région (celle de la requête) : il n'y a qu'une durée de vie en jeu.
- Une variante ne range rien de `r` dans ce qui peut lui survivre ; un
  argument de région n'est passé qu'à un paramètre qui ne le garde pas.
- Hypothèses inchangées de la phase 3 (`amm-escape.md` §4) : le code hors
  programme respecte la liste « lecture seule » des noms du runtime et
  des paquets ; `@c` / FFI = inconnu = garde tout.

## 3. Pas fait dans cette étape

- Variantes pour les paquets (c'est la question de §7).
- Appels entre fichiers (`@amm` multi-fichiers : un appel vers un autre
  fichier reste normal ; les types d'expression ne sont connus que pour
  le fichier contrôlé).
- Méthodes génériques, d'interface, redéfinies, `async`, avec lambda.
- Version en région des fonctions du runtime (`String_FromInt`,
  `String_Substring`, croissance d'une liste `AmalgameList_add`) : elles
  allouent au GC même dans une variante (§6).

## 4. Tests

| test | contenu | résultat |
|---|---|---|
| `tests/samples/amm_variant.am` (28 cas) | Une unité de requête `Run` appelée dans une fausse requête ; elle appelle des méthodes qui essaient chacune une façon de faire survivre une valeur produite par un appelé : appelé qui garde son résultat dans une statique (table C, `@c`), qui range dans un champ de son argument (objet du GC ou objet frais de la région), qui retourne son argument (alias), qui retourne une valeur d'une statique, récursion mutuelle (valeur gardée et valeur locale), méthode de sous-classe qui garde une valeur fraîche dans son paramètre (appelée en variante), méthode redéfinie (jamais en variante), résultat capturé par une lambda gardée, passé à une méthode qui le garde, appelé qui range une lambda, appelé qui lève (valeur construite dans le `throw`, valeur locale levée), chaîne reconstruite dans une boucle dans un appelé appelé 200 fois (la région ne grandit pas, piège des 80 Mo de la phase 5), résultat rangé dans un champ d'un paramètre, méthode d'instance qui garde dans son receveur, `for in` sur une liste retournée, `Map` retournée, résultat retourné par l'unité. Puis la région est libérée (0xDD en debug, empoisonnée sous ASan) et chaque valeur est relue. Cas positifs : résultat d'un appelé utilisé localement, appels imbriqués, liste retournée, objet de région passé à un appelé qui ne lit que ses scalaires (le curseur de la région bouge) | **28 PASS** ; témoin : en forçant à la main deux appels en variante dans le C (`Fresh(3)`, `MapOf(16)`), les deux cas correspondants échouent |
| `tools/amm-check/asan.sh` | `amm_variant` ajouté : gcc + bdwgc + debug + UBSan, clang 23 + ASan + UBSan + debug + shim GC, témoin d'utilisation après libération | vert (28 + 28 PASS) |
| `tests/run_all_tests.sh` | | **873 PASS / 0 FAIL / 8 SKIP** (845 avant ; +28) |
| `tools/golden-c/golden-c.sh` | | 15/15 |
| `tools/amm-check/cdiff.sh` (référence amc 0.9.3) | C de tous les exemples sans `@amm` | 118 identiques, **0 différent** ; `--target=cortex-m3` : 111 identiques, **0 différent** |
| embarqué | `amm_codegen.am` avec et sans `@amm` en `--target=cortex-m3` | même C |
| `tests/region/run.sh` | 20 runs complets | verts |
| mode rapport (`AMC_AMM_CHECK_REPORT=1`) | exemples et sources des paquets | paquets : 782 lignes, 0 `[error]` ; exemples : 562 lignes, 2 `[error]`, toutes deux dans le nouvel exemple (`MessageOf(e)` d'une exception attrapée rangée dans une collection : le mode rapport, modèle de la phase 3, ne sait pas renvoyer au GC une variable de `catch`) ; sans effet sur la compilation |
| exemples `@amm` existants | `amm_request` (20), `amm_lifetime` (13), `amm_codegen` (7), `amm_region_exits` (5) | inchangés, PASS |
| serveur de référence | `battery.sh` (gc, amm7, ammd) ; `check.sh` (chaque réponse vérifiée) | réponses identiques (hors durée cumulée de `/metrics`) ; **1,27 M de requêtes vérifiées** (amm7 et ammd, c20 et c128 pipeline 4), 0 fausse, serveur vivant |

Pas testé : macOS, Windows ; un build « quarantaine » (phase 2) ;
`@amm` sur plusieurs fichiers ; appel virtuel à travers une variable de
la classe de base tenant une instance de sous-classe (refusé par le
compilateur aujourd'hui, bug connu de la phase 5) ; champs statiques
(non générés par le compilateur, bug connu : la « statique » des tests
est une table C).

## 5. Mesures sur le serveur de référence

Même pile, mêmes outils que la phase 5 (`tools/amm-proto/build7a.sh`,
`bench.sh`, un worker, `wrk -t4 -c128`, 15 s après 5 s de chauffe).
Trois builds : `gc` (l'application telle quelle), `amm5` (`@amm`, amc de
la phase 5), `amm7` (`@amm`, amc de cette étape). Runs alternés
gc / amm5 / amm7, 3 par build et par route, rien d'autre ne tournait
(vérifié par `ps`). Résultats bruts : `tools/amm-proto/results/phase7a.txt`.

### 5.1 Ce qui va en région

7 appels de variante dans le C de `amm7` : `NoteJson__amm` dans
`ListNotes`, dans sa variante et dans `BenchNote__amm` ; `registerOn__amm`
dans `Register__amm` ; `Migrate__amm` et `EnvOr__amm` dans `Main` (hors
requête, donc au GC). **Aucun n'est exécuté par les deux routes
mesurées.**

| route | allocations en région / requête (compteurs `ammd`, 1 000 requêtes) | allocations GC / requête (`allocsurv`) |
|---|---|---|
| lecture `GET /bench/note/:id` | **5** (190 o), comme la phase 5 | gc 62 → amm7 **57** |
| écriture `POST /api/notes` | **1** (14 o), comme la phase 5 | gc 132 → amm7 **131** |
| liste `GET /api/notes` | **6 par note** (5 en phase 5) : le JSON de chaque note en plus | non mesuré |

### 5.2 Coût et débit

| lecture | gc | amm5 | amm7 |
|---|---|---|---|
| req/s (moyenne de 3, min–max) | 31 270 (30 150–32 070) | 29 360 (29 170–29 630) | 28 540 (27 100–29 760) |
| CPU serveur / requête | 32,1 µs | 34,1 µs | 35,2 µs |
| p99 (médiane) | 6,4 ms | 6,5 ms | 7,0 ms |
| collections / 1 000 requêtes | 0,179 | 0,177 | 0,183 |
| temps de collection en 15 s | 162 ms | 156 ms | 160 ms |
| RSS à la fin | 38,0–41,7 Mo | 37,4–41,7 Mo | 38,4–39,2 Mo |

| écriture | gc | amm5 | amm7 |
|---|---|---|---|
| req/s | 4 670 (4 510–4 840) | 4 760 (4 690–4 860) | 4 820 (4 810–4 840) |
| CPU serveur / requête | 58,7 µs | 58,3 µs | 56,1 µs |
| p99 (médiane) | 38,2 ms | 40,4 ms | 35,0 ms |
| collections / 1 000 requêtes | 0,757 | 0,766 | 0,807 |
| RSS à la fin | 45,3–48,4 Mo | 45,9–46,0 Mo | 43,1–47,3 Mo |

Lecture :

- **amm7 = amm5** sur ces routes : le code exécuté est le même (seul le
  binaire grossit, +9 Ko). Les écarts amm5 / amm7 (−3 % de débit en
  lecture, +1 % en écriture) sont dans le bruit (un run amm7 à 27 100
  req/s, les autres à 28 750–29 760).
- **Le coût de la phase 5 en lecture se confirme** : 2 à 3 µs de plus par
  requête que `gc` (−6 à −9 % de débit), pour 5 allocations en région.
  Candidats déjà nommés en phase 5 : l'appel du fournisseur à l'entrée de
  chaque unité, l'acquisition / libération d'une région par requête.
- Écriture : aucune différence au-delà du bruit (débit fixé par
  PostgreSQL).
- Correction : §4 (battery, 1,27 M de réponses vérifiées).

### 5.3 Pourquoi rien ne bouge : toute valeur de l'application part dans un paquet

Route de lecture, gestionnaire :

```
let j: string = store.BenchNote(ctx.Param("id"))
return HttpResponse.New().Json(j)
```

`j` est passé à `HttpResponse.Json`, méthode d'un paquet, qui le range
dans la réponse ; la réponse est rendue à Mosaic. Pour le contrôle, un
paquet peut tout garder : `j` va au GC, donc `BenchNote` est appelée en
version normale, donc son `return Store.NoteJson(rows, 0)` sort de
l'unité, donc `NoteJson` est appelée en version normale. De même
`Store.Args1(id)` est passé à `PostgreSQL.PoolQuery` (paquet, code C) :
GC. Route d'écriture : `Api.Field` n'alloue rien lui-même (le JSON est
dans le paquet), `Store.Args2(...)` part dans `PostgreSQL`, le JSON de la
réponse dans `HttpResponse.Json`.

Ce n'est pas propre à ce serveur : dans une application web, ce que
calcule le code de l'application pour une requête finit presque toujours
dans la réponse (un objet du framework) ou dans un appel au pilote de
base de données. Une variante ne sert que si le résultat de l'appelé est
**consommé** dans l'application ; ici il est **remis** à un paquet.

### 5.4 Ce qui reste au GC (lecture, 57 allocations / requête)

| allocations / requête | site | paquet | ce qu'il faudrait pour la région |
|---|---|---|---|
| 9 | `PostgreSQL_Query` ← `Store_BenchNote` | postgresql (C) | résumé du pilote (code C : annotation) ; les lignes sont consommées dans l'application |
| 7 | `WebContext_new` ← `WebApp_dispatch` | web | contrat à la frontière du gestionnaire (fermeture) |
| 5 | `HttpRequest_new` ← `FromH1Conn` ← `serveConn` | net-http | idem, la requête traverse le gestionnaire |
| 5 | `HttpResponse_new` ← gestionnaire | net-http | idem, la réponse est rendue au framework par la fermeture |
| 5 | `amalgame_h1_parse_request` | net-http (C) | runtime C de la connexion |
| 6 | `HttpResponse_Header`, `AmalgameMap_set` ← middlewares | net-http / runtime | idem réponse |
| 9 | `Router_Match`, `Route_SplitPath`, `String_Substring`, `AmalgameMap_set` | web / runtime | variantes du routeur + fonctions du runtime en région |
| 3 | `Json_EscapeString` ← `Store_NoteJson` | json | variante du paquet ; son résultat est copié par la concaténation |
| 2 | `Store_BenchNote` (liste de `Args1`, en ligne) | application | résumé de `PoolQuery` « ne garde pas ses arguments » |
| 2 | `Store_NoteJson` (dernière concaténation, `String_FromInt`) | application / runtime | la réponse en région ; `String_FromInt` en région |
| 4 | `dispatch`, `nh_header_block`, `Map_set` divers | web / net-http | frontière du gestionnaire |

Écriture (131) : l'arbre JSON du corps (≈ 48 allocations, paquet json,
appelé par `Api.Field`), la session à cookie signé (≈ 23), le parseur
HTTP (12), `WebContext` / `HttpRequest` / `HttpResponse` (17),
PostgreSQL (5), le reste du routeur et des en-têtes.

## 6. Le mécanisme lui-même : micro-benchmark

Pour mesurer ce que les variantes donnent quand les allocations sont
dans le code du programme : `tools/amm-proto/bench7a.am` (+ `bench7a.sh`).
Une « requête » (fausse région de requête comme dans les tests)
construit 20 objets et leur JSON par deux méthodes (`MakeItem`,
`ItemJson`), puis lit le résultat. 300 000 requêtes, gcc -O2, runs
alternés (5 + 3 runs) :

| | gc | amm5 | amm7 |
|---|---|---|---|
| octets alloués par le GC / requête | 10 196 | 5 439 (−47 %) | **2 880 (−72 %)** |
| collections | 17 300–17 580 | 10 083 (−43 %) | **5 295 (−70 %)** |
| temps (300 000 requêtes) | 1,52–1,64 s | 1,30–1,40 s (−14 %) | **1,15–1,19 s (−25 %)**, un run à 1,37 s |
| pic de RSS | 2,2–2,3 Mo | 2,2–2,3 Mo | 2,2–2,3 Mo |

Avant la correction des lectures scalaires (§2.1), amm7 faisait 7 823
collections : `ItemJson(MakeItem(i))` envoyait l'objet au GC parce que
`ItemJson` lit `String_FromInt(it.Id)`.

Ce qui reste au GC dans amm7 (≈ 2,9 Ko) : `String_FromInt` (60 par
requête : runtime, pas de version en région) et la croissance du tableau
de la liste (`AmalgameList_add` alloue au GC, même pour une liste de
région). Le mécanisme fait donc ce qu'on attend de lui : ce que la
phase 5 laissait au GC parce qu'il était retourné va en région.

## 7. Recommandation : go / no-go pour étendre aux paquets

**No-go pour l'extension telle que posée** (compiler les paquets en mode
`amm` avec leurs propres variantes `__amm`, mêmes règles d'inférence),
comme prochaine étape seule. Raisons, mesurées ou lues dans le code :

1. **La frontière qui bloque n'est pas « appelant / appelé » mais
   « application / framework ».** Le gros des allocations d'une requête
   (≈ 40 sur 57 en lecture : contexte, requête, réponse, en-têtes,
   routeur, parseur) est créé par le framework et passe par la
   **fermeture** du gestionnaire (et des middlewares), rangée dans le
   routeur. Un appel de fermeture n'est pas analysable : les règles
   actuelles le traitent comme « garde tout ». Des variantes dans
   Mosaic et net-http ne déplacent pas ces objets sans autre chose.
2. **Les pilotes et le parseur sont du C** (PostgreSQL, parseur HTTP de
   net-http) : l'inférence n'y voit rien (`@c` = garde tout). Il faut des
   annotations (`@borrow` / `@stores`, phase 7 de la feuille de route)
   sur leurs fonctions, écrites et vérifiées à la main.
3. **Ce que des variantes de paquets donneraient seules** (lecture) :
   les allocations internes de `PostgreSQL_Query` si son résultat est
   consommé dans l'application (9, mais code C : il faut l'annotation),
   la liste des arguments (2, idem), `EscapeString` (3), la fin de
   `NoteJson` (2 avec `String_FromInt` en région) : **≈ 15 sur 57 au
   mieux** (25 %), dont la moitié exige de toute façon des annotations.
   En écriture, l'arbre JSON du corps (≈ 48 sur 131) est le meilleur
   candidat : le paquet json est en Amalgame, et `Api.Field` consomme
   l'arbre localement ; mais la chaîne extraite part vers PostgreSQL (C).
4. **Le plafond sur ce serveur est modeste** (phase 2, tout en région
   sans contrôle, `amm-measure.md` §7.4) : CPU −4 à −9 % par requête,
   débit inchangé, collections ÷ 50, RSS −20 à −45 %. Et la mécanique de
   requête de la phase 5 coûte aujourd'hui 2 à 3 µs par requête en
   lecture (§5.2), soit plus que ce que 25 % du plafond rapporterait.

**Feu vert (go), sous conditions, pour une autre suite**, dans cet ordre, chacune
validée d'abord par un prototype écrit à la main sur le serveur de
référence avant toute généralisation :

1. **Supprimer le coût fixe** de la phase 5 (lecture du fournisseur à
   chaque entrée d'unité, région acquise même pour 190 octets) : sans
   cela, aucun gain partiel ne se verra.
2. **Un contrat à la frontière du framework** : le type du gestionnaire
   de Mosaic (et des middlewares) déclare que le contexte reçu et la
   réponse rendue vivent le temps de la requête, et la boucle de
   connexion de net-http / `dispatch` de Mosaic devient l'unité de
   requête. C'est ce qui ouvre les ≈ 40 allocations du framework ;
   l'inférence seule ne peut pas le prouver.
3. **Annotations `@borrow` / `@stores`** sur les fonctions C des paquets
   (PostgreSQL, parseur, collections et chaînes du runtime) et versions
   en région des fonctions du runtime qui allouent (`String_FromInt`,
   `String_Substring`, croissance des listes).
4. Ensuite seulement, les variantes `__amm` des paquets en Amalgame
   (json, routeur, session), qui réutilisent le mécanisme de cette étape
   tel quel.

Le mécanisme de cette étape est à garder : il est sûr dans les tests,
il ne change rien au code sans `@amm`, et il est la brique dont l'étape 4
aura besoin. Il ne suffit pas, seul, à obtenir un gain sur une
application web réelle.

## 8. Reprise

Branche `feature/amm` (worktree `C:\Users\eiffage\dev\amalgame-wt-amm`),
commits de cette étape après `f6c11fa` :

- `feat(amm): phase 7a, region variants of the methods of an @amm file`
- `fix(amm): a scalar read through a parameter is not a use of it`
- `chore(amm): phase 7a measurement tools and raw results`
- docs (ce fichier, feuille de route).

Code : `src/typechecker.am` (`AmmFinish`, `AmmVariantCandidate`,
`AmmVariantCallee`, `AmmRunUnit`, `AmmT` / `AmmSetT`, `AmmInProg`,
`AmmRootIsP`), `src/generator/c_gen.am` (`AmmVariantSig`,
`AmmEmitVariantBody`, `AmmTagOf`, appel étiqueté 6),
`src/parser/ast.am` (`Amm2`, `AmmV`).

Reconstruire et mesurer (WSL Debian) : comme la phase 5
(`amm-phase5-reprise.md`), avec `tools/amm-proto/build7a.sh` (variables
`AMC`, `AMC5`, `NETHTTP_H`) et `tools/amm-proto/bench7a.sh` (depuis la
racine d'un arbre amc construit). Répertoires WSL reconstructibles :
`~/ammphase7`, `~/ammphase7-bench`, `~/ammphase7-micro`,
`~/ammphase7-results`.
