/*
 * InputLeap -- mouse and keyboard sharing utility
 * Copyright (C) 2015-2016 Symless Ltd.
 *
 * This package is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * found in the file LICENSE that should have accompanied this file.
 *
 * This package is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#pragma once

#include "inputleap/clipboard_types.h"

#include <cstdint>
#include <string>

#define CLIPBOARD_CHUNK_META_SIZE 7

namespace inputleap {

class IStream;

class ClipboardChunk {
public:

    static ClipboardChunk start(ClipboardID id, std::uint32_t sequence, const std::size_t& size);
    static ClipboardChunk data(ClipboardID id, std::uint32_t sequence, std::string data);
    static ClipboardChunk end(ClipboardID id, std::uint32_t sequence);

    bool read(IStream* stream);

    std::uint8_t id_ = 0;
    std::uint32_t sequence_ = 0;
    std::uint8_t mark_ = 0;
    std::string data_;
};

class ClipboardTransfer {
public:
    int accept(const ClipboardChunk& chunk);
    bool in_progress() const { return id_ != kClipboardEnd; }
    std::size_t expected_size() const { return expected_; }
    const std::string& data() const { return data_; }

private:
    ClipboardID id_ = kClipboardEnd;
    std::uint32_t sequence_ = 0;
    std::size_t expected_ = 0;
    std::string data_;
};

} // namespace inputleap
