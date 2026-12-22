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
| `@lifetime(() => condition)` | **Supprimé** | Non décidable à la compilation, donc évalué à l'exécution, sans garantie |
| `@lifetime(.request/.session/...)` | `.request` d'abord, `.session` plus tard | `.request` = le cas serveur, borné et fréquent |
| `shared` / `weak` (ref-count) | **Phase ultérieure, optionnelle** | Les données longues et partagées restent au GC |
| Async, threads, interfaces « reportés » | **Traités (§7)** | Sans eux, AMM ne marche pas sur un serveur réel |
| Tableau comparatif d'objectifs | **Remplacé par des mesures (§11)** | Un chiffre mesuré vaut mieux qu'un ✅ |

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
   `persist(...)` ou `.copy()` est l'échappatoire explicite.
4. **Le contrôle est conservateur** : il signale une erreur seulement
   quand il est *sûr* qu'une valeur de région s'échappe. Dans le doute,
   l'allocation va au GC (jamais d'erreur à tort, au pire un gain perdu).
5. **Le GC voit les régions** : une région peut contenir des pointeurs
   vers des objets GC, donc Boehm la parcourt (§6.2).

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

## 3. Régions

### 3.1 Les trois portées

| Portée | Ouverte par | Libérée |
|--------|-------------|---------|
| **Bloc** | `region { ... }` | à l'accolade fermante |
| **Itération** | `for` / `while` dans une méthode `@amm` (inféré, §4) | à chaque tour |
| **Requête** | le framework (Mosaic) autour du handler, ou `@lifetime(.request)` | à la fin de la réponse |

```amalgame
@amm
namespace App.Handlers

public class Notes {
    // Toute allocation de ce handler va dans la région de la requête,
    // ouverte et libérée par Mosaic. Rien à écrire.
    public static HttpResponse Get(HttpRequest req) {
        let id   = req.Param("id")
        let note = Db.QueryOne("select * from note where id = $1", id)
        let body = Json.Encode(note)          // chaînes temporaires : région
        return HttpResponse.Json(body)        // sérialisée avant la libération
    }
}
```

### 3.2 `region { }` explicite

Pour un traitement lourd hors serveur (import de fichier, batch) :

```amalgame
for line in File.ReadLines(path) {
    region {
        let row = Csv.Parse(line)    // tout ce qui est alloué ici
        total = total + row.Amount   // est libéré à l'accolade
    }
}
```

### 3.3 `persist(...)` — l'échappatoire

Une valeur qui doit survivre à sa région est allouée hors région :

```amalgame
public static HttpResponse Login(HttpRequest req) {
    let user = Auth.Check(req)                  // région de la requête
    Sessions.Put(token, persist(user.Profile))  // tas GC : survit
    return HttpResponse.Ok()
}
```

`persist(expr)` évalue `expr` avec l'allocation redirigée vers le GC.
Pour une valeur déjà construite en région : `.copy()` (copie profonde
vers le GC).

---

## 4. Ce que le compilateur infère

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

## 5. Contrôle d'échappement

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
        //    → Handlers.Cache.Set(note.Id, persist(note))  ou  note.copy()
        return HttpResponse.Ok()
    }
}
```

Destinations « longues » contrôlées : champ statique, champ d'un objet
GC, collection GC, capture par une lambda qui survit à la région,
envoi vers un autre thread / canal, `return` hors de la région de bloc.

---

## 6. Runtime

### 6.1 Allocation

Une région hébergée est une liste de blocs (64 KiB par défaut) avec un
pointeur d'allocation (*bump*). Allouer = avancer le pointeur ; libérer
la région = remettre le pointeur au début et rendre les blocs au pool.
Les régions de requête viennent d'un **pool par worker** : aucun appel
système en régime établi.

Le code généré d'un fichier `@amm` alloue via une macro dédiée
(`AMC_ALLOC`) qui teste la région courante ; le code `@gc` et les `.o`
existants continuent d'appeler `GC_MALLOC` : ils restent corrects (leurs
allocations vont simplement au GC).

### 6.2 Cohabitation avec Boehm

- Les blocs de région sont alloués **non collectables mais parcourus**
  (`GC_MALLOC_UNCOLLECTABLE`) : un objet GC référencé seulement depuis
  une région reste vivant.
- Le sens inverse (un objet GC qui pointe dans une région) est
  **interdit par le contrôle d'échappement** (§5).
- À la libération, les blocs sont remis à zéro avant d'être rendus au
  pool, pour ne pas garder d'objets GC vivants par de vieux pointeurs.

### 6.3 Exceptions et `defer`

Une région de bloc ou de requête est libérée sur toutes les sorties, y
compris une exception : `amc` émet le même mécanisme que `defer` /
`using` (déjà implémenté).

---

## 7. Concurrence, async, génériques, lambdas, interfaces

| Sujet | Règle |
|-------|-------|
| **Async / fibres** | La région de requête appartient à la **requête** (la fibre), pas au thread : elle suit les `await`. Le pointeur « région courante » est sauvegardé et restauré au changement de fibre. |
| **Threads** | Une valeur de région ne passe pas à un autre thread (`Thread.Spawn`, canal, file) : **AMM011**. Un thread lancé depuis une requête a sa propre région, ou le GC. |
| **Génériques** | Les objets boxés (`AMALGAME_BOX`) créés dans une méthode `@amm` vont dans la région courante, avec les mêmes règles d'échappement. Pas d'annotation de lifetime sur `T`. |
| **Lambdas** | Une lambda qui capture une valeur de région ne peut pas survivre à la région (stockée, retournée, passée à un thread) : **AMM010**. Une lambda appelée pendant la région (callback, `Select`, `Where`) est libre. |
| **Interfaces** | Un appel via interface est opaque : ses arguments de région sont supposés s'échapper **seulement** si l'implémentation n'est pas connue ; dans ce cas l'allocation de l'argument va au GC (§4, « doute »). |
| **FFI** | `@unsafe` inchangé : pointeurs C bruts hors AMM, aucun contrôle, conversion explicite pour en sortir (**AMM009**). |

---

## 8. Erreurs de compilation

| Code | Message | Solution |
|------|---------|----------|
| `AMM003` | `region value escapes into long-lived state` | `persist(...)` à l'allocation, ou `.copy()` |
| `AMM004` | `region value used after its region ended` | Sortir la valeur avec `persist`, ou élargir le `region {}` |
| `AMM009` | `unsafe value cannot escape unsafe block` | `.fromPtr()` |
| `AMM010` | `lambda capturing a region value outlives the region` | Capturer une copie (`.copy()`), ou ne pas stocker la lambda |
| `AMM011` | `region value sent to another thread` | `persist(...)` ou `.copy()` |

Réservés à la phase *ownership* (§10), non utilisés en v0.5 :
`AMM001` (move), `AMM002` (shared), `AMM005` / `AMM006` (weak).
Supprimés : `AMM007` / `AMM008` (lifetime lambda).

---

## 9. Garanties (v0.5)

- ✅ Aucun accès à une valeur de région libérée **quand le contrôle
  d'échappement accepte le programme** (hors `@unsafe` et FFI).
- ✅ Aucun changement de comportement pour le code `@gc`.
- ✅ Libération déterministe des régions, y compris sur exception.
- ✅ Moins de travail pour le GC : seules les données longues y vont.
- ⚠️ Le GC existe toujours : pauses réduites, pas supprimées.
- ⚠️ Le contrôle est conservateur : certaines allocations qui pourraient
  aller en région restent au GC.

---

## 10. Phases ultérieures (optionnelles)

| Sujet | Condition pour le lancer |
|-------|--------------------------|
| `@lifetime(.session)` | Une application réelle avec un état de session volumineux |
| `shared` / `weak` (ref-count) | Des données longues partagées qui pèsent sur le GC malgré les régions |
| Mode « sans GC » par fichier | Les mesures montrent que le GC résiduel est négligeable |

---

## 11. Critères de réussite (mesurés, pas promis)

Mesurés sur le serveur de référence (`benchmarks`, routes lecture et
écriture), avant / après :

| Mesure | Avant (v0.9.x) | Objectif |
|--------|----------------|----------|
| Part des allocations d'une requête mortes à la fin de la requête | à mesurer (étape 0) | > 90 % pour justifier la région de requête |
| Allocations GC par requête | ~69 | < 10 |
| Temps CPU dans le GC | ~52 % | < 10 % |
| Débit (req/s) et p99 | référence actuelle | meilleurs, à publier dans `benchmarks` |
| RSS sous charge longue | croît (Boehm ne rend pas la mémoire) | stable |

L'étape 0 (mesure) décide du lancement : si la part d'allocations
mortes en fin de requête est faible, on analyse d'abord ce qui
s'échappe avant de coder les régions.
