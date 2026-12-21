# Contributing

Thanks for your interest in Amalgame.

## External contributions are paused

Amalgame is currently developed solely by Bastien Mouget. To keep
the project's direction tight while it's still finding its shape,
**outside pull requests are not being accepted at this time**.

Concretely, that means:

- PRs from forks will be closed without review.
- Feature requests filed as issues will be read but probably not
  prioritised against the public roadmap.
- The repository is kept public so anyone can read the source,
  fork it under the Apache-2.0 licence, and use Amalgame in their
  own projects.

This is a *current* policy, not a permanent one. The author may
reopen contributions later — most likely once the language
reaches feature stability and the contribution surface is easier
to scope (governance, code review bandwidth, testing
infrastructure all need to scale together). When that changes,
this file will be updated and an issue announcing the policy
shift will be pinned to the repository.

## What you *can* do

- **Use the language.** Build something with it. The strongest
  signal of interest is real-world usage.
- **Open a bug report** if you hit a clear-cut bug (`amc`
  crashes, generated C doesn't compile, a documented feature
  doesn't work). Use the issue tracker — bug reports are
  welcome even while contributions are paused.
- **Report security problems privately**, as described in
  [SECURITY.md](SECURITY.md) — never in a public issue.
- **Fork it.** Apache-2.0 lets you make your own derivative; the
  only ask is the NOTICE preservation per the licence text.
- **Tell the author.** If you'd like to be notified when
  contributions reopen, watch the repository or follow releases.

The rest of this file describes how the project is built, tested and
released. It applies to the maintainer today, to anyone working on a
fork, and to contributors once contributions reopen.

---

## Build from source

Requirements: `gcc` (or `clang`), `bash`, and the
Boehm GC development files:

| Platform        | Install                                              |
| --------------- | ---------------------------------------------------- |
| Debian / Ubuntu | `sudo apt install gcc libgc-dev`                      |
| macOS           | `brew install bdw-gc`                                 |
| Windows         | MSYS2 **UCRT64** shell: `pacman -S mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-gc` |

amc is written in Amalgame, so building it needs an existing amc.
The repository carries one as C source in `snapshot/amc_lib.c`:

```bash
# 1. Bootstrap compiler from the tracked snapshot (one gcc call)
gcc -O2 -Iruntime snapshot/amc_lib.c -lgc -lm -o snapshot/amc
#    (Windows / MSYS2: add -lz -lws2_32)

# 2. Self-host: compile src/*.am with the snapshot, then with itself
./build_amc.sh          # ~10 s, produces ./amc and lib/libamalgame.a

./amc --version
```

`build_amc.sh` uses `./amc` if present, otherwise `./snapshot/amc`.

### Bootstrap gotcha

If the bootstrap compiler is too old for the current sources, the build
fails with errors such as:

```
gen_test.c: fatal error: Amalgame_Math.h: No such file or directory
```

The old binary still emits `#include` lines for runtime headers that
have since been removed. Do **not** try to restore deleted headers from
git history. Instead:

1. take a recent release binary (from the
   [releases page](https://github.com/amalgame-lang/Amalgame/releases),
   or an installed `~/.local/bin/amc` / `/usr/local/bin/amc`);
2. copy it over `./amc`;
3. run `./build_amc.sh`;
4. refresh the snapshot so the next build doesn't hit the same wall:
   ```bash
   ./tools/save-snapshot.sh
   git add snapshot/ && git commit -m "chore: refresh snapshot to vX.Y.Z"
   ```

See [`snapshot/INFO.md`](snapshot/INFO.md) for the snapshot's provenance.

## Run the tests

```bash
./tests/run_all_tests.sh        # full suite (wraps `amc test ./tests/`)
tools/golden-c/golden-c.sh      # generated-C regression guard
```

- `tests/run_all_tests.sh` runs the test bundles under `tests/`
  (formatter, `amc new` scaffolders, stdlib, and the core bundle that
  covers lexer, parser, code generator, LSP and DAP). Integration
  inputs live in `tests/samples/`. CI runs it on every push and pull
  request (Linux x86_64 and ARM64; smoke builds on macOS and Windows).
- `tools/golden-c/golden-c.sh` compares the C that amc emits for a
  curated set of samples with committed goldens and fails on any byte
  difference. It is **not** part of the full suite: run it after every
  change to the code generator. After an intentional change, review the
  diff, then `tools/golden-c/golden-c.sh --update` and commit the new
  goldens with the change. See
  [`tools/golden-c/README.md`](tools/golden-c/README.md).

Read [`docs/VERSIONING.md`](docs/VERSIONING.md) before touching
`runtime/` headers or the C declarations amc emits: precompiled package
objects are not versioned, so existing C declarations must never
change; only additive changes are allowed.

## Where things live

| Stage / area        | Path                                                   |
| ------------------- | ------------------------------------------------------ |
| Lexer               | `src/lexer/lexer.am`, `src/lexer/token.am`             |
| Parser and AST      | `src/parser/parser.am`, `src/parser/ast.am`            |
| Name resolver       | `src/resolver/resolver.am`, `src/resolver/symbol.am`   |
| Type checker        | `src/typechecker.am`                                   |
| C code generator    | `src/generator/c_gen.am`                               |
| Diagnostics         | `src/diagnostics.am`                                   |
| CLI entry point     | `src/main.am`, `src/argparser.am`                      |
| Package manager     | `src/add_cmd.am`, `src/package_registry.am`            |
| Formatter / linter  | `src/formatter/formatter.am`, `src/linter.am`          |
| LSP / debugger      | `src/lsp.am`, `src/dap.am`, `src/dap/`                 |
| Bundled stdlib      | `src/stdlib/*.am` (precompiled into `lib/libamalgame.a` by `tools/build-stdlib.sh`) |
| C runtime headers   | `runtime/`                                             |
| Self-hosted C bundle | `src/amc_lib.c` (generated by `build_amc.sh`)         |
| Installers          | `install/` (`install.sh`, `windows/`, `homebrew/`)     |
| Release automation  | `tools/release.sh`, `.github/workflows/release.yml`    |

[`docs/guide/07-internals.md`](docs/guide/07-internals.md) explains the
compiler pipeline in more detail.

## Branches, commits and pull requests

- `main` carries release tags only; `develop` is the integration
  branch and pull requests target it.
- Work on a topic branch: `feat/<name>`, `fix/<name>`, `docs/<name>`, …
- Commit messages follow the
  [Conventional Commits](https://www.conventionalcommits.org/) style
  used in the history:

  ```
  feat(lang): using and defer, and a correct try/finally
  fix(cgen): keep types through obj.Field.Get(k) chains and field aliases
  docs(stdlib): SQLite/PostgreSQL binding, transactions and typed result sets
  test(golden-c): accept the unhandled-exception guard in main()
  chore(golden-c): refresh goldens to the current develop output
  ci: remove auto-close-external-prs workflow
  release: v0.8.98
  ```

  Types in use: `feat`, `fix`, `docs`, `test`, `chore`, `ci`,
  `release`. The scope names the area (`lang`, `cgen`, `cli`,
  `package`, `stdlib`, `windows`, …). Write the summary in English, in
  the imperative or as a short description of the result.
- User-visible changes get an entry in [`CHANGELOG.md`](CHANGELOG.md).

## Releasing amc

`tools/release.sh <X.Y.Z>` bumps the version (the single source of truth
is `PackageRegistry.AmcVersion()` in `src/package_registry.am`), builds,
tests, saves a snapshot, and walks `release/vX.Y.Z` → `develop` → `main`
→ tag `vX.Y.Z`. The tag triggers
[`.github/workflows/release.yml`](.github/workflows/release.yml), which
builds the Linux, macOS and Windows archives and the Windows installer,
and publishes the GitHub release with checksums and an SBOM.

### SBOM

[`tools/sbom/sbom.sh`](tools/sbom/sbom.sh) writes a
[CycloneDX 1.5](https://cyclonedx.org/docs/1.5/json/) JSON listing the C
libraries that the release archives bundle (Windows: MSYS2 DLLs, bdwgc,
the winlibs GCC toolchain, OpenSSL and zlib in the installer) or link
from the user's system (Linux/macOS: libgc). It needs only bash and
standard tools, builds nothing and runs in about a second. The release
workflow runs it in the `publish` job and attaches
`amalgame-<version>.cdx.json` to the release. To run it by hand:

```bash
tools/sbom/sbom.sh -o amalgame.cdx.json          # versions from this machine
tools/sbom/sbom.sh --scan ~/.amalgame/packages   # also list what installed
                                                 # packages vendor or link
                                                 # (SQLite, libpq, …)
tools/sbom/sbom.sh --help
```

## Releasing a package

Packages live in their own repositories (`amalgame-lang/amalgame-*`)
and are listed in
[`amalgame-lang/packages-index`](https://github.com/amalgame-lang/packages-index).

1. In the package's `amalgame.toml`, bump `version` and update
   `description` to match the release. Check
   `required-amalgame` still matches the oldest amc the package works
   with.
2. Commit, then tag and push: `git tag vX.Y.Z && git push origin vX.Y.Z`.
   The tag must be `vMAJOR.MINOR.PATCH`.
3. Wait for the package's own CI to pass on the tag.
4. Open a pull request on `amalgame-lang/packages-index` that appends a
   `[[version]]` entry to `packages.toml`:

   ```toml
   [[version]]
   package           = "<shortname>"
   tag               = "vX.Y.Z"
   required-amalgame = ">=0.8.40"
   ```

   `tools/register-package.sh <shortname> vX.Y.Z` does this for you: it
   checks that the tag exists and that CI passed, then opens the PR. A
   brand-new package also needs a `[[package]]` entry, added by hand the
   first time.

Package C headers follow the same rule as the runtime: existing
declarations never change between tags (see
[`docs/VERSIONING.md`](docs/VERSIONING.md)).

## Good first issues

Issues suitable for a first contribution carry the
[`good first issue`](https://github.com/amalgame-lang/Amalgame/labels/good%20first%20issue)
label. While outside pull requests are paused (see the top of this
file), they are a good way to learn the code base on a fork, and the
first place to look once contributions reopen.
