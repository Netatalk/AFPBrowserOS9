# AFP Browser Diagnostics

`AFP Browser Diagnostics` is a PowerPC test application. It loads the
discovery bridge from the data fork of the `AFP Browser` extension file. It
calls every bridge export and browses the network. It then loads and unloads
the bridge repeatedly to check for memory leaks and stale callbacks. It writes
the results to a text log. It tests the bridge without the Chooser or the 68K
package, so a failure here is in the bridge, mDNS, or Open Transport.

The application is a test tool and is not shipped. Its source is
[`src/diag/diag.c`](../src/diag/diag.c).

## Requirements

* A PowerPC Mac with Mac OS 9.0 or later and Open Transport TCP/IP with an
  address.
* A network that carries LAN multicast, with at least one AFP server
  advertising `_afpovertcp._tcp`. Use two or more to test sorting and
  duplicate names.
* The `AFP Browser` extension file from the same build. The application and
  the bridge must have the same ABI version.

SheepShaver's SLIRP networking does not deliver multicast. In SheepShaver
the application finds no servers and skips the verification check. The load,
export, and load/unload checks are still meaningful there. Test discovery on
real hardware, such as the PowerBook G3 running Mac OS 9.2.2.

## Getting the files onto the Mac

`scripts/build.sh` writes these files to `build/afp-browser/`:

| File | Contents |
| --- | --- |
| `AFP Browser Diagnostics.bin` | the application, as MacBinary |
| `AFP Browser.bin` | the extension, as MacBinary |
| `AFP Browser.dsk` | an HFS disk image that contains both, for emulators |

On real hardware, copy the two `.bin` files over and decode them with
StuffIt Expander or another MacBinary decoder. Both files need their
resource forks, types, and creators. The decoded names must be exactly
`AFP Browser Diagnostics` and `AFP Browser`. In SheepShaver, mount
`AFP Browser.dsk` and copy both files off it.

## Running

1. Close the Chooser. If AFP Browser is selected in the Chooser, the Chooser
   has its own copy of the bridge loaded. Two copies of mDNS running at the
   same time is an untested setup.
2. Put `AFP Browser` in the same folder as `AFP Browser Diagnostics`. If the
   application does not find it there, it uses `AFP Browser` from the System
   Folder's Extensions folder. To test the installed extension, leave it in
   Extensions and keep no copy next to the application.
3. Open `AFP Browser Diagnostics`. It opens no window and has no menus. It
   runs for about 30 seconds, then quits by itself.
4. Open `AFP Browser Diagnostics.log` with SimpleText. The log is at the root
   of the volume that holds the application, not in the application's folder.
   Each run overwrites it. It is written and flushed one line at a time, so
   after a crash it shows how far the run got.

A run takes about:

| Phase | Time |
| --- | --- |
| Browse | 15 seconds |
| Verification (only when servers were found) | 0.5 to 3 seconds |
| Resolving each server | a few ticks to a second each, up to 12 seconds for one that does not answer |
| Three quick start/stop cycles | 1.5 seconds |
| Nine load/unload cycles | 12 seconds |

If the log does not end with a `Diagnostics finished` line, the application
crashed or hung. The last line in the log shows where.

## Reading the log

Each line starts with one of these prefixes:

| Prefix | Meaning |
| --- | --- |
| `ok` | a check passed |
| `FAIL` | a check failed; the last line counts these failures |
| `note` | not a failure, but the run tested less than it should have |
| five spaces | detail for the line above, such as a snapshot or a service |

The run has these steps, in this order:

1. **Header.** The bridge ABI version and the Mac OS version, for example
   `Mac OS 0x0922`.
2. **Loading the bridge.** It loads the bridge with `GetDiskFragment` and
   looks up each of the seven exports with `FindSymbol`. A failure here
   stops the run.

   | Failure | Likely cause |
   | --- | --- |
   | `could not find "AFP Browser" here or in Extensions: -43` | the extension is in neither place, or its name is different |
   | `GetDiskFragment = -2804` | Open Transport or a library the bridge imports is missing |
   | `GetDiskFragment = -2821` | mDNS failed to start, for example without TCP/IP |
   | `GetDiskFragment` with another error | a missing or damaged data fork (it was not decoded from MacBinary), or not enough memory |
   | `FindSymbol(...)` | the extension and the application are from different builds |

3. **Export checks before browsing.** Calls made in the wrong state or with
   bad parameters return the expected errors. A wrong ABI version returns
   `-66001`, and starting a second browse returns `-66002`.
4. **Browse, 15 seconds.** Each time the service table changes, the log
   shows a snapshot:

   ```text
        after 1 s:
        generation 2: 2 of 2 services, address 192.168.0.12, 0 restarts, flags 0x0
        id 1 if 0 "Daniels-MacBook-Pro" in local.
        id 2 if 0 "netatalk" in local.
   ```

   * `address` is this Mac's IPv4 address. It is `0.0.0.0` when
     `network-down` is set.
   * `restarts` counts browse restarts, which the bridge uses to recover
     from lost events, a full table, or a network change. On a quiet network
     it stays 0.
   * The flag names after the hex value are the `kAFPBridge…` flags in
     [`afp_bridge.h`](../src/common/afp_bridge.h). `table-full`,
     `events-lost`, `browse-error`, and `name-too-long` are history: they stay
     set once they happen, and the bridge recovers from each one by itself.
   * `FAIL display name of id N repeats id M` means two rows would show the
     same name. The bridge should have added a `(2)` suffix.

   If no server appears in 15 seconds, the log says
   `note no AFP service seen` and skips verification and resolving
   listed services.
   On hardware, check the server and the network before going on.
5. **Verification.** It calls `AFPBridgeVerify`, which asks mDNS to
   confirm that every listed service is still present. Every advertised
   server is running during the test, so all of them should remain:

   ```text
   ok   verification took 31 ticks; 2 of 2 services remain
   ```

   This fails if a live server is dropped (a false removal), or if
   verification is still running after twice
   `AFP_BRIDGE_VERIFY_MAX_TICKS`. A server that stops advertising during
   the run also causes a failure, so keep the test servers running.
6. **Resolve checks.** It resolves every listed service, as **Connect**
   does, and logs the SRV target, the IPv4 address, and the port:

   ```text
   ok   resolved "netatalk" in 2 ticks: netatalk.local., 192.168.0.20 port 548
   ```

   An answer from mDNS's cache takes a few ticks; one that needs a query
   takes up to about a second. A live server that does not resolve within
   twice `AFP_BRIDGE_RESOLVE_TICKS` is a `FAIL` with the bridge's status,
   such as `-66007` (no answer). An IPv6-only server is logged as a `note`
   with `-66006`, not as a failure. It then starts a resolve and cancels
   it at once, and checks that a bad pointer, an unknown service id
   (`-66004`), and a poll with no resolve (`-66002`) are refused.
7. **Stop and restart.** It stops the browse, then runs three quick
   start/stop cycles, each listed as `ok   cycle N`.
8. **Load/unload cycles.** It loads, browses with, stops, and unloads the
   bridge nine times, as the Chooser does each time AFP Browser is selected.
   Alternate cycles unload before and after replies arrive. The cycles that
   wait for replies also leave a resolve running when they stop the
   browse, which must stop its mDNS questions too. It pauses after
   each unload so that any Open Transport notifier still pending runs with
   the bridge gone; a stale callback crashes here. The first cycle is a
   warm-up, and the next eight are measured:

   ```text
   ok   8 load/unload cycles: app heap 0 bytes lost, system heap 112 bytes lost
   ```

   This fails if the application heap loses more than 2 KB or the system heap
   more than 4 KB. Each cycle's failure is logged as `FAIL load cycle N`
   with the status of each call.
9. **Result.** `Diagnostics finished: 0 failures`.

A passing run has no `FAIL` lines and ends with
`Diagnostics finished: 0 failures`. When reporting a result, include the
whole log and say how many AFP servers were advertised, whether AppleTalk
was active, and which machine and Mac OS version ran the test. Record
hardware results in the [platform contract](platform-contract.md).
