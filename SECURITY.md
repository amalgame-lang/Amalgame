# Security policy

## Reporting a vulnerability

Please **do not open a public issue** for a security problem.

Report it privately through GitHub:

1. Go to the repository's **Security** tab:
   <https://github.com/amalgame-lang/Amalgame/security>
2. Click **Report a vulnerability** (GitHub private vulnerability
   reporting). This opens a draft security advisory that only you and
   the maintainers can see.

If the issue is in an official package (a repository under
[`amalgame-lang`](https://github.com/amalgame-lang)), you can report it
on that package's repository the same way, or on this one if you are
not sure where the bug lives.

A useful report contains:

- the affected component and version (`amc --version`, package tag);
- the operating system and architecture;
- a minimal reproduction (an `.am` file, a package manifest, a command);
- what an attacker gains (code execution, file write outside the
  project, credential leak, denial of service, ...).

## Scope

In scope:

- **`amc`**, the compiler and its subcommands (`build`, `run`, `test`,
  `package`, `lsp`, `dap`, `fmt`, the LLM helpers, telemetry);
- the **C runtime** shipped with amc (`runtime/` headers and the
  precompiled `libamalgame.a`) and the C code amc generates from it;
- the **installers**: `install/install.sh`, `install/windows/install.ps1`,
  the Windows `.msi`, the release archives and the toolchain bundled in
  them;
- the **official packages** hosted under the `amalgame-lang`
  organization and the package index (`amalgame-lang/packages-index`).

Out of scope: third-party packages listed in the index but hosted
elsewhere (report to their authors), and bugs in your own programs
that do not come from amc or the runtime.

## Supported versions

Amalgame is pre-1.0. Security fixes go into the **latest 0.9.x
release** only; older releases are not patched. Upgrade with your
installer or from the
[releases page](https://github.com/amalgame-lang/Amalgame/releases).

| Version         | Supported |
| --------------- | --------- |
| latest 0.9.x    | yes       |
| older releases  | no        |

## What to expect

- **Acknowledgement within 7 days.** This is a target, not a
  contractual guarantee: Amalgame is maintained by a single person.
- An assessment of the report, then a fix or a mitigation in a new
  release. You are kept informed in the advisory thread and credited
  in the advisory unless you ask not to be.
- Please give a reasonable delay before any public disclosure, so a
  fixed release can ship first.

## How fixes are announced

- a **GitHub release** whose notes mention the fix
  ([releases](https://github.com/amalgame-lang/Amalgame/releases));
- a **GitHub security advisory** on the affected repository
  ([advisories](https://github.com/amalgame-lang/Amalgame/security/advisories)),
  with the affected and fixed versions;
- an entry in [`CHANGELOG.md`](CHANGELOG.md).

Each release also ships a CycloneDX SBOM
(`amalgame-<version>.cdx.json`) listing the C libraries that the
release archives bundle or link against; see
[`tools/sbom/sbom.sh`](tools/sbom/sbom.sh).
