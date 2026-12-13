# Releasing AFP Browser

`scripts/build.sh` builds the release package with every build, in
`build/afp-browser/release`. A release is that package, built from a clean
tree at a tagged commit.

## Version

[`VERSION`](../VERSION) is the only place the version is set. It holds
`MAJOR.MINOR.PATCH`, optionally followed by a prerelease stage and number:
`d` (development), `a` (alpha), `b` (beta), or `fc` (final candidate), as
in `1.1.0b2`. The 'vers' resource limits MINOR and PATCH to one digit.

[`scripts/version.py`](../scripts/version.py) checks the format and writes
'vers' 1 and 2 for Rez. Finder's **Get Info** shows 'vers' 1: the version
and the copyright line. The build passes the version on to the Read Me,
the package names, and the `RDEV` check.

## Package contents

`afp-browser-VERSION.zip` holds one folder, `afp-browser-VERSION`:

| File | Contents |
| --- | --- |
| `afp-browser-VERSION.dsk` | An HFS image named **AFP Browser VERSION** with the extension and three SimpleText documents |
| `AFP Browser.bin` | The extension as MacBinary, for StuffIt Expander |
| `README.txt`, `LICENSE.txt`, `APSL-2.0.txt` | The three documents as UTF-8 text |

The diagnostic application is a test tool and is not in the package.

The documents on the image are Mac OS Roman with CR line ends, type
`TEXT` and creator `ttxt`, under 32 KB each so SimpleText opens them.
[`scripts/package.py`](../scripts/package.py) makes both copies:

| On the image | Source |
| --- | --- |
| **Read Me** | [`dist/read-me.txt`](../dist/read-me.txt): requirements, installation, use, troubleshooting, license, and source locations. Paragraphs are unwrapped on the image so SimpleText wraps them. |
| **License** | [`LICENSE`](../LICENSE), then [`dist/notices.txt`](../dist/notices.txt), the notices for the third-party code in the binaries |
| **Apple Public Source License** | `APPLE_LICENSE` from the mDNSResponder submodule |

`@VERSION@`, `@MDNS_COMMIT@`, and `@SOURCE_URL@` in the sources are
replaced at build time. `SOURCE_URL` is set at the top of
`scripts/build.sh`.

## Licenses and notices

The `RDEV` combines code under several licenses:

| Code | License | What the package does for it |
| --- | --- | --- |
| AFP Browser (`src/`) | BSD-3-Clause | **License** |
| mDNSResponder core, Mac OS 9 platform layer, DNS-SD client shim | APSL 2.0 | Apple's notices in **License**, the full text in **Apple Public Source License**, and a source notice in the binary and the Read Me (APSL §2.3) |
| mDNSResponder `dnssd_clientlib.c`, `dns_sd.h` | BSD-3-Clause (Apple) | Apple's notice in **License** |
| newlib `memcmp`, `memcpy`, `memmove`, `memset`, `strlen`, `strncmp` (PowerPC) | Red Hat's newlib license (BSD-3-Clause) | notice in **License** |
| newlib 68K `memcpy`, `memset`, `strlen` | mocom software's notice; W. Eric Norum's code | notices in **License** |
| Retro68 `libretro` | GPL 3 with the GCC Runtime Library Exception | none required; listed in **License** |

The APSL §2.3 source notice says where the APSL source is: the Netatalk
mDNSResponder fork at the pinned submodule commit. It is in `'TEXT'`
-4070 in the resource fork, with the commit, and in a string in the bridge
PEF ([`bridge.c`](../src/bridge/bridge.c)). `scripts/macbinary.py
check-rdev` fails the build if either is missing, if the resource names
another commit, or if 'vers' does not match `VERSION`.

The bridge also links Open Transport's static client glue from the
developer's MPW libraries (`OpenTransportExtnPPC.o`) and import stubs for
the system libraries it calls.

When a new build links more library code, update `dist/notices.txt`. The
functions linked from a library show up when the defined symbols of
`build/ppc/bridge/libAFPBridge.so` and `build/m68k/pack/PACK.flt.gdb` are
compared with those of the library.

## Making a release

1. Update [`VERSION`](../VERSION).
2. If the mDNSResponder submodule moved, check that the commit is pushed
   to <https://github.com/Netatalk/mDNSResponder>: the source notice
   points there.
3. Run `sh scripts/build.sh` on a clean checkout with the submodule at
   its pinned commit. Every check must pass.
4. On a Mac OS 9 system, open the release image. Check that **Read Me**
   and **License** open in SimpleText, that **Get Info** on
   `AFP Browser` shows the version, and that the extension installs and
   lists servers as the Read Me describes.
5. Tag the commit in Netatalk's style, with the dots replaced by dashes
   (`afp-browser-1-0-0` for 1.0.0), and attach `afp-browser-VERSION.zip`
   to the release.
