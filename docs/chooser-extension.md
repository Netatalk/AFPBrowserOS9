# AFP Browser Chooser extension

AFP Browser ships as one Chooser extension file, `AFP Browser`, of type
`RDEV`. Its resource fork holds a classic 68K Chooser package. Its data fork
holds a PowerPC Code Fragment Manager (CFM) fragment, the *discovery bridge*,
which contains the DNS-SD code. The package loads the bridge from its own file
and calls it through Mixed Mode. See the [platform contract](platform-contract.md)
for why the project uses this design, and
[development environment](development-environment.md) for how to build it.

## Binaries and build paths

| Binary | Code | Source | Toolchain and interfaces | Output | Shipped as |
| --- | --- | --- | --- | --- | --- |
| Chooser package | 68K, flat code | `src/pack` | Retro68 GCC, Multiversal; `--mac-flat`, `-ffixed-a5` | `build/m68k/pack/PACK.flt` | `PACK` -4096, after the 16-byte Chooser header |
| Discovery bridge | PowerPC CFM fragment | `src/bridge` + `submodules/mDNSResponder` | Retro68 GCC, Universal Interfaces 3.4; MakePEF, then CFM hook and export-hash fixes | `build/ppc/bridge/AFPBridge.pef` | the `RDEV` data fork |
| Diagnostics | PowerPC application | `src/diag` | Retro68 GCC, Universal Interfaces 3.4 | `build/afp-browser/AFP Browser Diagnostics.bin` | test tool; not shipped; see [Diagnostics](diagnostics.md) |
| Extension file | — | `src/rsrc` | Retro68 Rez | `build/afp-browser/AFP Browser.bin` (and `.dsk`) | MacBinary / HFS image, in the [release package](releasing.md) |

The bridge's own sources are `bridge.c` (the exports and the Mac OS
platform hooks), `browse.c` (the browse controller), `resolve.c` (the
resolve controller), `service_table.c` (the notifier queue and service
table), `mac_roman.c`, `mdns_verify.c`, and `mdns_resolve.c`. The last two
reconfirm cached browse answers and resolve a service. They are built
with mDNS's prefix because they use mDNS core structures.

The package's sources are `pack.c` (the Chooser entry point), `session.c`
(the bridge, the browse, and the list), `connect.c` (resolving with a
progress dialog, mounting, and error alerts), and `afpx_record.c` (the
AppleShare mount record). The bridge compiles the fork's mDNS core, Mac OS 9 platform layer, and DNS-SD
client shim into the fragment. It uses the fork's `prefix.h` for Apple's
sources, and the fork's `set_cfm_hooks.py` sets the fragment's init and term
vectors to `mDNS_CFMInit` and `mDNS_CFMTerm`. The link exports only the seven
ABI entry points in `src/bridge/exports.txt`. The link uses `-bnogc` so that
`mDNS_CFMTerm` survives; the termination vector is its only reference.

## Bridge ABI

[`src/common/afp_bridge.h`](../src/common/afp_bridge.h) defines the ABI, `AFP_BRIDGE_ABI_VERSION`.

| Export | Parameters | Purpose |
| --- | --- | --- |
| `AFPBridgeStartBrowse` | ABI version | Browse `_afpovertcp._tcp` in `local.` on all interfaces; clear the table |
| `AFPBridgeSnapshot` | info, services, capacity | Apply queued browse events, keep the table consistent, then copy it |
| `AFPBridgeStartResolve` | service id | Begin resolving one current service; cancels any running resolve |
| `AFPBridgePollResolve` | result | Apply queued browse events; `kAFPBridgePending` until the resolve finishes |
| `AFPBridgeCancelResolve` | — | Abandon a running resolve and forget a finished one |
| `AFPBridgeStopBrowse` | — | Cancel any resolve and stop browsing; no callbacks follow |
| `AFPBridgeVerify` | — | Ask every listed service to answer again; drop those that do not |

* **Calling convention.** Each export returns an `int32_t` and takes only 32-bit
  parameters. The 68K package calls them through routine descriptors built
  with `AFP_BRIDGE_PROCINFO(n)`: `kPascalStackBased` with four-byte
  parameters and result. Call only at foreground time, one call at a time.
* **Layout.** Structures use fixed-width fields at naturally aligned offsets,
  so 68K and PowerPC compilers produce the same layout.
  `AFP_BRIDGE_CHECK_LAYOUT()` checks the sizes and offsets on the 68K side,
  the PowerPC side, and the host.
* **Ownership.** The caller owns every buffer, and the bridge never keeps a
  pointer after the call returns.
* **Identity.** A service's identity is its instance name, type, domain, and
  interface index. The bridge assigns each new identity a nonzero
  `service_id` and never reuses it while the fragment is loaded. The Chooser
  stores the selected service, not its row, so a reordered or expired row
  cannot select another server. `display_name` is the instance name
  converted from UTF-8 to Mac OS Roman, with `?` for unmappable characters.
  `name` keeps the UTF-8 bytes for identity.
* **Interfaces.** The browse uses interface index 0, all interfaces. The
  Mac OS 9 platform layer registers one interface, Open Transport's default
  IPv4 interface. The DNS-SD shim reports index 0 for every service, so
  in practice the identity is the name and domain.
* **Duplicate names.** mDNS keeps instance names unique on a link, so two
  entries never share an identity; a repeated add is ignored. Two different
  names can still convert to the same Mac OS Roman text, for example names
  that differ only in emoji. The later entry's display name then gets a
  suffix, ` (2)`, ` (3)`, and so on, shortening the name if needed to stay
  within 63 characters. The suffix stays for the entry's lifetime.
* **Bounds.** The table holds 32 services and the notifier queue 64 events.
  Strings are at most 63 bytes, the DNS label limit. Overflow never writes
  out of bounds. The table and queue respond as follows.

  | Condition | Behavior |
  | --- | --- |
  | Queue overflow | The callback counts the lost event and sets `kAFPBridgeEventsLost`. The next foreground call resyncs. |
  | Table full | The add is refused and `kAFPBridgeTableFull` set. When an entry later goes, the next call resyncs so the refused service can appear. |
  | Service removal | The entry goes at the next drain, and the list changes at the next fill or **Refresh**. |
  | Address change | The next call resyncs. Services on the new network keep their ids if mDNS reports them again. |
  | No IPv4 address | `OTInetGetInterfaceInfo` fails or returns 0. The table is emptied and `kAFPBridgeNetworkDown` set; the browse keeps running. When an address returns, the bridge resyncs. |
  | Restart fails | `kAFPBridgeNotBrowsing` is set and each later call retries. Entries not confirmed within the window are dropped. |

  A *resync* stops the browse, marks every entry stale, and starts the
  browse again. mDNS answers a new browse from its cache, so services that
  are still present are reported again and keep their entries and ids.
  Entries not reported again within `AFP_BRIDGE_RESYNC_TICKS` (two seconds)
  are dropped. `kAFPBridgeResyncing` is set during that window. The low byte
  of the flags is history, kept until the browse stops. The bridge recovers
  from each of those conditions itself, so they are for diagnostics.
* **Network checks.** mDNS handles sleep and TCP/IP reconfiguration itself.
  Open Transport closes its endpoint, mDNS purges its cache, and it reopens
  the endpoint when the stack reloads. While the endpoint is closed,
  mDNS's timer does not run, so purged services are not reported as removed.
  For that reason the bridge also checks the address at every foreground
  call.
* **Stale services.** A server that stops advertising sends an mDNS
  goodbye. mDNS then removes its record after one second, and the browse
  reports the removal. A server that vanishes without a goodbye stays in
  mDNS's cache until its PTR record's TTL runs out, often 75 minutes. That
  happens after a crash, a pulled cable, or a lost multicast packet.
  mDNSResponder 108's `DNSServiceReconfirmRecord` does nothing, and
  `mDNS_ReconfirmByValue` takes at least 15 seconds. `AFPBridgeVerify`
  therefore ages each cached `_afpovertcp._tcp.local.` PTR record itself,
  as `mDNS_Reconfirm_internal` does, so that it expires in
  `AFP_BRIDGE_VERIFY_TICKS` (2.5 seconds). mDNS then sends its four
  refresh queries, 0.5 seconds apart, without the record as a known
  answer. A live server answers, and mDNS restores the full TTL. A record
  nobody answers expires, and the browse reports its removal.
  `kAFPBridgeVerifying` stays set until every aged record has been
  answered or removed, at most `AFP_BRIDGE_VERIFY_MAX_TICKS` (3 seconds).
  The bridge checks for that before draining the queue. mDNS posts a
  removal in the same notifier pass that drops the record, so the drain
  sees every removal that ended the verification.
* **Notifier safety.** DNS-SD browse callbacks run at Open Transport notifier
  time. They only copy the event into a single-producer, single-consumer
  ring, with no allocation or Toolbox calls. Foreground calls drain the
  ring. A resync resets the ring only between stopping one browse and
  starting the next, when no callback can run.
* **Resolution.** A resolve looks up the service's SRV record, then an
  IPv4 address for its target. mDNSResponder 108's resolvers do not fit:
  `DNSServiceResolve` and `mDNS_StartResolveService` both wait for a TXT
  record as well, keep only the last address record received, and report
  at Open Transport notifier time. `mdns_resolve.c` instead starts plain SRV
  and A questions whose callbacks do nothing, so that mDNS sends queries.
  Each `AFPBridgePollResolve` then reads the answers from mDNS's cache
  under mDNS's lock, at foreground time. No resolve code runs at notifier
  time, and an answer already in the cache, as is usual after a browse,
  completes the resolve at the first poll. Cancelling stops both questions
  under mDNS's lock, so nothing refers to them afterwards.

  | Outcome | Status |
  | --- | --- |
  | SRV and A records found | `kAFPBridgeNoErr`: the SRV target, its port, and one IPv4 address. Of several addresses, the bridge prefers one on this Mac's subnet (from `OTInetGetInterfaceInfo`), then one outside 169.254/16, and ignores 0.0.0.0 and 127/8. |
  | The service leaves the table, or the network goes down | `kAFPBridgeErrNoSuchService` (-66004), at the next poll |
  | No SRV answer within `AFP_BRIDGE_RESOLVE_TICKS` (6 seconds) | `kAFPBridgeErrTimeout` (-66007) |
  | An SRV answer but no A record in that time, as for an IPv6-only server | `kAFPBridgeErrNoIPv4` (-66006) |

  The SRV record with the lowest priority wins; a record with port 0 is
  ignored. mDNS on Mac OS 9 has no unicast DNS servers configured, so an
  SRV target outside `local.` does not resolve and ends in
  `kAFPBridgeErrNoIPv4`. Netatalk and macOS advertise `.local.` targets.
* **Status.** Results are `0`, `kAFPBridgePending` (1), the bridge's own
  errors -66001 to -66007, or Mac OS and DNS-SD errors passed through.
  `kAFPBridgeErrUnimplemented` (-66005) is no longer returned.

`src/bridge/service_table_test.c`, `src/bridge/browse_test.c`, and
`src/bridge/resolve_test.c` test the table and the two controllers on the
build host, with fake DNS-SD, mDNS cache, network, and tick hooks.
`src/pack/afpx_record_test.c` tests the mount record against TN1111's
example. `scripts/build.sh` runs all four.

## The `RDEV` file

| Item | Value |
| --- | --- |
| File type / creator | `RDEV` / `AFBR`, with the Finder's `hasBundle` flag set |
| `PACK` -4096 | `600E 0001 'PACK' F000 0001` + flags `0C02B800` + flat code; locked, purgeable |
| Package flags | bit 27 left button, 26 right button, 17 `chooserInitMsg`, 15 `fillListMsg`, 13 `selectMsg`, 12 `deselectMsg`, 11 `terminateMsg`. Bit 31 (AppleTalk device) is clear, so the icon stays available with AppleTalk inactive. |
| `STR ` -4091 | list label **AFP Servers** |
| `STR ` -4093 / -4092 | left button **Connect**, right button **Refresh** |
| `DLOG`/`DITL` -4080 | Connect's progress dialog: **Looking up "*server*"…** with **Cancel** |
| `ALRT`/`DITL` -4079 | Connect's error alert: a message (`^0`) and an error code line (`^1`) |
| `STR#` -4080 | Connect's eight messages, in which the package replaces `^0` with the server's name |
| Icon | `ICN#` and `ics#` 128: a server with broadcast arcs, from `src/rsrc/icon.txt`, bound by `BNDL` 128 / `FREF` 128 / owner `AFBR` 0 |
| Version | `vers` 1 and 2, generated from [`VERSION`](../VERSION) by `scripts/version.py`; see [Releasing](releasing.md#version) |
| `TEXT` -4070 | the Apple Public Source License's source notice, with the pinned mDNSResponder commit; the bridge PEF carries the same notice |
| `cfrg` | None. The package loads the data fork by file spec. A `cfrg` would also let the Code Fragment Manager offer the extension as a shared library. |

`scripts/macbinary.py check-rdev` verifies each row of this table during the build.

## Session lifetime

1. **Load.** On `chooserInitMsg`, or the first `fillListMsg`, the package
   finds its own file. The Chooser makes the selected extension the current
   resource file, so `CurResFile`, `PBGetFCBInfo`, and `FSMakeFSSpec` locate
   it. The package confirms that the file is an `RDEV`/`AFBR`. If the
   current resource file is some other file, loading waits for the next
   message. The package calls `GetDiskFragment` on the whole data fork with
   `kLoadNewCopy`. CFM then runs `mDNS_CFMInit`, which initializes mDNS in
   the system heap and opens its Open Transport endpoints. The package looks
   up the seven exports, builds their routine descriptors, and starts the
   browse.
2. **List.** On the first `fillListMsg`, the package polls the bridge every
   six ticks with a watch cursor. It stops when services are listed and
   none has changed for 20 ticks, when 90 ticks have passed since the browse
   started, or when the network is down. Stopping at the first reply would
   miss servers that answer a few milliseconds later. The package sorts the
   services with `IUMagString`, the system script's sort order, and fills
   column 0 with their display names. A status row replaces the list if the
   bridge failed to load (see below) or if TCP/IP has no address
   (**TCP/IP is not available**). With no servers found the list is empty,
   like the AppleShare list.
3. **Buttons and selection.** `selectMsg` copies the selected service into
   the session; `deselectMsg` clears it when the row is that service or out
   of range. Neither calls the List Manager. `selectMsg` returns `paramErr`
   for a status row, which keeps it unselected (Inside Macintosh IV-218).
   **Refresh** calls `AFPBridgeVerify` and polls with a watch cursor
   until verification ends. That takes about half a second when every
   server answers, and up to three seconds when one does not. Refresh then
   copies the snapshot into the list. It never mounts anything.

   The Chooser highlights **Connect** only while a row is selected (Inside
   Macintosh V-430), and it tracks the selection from the user's clicks: it
   does not see the package's own `LDelRow` and `LSetSelect` calls. The
   package therefore changes the list as little as it can. A refill that
   finds the same services in the same order leaves the list alone. A
   refill that changes the rows looks up the selected service by id and
   selects its new row with `LSetSelect`, or forgets it if it is gone, and
   draws the list at once rather than waiting for an update event: after
   **Connect**, the alert that follows takes the Chooser's update event
   without drawing, which left a removed row visible around the alert. A
   `fillListMsg` from the Chooser rewrites the list with nothing selected,
   because the Chooser sends it for a list it considers new.

   In step 3, **Connect** refilled the list and beeped, and on hardware a
   server could then stay listed with **Connect** dimmed even after
   **Refresh**. The likely cause is that rewriting the list and selecting
   the row again left the row highlighted where the Chooser counted no
   selection. Clicking a highlighted row changes nothing for the Chooser,
   so **Connect** stayed dimmed until another row or an empty part of the
   list was clicked. **Connect** no longer refills the list, and **Refresh**
   leaves an unchanged list alone. The [step 4 runtime
   validation](#step-4-runtime-validation) checks this.
4. **Connect.** See [Connecting](#connecting).
5. **Unload.** On `terminateMsg`, the package stops the browse with
   `DNSServiceRefDeallocate`, so no callback can follow, and stops any
   resolve's mDNS questions. It disposes of the
   routine descriptors and closes the connection; CFM then runs
   `mDNS_CFMTerm`, which calls `mDNS_Close`. Finally the package frees its
   Retro68 globals.

The session state is held in package globals. Retro68 keeps them in the
locked `PACK` resource and a block allocated at first use. The design
assumes the Chooser keeps that resource loaded from selection until
`terminateMsg`; the runtime validation below checks this. Every message
handler restores the current resource file, graphics port, and default
directory before returning.

## Connecting

**Connect**, or a double-click on a row, runs `ConnectService` in
[`connect.c`](../src/pack/connect.c) for the selected service:

1. **AppleShare Client.** Gestalt `'afps'` must report version 7
   (`gestaltAFPClient3_7_2`) or later, the first with TCP/IP mounting from
   a record (see the [platform contract](platform-contract.md)).
2. **Resolve.** `AFPBridgeStartResolve` checks that the service is still in
   the bridge's table. The package polls for up to 20 ticks with a watch
   cursor, which is enough for an answer from mDNS's cache. If the resolve
   is still running, it shows the progress dialog **Looking up
   "*server*"…** with **Cancel**. The dialog's `ModalDialog` filter polls
   the bridge every three ticks. **Cancel**, Escape, and Command-period
   cancel the resolve; Return and Enter do nothing. The bridge ends every
   resolve within `AFP_BRIDGE_RESOLVE_TICKS`, and the filter gives up two
   seconds after that if it somehow does not.
3. **Mount.** The package builds an `AFPXVolMountInfo` record
   ([`afpx_record.c`](../src/pack/afpx_record.c), Apple TN1111): the
   server's display name cut to 31 characters, the IPv4 address and SRV
   port as the alternate-address tag, `uamType` 3, interactive mounting,
   and empty volume, user, and password strings. `PBVolumeMount` then shows
   AppleShare Client's login dialog and volume list. AppleShare handles
   guest and registered-user login, passwords, and volume choice; AFP
   Browser never sees credentials. The package saves the graphics port,
   the current resource file, and A5 before the call and restores them
   after it.
4. **Result.** `ConnectReport` shows an alert unless the result needs
   none. The list is refilled first when the service has gone.

| Result | Alert |
| --- | --- |
| `noErr` | none: the volume is on the desktop. The package does not use the returned vRefNum, which AppleShare leaves invalid for a volume that was already mounted. |
| `userCanceledErr` (-128) | none: the user cancelled the progress dialog or one of AppleShare's dialogs |
| `afpAlreadyMounted` (-5062) | none |
| AppleShare Client missing or older than 3.7.2 | **AFP Browser needs AppleShare Client 3.7.2 or later…** |
| `kAFPBridgeErrNoSuchService` | **The file server "*x*" is no longer available.** The row is gone. |
| `kAFPBridgeErrTimeout`, `afpNoServer` (-5016) | **The file server "*x*" did not respond.** |
| `kAFPBridgeErrNoIPv4` | **The file server "*x*" has no IPv4 address…** |
| `afpBadVersNum` (-5003) | **…uses a version of AFP that this Mac does not support.** |
| `afpBadUAM` (-5002) | **…offers no login method that this Mac supports.** |
| any other error | **Could not connect to the file server "*x*".** |

Alerts for AppleShare's errors also show **Error code:** and the number.
AppleShare reports some failures in its own dialogs, for example a wrong
password at its login dialog. If it also returns an error afterwards, the
user sees two alerts. The step 4 runtime validation records which errors
AppleShare reports itself.

## Load failure behavior

The package always returns `noErr` to the Chooser. If any step of the load
fails, it skips the rest. The list then shows a single row with the
problem and its error number:

| Row | Cause |
| --- | --- |
| `Requires a PowerPC Mac` | a 68K Mac; the bridge needs CFM on PowerPC |
| `Cannot find the AFP Browser file` *err* | the extension's file could not be found from the current resource file; `-43` if it was not the `RDEV` even at `fillListMsg` |
| `Open Transport is not installed -2804` | `cfragNoLibraryErr`: Open Transport or another imported library is missing |
| `TCP/IP is not available -2821` | `cfragInitFunctionErr`: `mDNS_CFMInit` failed, for example without usable TCP/IP |
| `Not enough memory` *err* | `cfragNoPrivateMemErr` (-2809), `cfragNoClientMemErr` (-2810), or `memFullErr` (-108) |
| `AFP Browser is damaged` *err* | the data fork is missing or damaged, does not match this package (a missing export), or has another ABI version (-66001) |
| `Could not search the network` *err* | DNS-SD could not start the browse, or the bridge rejected a snapshot or verification |

`TCP/IP is not available` without a number is the normal row for a
running bridge while this Mac has no IPv4 address.
