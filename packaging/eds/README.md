# EDS managed-calendar transport and lifecycle patch

This optional downstream patch confines calendar requests using the
`HyprShelld` authentication method to the HTTPS origin captured when their
EDS session is created. Managed CalDAV backends additionally implement an
acknowledged network pause, credential retirement and source/cache retention.
Other authentication methods retain upstream policy. The patch targets
Evolution Data Server 3.60.2 without changing existing public function signatures
or D-Bus interfaces; it adds an opt-in source property and backend capabilities.

The normal HyprShelld build does **not** install this patch, replace the system
EDS library, change service environments or enable account sharing. Local
Calendard continues to use the distribution EDS package. The shell's native
Accounts bridge and explicit Settings sharing controls require an independently
qualified deployment of this backend contract. The accompanying EDS credential
module only wakes Accountsd; it does not implement backend confinement or replace
these patched services. This directory is a dependency prerequisite, not an
account-sharing installer.

## Source and license

Download the [official EDS 3.60.2 source archive](https://download.gnome.org/sources/evolution-data-server/3.60/evolution-data-server-3.60.2.tar.xz).
Its SHA-256 is
`2084dbdac396371b365d504c1ff45866ba8dca2f1252e5da1d3d9c33abdc1286`.
The verification script checks this exact input before extracting or patching it.

Preserve the archive's original file notices and [COPYING](EDS-COPYING) when
distributing a modified EDS build. These upstream terms cover their respective
code; they do not select a license for the whole HyprShelld project. The six
changed source files are represented in `calendar-origin.patch`.

## Build and verify without installing

Use the upstream native build dependencies, CMake, Ninja, a C++23 compiler,
pkg-config, Python 3, OpenSSL and D-Bus command-line utilities. The probes also
use installed `libedataserver-1.2` and `libecal-2.0` development headers. Choose an output directory that does
not already exist, then run from the HyprShelld source directory:

```sh
bash packaging/eds/build-and-test.sh /path/to/evolution-data-server-3.60.2.tar.xz /tmp/hsd-eds-check
```

This checks the archive, applies the patch, builds private libraries/services
and runs transport and actual CalDAV-backend tests. It starts private EDS
registry/factory processes on an activation-disabled private bus, including a
private cache-reaper module. It does not download anything, install anything,
restart installed services, inspect real accounts or open a personal credential
store. Synthetic TLS/HTTP/proxy peers listen on loopback only. Certificates,
private account/cache state and sockets are discarded afterward; build artifacts,
results and diagnostic logs stay in the output directory. Local socket access
is required. Operations have bounded deadlines and private HOME/XDG state.

To repeat just the matrix, pass its compiled probe and the two build-library
directories to `tests/run.py --probe ... --library-path ... --output ... --lifecycle`.
The adjacent results provenance records probe, driver and loaded-library hashes.
`--baseline` characterizes an unpatched library; it is not a passing security
gate. Never export a private test library path into the login environment.

The lifecycle drivers take `--build BUILD --probe PROBE --output DIRECTORY
--label UNIQUE-LABEL`. `pause-test.py` also accepts `--registry-modules` for the
private `build/src/modules/cache-reaper` directory. Evidence labels must be new;
earlier results are not overwritten. Tests exercise two open ECalClients, delayed
and dropped upload responses, offline create/modify/delete, restart and resume,
removal refusal, source identity drift, missing/malformed grants and ordinary
password-source compatibility. No test opens EDS's SQLite database directly.

## Managed source protocol

The lifecycle policy is frozen when a backend is constructed for a Calendar
source with backend `caldav` and authentication method exactly `HyprShelld`.
The WebDAV extension exposes the persisted string property
`hyprshelld-sync-state`. Its only admitted values are `active:UUID` and
`paused:UUID`; use a **fresh UUID for every request**, including resume. Missing,
malformed or unconverged state refuses network access. Do not change the managed
source's UID, backend type or authentication method to park it.

1. Require `hsd-calendar-policy-v1` from the actual opened backend's Capabilities.
   An installed package version or client-side property is insufficient.
2. To activate, persist a fresh `active:UUID` and wait for the exact
   `hsd-active-UUID` capability. Supply credentials through the native bridge
   with `hsd-sync-state` equal to that admitted token. The backend privately
   binds construction to the source URI; callers do not supply `hsd-source-uri`.
   An active capability is permission to authenticate, **not** authentication
   success, a completed sync or an upload receipt.
3. To pause/disconnect, stop granting new credentials, persist a fresh
   `paused:UUID`, and wait for the exact `hsd-paused-UUID` capability. This is
   emitted after the serial operation barrier and authentication lock have
   drained earlier work, disconnected sessions and retired reusable credentials.
   A source write, `Enabled=false`, successful Refresh or fixed delay is not
   acknowledgement. If no matching receipt arrives, show pause as unconfirmed.
4. Keep the same source and canonical cache. Existing downloaded data remains
   readable by compatible EDS applications; previously observed write permission
   allows cached offline edits. Never-connected calendars do not invent write
   permission. Pausing is **not** a read-only archive or erasure operation.
5. Resume with a new active token and newly authorized credentials. Existing
   EDS pending create/modify/delete intent is retained and can then synchronize.
   Never remove/recreate a source as a substitute for resume.

Removal of a managed source, or an ancestor containing one, is refused before
unexport or credential deletion. This keeps unsynced data out of expiring EDS
trash. Explicit permanent purge/export is a separate future user operation; the
patch does not implement it. Account removal must park, not delete, its calendar
sources, and must explain that downloaded data remains on this computer.

Observed method/URI identity drift retires an admitted generation within the
running backend. Restoring the old tuple does not revive it; a different active
token is required. Internally bound CalDAV transport sessions check that same
source identity on every request and retire on source-property notifications,
so background work cannot follow a changed URL while the serial barrier waits.
Transport sessions also retire permanently when their token changes.
Across backend restart, credentials are not recovered by this patch:
the native bridge must revalidate the account, grant, source UID, URI, login and
current generation before releasing any credentials. This is not a persistent
grant-history database or protection against arbitrary same-user source/file
tampering. Credential retirement does not promise secure erasure of every
temporary memory copy.

An already-issued request may have reached the provider before pause. The
barrier waits for it to finish or fail; it cannot undo a server-side write.
For example, a PUT can succeed remotely while its response or follow-up GET
fails. Clients must keep failed/unconfirmed editor drafts and reconcile that
uncertainty rather than claim rollback or exactly-once upload. Successfully
accepted offline cache edits are a different case and are covered by retention
and resume tests. Refresh reports repository-offline while paused.

After an authentication failure, managed operations report the native credential
challenge and return their original failure without waiting on the serial queue
for new credentials. That queue must remain able to acknowledge the next pause
or activation policy. The bridge owns authorized recovery; this does not silently
retry a failed or uncertain write. Ordinary EDS sources retain their usual wait.

## Boundary

The patch checks HTTPS scheme, case-insensitive host and effective port before
authentication and send, and before following each redirect. It covers actual
EDS CalDAV send paths, direct absolute resource URLs, preemptive/cached
authentication and async prepare-to-send changes. It refuses account-password
use for proxy authentication. TLS verification remains enabled. Same-origin
redirects preserve methods and request bodies through EDS's normal replay hook.
Source-derived unspecified HTTPS ports resolve to 443 without rewriting saved
preferences; explicit request port zero remains refused.

The captured origin is immutable for a session. Ordinary source property edits
are not a pause acknowledgement, and downloaded data is not erased by refusing
new requests.
Code that bypasses EDS wrappers and directly invokes inherited libsoup APIs is
outside this boundary; this is not a sandbox for hostile in-process native code.

EDS performs calendar networking in its shared calendar factory. Patching only
the Calendard client library cannot protect an unpatched running factory or a
different compatible client. Deployment must qualify the actual backend loaded
by that service, preserve ordinary EDS interoperability, and use an explicit
package-manager action. A version string alone is insufficient. This directory
does not provide automatic host replacement or a second EDS registry.
