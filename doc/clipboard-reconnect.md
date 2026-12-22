# Clipboard and reconnect checks

Use the same commit on both machines. For a new checkout run

```powershell
git clone --recurse-submodules --branch updates/windows-server https://github.com/AEW2015/input-leap.git
Set-Location input-leap
git rev-parse HEAD
```

For an existing checkout, fetch the branch and update submodules. Reconfigure CMake
to pick up the new source files. With the usual project dependencies installed
(see clean_build.ps1 for Windows), build the client, server and tests.

```powershell
cmake -S . -B out/build -DINPUTLEAP_BUILD_TESTS=ON
cmake --build out/build --config Release --parallel
ctest --test-dir out/build -C Release -R "^unittests$" --output-on-failure
```

To run just the transfer tests in an x64 Visual Studio developer shell without Qt
or OpenSSL, run these commands from the repository root.

```powershell
New-Item -ItemType Directory -Force out | Out-Null
Push-Location out
cl /nologo /EHsc /std:c++17 /MD /I../src/lib /I../ext/gtest/googletest /I../ext/gtest/googletest/include ../src/lib/inputleap/ClipboardTransfer.cpp ../src/test/unittests/inputleap/ClipboardTransferTests.cpp ../ext/gtest/googletest/src/gtest-all.cc ../ext/gtest/googletest/src/gtest_main.cc /Fe:transfer-tests.exe
if ($LASTEXITCODE -eq 0) { .\transfer-tests.exe }
Pop-Location
```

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
