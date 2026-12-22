// Distributed under the terms in LICENSE, including the OpenSSL exception.

#pragma once

#include "inputleap/clipboard_types.h"

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

namespace inputleap {

struct MSWindowsClipboardAccess {
    static bool supports(ClipboardID id)
    {
        // Windows has one clipboard. PRIMARY is an independent selection on X11.
        return id == kClipboardClipboard;
    }

    template<class Open, class Delay>
    static bool tryOpen(Open open, Delay delay)
    {
        // Another application can briefly hold the clipboard. Keep the retry
        // budget small because the input event loop is waiting for this call.
        for (int retry = 0; ; ++retry) {
            if (open()) {
                return true;
            }
            if (GetLastError() != ERROR_ACCESS_DENIED || retry == 2) {
                return false;
            }
            delay(5);
        }
    }
};

} // namespace inputleap
