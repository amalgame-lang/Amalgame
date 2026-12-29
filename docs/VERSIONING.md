# Versioning and compatibility

Amalgame follows `MAJOR.MINOR.PATCH` version numbers, but it is still
**pre-1.0**. This page says what may change between releases today,
which rules are already enforced, and what 1.0 is planned to mean.

The compiler version lives in one place: `PackageRegistry.AmcVersion()`
in [`src/package_registry.am`](../src/package_registry.am)
(`amc --version` prints it). Every release is a `vX.Y.Z` tag on `main`,
built by [`.github/workflows/release.yml`](../.github/workflows/release.yml)
and described in [`CHANGELOG.md`](../CHANGELOG.md).

## What a 0.x release may change

While the major version is 0, the usual semver promise does not hold
in full:

- **Language syntax and semantics** may change in a minor release
  (`0.8.x` → `0.9.0`) and, in practice, patch releases of the 0.8
  series also add features. Breaking changes are listed in the
  changelog under `Changed` / `Removed`.
- **The standard library surface** (the `Amalgame.*` namespaces shipped
  with amc) may gain classes and methods in any release. Removing or
  renaming a public method is a breaking change and follows the
  deprecation policy below.
- **The `amc` command line** (subcommands, flags, `amalgame.toml` keys)
  follows the same rule: additions any time, removals only after
  deprecation.
- **Generated C** is an implementation detail. Its exact text may
  change in any release, **except for the C declarations described in
  the next section**.

## The C compatibility rule (enforced today)

Packages can be precompiled. `amc package add` compiles a package's C
sources and its Amalgame facade once and caches the result in the
package directory:

```
<pkgDir>/build/<os>-<arch>/        e.g. linux-x86_64, macos-arm64, windows-x86_64
    <class>-<source>.o
    libamalgame-pkg-<class>.a
```

(see `PackageRegistry.PrecompileCacheDir` in
[`src/package_registry.am`](../src/package_registry.am)).

**This cache is keyed by the amc version** (since v0.9.6, #761):
`amc package add` / `amc package update` write the version of the amc
that produced the objects to `<pkgDir>/build/<os>-<arch>/amc-version`,
and `amc build` / `amc test` link the cached objects only when that
stamp matches the running amc (`PackageRegistry.PrecompileCacheCurrent`).
Otherwise the package is compiled into temporary objects whose names
carry the amc version (`amc-pkg-<version>-…` under the temp directory),
reused only while they are newer than the amc binary, the package
sources and the project's `amalgame.lock`. An upgraded amc therefore
never links objects that an older amc produced.

The C declarations must still stay stable between 0.x releases,
because packages are written against them: package C sources, `@c`
blocks and stub headers call runtime functions and the names amc emits
for Amalgame code directly, and a package tag must keep building with
every amc its `required-amalgame` range accepts. So, between any two
0.x releases:

- The **C declarations in `runtime/` headers** (`_runtime.h`,
  `Amalgame_*.h`) must not change: no change to a function signature,
  to a struct or typedef layout, to a macro that expands into calls, and
  no removal or renaming of a symbol.
- The **C declarations amc emits for Amalgame code** (class structs,
  constructor / method names and signatures, name mangling,
  boxing conventions) must stay link-compatible with what earlier
  releases emitted. Example: erased generics for user classes keep a single C
  layout per generic class precisely so that older precompiled objects
  still link.
- The same holds for the **C headers of official packages**: a new
  package tag may add functions, never change existing ones.
- **Only additive changes are allowed**: a new function, a new header, a
  new field appended in a way that existing code never reads, a new
  macro.

When an incompatible change is truly needed, it must be announced as a
breaking change: the version stamp keeps stale objects out of the link,
but it does not fix package sources that use the old declarations.
Until a versioned C ABI exists (see 1.0 below), treat it as forbidden.

### How it is checked

- [`tools/golden-c/golden-c.sh`](../tools/golden-c/golden-c.sh)
  compiles a curated set of samples (`tools/golden-c/samples.txt`) and
  fails on **any** byte difference with the committed C in
  `tools/golden-c/golden/`. A drift in emitted declarations therefore
  shows up as a diff that must be reviewed; goldens are refreshed with
  `--update` only after an intentional, compatible change. Run it after
  every change to the code generator (it is not part of
  `tests/run_all_tests.sh`).
- Changes to `runtime/` headers are reviewed by hand against this rule.

## Deprecation policy

Policy from now on (pre-1.0 included):

1. A feature to be removed (syntax, stdlib method, CLI flag,
   `amalgame.toml` key) is first **marked deprecated**: an entry in the
   `CHANGELOG.md` section of the release that deprecates it, and a
   **compiler warning** when it is used. For stdlib methods, the
   `@deprecated` decorator already exists; it makes the C compiler warn
   at each call site.
2. It stays available, with the warning, for **at least one minor
   release** (deprecated in `0.N.x`, removed in `0.(N+1).0` at the
   earliest).
3. Its removal is listed under `Removed` in the changelog of the release
   that removes it, with the replacement to use.

The C compatibility rule above is not subject to deprecation: existing
C declarations do not get removed during 0.x.

## Packages

A package declares the compiler versions it supports with
`required-amalgame` in its `amalgame.toml` (for example `">=0.8.40"`).
The package index records it for every tag, so `amc package search`,
`amc package versions` and `amc package add` only pick tags compatible
with the installed amc.

## Planned for 1.0

These are **plans**, not commitments with a date. 1.0 is planned once:

- the **syntax is stable**: no breaking change without a new major
  version;
- the **standard library surface is stable** and documented, with the
  deprecation policy above applied to every change;
- packages have a **versioned C ABI**: packages declare the ABI version
  they are written against, so an incompatible runtime change is
  reported when a package is added instead of failing at compile or
  link time (precompiled objects are already tied to the amc version,
  see above);
- a **published benchmark** tracks compiler and runtime performance
  release over release;
- the **security process** in [`SECURITY.md`](../SECURITY.md) has been
  in place and used, with SBOMs attached to every release.

After 1.0, semver applies in full: breaking changes only in a new major
version.
