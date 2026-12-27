// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "dpi_call.h"
#include "kirimasim/sir/dpi.h"

#include <ffi.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <limits>
#include <vector>

namespace kirimasim::driver {
namespace {
/// The SIR verifier has checked these codes before binding. The ABI uses
/// plain char for SV byte, including on targets where plain char is unsigned.
ffi_type* abiType(char code) {
    switch (code) {
        case 'v': return &ffi_type_void;
        case 'b':
        case 'l':
        case 'C': return &ffi_type_uint8;
        case 'c': return std::numeric_limits<char>::is_signed ? &ffi_type_sint8 : &ffi_type_uint8;
        case 'h': return &ffi_type_sint16;
        case 'H': return &ffi_type_uint16;
        case 'T':
        case 'i': return &ffi_type_sint32;
        case 'I': return &ffi_type_uint32;
        case 'j': return &ffi_type_sint64;
        case 'J': return &ffi_type_uint64;
        case 'f': return &ffi_type_float;
        case 'd': return &ffi_type_double;
        case 's':
        case 'B':
        case 'L':
        case 'p': return &ffi_type_pointer;
        default: return nullptr;
    }
}

struct Cell {
    alignas(std::max_align_t) std::array<std::byte, std::max({sizeof(ffi_arg), sizeof(void*),
                                                              sizeof(std::uint64_t)})> bytes{};
    template <typename T> void put(T value) {
        std::memcpy(bytes.data(), static_cast<const void*>(&value), sizeof(T));
    }
    template <typename T> T get() const {
        T value;
        std::memcpy(static_cast<void*>(&value), bytes.data(), sizeof(T));
        return value;
    }

    void encode(char code, const vm::DpiValue& value) {
        switch (code) {
            case 'b':
            case 'l':
            case 'c':
            case 'C': put(static_cast<std::uint8_t>(value.bits)); break;
            case 'h':
            case 'H': put(static_cast<std::uint16_t>(value.bits)); break;
            case 'i':
            case 'I':
            case 'f': put(static_cast<std::uint32_t>(value.bits)); break;
            case 'j':
            case 'J':
            case 'd': put(value.bits); break;
            case 's': put(value.text); break;
            case 'B':
            case 'L':
            case 'p': put(value.handle); break;
            default: break;  // No payload for a void result.
        }
    }
    vm::DpiValue decode(char code, bool result) const {
        // libffi widens narrow integral results to a whole ffi_arg.
        const auto integer = [this, result]<typename T>() -> std::uint64_t {
            return result && sizeof(T) < sizeof(ffi_arg) ? static_cast<T>(get<ffi_arg>())
                                                         : get<T>();
        };
        switch (code) {
            case 'b':
            case 'l':
            case 'c':
            case 'C': return {integer.operator()<std::uint8_t>()};
            case 'h':
            case 'H': return {integer.operator()<std::uint16_t>()};
            case 'i':
            case 'T':
            case 'I': return {integer.operator()<std::uint32_t>()};
            case 'j':
            case 'J':
            case 'd': return {get<std::uint64_t>()};
            case 'f': return {get<std::uint32_t>()};
            case 's': return {.text = get<const char*>()};
            case 'B':
            case 'L':
            case 'p': return {.handle = get<void*>()};
            default: return {};
        }
    }
};

class NativeCall final : public vm::DpiFunction {
public:
    NativeCall(void* address, std::string_view signature)
        : address_(address), signature_(signature),
          formals_(sir::dpiFormals(signature_).value_or(std::vector<sir::DpiFormal>{})) {}
    bool prepare() {
        // A structure or an array passes an address or a handle (H.8.6, H.8.7).
        for (const auto& formal : formals_)
            types_.push_back(sir::usesDpiFrames(formal) ? &ffi_type_pointer
                                                        : abiType(formal.code()));
        if (types_.size() > std::numeric_limits<unsigned>::max()) return false;
        return ffi_prep_cif(&cif_, FFI_DEFAULT_ABI, static_cast<unsigned>(types_.size()),
                            abiType(signature_.front()), types_.data()) == FFI_OK;
    }
    vm::DpiValue call(std::span<vm::DpiValue> args) const override {
        std::vector<Cell> cells(args.size());
        std::vector<void*> pointers(args.size()), argv(args.size());
        for (std::size_t i = 0; i < args.size(); ++i) {
            const auto& formal = formals_[i];
            if (sir::isDpiArray(formal.direction) || formal.structure()) {
                cells[i].put(args[i].handle);
                argv[i] = cells[i].bytes.data();
                continue;
            }
            const char code = formal.code();
            cells[i].encode(code, args[i]);
            pointers[i] = cells[i].bytes.data();
            // Packed data always passes its first canonical word by address.
            const bool byValue = formal.direction == 'i' || code == 'B' || code == 'L';
            argv[i] = byValue ? pointers[i] : static_cast<void*>(&pointers[i]);
        }
        Cell result;
        ffi_call(&cif_, FFI_FN(address_), result.bytes.data(), argv.data());
        for (std::size_t i = 0; i < args.size(); ++i) {
            const auto& formal = formals_[i];
            if ((formal.direction == 'm' || formal.direction == 'o') && !formal.structure())
                args[i] = cells[i].decode(formal.code(), false);
        }
        return result.decode(signature_.front(), true);
    }

private:
    void* address_;
    std::string signature_;
    std::vector<sir::DpiFormal> formals_;  ///< Views into the signature.
    std::vector<ffi_type*> types_;
    // ffi_call accepts a non-const prepared interface. Its ABI is named, as
    // the enumeration of Linux's libffi has no zero value.
    mutable ffi_cif cif_{.abi = FFI_DEFAULT_ABI};
};
}  // namespace

const vm::DpiFunction* DpiCalls::bind(std::string_view name, std::string_view signature) {
    auto [it, inserted] = bound_.try_emplace({std::string(name), std::string(signature)});
    if (inserted) {
        if (void* address = libraries_.find(it->first.first.c_str())) {
            auto call = std::make_unique<NativeCall>(address, signature);
            if (call->prepare()) it->second = std::move(call);
        } else if (uvm_) {
            it->second = uvm_->bind(name, signature);
        }
    }
    return it->second.get();
}
}  // namespace kirimasim::driver
