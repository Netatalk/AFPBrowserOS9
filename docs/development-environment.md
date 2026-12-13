# Retro Mac development environment

This project builds on a modern host, but the binaries run on Mac OS 9.
The build uses the [Retro68](https://github.com/autc04/Retro68) cross compilers
together with Apple's Macintosh Programmer's Workshop (MPW) Universal Interfaces 3.4.

The MPW headers and libraries must be sourced by the reader from a private copy
or a public archive. The Retro68 project distributes free replacements for many of
Apple's headers, but notably not for Open Transport at the time of writing.

## Build Retro68

Clone Retro68 next to this repository and initialize its submodules:

```sh
git clone --recurse-submodules https://github.com/autc04/Retro68 ../Retro68
```

The scripts use `../Retro68` by default, relative to this repository. If the
checkout is elsewhere, set `RETRO68_SOURCE_DIR` to its path when running
`build-retro68.sh`, `import-mpw-interfaces.sh`, and `select-interfaces.sh`.
Retro68 needs CMake, Ninja, GMP, MPFR, MPC, Boost, Bison 3, flex, texinfo,
Ruby, and a C/C++ host compiler. On Homebrew hosts, the build wrapper finds
the keg-only Bison, m4, and texinfo tools under the installed Homebrew prefix.

From the AFP Browser repository root:

```sh
./scripts/build-retro68.sh > build/retro68-build.log 2>&1
```

This builds **68K and classic PowerPC** with Multiversal Interfaces, disables
Carbon, and uses four jobs. It installs into `build/retro68/toolchain` without
changing the Retro68 source tree. The wrapper refuses to run again if a
toolchain directory already exists, because Retro68's fresh-build script would
delete that directory. Inspect the log before any rebuild or cleanup.

**Verified:** the build completed on this host. Both installed GCC drivers report
version 16.1.0, and `./scripts/check-retro68.sh` built a standalone C application
for each architecture. Its outputs are MacBinary files under
`build/retro68-check/{m68k,powerpc}/AFPToolchainProbe.bin`. The check also
compiles a small resource file with Retro68's Rez. Run it again after
toolchain changes:

```sh
./scripts/check-retro68.sh
```

After a successful build, use the toolchain for the current shell:

```sh
export PATH="$PWD/build/retro68/toolchain/bin:$PATH"
m68k-apple-macos-gcc -dumpmachine
powerpc-apple-macos-gcc -dumpmachine
```

The expected machine names are `m68k-apple-macos` and
`powerpc-apple-macos`. The installed CMake toolchain files are under
`build/retro68/toolchain/m68k-apple-macos/cmake/` and
`build/retro68/toolchain/powerpc-apple-macos/cmake/`. Use separate CMake build
directories for the two architectures.

## Source layout

| Path | Contents |
| --- | --- |
| `src/pack` | Classic 68K Chooser package (`PACK` -4096): message handling, bridge loading, Mixed Mode calls, Connect and the AppleShare mount record |
| `src/bridge` | PowerPC CFM discovery bridge: the `AFPBridge*` exports, the browse and resolve controllers, the bounded service table, Mac OS Roman conversion |
| `src/common` | [`afp_bridge.h`](../src/common/afp_bridge.h), the versioned bridge ABI shared by both sides |
| `src/rsrc` | `RDEV` resources and the editable icon art |
| `src/diag` | PowerPC diagnostic application that exercises the bridge; see [Diagnostics](diagnostics.md) |
| `submodules/mDNSResponder` | The maintainer's mDNSResponder fork, pinned as a submodule |
| `dist` | The release's Read Me and third-party notices; see [Releasing](releasing.md) |
| `VERSION` | The release version, the only place it is set |

The [Chooser extension design](chooser-extension.md) describes the binaries and
the ABI between them.

## mDNSResponder submodule

The fork at <https://github.com/Netatalk/mDNSResponder> is pinned at
`submodules/mDNSResponder`, tracking branch `retro68-macos9-cfm`,
which adds the Retro68 build system (`mDNSMacOS9/retro68`) directly on top of Apple's
`mDNSResponder-108.6` release from the Mac OS X 10.4 Tiger era, the last version that supported Mac OS 9.

```sh
git submodule update --init
```

To move the pin, update the submodule checkout, rebuild, and commit the new
gitlink. `scripts/extract-mdns.sh` exports Apple's unmodified revision into
`build/` for comparison.

## MPW Universal Interfaces

Each developer supplies their own copy of MPW. Apple's headers and libraries
are never committed to this repository.

The verified build uses MPW Shell 3.5 with Apple Universal Interfaces 3.4. The
import needs these C headers: `OpenTransport.h`, `OpenTptInternet.h`,
`OpenTptClient.h`, and `CodeFragments.h`. It also needs these PowerPC
libraries, with the shared libraries' resource forks intact: `InterfaceLib`,
`OpenTransportLib`, `OpenTptInternetLib`, `OpenTransportExtnPPC.o`,
`TextCommon`, `UnicodeConverter`, and `OpenTransportAppPPC.o`.

Import them once per toolchain build, pointing at the folder that contains
`Interfaces&Libraries`:

```sh
MPW_GM_ROOT=/path/to/MPW-GM sh scripts/import-mpw-interfaces.sh
```

The script converts the interfaces into the ignored
`build/retro68/toolchain/universal` tree and logs to
`build/retro68/mpw-interfaces-import.log`. It then selects the project's
**mixed** interface configuration.

## Mixed interfaces

AFP Browser builds 68K code against Retro68's Multiversal Interfaces and
PowerPC code against Universal Interfaces 3.4. Multiversal lacks Open
Transport, which the bridge needs. Retro68 normally links one interface set
for both targets, so `scripts/select-interfaces.sh` links them separately and
rebuilds the PowerPC `libretrocrt` against the Universal headers:

```sh
bash scripts/select-interfaces.sh mixed        # what the build expects
bash scripts/select-interfaces.sh multiversal  # Retro68's original state
```

The 68K runtime stays on Multiversal in both modes, so its verified Chooser
setup is unchanged. While switching, Retro68's helpers print a failed
`strings.h` copy and an existing `fenv.h` link. These messages are harmless:
Retro68's own switches print them too. The PowerPC runtime rebuild is logged
to `build/retro68/retrocrt-ppc.log`.

## Build

```sh
sh scripts/build.sh
```

The script refuses to run without the submodule or the mixed interfaces. It
runs these steps:

1. Builds and runs the host unit tests: the bridge's service table and
   Mac OS Roman conversion, its browse and resolve controllers, and the
   package's AppleShare mount record.
2. Configures `src/` with the 68K toolchain in `build/m68k` and builds
   `PACK.flt`.
3. Configures `src/` with the PowerPC toolchain in `build/ppc`. This builds
   the bridge, `AFPBridge.pef`, and the diagnostic application. The bridge's
   PEF gets its CFM init/term vectors set and its export hash table rebuilt.
   `scripts/check-pef.py` then confirms that exactly the ABI exports listed in `src/bridge/exports.txt` are
   present and reachable the way CFM looks them up.
4. Packages and verifies the results in `build/afp-browser`:
   * `AFP Browser.bin`: the `RDEV` as MacBinary. Its resource fork holds the
     `PACK` and resources; its data fork holds the bridge PEF.
     `scripts/macbinary.py` sets `hasBundle` and checks every resource.
   * `AFP Browser Diagnostics.bin`: the diagnostic application.
   * `AFP Browser.dsk`: an HFS image containing both, for emulators.
5. Builds the release package, `release/afp-browser-VERSION.zip`: an HFS
   image with the extension, **Read Me**, **License**, and **Apple Public
   Source License**, plus `AFP Browser.bin` and the documents as text. See
   [Releasing](releasing.md).

**Verified on this host:** a clean `scripts/build.sh` after a fresh
`import-mpw-interfaces.sh`, with every check above passing. AFP Browser's
own sources build with `-Werror`. The remaining compiler warnings all come
from Apple's mDNS sources.
