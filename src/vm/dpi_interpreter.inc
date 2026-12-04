// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

    // Tokens keep C pointer identity local to this simulation (RUNTIME_ABI 9.6).
    std::vector<void*> dpiHandles_{nullptr};
    std::uint64_t dpiHandle(void* ptr) {
        const auto it = std::find(dpiHandles_.begin(), dpiHandles_.end(), ptr);
        if (it != dpiHandles_.end()) return static_cast<std::uint64_t>(it - dpiHandles_.begin());
        dpiHandles_.push_back(ptr);
        return dpiHandles_.size() - 1;
    }

    W4 dpiResult(char code, const DpiValue& x) {
        switch (code) {
            case 's': return {strings_.intern(x.text), 0};
            case 'p': return {dpiHandle(x.handle), 0};
            case 'b': return {x.bits & 1U, 0};
            case 'l': return {x.bits & 1U, (x.bits >> 1U) & 1U};
            default: return {x.bits, 0};
        }
    }

    bool dpiCall(const sir::Process& p, const sir::Instr& in, const DpiFunction* binding) {
        const auto& ops = in.operands;
        if (!binding) {
            designErrorIn(p, in, options_.dpi ? "unresolved DPI-C function '" + ops[1].text + "'"
                                              : "DPI-C function calls are disabled in this build");
            return false;
        }
        const auto& signature = ops[2].text;
        std::vector<DpiValue> args(ops.size() - 3);
        // Own the source strings through copy-out. C may return an argument
        // pointer, and interning another string can relocate the kernel pool.
        std::vector<std::string> strings(args.size());
        for (std::size_t i = 0; i < args.size(); ++i) {
            const char dir = signature[2*i + 1], code = signature[2*i + 2];
            if (dir == 'o') continue;
            const auto& op = ops[i + 3];
            W4 word{};
            if (dir == 'm') readFrame(op.asFrame(), 0, {&word, 1});
            else word = value(op);
            switch (code) {
                case 's':
                    strings[i] = strings_.get(word.a);
                    args[i].text = strings[i].c_str();
                    break;
                case 'p':
                    if (word.a >= dpiHandles_.size()) {
                        designErrorIn(p, in, "invalid chandle passed to DPI-C function '" + ops[1].text + "'");
                        return false;
                    }
                    args[i].handle = dpiHandles_[word.a];
                    break;
                case 'l': args[i].bits = (word.a & 1U) | ((word.b & 1U) << 1U); break;
                default: args[i].bits = word.a; break;
            }
        }
        const DpiValue result = binding->call(args);
        const auto invalidString = [&](char code, const DpiValue& v) {
            if (code != 's' || v.text) return false;
            designErrorIn(p, in, "null string from DPI-C function '" + ops[1].text + "'");
            return true;
        };
        if (invalidString(signature.front(), result)) return false;
        for (std::size_t i = 0; i < args.size(); ++i) {
            if (signature[2*i + 1] != 'i' && invalidString(signature[2*i + 2], args[i])) return false;
        }
        if (in.result != sir::kNone) temp(in.result) = dpiResult(signature.front(), result);
        for (std::size_t i = 0; i < args.size(); ++i) {
            if (signature[2*i + 1] != 'i')
                writeFrame(ops[i + 3].asFrame(), dpiResult(signature[2*i + 2], args[i]));
        }
        return true;
    }
