# AMM — Contrôle d'échappement hébergé (phase 3)

> Statut : **en cours** (branche `feature/amm`). Ce document décrit ce qui
> est implémenté dans `src/typechecker.am` (méthodes `Amm*`) et ce qui
> reste à faire. Spécification : `amm-spec.md` §6, §9, §10.

## 1. Quand le contrôle s'exécute

- Cible hébergée seulement (`--target` absent). Le contrôle embarqué
  *arena ↛ persistent* (§6.4 de `amc-embedded.md`) est inchangé.
- Uniquement sur une méthode qui contient un bloc `region { }` (le parseur
  le réécrit en bloc encadré par les marqueurs `amc_arena_push_mark` /
  `amc_arena_pop_mark` ; le contrôle les reconnaît). Un `region { }` dans
  le corps d'une lambda est contrôlé comme une méthode à part.
- Le code sans construction AMM ne passe jamais par ce chemin : mêmes
  programmes acceptés, même C généré (golden-c).

Rappel : en phase 3, `region { }` et `persist(...)` restent **sans effet à
l'exécution** sur cible hébergée (tout va au GC). Le contrôle garantit
qu'un programme accepté reste correct le jour où la phase 4 allouera
vraiment dans la région.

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
allocations iront au GC) et `x.copy()` (copie profonde vers le GC,
générée en phase 4) donnent une valeur de niveau 0.

## 3. Destinations contrôlées et erreurs

| Destination | Code | Exemple |
|---|---|---|
| champ statique, champ de `this`, champ d'un objet qui peut survivre à la région | AMM003 | `Store.Last = a`, `outer.Next = a` |
| collection qui peut survivre à la région (`Add`, `Set`, `Push`, `Insert`, `Put`, `Append`…) | AMM003 | `list.Add(a)` avec `list` déclarée hors de la région |
| argument d'un appel qui peut garder sa valeur | AMM003 | `Store.Keep(a)` (méthode qui range son paramètre), appel d'interface, de fermeture, de méthode inconnue |
| constructeur inconnu qui peut garder un argument | AMM003 | `new Ext(a)` avec `Ext` hors du programme |
| `persist(x)` où `x` vit déjà dans la région | AMM003 | `persist(a)` → utiliser `a.copy()` |
| variable déclarée hors de la région | AMM004 | `outer = a` |
| `return` hors de la région | AMM004 | `region { return n }` |
| `throw` d'une valeur déjà dans la région | AMM004 | `let e = new Err(); throw e` |
| lambda qui capture une valeur de région et qui s'échappe (stockée, passée à un appel qui peut la garder) | AMM010 | `handlers.Add(x => a.Title)` |
| envoi à un autre thread / une autre fibre (`Spawn`, `FiberSpawn`, `Send`, `Post`, `Start`, `Go`) | AMM011 | `Fiber.Spawn(x => a.Title)` |

Les messages sont en anglais, comme tous les diagnostics d'amc. Ils
disent quoi (la valeur), où elle a été allouée (« the region {} opened at
line N »), où elle va (la destination) et comment corriger :

```
error[typechecker]: AMM003: 'a' is allocated in the region {} opened at line 40
but escapes into a field of 'Store' (static or field: outlives the region); it
would be used after the region is freed. Fix: allocate it with persist(...) or
store a .copy(), or move the allocation out of the region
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
   sur une valeur existante ; l'exemple est corrigé en `.copy()`.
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
   un message qui propose `persist(...)` ou `.copy()`.

## 4. Ce qui est garanti, ce qui ne l'est pas encore

Garanti (phase 3) : dans un programme accepté, aucune valeur allouée
dans un `region { }` n'est rangée dans un état qui survit à la région
(statique, champ d'un objet plus ancien, collection plus ancienne,
variable externe, valeur de retour, autre thread, lambda conservée), à
condition que :

- le code appelé hors programme (paquets compilés à part, runtime C)
  respecte la liste des fonctions « lecture seule » du §3 ;
- il n'y ait pas de `@c { }` / FFI dans la région (hors contrôle, comme
  `@unsafe`).

Pas encore garanti / pas encore fait :

- `@amm` / `@gc` et l'allocation réelle en région (phase 4). Sans phase
  4, rien n'est alloué en région sur cible hébergée.
- `@lifetime(.call / .loop / .request / objet)` : non analysés par le
  parseur hébergé (phase 5, 6). Le niveau `.request` (région implicite
  d'un handler) n'est pas encore modélisé : c'est lui qui couvre les six
  échappements de la phase 2 (§5).
- Mode rapport (`--amm-check-report`) : à faire (§6).
- `await` / fibres à l'intérieur d'un `region { }` : non traité (une
  région de bloc ne doit pas traverser un changement de fibre ; à
  refuser ou à rattacher à la fibre en phase 4).

## 5. Les six échappements de la phase 2 (`amm-measure.md` §7.3)

| # | Site | Traitement prévu | État |
|---|---|---|---|
| 1 | `__amc_char_table` rempli au premier usage dans une requête | runtime C : hors contrôle ; allocation GC forcée (déjà faite dans le prototype), à intégrer au runtime en phase 4 (`persist` dans le C) | à faire (runtime) |
| 2 | connexion PostgreSQL ouverte paresseusement dans `Acquire`, gardée par le pool | en `@amm` : `pool.idle.Add(conn)` avec `pool` de niveau inférieur → AMM003 ; correction `persist(Open(...))` | règle en place pour `region {}` ; modèle `.request` à faire |
| 3 | `AmalgameH1Conn` pointe vers les chaînes de la requête jusqu'à `ResetForReuse` | AMM003 « champ d'un objet qui peut survivre » ; la correction (fin de région après `ResetForReuse`) suppose `@lifetime(conn)` (phase 6) | à faire (phase 5/6) |
| 4 | finaliseur enregistré sur un objet de requête (`MutexNew`) | décision proposée : un appel qui enregistre un finaliseur reçoit un argument « gardé » (AMM003) ; l'objet finalisable va au GC | à faire |
| 5 | `last_error` de PostgreSQL rangé dans la connexion persistante | AMM003 (champ d'un objet plus ancien) | règle en place pour `region {}` |
| 6 | `FiberSpawn` depuis un handler | AMM011 (le nom `FiberSpawn` est reconnu) | règle en place pour `region {}` |

## 6. Faux positifs

Mesuré : suite de tests complète (aucun programme existant n'utilise
`region { }` en hébergé, donc 0 diagnostic nouveau ; voir la note de
reprise pour les chiffres du dernier run). La mesure sur les paquets
officiels demande le mode rapport, pas encore écrit : voir
`amm-phase3-reprise.md`.
