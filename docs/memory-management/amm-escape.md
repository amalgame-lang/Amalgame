# AMM — Contrôle d'échappement hébergé (phase 3)

> Statut : **en cours** (branche `feature/amm`). Ce document décrit ce qui
> est implémenté dans `src/typechecker.am` (méthodes `Amm*`) et ce qui
> reste à faire. Spécification : `amm-spec.md` §6, §9, §10.

## 1. Quand le contrôle s'exécute

- Cible hébergée seulement (`--target` absent). Le contrôle embarqué
  *arena ↛ persistent* (§6.4 de `amc-embedded.md`) est inchangé.
- Uniquement sur une méthode qui contient un bloc `region { }` (le parseur
  le réécrit en bloc encadré par les marqueurs `amc_arena_push_mark` /
  `amc_arena_pop_mark` ; le contrôle les reconnaît) ou une déclaration
  `@lifetime(...) let|var`. Un `region { }` / `@lifetime` dans le corps
  d'une lambda est contrôlé comme une méthode à part.
- `@lifetime(.call | .loop | .request | .app | objet)` devant `let` /
  `var` est analysé par le parseur depuis la phase 3 (c'était une erreur
  de syntaxe) ; le niveau est gardé sur le `VAR_DECL` (`Str4`) pour le
  contrôle, la génération de code l'ignore. `@lifetime(objet)` est refusé
  (« not implemented yet (AMM phase 6) »), `.loop` hors d'une boucle aussi.
- Le code sans construction AMM ne passe jamais par ce chemin : mêmes
  programmes acceptés, même C généré (golden-c).

Rappel : en phase 3, `region { }`, `@lifetime` et `persist(...)` restent
**sans effet à l'exécution** sur cible hébergée (tout va au GC). Le
contrôle garantit qu'un programme accepté reste correct le jour où la
phase 4 allouera vraiment dans la région. Depuis la phase 4, un `region { }`
d'un fichier `@amm` accepté par ce contrôle alloue réellement dans une
région (`amm-phase4.md`) ; le contrôle marque le bloc (`Str4 =
"amm-checked"`) et seul un bloc marqué reçoit une région.

### Niveaux `@lifetime` (spec §3.2)

Dans une méthode qui utilise `@lifetime`, les niveaux sont : 0 =
paramètres, `this`, statiques, GC ; 1 = région de requête (`.request`) ;
2 = région de la méthode (`.call`, et les locales de la méthode) ; 3 et
plus = `region { }` et corps de boucle portant un `@lifetime(.loop)`
(remis à zéro à chaque tour). L'initialiseur d'un `@lifetime(L) let x =
...` est évalué avec ses allocations dans la région de L. Conséquences :
une valeur `.request` peut être retournée mais pas rangée dans un
paramètre, `this` ou une statique (ils peuvent survivre à la requête) ;
une valeur `.call` ne peut être ni retournée ni rangée hors de la
méthode ; une valeur `.loop` ne sort pas du tour de boucle ; `.app` se
comporte comme `persist` (refusé si l'initialiseur garde une valeur de
région existante).

## 2. Ce que le contrôle prouve

Chaque valeur reçoit un **niveau** : le niveau de région le plus profond
vers lequel elle peut pointer (0 = hors de toute région explicite : GC,
littéral, scalaire, ou toute valeur qui existait avant l'ouverture de la
région). Chaque destination reçoit une **durée de vie minimale** (`lo`) :
le niveau avec lequel elle meurt à coup sûr (0 sauf pour une locale liée
à une allocation fraîche faite dans la région).

Règle : **un stockage de `v` dans `d` n'est accepté que si
niveau(v) ≤ lo(d)**. Invariant qui en découle : tout objet atteignable
depuis un état de niveau 0 (paramètres, `this`, statiques, locales
déclarées avant la région) reste de niveau 0. Lire un champ d'un objet de
niveau 0 donne donc une valeur de niveau 0.

Sources de niveau > 0 dans une région de niveau `n` : `new`, littéral de
liste, compréhension, concaténation, chaîne interpolée, lambda (la
fermeture est allouée dans la région, et elle capture), résultat d'appel
non scalaire (il peut être alloué dans la région courante ou être un de
ses arguments), lecture d'un champ / élément d'une valeur de niveau > 0.
Une valeur de type scalaire (`int`, `bool`, `float`…) est toujours de
niveau 0.

Sorties : `persist(e)` (si `e` ne lit aucune valeur de région : toutes ses
allocations iront au GC) donne une valeur de niveau 0. `x.copy()` n'est
pas générée (décision de la phase 5) : amc la refuse sur une valeur de
région avec un message qui propose `persist(...)`.

## 3. Destinations contrôlées et erreurs

| Destination | Code | Exemple |
|---|---|---|
| champ statique, champ de `this`, champ d'un objet qui peut survivre à la région | AMM003 | `Store.Last = a`, `outer.Next = a` |
| collection qui peut survivre à la région (`Add`, `Set`, `Push`, `Insert`, `Put`, `Append`…) | AMM003 | `list.Add(a)` avec `list` déclarée hors de la région |
| argument d'un appel qui peut garder sa valeur | AMM003 | `Store.Keep(a)` (méthode qui range son paramètre), appel d'interface, de fermeture, de méthode inconnue |
| constructeur inconnu qui peut garder un argument | AMM003 | `new Ext(a)` avec `Ext` hors du programme |
| `persist(x)` où `x` vit déjà dans la région | AMM003 | `persist(a)` → mettre `persist` sur l'allocation de `a` |
| variable déclarée hors de la région | AMM004 | `outer = a` |
| `return` hors de la région | AMM004 | `region { return n }` |
| `throw` d'une valeur déjà dans la région | AMM004 | `let e = new Err(); throw e` |
| lambda qui capture une valeur de région et qui s'échappe (stockée, passée à un appel qui peut la garder) | AMM010 | `handlers.Add(x => a.Title)` |
| envoi à un autre thread / une autre fibre (`Spawn`, `FiberSpawn`, `Send`, `Post`, `Start`, appel d'une méthode `async fn` du programme) | AMM011 | `Fiber.Spawn(x => a.Title)`, `Program.Background(n)` |
| valeur `@lifetime(.call)` retournée, valeur `.loop` rangée hors du tour | AMM004 | `return tmp`, `last = row` |
| `@lifetime(.app)` dont l'initialiseur garde une valeur de région | AMM003 | comme `persist(x)` |

Les messages sont en anglais, comme tous les diagnostics d'amc. Ils
disent quoi (la valeur), où elle a été allouée (« the region {} opened at
line N »), où elle va (la destination) et comment corriger :

```
error[typechecker]: AMM003: 'a' is allocated in the region {} opened at line 40
but escapes into a field of 'Store' (static or field: outlives the region); it
would be used after the region is freed. Fix: allocate it with persist(...) or
outside the region (the value then stays on the GC)
```

### Appels : ce qui est accepté sans erreur

- **Fonctions qui lisent sans garder** (liste fixe) : classes statiques
  `Console`, `Math`, `String`, `Convert`, `Path`, `Json`, `File`, `Regex`…,
  fonctions `String_*`, méthodes de lecture (`Contains`, `IndexOf`,
  `Equals`, `StartsWith`, `Get`, `Count`, `Substring`, `Split`, `Write`…).
- **Fonctions d'ordre supérieur** qui appellent la lambda pendant l'appel
  (`Filter`, `Map`, `Any`, `All`, `ForEach`, `Sort`, `Reduce`…).
- **Mutateurs de collection** : la valeur va dans le récepteur ; accepté
  si le récepteur meurt avec la région (`tmp.Add(row)` avec
  `let tmp = new List<Row>()` dans la région).
- **Méthode statique du programme** dont le corps est analysé : le
  paramètre est accepté s'il n'est que lu (champs, comparaisons,
  concaténations, lectures de collection, affichage). Il est refusé s'il
  est retourné, rangé (champ, collection, variable), capturé par une
  lambda, ou passé à un autre appel (résumé syntaxique, non récursif).
- **Constructeur du programme** : un paramètre rangé dans un champ de
  `this` est accepté (le nouvel objet est dans la région courante) ;
  toute autre fuite est refusée. Constructeur d'un type de la
  bibliothèque standard (`List`, `Map`, `Set`, `StringBuilder`,
  `Exception`…) : accepté.

### Décisions phase 3 (non couvertes par la spécification)

1. **Exceptions.** Une exception allouée dans l'expression du `throw`
   elle-même (`throw new Err("ligne " + n)`) sera allouée au GC
   (phase 4 : le `throw` est évalué comme un `persist`). Seul le `throw`
   d'une valeur qui vit déjà dans la région est refusé (AMM004).
2. **`persist(x)` sur une valeur existante** est refusé (AMM003) : il ne
   déplace rien. La spécification (§3.6) utilisait `persist(user.Profile)`
   sur une valeur existante ; l'exemple est corrigé (phase 5 : `persist`
   sur l'allocation, `.copy()` n'étant pas générée).
3. **Méthodes d'instance** : une méthode d'instance peut être redéfinie
   dans une sous-classe que le contrôle ne voit pas ; un argument de
   région passé à une méthode d'instance d'un objet de niveau 0 est donc
   refusé, sauf pour les méthodes de lecture connues. Les résumés
   inter-procéduraux complets et `@borrow` / `@stores` (phase 7) lèveront
   ces refus.
4. **Doute = refus** dans une région explicite. Une valeur allouée dans
   un `region { }` ne peut pas être redirigée vers le GC sans que le
   développeur le dise (il a demandé la région) : quand le contrôle ne
   peut pas prouver qu'un appel ne garde pas l'argument, il refuse avec
   un message qui propose `persist(...)` ou une allocation hors de la
   région (au GC).
5. **`await` dans un `region { }`** : accepté. La région courante est
   sauvée / restaurée à chaque changement de fibre ; les valeurs qui
   passent à une autre fibre sont contrôlées (AMM011, y compris l'appel
   d'une méthode `async fn`, dont le corps tourne sur une nouvelle fibre).

## 4. Ce qui est garanti, ce qui ne l'est pas encore

Garanti (phase 3) : dans un programme accepté, aucune valeur allouée
(dans un `region { }` ou par un `@lifetime(.call|.loop|.request)`)
n'est rangée dans un état qui survit à la région
(statique, champ d'un objet plus ancien, collection plus ancienne,
variable externe, valeur de retour, autre thread, lambda conservée), à
condition que :

- le code appelé hors programme (paquets compilés à part, runtime C)
  respecte la liste des fonctions « lecture seule » du §3 ;
- il n'y ait pas de `@c { }` / FFI dans la région (hors contrôle, comme
  `@unsafe`).

Pas encore garanti / pas encore fait :

- Allocation réelle en région : faite en phase 4 pour les `region { }`
  des fichiers `@amm` seulement (`amm-phase4.md`) ; ailleurs tout va
  au GC.
- `@lifetime(objet)` (phase 6) ; la région de requête *implicite* d'un
  handler `@amm` (sans `@lifetime(.request)` écrit) : seulement dans le
  modèle du mode rapport (§6).
- `amc fmt` garde `@lifetime`, `region {`, `setup {` et `@amm` / `@gc`
  (corrigé en phase 4).
- Le mode rapport (§6) suppose que les paramètres et `this` sont plus
  anciens que les allocations de la méthode. Dans un vrai handler `@amm`,
  un paramètre peut lui-même être dans la région de requête et `this`
  peut être plus ancien que lui (connexion gardée entre requêtes,
  échappement n° 3) : ce cas demande les durées de vie d'objets
  (`@lifetime(objet)`, phase 6) ou `@stores` (phase 7).
- `await` dans un `region { }` : accepté (décision phase 3 n° 5) : la
  région courante est sauvée / restaurée à chaque changement de fibre
  (`amm-runtime.md`, prototype de la phase 2), et ce qui passe d'une
  fibre à l'autre est contrôlé (AMM011 sur `Send`, `Spawn`, `async fn`).

## 5. Les six échappements de la phase 2 (`amm-measure.md` §7.3)

Constat de la phase 3 : **cinq des six sites sont dans du C** (runtime
amc, en-têtes `runtime/*.h` des paquets postgresql, threading, async et
la partie C de net-http). Un contrôle à la compilation du code Amalgame
ne les voit pas, quel que soit son niveau de détail. Ils relèvent de la
règle de la spec §1 bis.4 / §7.1 : le C existant et le code `@gc`
allouent par `GC_MALLOC`, jamais en région ; ces sites ne sont exposés
que par le prototype de la phase 2, qui redirigeait *tout* `GC_MALLOC`
vers la région. Le traitement est donc « allocation GC » côté C, et
l'analyse sert le jour où ces paquets sont réécrits en Amalgame `@amm`.

| # | Site | Où | Traitement |
|---|---|---|---|
| 1 | `__amc_char_table` rempli au premier usage dans une requête | runtime C d'amc | hors contrôle (C) ; en phase 4 le runtime n'alloue pas en région (`GC_MALLOC` inchangé) : rien à faire tant que seul le code `@amm` utilise `AMC_ALLOC` |
| 2 | connexion PostgreSQL ouverte dans `Acquire`, gardée par le pool | C (`Amalgame_Database_PostgreSQL.h`) | idem (C → GC) ; l'équivalent Amalgame (`pool.Add(conn)` avec une connexion allouée dans la région) est refusé : AMM003 « the collection of 'pool' » (test `amm: add to outer list`) |
| 3 | `AmalgameH1Conn` pointe vers les chaînes de la requête | net-http (C) | hors contrôle ; l'équivalent Amalgame (`conn.Path = req.Path` avec `conn` plus ancien) est refusé : AMM003 « a field of 'conn' » (test `amm: field of outer object`). Pour le cas « paramètre dans la région, `this` plus ancien », voir §4 (phase 6/7) |
| 4 | finaliseur enregistré sur un objet de requête (`MutexNew`) | threading (C) | hors contrôle ; décision phase 3 : un appel inconnu qui reçoit une valeur de région est refusé (AMM003), ce qui couvre un enregistrement de finaliseur écrit en Amalgame ; un objet finalisable doit aller au GC (`persist`) |
| 5 | `last_error` rangé dans la connexion persistante | postgresql (C) | hors contrôle ; équivalent Amalgame refusé : AMM003 (champ d'un objet plus ancien) |
| 6 | `FiberSpawn` depuis un handler | async (C) / appel Amalgame | **contrôlé** : AMM011 sur tout appel `Spawn` / `FiberSpawn` / `Send` / `Post` / `Start` recevant une valeur de région (test `amm: lambda to fiber`) |

## 6. Mode rapport et faux positifs

`AMC_AMM_CHECK_REPORT=1 amc ...` analyse **toutes** les méthodes
hébergées comme si leur corps s'exécutait dans une région de requête
(`@amm`, région implicite de niveau 1 : allocations de la méthode au
niveau 1, paramètres, `this` et statiques au niveau 0, `return` permis).
Chaque diagnostic potentiel est écrit sur stderr
(`amm-report: <fichier>:<ligne>: [routed|error] AMMxxx: ...`), suivi d'un
total ; rien n'est ajouté aux erreurs, le build n'échoue pas. Sans la
variable, rien de nouveau ne s'exécute ni ne s'affiche.

- `[routed]` : la valeur vient d'allocations faites dans la méthode et ne
  lit aucune valeur de région non redirigeable ; en `@amm` (phase 4)
  l'inférence l'enverra au GC (§5 de la spec) : **pas une erreur**, un
  gain perdu.
- `[error]` : la valeur ne peut pas être redirigée ; ce serait une erreur
  en `@amm`. C'est le compte de faux positifs potentiels.

Résultats (2026-12-23, amc de la branche, `amc --check` fichier par
fichier ; les façades stdlib et des paquets importés sont analysées
avec) :

| Corpus | Fichiers | `[error]` | `[routed]` |
|---|---|---|---|
| `tests/samples/*.am` (suite) | 125 | **0** | 294 (212 sites distincts : les façades stdlib, json en tête, sont comptées une fois par exemple qui les importe) |
| paquets officiels (sources `.am`, hors tests / exemples) : web v0.43.1, net-http v0.34.2, tls v0.3.7, datetime v0.2.2, crypto v0.9.0, logging v0.3.0, random v0.1.0 | 40 | **0** | 549 (548 sites distincts) |

Les autres paquets (postgresql, sqlite, async, threading, redis,
compress) n'ont pas de source Amalgame hors tests : leur code est en C.

Lecture : **zéro faux positif** au sens « programme correct refusé »
(aucun `[error]`) dans le modèle de la phase 3. Les `[routed]` mesurent
la précision : ce sont des allocations qu'une région de requête ne
pourra pas garder (stockées dans un objet plus ancien, ou passées à un
appel que le contrôle ne sait pas analyser : méthodes d'instance,
méthodes statiques qui passent leur paramètre plus loin). Les plus
fréquents viennent d'appels de méthodes d'instance et de fonctions
utilitaires statiques ; les résumés inter-procéduraux et
`@borrow` / `@stores` (phase 7) les réduiront.

Dans un vrai `region { }` (pas en mode rapport), un `[routed]` devient
une erreur : le développeur a demandé la région, le compilateur ne
redirige pas en silence (décision phase 3 n° 4).

Répartition des 843 `[routed]` (suite + paquets) par destination : appel
non analysable ou qui garde l'argument 620 (74 %), champ d'un objet plus
ancien 146, collection plus ancienne 76, constructeur inconnu 1.
