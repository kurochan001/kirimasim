// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <cstddef>
#include <string_view>

#include "kirimasim/sir/text_v1.h"

namespace kirimasim::test {

// Compare each piece with the printed bytes without allocating in the noexcept sink.
class StreamedText {
public:
    explicit StreamedText(std::string_view printed) : remaining_(printed) {}
    sir::TextSink sink() { return {this, compare}; }
    bool matches() const { return equal_ && remaining_.empty(); }
    std::size_t pieces() const { return pieces_; }

private:
    static void compare(void* frame, std::string_view piece) noexcept {
        auto& self = *static_cast<StreamedText*>(frame);
        ++self.pieces_;
        if (self.remaining_.starts_with(piece))
            self.remaining_.remove_prefix(piece.size());
        else
            self.equal_ = false;
    }

    std::string_view remaining_;
    std::size_t pieces_ = 0;
    bool equal_ = true;
};

}  // namespace kirimasim::test
