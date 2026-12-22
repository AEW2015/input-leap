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
creates a temporary certificate, checks a 16,000,000-byte bitmap payload
byte for byte, then checks a 10 MiB file transfer on the same connection.
These tests use mock screens and leave the system clipboard alone.
See `out\windows-core\loopback.log` for details.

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

## Two-machine comparison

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
