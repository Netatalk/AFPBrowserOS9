# AFP Browser - Bonjour AFP Server Browser for the Mac OS 9 Chooser

<img width="472" height="318" alt="image" src="https://github.com/user-attachments/assets/1fa74187-dc38-423b-ac47-ae0fe261c69b" />

## About AFP Browser

AFP Browser is a Chooser extension for Mac OS 9. It finds AFP file servers
that advertise `_afpovertcp._tcp` with Bonjour (DNS-SD) on the local network,
such as [Netatalk](https://netatalk.io/) servers and Macs with file sharing
on, and lists them in the Chooser. **Connect** hands the selected server to
AppleShare Client over TCP/IP, which then handles login and shows the
server's volumes.

AppleShare on Mac OS 9 predates Bonjour, so its Chooser panel does not see
servers that advertise only with Bonjour, as current Netatalk and macOS
servers do. AFP Browser finds them without AppleTalk and without typing an
address.

AFP Browser is part of the Netatalk project.

## Requirements

* A PowerPC Mac with Mac OS 9.0 or later and Open Transport TCP/IP
* AppleShare Client 3.7.2 or later, to connect
* A network that carries multicast between the Mac and the servers

AppleTalk may be active or inactive.

## Installing

Download a release and copy `AFP Browser` into the System Folder's
**Extensions** folder, from the disk image or from `AFP Browser.bin` decoded
with StuffIt Expander. No restart is needed. The release's
[Read Me](dist/read-me.txt) covers installation, use, and troubleshooting.


1. Close the Chooser.
2. Decode `AFP Browser.bin` from MacBinary, or copy `AFP Browser` from
   the release's disk image. ***Note:*** Do this on a Mac OS 9 system, not on a modern computer. The file must have its resource fork, type, and creator.
3. Put `AFP Browser` in the System Folder's **Extensions** folder. No restart
   is needed: it has no startup code and loads only while selected in the
   Chooser.
4. Open the Chooser and select the **AFP Browser** icon.

To uninstall, close the Chooser and drag `AFP Browser` out of the
Extensions folder.

## Building

AFP Browser is built with the [Retro68](https://github.com/autc04/Retro68)
cross compilers and Apple's MPW Universal Interfaces 3.4.
See [development environment](docs/development-environment.md)
for the setup, and then run:

```sh
git submodule update --init
sh scripts/build.sh
```

## Documentation

* [Chooser extension design](docs/chooser-extension.md): binaries, bridge
  ABI, resources, lifetime, and connecting
* [Platform contract](docs/platform-contract.md): supported systems and the
  evidence behind the design
* [Diagnostics](docs/diagnostics.md): the bridge test application
* [Development environment](docs/development-environment.md)
* [Release process](docs/releasing.md)

## License

AFP Browser's own code is released under the [BSD 3-Clause License](LICENSE).

The discovery bridge links Apple's mDNSResponder-108.6 from the
[Netatalk mDNSResponder fork](https://github.com/Netatalk/mDNSResponder),
pinned as the `submodules/mDNSResponder` submodule. Most of it is under the
Apple Public Source License 2.0, and its DNS-SD client library under a BSD
license. The [third-party notices](dist/notices.txt) list every license
that applies to the built extension.
