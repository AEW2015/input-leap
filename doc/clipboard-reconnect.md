# Clipboard and reconnect checks

Use the same commit on both machines. For a new checkout run

```powershell
git clone --recurse-submodules --branch updates/windows-server https://github.com/AEW2015/input-leap.git
Set-Location input-leap
git rev-parse HEAD
```

For an existing checkout, save local changes first. Use the agreed commit ID on
both machines. A detached checkout keeps the test independent of later pushes.

```powershell
git fetch origin updates/windows-server
git switch --detach COMMIT_ID
git submodule update --init --recursive
```

## Windows x64 build

Use an **x64 Native Tools Command Prompt** with Visual Studio 2019 or 2022,
the Desktop development with C++ workload, a Windows SDK, CMake 3.21 or
newer, Ninja and Git. Check `cmake --version` in that shell. Older VS 2019
installations may put CMake 3.20 first on PATH.

```bat
powershell.exe -NoProfile -File .\build-windows-core.ps1 -RunLoopbackTests
```

The first build downloads SHA256-pinned OpenSSL 3.5.10 source, portable
Strawberry Perl, NASM and Jom into `out` using curl and tar. Allow several
minutes. To use an existing x64 static OpenSSL build with the dynamic MSVC
runtime, pass `-OpenSSLRoot C:\path\to\openssl` with headers in `include`
and static libraries in `lib`. No administrator access or Qt is required.

The script builds the Release client, server and daemon, checks both endpoint
version strings and runs unit tests. It leaves installed programs and services
alone. The optional loopback tests use ports 24802 and 24803. The TLS test
creates a temporary certificate and checks a 4096 × 3072 32-bit bitmap
in each direction. Each serialized clipboard is 50,331,700 bytes. The test
also checks a 10 MiB file transfer and a failed clipboard read, then waits
ten seconds and verifies a text copy on the same connection. These tests
use mock screens and leave the system clipboard alone.
See `out\windows-core\loopback.log` for details.

The receiver matters. In a Windows loopback comparison, limiting only the
server's TLS reads to the 4 KiB used by 3.0.2 stalled a single bitmap at
1,048,576 bytes and triggered the nine-second server heartbeat timeout.
Reading a full TLS record on each endpoint allowed both directions to
complete with the default timeout. An updated sender also limits the
plaintext in each outgoing TLS record to 4 KiB so older receivers can
drain a record in one read. The authenticatedTransferToLegacyReader test
repeats the bitmap, file and text checks with a client that reads at most
4 KiB per call. That test models the older read size only. Verify the
actual running executable on both PCs for mixed-version trials.

## Other builds

With the project's GUI and development dependencies installed, use CMake.

```powershell
cmake -S . -B out/build -DINPUTLEAP_BUILD_TESTS=ON
cmake --build out/build --config Release --parallel
ctest --test-dir out/build -C Release -R "^unittests$" --output-on-failure
```

## Client trial

First test the new client against the existing server. Keep a local keyboard
and mouse available. Stop the old client from its GUI. Confirm it stays stopped
before running the new client in the foreground under the same Windows account.
Use the screen name configured on the server and the usual server address.

```powershell
$client = '.\out\windows-core\bin\input-leapc.exe'
& $client --version
& $client -f --no-tray --debug DEBUG --name 'CLIENT_NAME' 'SERVER_ADDRESS'
```

If certificate trust fails, stop and verify fingerprints through the normal GUI.
Keep TLS enabled. A service running under a different account may use another
profile. Use Ctrl+C to end the foreground trial and restart the installed client
from its GUI to roll back.

1. With the pointer on the client, briefly interrupt the connection. Restore it
   and check that input and small text copies work again without a manual start.
2. Repeat after sleep and wake. Record attempts and time to reconnect. A
   restartable client schedules a retry one second after detecting failure.
   Network detection and connection time are additional.
3. Check that the debug log reports the configured clipboard limit in bytes.
   With the 4 MB trial limit, check that a large bitmap is skipped and a
   subsequent small text copy still works.

## Windows service trial

Use a separate test installation with the newly built `input-leapd.exe` and
matching client or server. A foreground run does not exercise the watchdog.
From the GUI, repeat Stop and Start, apply a configuration change and check
that the old child exits before a new one appears. On the server, verify that
only one process is listening on the configured port. The watchdog does not
clean up unrelated processes left by earlier installations.

## Two-machine bitmap test

Build the same revision on both PCs. Keep a local mouse and keyboard
available. Use the existing screen names, layout, TLS profiles and port.
Save the server configuration to a persistent file before stopping the GUI
server. Its automatically generated configuration may be temporary.
Stop the installed server from its GUI and verify that its port is free.
Start the test server with the same certificate and client authentication
settings as the installation. For a server using the default profile and
mutual authentication, run

```powershell
$server = '.\out\windows-core\bin\input-leaps.exe'
& $server --version
& $server -f --no-tray --debug DEBUG --name 'SERVER_NAME' -c 'PATH_TO_CONFIG' --address ':24800'
```

1. Start the test client as above. Confirm the version on each PC, TLS
   negotiation, and a clipboard limit above 50,331,700 bytes. A limit of
   100,000,000 bytes allows room for additional formats. Leave heartbeat
   settings unchanged.
2. Copy a 4096 × 3072 32-bit bitmap on the client and move to the server.
   Check the pasted pixels and dimensions. For a bitmap alone, look for
   one `queued clipboard 0 size=50331700` on the sender and a matching
   `received` line on the receiver. Queuing alone does not prove delivery.
   Windows should never queue a second copy on clipboard 1.
3. Wait at least ten seconds, copy a short text string and verify it arrives
   without a reconnect. Repeat in reverse with a different image, then repeat
   while switching screens several times.
4. If a disconnect occurs, record both clocks and the first error on each end.
   A heartbeat timeout on the receiver during a partial clipboard transfer
   now logs received and expected byte counts. Check for a later reconnect.
   End the foreground processes with Ctrl+C and start the installed server
   and client from their GUIs to restore the previous setup.

Windows publishes its native clipboard as ID 0. X11 PRIMARY (ID 1) remains
separate. Use explicit Copy on X11 to share a selection with Windows.

## Optional size-limit comparison

Keep local input available on both machines. Save the original configuration.
Keep TLS and heartbeat settings unchanged. Avoid running two servers on the same port.

1. Record both versions and the start time. With the installed binaries, copy
   short text in both directions, then copy a large bitmap and switch screens
   repeatedly. Record timeouts, disconnects and reconnect times on both ends.
2. Repeat with only the server option `clipboardSharingSize = 4000000` changed.
   This is a trial limit in bytes for the entire serialized clipboard. Larger
   clipboard contents will be skipped. Check that smaller text still transfers.
3. Restore the original limit and repeat with the rebuilt binaries. Interrupt a
   transfer by closing the client, reconnect, and check that new text arrives intact.
4. Compare the logs. Separate heartbeat timeouts from clean server stops, service
   restarts and write errors. Restore the previous binaries and configuration if
   the session becomes unstable.

Keep machine names, certificates, personal configurations and raw logs private.
