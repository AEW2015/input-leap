// Distributed under the terms in LICENSE, including the OpenSSL exception.

#pragma once

#include "inputleap/option_types.h"
#include <climits>
#include <cstddef>

namespace inputleap {

struct ClipboardOptions {
    bool sharing = true;
    std::size_t max_bytes = INT_MAX;

    bool enabled() const { return sharing && max_bytes != 0; }

    void apply(const OptionsList& options)
    {
        // CLPS normally precedes CLSZ in the server's sorted option map.
        // Read both pairs regardless of their order.
        for (std::size_t i = 0; i + 1 < options.size(); i += 2) {
            const auto value = options[i + 1];
            if (options[i] == kOptionClipboardSharing) {
                sharing = value != 0;
            } else if (options[i] == kOptionClipboardSharingSize) {
                // The server encodes signed option values as unsigned integers.
                max_bytes = value <= INT_MAX ? value : 0;
            }
        }
    }
};

} // namespace inputleap
