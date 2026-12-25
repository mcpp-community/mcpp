# AUR packaging

Arch Linux packaging for mcpp: three packages, one wrapper and one per-user home.

| Package | What it installs | Published by |
| --- | --- | --- |
| [`mcpp-bin`](mcpp-bin/) | the prebuilt release: the openkal bundle [`install.sh`](../../install.sh) downloads | `aur-publish.yml` |
| [`mcpp-m`](mcpp-m/) | a release built from its source archive by the release's steps, with the mcpp the release pins | `aur-publish.yml` |
| [`mcpp-git`](mcpp-git/) | the git master, bootstrapped with `mcpp-bin` | by hand |

The three conflict with each other. Architectures: `x86_64`, `aarch64`. The names are not `mcpp`
because `extra/mcpp`, Matsui's C preprocessor, holds that name and `/usr/bin/mcpp`; these packages
install the `mcpp` command there and conflict with it.

## The installed files

mcpp writes its registry, caches and toolchains into `MCPP_HOME`, which cannot lie under a root-owned
prefix, and it takes `MCPP_HOME` from the directory it is installed in. So the tree is read-only
under `/opt/mcpp` and the command on `PATH` is a wrapper:

| Path | Contents |
| --- | --- |
| `/opt/mcpp/bin/mcpp` | the launcher of the pack |
| `/opt/mcpp/lib/<arch>/mcpp.oke` | mcpp, the ok image of this architecture |
| `/opt/mcpp/libexec/okrun/linux-<arch>/okrun` | the platform's runner for Linux |
| `/usr/bin/mcpp` | `mcpp.sh`: `MCPP_HOME=${MCPP_HOME:-$HOME/.mcpp}`, then the launcher |

## Publication

Each directory is what the AUR repository of the package holds, apart from `.SRCINFO`. The
`PKGBUILD` of `mcpp-bin` and `mcpp-m` is a template:
[`mcpp-community/aur-publish`](https://github.com/mcpp-community/aur-publish) writes `pkgver`,
`_mcppver` and the checksums of the release's assets, builds, installs and checks the package
([`check.sh`](check.sh)), and pushes it. A packaging fix for a released version is made in the
template, as that `pkgver` with a higher `pkgrel`.

[`aur-publish.yml`](../../.github/workflows/aur-publish.yml) runs after `release`, every six hours
and on request:

- A run on request reports the difference and pushes nothing unless `publish` is `true`, or `create`
  for the first publication of a package.
- The other runs publish only while the repository variable `AUR_AUTOPUBLISH` is `true`; unsetting it
  stops them.
- The key is the secret `AUR_SSH_PRIVATE_KEY`: the private half of an SSH key without a passphrase,
  whose public half the AUR account of the packages holds (*My Account > SSH Public Key*).

## Trying a package on Arch

The checksums of a template are written at publication, so a local build takes
`--skipchecksums`:

```sh
cd tools/aur/mcpp-bin && makepkg -si --skipchecksums   # prebuilt
cd tools/aur/mcpp-m   && makepkg -si --skipchecksums   # from source
cd tools/aur/mcpp-git && makepkg -si                   # git master
```
