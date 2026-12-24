# AMM phase 4 — `@amm` / `@gc` et génération de code

> Statut : **fait en partie** (branche `feature/amm`, 2026-12-24). Les
> blocs `region { }` des fichiers `@amm` allouent vraiment dans une
> région. Pas encore : `.copy()` générée, région de requête implicite,
> `@lifetime` à l'exécution, allocation en région dans les méthodes
> appelées. Spécification : `amm-spec.md` ; contrôle : `amm-escape.md` ;
> runtime : `amm-runtime.md`.
>
> Suite : `amm-phase5.md` (`@lifetime` à l'exécution, région de
> requête implicite ; `.copy()` abandonnée, les messages ne la proposent
> plus).

## 1. Activer le mode AMM

| Où | Syntaxe | Effet |
|---|---|---|
| Fichier | `@amm` ou `@gc` seul sur sa ligne, en tête de fichier (avant ou juste après `namespace`) | Mode de ce fichier |
| Projet | `[memory]` puis `mode = "amm"` dans `amalgame.toml` | Mode des fichiers sans `@amm` / `@gc` |
| Ligne de commande | `amc --memory=gc` ou `--memory=amm` | Remplace la valeur de `amalgame.toml` (utilisé pour compiler les paquets) |

Sans rien de tout cela : `gc`, comme aujourd'hui. Sur une cible embarquée
(`--target=...`), `@amm` est ignoré : le modèle d'arène de l'embarqué ne
change pas (C généré identique, vérifié).

`amc fmt` garde `@amm` / `@gc`, `region { }` et `setup { }` (avant la
phase 4 il imprimait le bloc désucré) ; `@lifetime(...)` et
`persist(...)` étaient déjà gardés.

## 2. Ce qui est généré

Seulement dans un fichier `@amm`, et seulement pour un `region { }` que
le contrôle d'échappement a accepté (le vérificateur marque le bloc ; un
bloc non contrôlé reste un bloc ordinaire, au GC) :

```c
{
    AmcRegion* _amm_r1 = amc_region_acquire();
    /* try { ... } finally { amc_region_release(_amm_r1); } :
       même mécanisme que defer / try-finally */
}
```

La libération passe par le `try/finally` déjà utilisé par `defer` : elle a
lieu à la fin du bloc, sur `return` (la valeur est calculée avant la
libération), `break`, `continue` et sur exception (libération puis
relance). Les régions imbriquées sont libérées de l'intérieur vers
l'extérieur.

Les allocations **écrites dans le bloc** vont dans la région du bloc le
plus intérieur, par un pointeur de région explicite :

| Construction | GC (avant, et hors région) | Dans un `region { }` d'un fichier `@amm` |
|---|---|---|
| `new C(...)` (classe du programme, constructeur sûr, voir plus bas) | `C_new(...)` | `C_new__amm(_amm_rN, ...)` |
| `new List<T>()`, `new Map<K,V>()`, `new Set<T>()` | `AmalgameList_new()` ... | `amc_region_list_new(_amm_rN)` ... |
| littéral de liste, compréhension | `AmalgameList_new()` | `amc_region_list_new(_amm_rN)` |
| `a + b` (chaînes), chaîne interpolée | `code_string_concat(a, b)` | `amc_region_concat(_amm_rN, a, b)` |
| boxing générique (`AMALGAME_BOX`) | rien n'est alloué sur 64 bits | idem |

Restent au GC, même dans un `region { }` :

- l'argument de `persist(...)` ;
- l'expression d'un `throw` (décision n° 1 d'`amm-escape.md`) ;
- l'initialiseur d'un `@lifetime(...) let` (son niveau n'est pas celui du
  bloc ; `@lifetime` n'a pas encore d'effet à l'exécution) ;
- le corps d'une lambda (fonction C à part, appelée à un moment
  inconnu) ; un `region { }` écrit dans une lambda a sa propre région ;
- le corps d'une `async fn` et un bloc qui contient un `await` (le cadre
  `try` de la région ne doit pas traverser un changement de fibre) ;
- tout ce qu'allouent les méthodes appelées (code `@gc`, paquets, runtime
  C, mais aussi méthodes `@amm` : elles n'allouent en région que dans
  leurs propres `region { }`) ;
- la fermeture d'une lambda, le stockage agrandi d'une liste ou d'une
  table (`Add` au-delà de la capacité : nouveau tableau au GC, référencé
  depuis la région, donc gardé vivant par le collecteur).

**Constructeur sûr** (`C_new__amm` généré) : classe non générique, sans
`extends`, pas une interface, constructeur non variadique, et dont le
corps (et les initialiseurs de champs) ne laisse pas sortir `this` : pas
de `this` nu, pas d'appel de méthode sur `this` (qualifié ou non), pas
de lambda, pas de `@c { }`. Sinon l'objet va au GC. Le corps du
constructeur est le même ; seul l'objet lui-même est en région.

Le runtime ne reçoit que des **ajouts** : `amc_region_concat`,
`amc_region_list_new`, `amc_region_map_new`, `amc_region_set_new` dans
`runtime/amc_region.h`, compilés seulement quand `_runtime.h` est inclus
avant (le C généré l'inclut après `_runtime.h`, une fois, avant le
premier fichier `@amm`). Taille de bloc par défaut : **16 Kio** (64 Kio
jusqu'ici ; la phase 2 a mesuré moins de RSS au même débit).

**Pourquoi un pointeur explicite et pas la « région courante »** du
thread (`amc_region_enter` + `AMC_ALLOC`) : avec la région courante,
toute allocation `AMC_ALLOC` d'une méthode appelée, d'une lambda, ou
d'une autre fibre qui reprend après un `await` irait dans la région du
bloc sans que le contrôle l'ait vérifié. Le pointeur explicite limite la
région à ce que le contrôle a vu. `amc_region_enter` / `leave` /
`AMC_ALLOC` restent disponibles pour la région de requête (phase 5, avec
l'inférence inter-procédurale).

## 3. Contrôle d'échappement : changements de la phase 4

- Le corps d'un `region { }` hébergé est maintenant **typé** (il ne
  l'était pas : un bloc nu n'est pas visité par le vérificateur). Le
  contrôle sait donc que `this.Total + String_Length(s)` est un entier,
  et ne le prend plus pour une chaîne allouée. Les autres blocs nus et
  la cible embarquée ne changent pas.
- Un constructeur qui laisse sortir `this` (le range, le passe à un
  appel, appelle une méthode de l'objet) emmène ses arguments : un
  argument de région est **AMM003**, et l'objet créé n'est pas une
  locale « fraîche » (on ne peut pas y ranger une valeur de région).
  Classe inconnue sans constructeur visible : même règle (prudence).
- `+` avec un opérande numérique est une addition, pas une allocation.
- Une méthode qui retourne un scalaire ne retourne pas de pointeur de
  région (plus d'AMM004 sur `return liste.Count()`).
- `x.copy()` : seule la copie fournie par le compilateur sort d'une
  région ; une méthode `copy()` écrite par l'utilisateur (qui peut
  retourner `this`) est analysée comme un appel ordinaire. La copie
  fournie n'est **pas encore générée** : `x.copy()` dans une méthode
  contrôlée est une erreur amc claire (« not generated yet ») au lieu
  d'un échec d'édition de liens.
- Le mode rapport (`AMC_AMM_CHECK_REPORT=1`) ne marque aucun bloc : un
  build en mode rapport reste au GC.

## 4. Garanties

- **Code sans `@amm`** (et sans `[memory] mode = "amm"`) : C généré
  identique octet pour octet. golden-c 15/15, et les 118 exemples de
  `tests/samples` qu'amc 0.9.3 compile donnent le même C avec l'amc de la
  branche (comparaison fichier par fichier). Cible embarquée : même C
  qu'amc 0.9.3, avec ou sans `@amm`.
- **Cache des `.o` précompilés** : le mode mémoire fait partie de la
  clé. Un paquet AMM (`[memory] mode = "amm"` dans son manifeste, ou une
  source `@amm`) a son propre répertoire (`build/<plateforme>-amm/`) et
  son propre objet volatil (`amc-pkg-<Classe>-amm.o`) ; un paquet GC garde
  les chemins actuels. La précompilation passe `--memory=` explicitement :
  l'`amalgame.toml` du projet consommateur ne change jamais la façon dont
  un paquet est compilé.
- **Sûreté** : une allocation va en région seulement si elle est écrite
  dans un `region { }` accepté par le contrôle (qui refuse tout
  échappement qu'il ne peut pas exclure, décision n° 4). Dans un
  programme accepté, aucune valeur de région n'est lue après la
  libération, aux conditions d'`amm-escape.md` §4 (code hors programme
  conforme à la liste « lecture seule », pas de `@c` / FFI qui garde un
  pointeur). Vérifié sous ASan (voir §5), y compris un contre-exemple
  volontaire en `@c` que ASan détecte.

## 5. Tests et mesures (2026-12-24)

| Vérification | Résultat |
|---|---|
| `tests/run_all_tests.sh` | **810 PASS / 0 FAIL / 8 SKIP** (792 avant la phase 4, après fusion de develop v0.9.3) |
| `tools/golden-c/golden-c.sh` | 15/15 identiques |
| `tests/region/run.sh` (normal, debug + UBSan, ASan + UBSan, ASan + UBSan + debug) | vert, blocs de 16 Kio |
| `tools/amm-check/asan.sh` : `amm_codegen`, `amm_region_exits`, `fmt_amm` en gcc + bdwgc + `-DAMC_REGION_DEBUG` + UBSan, et en clang ASan + UBSan + debug (GC remplacé par calloc) | vert ; témoin `uaf.am` détecté (`use-after-poison`) |
| Mode rapport, exemples de la suite | 0 `[error]`, 294 `[routed]` (inchangé) |
| Mode rapport, 40 sources `.am` des paquets (web v0.44.0, net-http v0.34.2, tls v0.3.7, datetime v0.2.2, crypto v0.9.0, logging v0.3.0, random v0.1.0) | 0 `[error]`, 595 `[routed]` (549 en phase 3 avec web v0.43.1 : version de web différente et règle « constructeur qui garde `this` » plus prudente) |
| C de la cible embarquée (`--target=cortex-m3`, 5 exemples dont un avec `region { }`) | identique à amc 0.9.3 ; `@amm` ignoré |

Nouveaux tests : `tests/samples/amm_codegen.am` (7 cas : régions libérées
sur toutes les sorties, allocations réellement en région, valeurs,
`persist`, `return` et `throw` dans une région, constructeur qui garde
`this` au GC), `tests/samples/amm_region_exits.am` (5 cas : `return` et
`throw` depuis une région imbriquée, `break` / `continue` dans des
boucles `while` / `for`, région dans une lambda, région dans une méthode
d'instance), `fmt_amm.am` (formateur), 3 nouveaux cas d'échec dans
`amm_escape_bad.am`.

**Micro-benchmark** (`tools/amm-check/bench.am`, même fichier compilé en
`--memory=gc` puis `--memory=amm`, gcc -O2, 2 millions d'itérations
créant 4 objets, une liste et des chaînes, 3 runs, machine au repos) :

| | GC | AMM |
|---|---|---|
| Temps | 964–981 ms | **541–542 ms** (−44 %) |
| Collections du GC | 18 931 | **3 362** (÷ 5,6) |

Les collections qui restent viennent de `String_FromInt` (runtime C,
alloue au GC) : les méthodes appelées ne sont pas encore en région.

## 6. Limites (à traiter en phase 5 ou plus tard)

1. **`.copy()` n'est pas générée** (erreur amc claire). Les messages
   AMM003 / AMM010 / AMM011 proposent encore `.copy()` comme correction :
   à générer (copie profonde par classe, avec gestion des cycles) ou à
   retirer des messages.
2. **Méthodes appelées** : ce qu'elles allouent va au GC, même appelées
   depuis une région (`String_FromInt`, méthodes du programme). Il faut
   l'inférence inter-procédurale (résumés, `@borrow` / `@stores`,
   phase 7) pour les faire allouer dans la région de l'appelant.
3. **Région de requête implicite** (Mosaic, handler `@amm`) et
   `@lifetime(.call/.loop/.request)` à l'exécution : non faits ;
   `@lifetime` est contrôlé mais tout va au GC.
4. **`await` / `async fn`** : un `region { }` qui contient un `await`, ou
   dans une `async fn`, reste au GC (le `try` de la région ne doit pas
   traverser un changement de fibre ; même limite que `try` / `defer`
   aujourd'hui).
5. **Coût d'entrée** : chaque `region { }` fait un `setjmp` (le `try` du
   `finally`). Négligeable devant une requête ; mesurable pour un bloc
   minuscule dans une boucle très chaude. Piste : sans `throw` possible
   dans le bloc, libérer sans `try`.
6. **Windows** : `amc_region.h` utilise une variable TLS non `weak` sous
   Windows ; deux unités de traduction `@amm` liées ensemble (programme +
   paquet `@amm`) donneraient un symbole en double. Non testé sous
   Windows ni macOS (tests faits sous Linux / WSL Debian, gcc 14 et
   clang 23).
7. **Clé de cache** : la détection d'un paquet AMM lit le manifeste et
   les fichiers qu'il déclare (`facade`, `sources`) ; un `@amm` dans un
   fichier `.am` non déclaré du paquet n'est pas vu. Le chemin
   « précompilation par `amc package add` » n'a pas été testé avec un
   vrai paquet `@amm` (aucun n'existe).
8. Liste « lecture seule » des fonctions externes et `@c` / FFI : hors
   contrôle, comme en phase 3.
