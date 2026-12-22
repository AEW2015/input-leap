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

#include "inputleap/ClipboardChunk.h"
#include "inputleap/protocol_types.h"

#include <sstream>

namespace inputleap {

int ClipboardTransfer::accept(const ClipboardChunk& chunk)
{
    if (chunk.mark_ == kDataStart) {
        id_ = kClipboardEnd;
        data_.clear();
        std::istringstream size(chunk.data_);
        if (chunk.id_ >= kClipboardEnd || chunk.data_.find_first_not_of("0123456789") != std::string::npos ||
            !(size >> expected_) || expected_ < sizeof(std::uint32_t)) {
            return kError;
        }
        id_ = chunk.id_;
        sequence_ = chunk.sequence_;
        return kStart;
    }

    if (id_ != kClipboardEnd && chunk.id_ == id_ && chunk.sequence_ == sequence_) {
        if (chunk.mark_ == kDataChunk && chunk.data_.size() <= expected_ - data_.size()) {
            data_.append(chunk.data_);
            return kNotFinish;
        }
        if (chunk.mark_ == kDataEnd && data_.size() == expected_) {
            id_ = kClipboardEnd;
            return kFinish;
        }
    }

    id_ = kClipboardEnd;
    data_.clear();
    return kError;
}

} // namespace inputleap
