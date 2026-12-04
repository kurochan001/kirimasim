// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

    // Tokens keep C pointer identity local to this simulation (RUNTIME_ABI 9.6).
    std::vector<void*> dpiHandles_{nullptr};
    bool dpiScopesInitialized_ = false;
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

    struct DpiVector {
        std::vector<svBitVecVal> two;
        std::vector<svLogicVecVal> four;

        void* prepare(char code, unsigned width, std::span<const W4> source) {
            const auto count = (width - 1U) / 32U + 1U;
            if (code == 'B') {
                two.resize(count);
                if (!source.empty()) kernel::toCVector<svBitVecVal>(source, width, two);
                return two.data();
            }
            four.resize(count);
            if (!source.empty()) kernel::toCVector<svLogicVecVal>(source, width, four);
            return four.data();
        }
        std::vector<W4> result(unsigned width) const {
            std::vector<W4> words(kernel::wordsFor(width));
            if (!two.empty()) kernel::fromCVector<svBitVecVal>(two, width, words);
            else kernel::fromCVector<svLogicVecVal>(four, width, words);
            return words;
        }
    };

    bool dpiCall(const sir::Process& p, const sir::Instr& in, const InstrInfo& info) {
        const auto& ops = in.operands;
        const auto& signature = ops[2].text;
        const bool task = signature.front() == 'T';
        const auto name = [&] {
            return std::string(task ? "DPI-C task '" : "DPI-C function '") + ops[1].text + "'";
        };
        if (!info.dpi) {
            designErrorIn(p, in, options_.dpi ? "unresolved " + name()
                                              : task ? "DPI-C task calls are disabled in this build"
                                                     : "DPI-C function calls are disabled in this build");
            return false;
        }
        std::vector<DpiValue> args(signature.size() / 2);
        // Own the source strings through copy-out. C may return an argument
        // pointer, and interning another string can relocate the kernel pool.
        std::vector<std::string> strings(args.size());
        std::vector<DpiVector> vectors;
        std::vector<std::optional<kernel::DpiOpenArray>> arrays;
        if (signature.find_first_of("BL") != std::string::npos) vectors.resize(args.size());
        for (std::size_t i = 0; i < args.size(); ++i) {
            const char dir = signature[2 * i + 1], code = signature[2 * i + 2];
            const auto& op = ops[i + 3];
            if (dir == 'I' || dir == 'O' || dir == 'M') {
                if (arrays.empty()) arrays.resize(args.size());
                const auto& frame = bodyFrame(act_.body)[op.asFrame().index()];
                std::vector<kernel::DpiRange> ranges;
                for (const auto dim : frame.dims)
                    ranges.push_back({static_cast<int>(dim.left), static_cast<int>(dim.right)});
                const auto width = frame.type.kind == sir::TypeKind::Real ? 64U :
                                   frame.type.kind == sir::TypeKind::ShortReal ? 32U : frame.type.width;
                auto& array = arrays[i].emplace(code, width, std::move(ranges));
                const auto def = sir::isFourState(frame.type) ? W4{UINT64_MAX, UINT64_MAX} : W4{};
                std::vector<W4> words(chunksOf(frame.type), def);
                const auto n = sir::elementCount(frame);
                for (std::size_t j = 0; j < n; ++j) {
                    if (dir != 'O') readFrame(op.asFrame(), j, words);
                    array.setFromSV(j, words);
                }
                args[i].handle = &array;
                continue;
            }
            if (code == 'B' || code == 'L') {
                const auto copy = dir == 'o' ? std::vector<W4>{} : chunks(op);
                args[i].width = typeOf(op).width;
                args[i].handle = vectors[i].prepare(code, args[i].width, copy);
                continue;
            }
            if (dir == 'o') continue;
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
                        designErrorIn(p, in, "invalid chandle passed to " + name());
                        return false;
                    }
                    args[i].handle = dpiHandles_[word.a];
                    break;
                case 'l': args[i].bits = (word.a & 1U) | ((word.b & 1U) << 1U); break;
                default: args[i].bits = word.a; break;
            }
        }
        const char* file = info.dpiScope && in.loc.file < d_.sources.size()
                               ? d_.sources[in.loc.file].c_str() : nullptr;
        kernel::DpiScopes::Entry entry(context_, info.dpiScope, file, in.loc.line);
        const DpiValue result = info.dpi->call(args);
        if (task && result.bits != 0) {
            context_.report(KIRIMA_REPORT_FATAL, 1,
                            reportSite(in.loc, d_.instance(instanceOf(p)).scopeName),
                            name() + " returned nonzero disable status for an active process");
            return false;
        }
        const auto invalidString = [&](char code, const DpiValue& v) {
            if (code != 's' || v.text) return false;
            designErrorIn(p, in, "null string from " + name());
            return true;
        };
        if (invalidString(signature.front(), result)) return false;
        for (std::size_t i = 0; i < args.size(); ++i) {
            if (signature[2 * i + 1] != 'i' && invalidString(signature[2 * i + 2], args[i])) return false;
        }
        if (in.result != sir::kNone) temp(in.result) = dpiResult(signature.front(), result);
        for (std::size_t i = 0; i < args.size(); ++i) {
            const char direction = signature[2 * i + 1];
            if (direction == 'i' || direction == 'I') continue;
            const auto& op = ops[i + 3];
            const char code = signature[2 * i + 2];
            if (direction == 'O' || direction == 'M') {
                const auto& frame = bodyFrame(act_.body)[op.asFrame().index()];
                std::vector<W4> words(chunksOf(frame.type));
                const auto n = sir::elementCount(frame);
                for (std::size_t j = 0; j < n; ++j) {
                    arrays[i]->getForSV(j, words);
                    writeFrame(op.asFrame(), j, words);
                }
            } else if (code == 'B' || code == 'L')
                writeFrame(op.asFrame(), 0, vectors[i].result(typeOf(op).width));
            else
                writeFrame(op.asFrame(), dpiResult(code, args[i]));
        }
        return true;
    }
