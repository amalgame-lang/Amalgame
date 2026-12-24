# AMM — Amalgame Memory Management
## Spécification v0.5 (DESIGN — non implémenté)

> ⚠️ **Statut : proposition de design, PAS encore implémentée.**
> Le runtime hébergé utilise le **Boehm GC** (`runtime/_runtime.h`).
> Le profil embarqué (`runtime/embedded/_runtime.h`) a déjà une arène
> par tick, `region {}`, `persist(...)` et le contrôle d'échappement
> *arena ↛ persistent* (`typechecker.am`, §6.4). AMM v0.5 étend ce
> modèle au code hébergé (serveurs d'abord). Voir `amm-roadmap.md`.

> **AMM = le GC par défaut, et le compilateur sort le chemin chaud du GC.**
> Les allocations dont la durée de vie est connue (une requête, une
> itération, un bloc) vont dans une **région** libérée d'un bloc ; le
> reste reste au GC. Le compilateur vérifie qu'aucune valeur de région
> ne s'échappe. Aucune annotation obligatoire, aucune rupture du code
> existant.

---

## Changements depuis v0.4

| v0.4 | v0.5 | Raison |
|------|------|--------|
| « Zéro GC » | GC par défaut + régions | Livrable, mesurable, sans rupture |
| Move par défaut (`let b = a` invalide `a`) | **Supprimé** | Casse le code existant ; exige un vérificateur d'emprunts complet |
| Contrôle « un seul propriétaire » | **Contrôle d'échappement** : une valeur de région ne sort pas de sa région | Couvre l'essentiel du gain pour une fraction du coût ; déjà codé pour l'embarqué |
| `@lifetime(() => condition)` | **Remplacé par `@lifetime(objet)`** (§3.3) | Une condition arbitraire n'est pas décidable à la compilation ; un objet propriétaire l'est |
| `@lifetime(.call/.request/.session/.app/.static)` | **Gardé, au centre (§3)** : `.call`, `.loop` (nouveau), `.request`, `.app` ; `.static` fusionné dans `.app` ; `.session` devient `@lifetime(session)` | Chaque niveau correspond à une région concrète |
| Balises éparses | **Inventaire complet (§4)** : gardées, fusionnées, supprimées, reportées | Une seule référence |
| `shared` / `weak` (ref-count) | **Phase ultérieure, optionnelle** | Les données longues et partagées restent au GC |
| Async, threads, interfaces « reportés » | **Traités (§8)** | Sans eux, AMM ne marche pas sur un serveur réel |
| Tableau comparatif d'objectifs | **Remplacé par des mesures (§12)** | Un chiffre mesuré vaut mieux qu'un ✅ |

---

## 1. Principes

1. **Le GC reste le défaut.** Un fichier sans annotation se comporte
   exactement comme aujourd'hui.
2. **Une région a une durée de vie connue** : un bloc, une itération,
   une requête. Elle est libérée d'un coup à la fin (remise à zéro d'un
   pointeur), sans parcours du GC.
3. **Une valeur de région ne s'échappe pas** de sa région : ni vers le
   tas GC, ni vers une variable statique, ni vers un autre thread, ni
   dans une lambda qui survit à la région. Le compilateur le vérifie ;
   `persist(...)` est l'échappatoire explicite (`.copy()` n'est pas
   générée : décision de la phase 5, voir `amm-phase5.md`).
4. **Le contrôle est conservateur** : il signale une erreur seulement
   quand il est *sûr* qu'une valeur de région s'échappe. Dans le doute,
   l'allocation va au GC (jamais d'erreur à tort, au pire un gain perdu).
5. **Le GC voit les régions** : une région peut contenir des pointeurs
   vers des objets GC, donc Boehm la parcourt (§7.2).

---

## 1 bis. Non-régression (règle bloquante)

AMM ne doit **rien casser**. Chaque phase n'est fusionnée que si :

1. **Le C généré pour du code sans `@amm` est identique octet pour
   octet** à celui d'avant (`tests/golden-c.sh`, étendu si besoin).
2. **Le runtime ne reçoit que des ajouts** (`runtime/amc_region.h`) :
   aucune déclaration ni fonction existante modifiée.
3. **Le mode mémoire fait partie de la clé du cache des `.o`** : pas de
   mélange GC / AMM.
4. **Dans le doute, le GC** : une valeur dont la destination est
   inconnue (code `@gc`, interface, appel indirect) est allouée au GC.
   Au pire un gain perdu, jamais une libération à tort.
5. **Mosaic sans `@amm` = comportement actuel** : la région de requête
   ne s'ouvre que pour un handler `@amm`.
6. **Suites complètes vertes** : compilateur (`run_all_tests.sh`),
   golden-c, paquets (postgresql, sqlite, async, threading, web), CI
   sur les 4 OS.

---

## 2. Activer AMM

Inchangé par rapport à `memory-mode.md` :

```toml
# amalgame.toml — tout le projet
[memory]
mode = "amm"
```

```amalgame
@amm
namespace App.Handlers   // ce fichier seulement ; le reste reste @gc
```

`@gc` et `@amm` coexistent dans un projet. Le mode d'un fichier entre
dans la **clé du cache des `.o` précompilés** (un `.o` compilé en mode
GC n'est jamais réutilisé pour un build AMM, et inversement).

---

## 3. `@lifetime` — choisir quand la mémoire est libérée

`@lifetime(...)` est **la** balise d'AMM : le développeur dit *quand* une
valeur doit être libérée, le compilateur choisit la région, vérifie
qu'elle ne s'échappe pas et génère la libération. Sans balise, le
compilateur infère (§5).

### 3.1 Les niveaux

| Balise | Libération | Région |
|--------|------------|--------|
| *(aucune)* | inférée : pile, région courante ou GC | §5 |
| `@lifetime(.call)` | à la sortie de la méthode (toutes les sorties) | région de bloc |
| `@lifetime(.loop)` | à chaque tour de la boucle englobante | région remise à zéro à chaque tour |
| `@lifetime(.request)` | à la fin de la requête (réponse envoyée) | région de requête du worker / de la fibre |
| `@lifetime(.app)` | jamais avant la fin du programme | GC (équivaut à `persist(...)`) |
| `@lifetime(objet)` | quand `objet` se termine | région attachée à l'objet (§3.3) |

```amalgame
@lifetime(.call)    let parser = new Parser(data)
@lifetime(.loop)    let row    = Csv.Parse(line)
@lifetime(.request) let page   = new PageModel()
@lifetime(.app)     let config = Config.Load()
@lifetime(ws)       let history = new List<Message>()
```

`.static` (v0.4) est fusionné dans `.app` : sur un programme hébergé,
« jamais libéré » et « libéré à la fin du programme » sont identiques.

### 3.2 Règle de sûreté

Une valeur de lifetime **L** ne peut être stockée que dans quelque chose
qui vit **au plus aussi longtemps que L** :

```
.call  <  .loop*  <  .request  <  objet**  <  .app
```

\* `.loop` est imbriqué dans `.call`. \*\* Un objet propriétaire se
place selon son propre lifetime (un WebSocket ouvert pendant une requête
est `< .request` ; une session stockée au GC est `< .app`).

Stocker plus long que permis : **AMM003**. Sortir une valeur vers plus
long : `persist(...)` (vers `.app`), ou allouer la valeur hors de la
région (au GC). `.copy()` n'est pas générée (phase 5).

### 3.3 `@lifetime(objet)` — un lifetime métier

La région vit tant que l'objet propriétaire vit, et elle est libérée
d'un bloc quand il se termine. Remplace `@lifetime(() => condition)` de
v0.4 : on garde l'idée d'une fin de vie *métier* (une connexion, une
session, un document ouvert), mais elle devient décidable.

```amalgame
public static void OnConnect(WsConn ws) {
    @lifetime(ws) let history = new List<string>()
    while (!ws.IsClosed()) {
        @lifetime(.loop) let msg = ws.ReceiveText()
        history.Add(msg)            // (phase 6 : objet propriétaire)
    }
}   // fin du handler de ws → la région de history est libérée
```

**Quand l'objet « se termine »** (v0.5, du plus simple au plus riche) :

1. **Local ou paramètre** : à la fin de la portée où il est déclaré
   (le handler pour `ws` ci-dessus).
2. **Ressource `using`** : au `Dispose()` / `Close()` émis par `using`.
3. **Objet long** (session gardée au GC, entre requêtes) : quand il
   implémente `IDisposable` et qu'on appelle `Dispose()`. Le runtime
   tient une table *objet → région* ; `Dispose()` libère la région.
   Un objet sans `Dispose()` ne peut pas servir de propriétaire :
   **AMM012**.

`@lifetime(session)` remplace `@lifetime(.session)` de v0.4 : la session
est un objet comme un autre.

### 3.4 Régions inférées et blocs

| Portée | Ouverte par | Libérée |
|--------|-------------|---------|
| **Bloc** | `region { ... }` | à l'accolade fermante |
| **Itération** | `@lifetime(.loop)`, ou inférée dans une boucle d'une méthode `@amm` (§5) | à chaque tour |
| **Requête** | le framework (Mosaic) autour du handler, ou `@lifetime(.request)` | à la fin de la réponse |

```amalgame
@amm
namespace App.Handlers

public class Notes {
    // Les allocations de ce handler qui ne lui survivent pas vont dans
    // la région de la requête, ouverte et libérée par le serveur ; le
    // reste au GC (phase 5 : amm-phase5.md). Rien à écrire.
    public static HttpResponse Get(HttpRequest req) {
        let id   = req.Param("id")
        let note = Db.QueryOne("select * from note where id = $1", id)
        let body = Json.Encode(note)          // chaînes temporaires : région
        return HttpResponse.Json(body)        // sérialisée avant la libération
    }
}
```

### 3.5 `region { }` explicite

Pour un traitement lourd hors serveur (import de fichier, batch) :

```amalgame
for line in File.ReadLines(path) {
    region {
        let row = Csv.Parse(line)    // tout ce qui est alloué ici
        total = total + row.Amount   // est libéré à l'accolade
    }
}
```

### 3.6 `persist(...)` — l'échappatoire

Une valeur qui doit survivre à sa région est allouée hors région :

```amalgame
public static HttpResponse Login(HttpRequest req) {
    let user = Auth.Check(req)                  // région de la requête
    Sessions.Put(token, persist(new Profile(user.Name)))   // au GC : survit
    return HttpResponse.Ok()
}
```

`persist(expr)` évalue `expr` avec l'allocation redirigée vers le GC.
Une valeur déjà construite en région ne peut pas en sortir : il faut
l'allouer avec `persist(...)` ou hors de la région. La copie profonde
`x.copy()` n'est pas générée (décision de la phase 5) ; amc refuse
`x.copy()` sur une valeur de région avec un message clair.

---

## 4. Toutes les balises

### 4.1 Gardées en v0.5

| Balise | Rôle | Où |
|--------|------|----|
| `@amm` / `@gc` | Mode mémoire d'un fichier (et `[memory] mode` pour le projet) | en tête de fichier |
| `@lifetime(...)` | **Quand** libérer : `.call`, `.loop`, `.request`, `.app`, `objet` | devant un `let` / `var` |
| `region { }` | Région de bloc explicite | bloc |
| `persist(expr)` | Allouer `expr` au GC (sortir d'une région) | expression |
| `.copy()` | *Non générée (décision de la phase 5)* : amc refuse `x.copy()` sur une valeur de région et propose `persist(...)` | expression |
| `@unsafe { }` | FFI : pointeurs C bruts, aucun contrôle AMM | bloc |

### 4.2 Optionnelles : aider le contrôle d'échappement

Le contrôle est conservateur (§6). Quand il ne peut pas conclure (une
méthode utilisateur qui range son argument, une interface), l'allocation
va au GC et le gain est perdu. Deux balises de **paramètre** permettent
de le dire au compilateur, sans rien changer pour l'appelant :

| Balise | Sens | Effet |
|--------|------|-------|
| `@borrow` | La méthode lit le paramètre et ne le garde pas | L'argument peut rester en région |
| `@stores` | La méthode garde le paramètre (champ, collection, cache) | L'argument doit être long : **AMM003** à l'appel s'il vient d'une région plus courte |

```amalgame
public class Index {
    public void Add(@stores Note n) { this.Items.Add(n) }
    public int  Score(@borrow Note n) { return n.Title.Length() }
}
```

Le compilateur **vérifie** ces balises contre le corps de la méthode :
`@borrow` sur un paramètre qui est stocké donne **AMM013**. Sans
balise, le comportement par défaut reste correct (au pire, du GC).
Venues du design embarqué (`amc-embedded.md`, §6.4).

### 4.3 Fusionnées, supprimées, reportées

| Balise v0.4 | Statut v0.5 | Remplacée par |
|-------------|-------------|---------------|
| `@lifetime(.static)` | Fusionnée | `@lifetime(.app)` |
| `@lifetime(.session)` | Remplacée | `@lifetime(session)` (objet propriétaire) |
| `@lifetime(() => condition)` | Supprimée | `@lifetime(objet)` |
| Move implicite (`let b = a`) | Supprimé | Contrôle d'échappement |
| `shared` / `weak` | Reportées (§11) | GC pour les données longues partagées |
| `Container<@lifetime(...) T>` | Supprimée | `T` suit la région de son conteneur ; `persist` à l'insertion si besoin |
| `int[1024]` / `int[n]` (tableaux pile / région) | Reportée | Analyse d'échappement vers la pile (§5) |

---

## 5. Ce que le compilateur infère

Dans un fichier `@amm`, pour chaque allocation (`new`, littéral de
liste, concaténation, boxing générique, appel runtime qui alloue) :

| Situation | Décision |
|-----------|----------|
| Valeur locale qui ne sort pas de la méthode, taille fixe et petite | **Pile C** (analyse d'échappement) |
| Valeur qui ne sort pas de la région courante | **Région courante** |
| Valeur retournée par une méthode appelée *depuis* la région | **Région de l'appelant** (même région) |
| Valeur stockée dans un champ d'un objet GC, une statique, une collection GC | **GC** si le compilateur le voit à l'allocation ; sinon **erreur AMM003** au stockage |
| Doute (appel indirect, interface, réflexion) | **GC** |

L'analyse est intra-procédurale d'abord, puis inter-procédurale sur les
méthodes du même module (résumés « ce paramètre s'échappe / ne
s'échappe pas »), avec un marqueur `visiting` pour la récursion
mutuelle (suppose « s'échappe » par sécurité).

---

## 6. Contrôle d'échappement

Généralisation du contrôle *arena ↛ persistent* de l'embarqué
(`typechecker.am`, §6.4) : on connaît l'**origine** d'une valeur
(région ou GC) et la **destination** d'un stockage. Erreur seulement
quand les deux sont connues et incompatibles.

```amalgame
@amm
public class Handlers {
    private static Cache: Map<string, Note>

    public static HttpResponse Get(HttpRequest req) {
        let note = new Note(req.Param("id"))
        Handlers.Cache.Set(note.Id, note)
        // ❌ AMM003 : valeur de la région de la requête stockée dans
        //    une statique ; elle serait libérée à la fin de la requête.
        //    → let note = persist(new Note(req.Param("id")))
        return HttpResponse.Ok()
    }
}
```

Destinations « longues » contrôlées : champ statique, champ d'un objet
GC, collection GC, capture par une lambda qui survit à la région,
envoi vers un autre thread / canal, `return` hors de la région de bloc.

### 6.1 État d'implémentation (phase 3, en cours)

Implémenté pour les blocs `region { }` explicites et les déclarations
`@lifetime(.call | .loop | .request | .app) let|var` sur cible hébergée
(`typechecker.am`, méthodes `Amm*` ; `@lifetime` est analysé par le
parseur depuis la phase 3) : niveaux de région, destinations,
règles d'appel et décisions phase 3 dans `amm-escape.md`. Dans une région
explicite, le doute donne une erreur (la valeur ne peut pas être
redirigée vers le GC sans que le développeur le dise). Codes émis :
AMM003, AMM004, AMM010, AMM011. Mode rapport `AMC_AMM_CHECK_REPORT=1`
(analyse de tout le code comme s'il était `@amm`, sans échec du build,
`amm-escape.md` §6). Pas encore : `@lifetime(objet)` (refusé avec un
message, phase 6), région de requête implicite des fichiers `@amm`
(au-delà du modèle du mode rapport).

---

## 7. Runtime

### 7.1 Allocation

Une région hébergée est une liste de blocs (16 Kio par défaut depuis la phase 4) avec un
pointeur d'allocation (*bump*). Allouer = avancer le pointeur ; libérer
la région = remettre le pointeur au début et rendre les blocs au pool.
Les régions de requête viennent d'un **pool par worker** : aucun appel
système en régime établi.

Le code généré d'un fichier `@amm` alloue via une macro dédiée
(`AMC_ALLOC`) qui teste la région courante ; le code `@gc` et les `.o`
existants continuent d'appeler `GC_MALLOC` : ils restent corrects (leurs
allocations vont simplement au GC).

### 7.2 Cohabitation avec Boehm

- Les blocs de région sont alloués **non collectables mais parcourus**
  (`GC_MALLOC_UNCOLLECTABLE`) : un objet GC référencé seulement depuis
  une région reste vivant.
- Le sens inverse (un objet GC qui pointe dans une région) est
  **interdit par le contrôle d'échappement** (§6).
- À la libération, les blocs sont remis à zéro avant d'être rendus au
  pool, pour ne pas garder d'objets GC vivants par de vieux pointeurs.

### 7.3 Exceptions et `defer`

Une région de bloc ou de requête est libérée sur toutes les sorties, y
compris une exception : `amc` émet le même mécanisme que `defer` /
`using` (déjà implémenté).

---

## 8. Concurrence, async, génériques, lambdas, interfaces

| Sujet | Règle |
|-------|-------|
| **Async / fibres** | La région de requête appartient à la **requête** (la fibre), pas au thread : elle suit les `await`. Le pointeur « région courante » est sauvegardé et restauré au changement de fibre. |
| **Threads** | Une valeur de région ne passe pas à un autre thread (`Thread.Spawn`, canal, file) : **AMM011**. Un thread lancé depuis une requête a sa propre région, ou le GC. |
| **Génériques** | Les objets boxés (`AMALGAME_BOX`) créés dans une méthode `@amm` vont dans la région courante, avec les mêmes règles d'échappement. Pas d'annotation de lifetime sur `T`. |
| **Lambdas** | Une lambda qui capture une valeur de région ne peut pas survivre à la région (stockée, retournée, passée à un thread) : **AMM010**. Une lambda appelée pendant la région (callback, `Select`, `Where`) est libre. |
| **Interfaces** | Un appel via interface est opaque : ses arguments de région sont supposés s'échapper **seulement** si l'implémentation n'est pas connue ; dans ce cas l'allocation de l'argument va au GC (§5, « doute »). |
| **FFI** | `@unsafe` inchangé : pointeurs C bruts hors AMM, aucun contrôle, conversion explicite pour en sortir (**AMM009**). |

---

## 9. Erreurs de compilation

| Code | Message | Solution |
|------|---------|----------|
| `AMM003` | `region value escapes into long-lived state` | `persist(...)` à l'allocation, ou allouer hors de la région (au GC) |
| `AMM004` | `region value used after its region ended` | Sortir la valeur avec `persist`, ou élargir le `region {}` |
| `AMM009` | `unsafe value cannot escape unsafe block` | `.fromPtr()` |
| `AMM010` | `lambda capturing a region value outlives the region` | Ne capturer que des valeurs allouées avec `persist(...)` ou hors de la région, ou ne pas stocker la lambda |
| `AMM011` | `region value sent to another thread` | `persist(...)`, ou allouer hors de la région (au GC) |
| `AMM012` | `@lifetime owner must be a local, a parameter, a using resource or IDisposable` | Choisir un propriétaire qui a une fin connue |
| `AMM013` | `@borrow parameter is stored` | Remplacer par `@stores`, ou ne pas stocker |

Réservés à la phase *ownership* (§11), non utilisés en v0.5 :
`AMM001` (move), `AMM002` (shared), `AMM005` / `AMM006` (weak).
Supprimés : `AMM007` / `AMM008` (lifetime lambda).

Émis depuis la phase 3 (blocs `region { }` hébergés) : AMM003 (aussi pour
`persist(x)` sur une valeur déjà en région : mettre `persist` sur
l'allocation elle-même), AMM004
(`return`, variable externe, `throw` d'une valeur de région), AMM010,
AMM011. Format : `AMMxxx: <valeur> is allocated in the region {} opened
at line N but escapes into <destination>; ... Fix: ...`
(`amm-escape.md` §3).

---

## 10. Garanties (v0.5)

- ✅ (phase 3, `region { }` hébergé) aucune valeur allouée dans un
  `region { }` n'est rangée dans un état qui lui survit, si le code hors
  programme respecte la liste « lecture seule » et hors `@c` / FFI
  (`amm-escape.md` §4). Depuis la phase 4, ces valeurs sont réellement
  allouées en région dans un fichier `@amm` (`amm-phase4.md`).
- ✅ (phase 5) `@lifetime(.call / .loop / .request)` à l'exécution et
  région de requête implicite pour les méthodes et lambdas d'un fichier
  `@amm` : seules les valeurs dont le contrôle prouve qu'elles ne
  survivent pas à l'appel y sont allouées, le reste va au GC
  (`amm-phase5.md`). Pas encore : objet propriétaire (phase 6),
  `.copy()` (non générée, décision de la phase 5).
- 🎯 Objectif v0.5 : aucun accès à une valeur de région libérée **quand le contrôle
  d'échappement accepte le programme** (hors `@unsafe` et FFI).
- ✅ Aucun changement de comportement pour le code `@gc`.
- ✅ Libération déterministe des régions, y compris sur exception.
- ✅ Moins de travail pour le GC : seules les données longues y vont.
- ⚠️ Le GC existe toujours : pauses réduites, pas supprimées.
- ⚠️ Le contrôle est conservateur : certaines allocations qui pourraient
  aller en région restent au GC.

---

## 11. Phases ultérieures (optionnelles)

| Sujet | Condition pour le lancer |
|-------|--------------------------|
| `@lifetime(objet)` pour des objets longs entre requêtes (sessions) | Une application réelle avec un état de session volumineux ; v0.5 couvre d'abord locaux, paramètres et `using` |
| Inférence automatique de `@borrow` / `@stores` | Les annotations manuelles s'avèrent fréquentes dans le code réel |
| `shared` / `weak` (ref-count) | Des données longues partagées qui pèsent sur le GC malgré les régions |
| Mode « sans GC » par fichier | Les mesures montrent que le GC résiduel est négligeable |

---

## 12. Critères de réussite (mesurés, pas promis)

Mesurés sur le serveur de référence (`benchmarks`, routes lecture et
écriture), avant / après :

| Mesure | Avant (pile v0.9.2) | Objectif |
|--------|---------------------|----------|
| Part des allocations d'une requête mortes à la fin de la requête | **100 %** des objets et des octets (lecture et écriture) ; rien ne survit à la requête depuis les correctifs v0.9.2 (étape 0 : 95,7 % / 93,9 %) (`amm-measure.md` §6) | > 90 % : atteint |
| Allocations GC par requête | 62 (lecture), 132 (écriture) (étape 0 : 69 / 148) | < 10 |
| Temps CPU dans le GC | collectes 0,9 % (lecture) / 3,2 % (écriture) ; tout le chemin `GC_malloc*` 6,3 % / 12,2 % ; pauses 2,2 à 2,9 ms, environ 4 collectes par seconde en pleine charge | chemin d'allocation < 2 %, plus de pauses sur le chemin chaud |
| Débit (req/s) et p99 (un worker, `wrk -t4 -c128`) | lecture 21 300 req/s, p99 10 ms ; écriture 4 380 req/s, p99 46 ms (bruit d'un run à l'autre : ±7 %) | meilleurs, à publier dans `benchmarks` |
| RSS sous charge longue (10 min, ~1 800 req/s, 80 % lecture / 20 % écriture) | **21,3 Mo, plat** du début à la fin ; non rendu après la charge (étape 0 : 16,9 Mo, plat) | stable |

L'étape 0 (mesure) décide du lancement : si la part d'allocations
mortes en fin de requête est faible, on analyse d'abord ce qui
s'échappe avant de coder les régions.
