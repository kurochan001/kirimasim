// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

    // Tokens keep C pointer identity local to this simulation (RUNTIME_ABI 9.6).
    std::vector<void*> dpiHandles_{nullptr};
    bool dpiScopesInitialized_ = false;
    bool hasDpiTaskExport_ = false;
    using DpiExportKey = std::pair<std::string_view, std::string_view>;
    std::map<DpiExportKey, sir::SubroutineId> dpiExports_;
    std::map<const sir::Subroutine*, std::vector<detail::DpiArgument>> dpiExportArguments_;
    std::vector<std::vector<detail::DpiArgument>> dpiCalls_;  ///< By InstrInfo::dpiCall.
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

    struct DpiActivation {
        Interpreter& vm;
        Frame& frame;
        const sir::Process& process;
        const sir::Instr& site;
        std::uint64_t& steps;
        bool context;
        bool task;
        bool failed = false;
        std::set<std::string, std::less<>>& returnedStrings;
        bool maySuspend = false, entered = false;
        Exit transfer = Exit::Ret;
        kernel::DpiScopes::DisableState disable{};
    };

    static std::uint64_t invokeDpiExport(void* active, std::string_view name,
                                         std::string_view signature, std::span<std::uint64_t> args) {
        auto& a = *static_cast<DpiActivation*>(active);
        if (a.failed) return 0;
        try {
            try {
                return a.vm.runDpiExport(a, name, signature, args);
            } catch (const StorageFailure& failure) {
                a.vm.frameStatus(failure.error);
            }
        } catch (const std::bad_alloc&) {
            a.vm.sched_.outOfMemory();
        } catch (const std::length_error&) {
            a.vm.sched_.outOfMemory();
        }
        a.failed = true;
        return 0;
    }

    // Scalar output and inout arguments point to C objects of their ABI size.
    // Copy their representation without aliasing a C float, pointer or signed value.
    static void transferDpiScalar(char code, void* address, std::uint64_t& bits, bool store) {
        const auto transfer = [&]<typename T>() {
            T word;
            if (store) {
                word = static_cast<T>(bits);
                std::memcpy(address, &word, sizeof(word));
            } else {
                std::memcpy(&word, address, sizeof(word));
                bits = word;
            }
        };
        switch (code) {
            case 'b': case 'l': case 'c': case 'C':
                return transfer.template operator()<std::uint8_t>();
            case 'h': case 'H': return transfer.template operator()<std::uint16_t>();
            case 'i': case 'I': case 'f': return transfer.template operator()<std::uint32_t>();
            case 's': case 'p': return transfer.template operator()<std::uintptr_t>();
            default: return transfer.template operator()<std::uint64_t>();
        }
    }

    std::uint64_t runDpiExport(DpiActivation& a, std::string_view name,
                               std::string_view signature, std::span<std::uint64_t> args) {
        const auto fail = [&](const std::string& reason) {
            designErrorIn(a.process, a.site, reason);
            a.failed = true;
            return std::uint64_t{0};
        };
        if (!a.context)
            return fail("DPI-C export '" + std::string(name) + "' requires a context import");
        if (signature.front() == 'T' && !a.task)
            return fail("DPI-C exported task '" + std::string(name) + "' requires a context task import");
        const auto& scopes = context_.dpiScopes();
        const char* selected = scopes.name(scopes.caller().scope);
        const std::string_view scopeName = selected ? selected : "";
        const auto found = dpiExports_.find({scopeName, name});
        if (found == dpiExports_.end())
            return fail("DPI-C export '" + std::string(name) + "' is absent from the selected scope");
        const auto sub = found->second;
        const auto& body = d_.subroutine(sub);
        if (signature != body.dpiSignature)
            return fail("DPI-C export signature mismatch for '" + std::string(name) + "'");
        const auto& formals = dpiExportArguments_.at(&body);
        if (args.size() != formals.size())
            return fail("DPI-C export signature mismatch for '" + std::string(name) + "'");
        const auto address = [&](std::size_t i) {
            return std::bit_cast<void*>(static_cast<std::uintptr_t>(args[i]));
        };
        const auto nullString = [&] {
            return fail("null string passed to DPI-C export '" + std::string(name) + "'");
        };
        std::vector<std::vector<W4>> inputs(body.params.size());
        bool writable = false;
        for (std::size_t i = 0; i < args.size(); ++i) {
            const auto& argument = formals[i];
            const char direction = argument.direction(), code = argument.formal.code();
            const bool packed = code == 'B' || code == 'L';
            writable |= direction != 'i';
            if ((packed || argument.byLayout() || direction != 'i') && !address(i))
                return fail("null argument address passed to DPI-C export '" + std::string(name) + "'");
            if (direction == 'o') continue;
            if (argument.byLayout()) {
                const auto& values = argument.layout.values();
                for (std::size_t k = 0; k < values.size(); ++k)
                    if (!readForeign(values[k], static_cast<const std::byte*>(address(i)),
                                     body.params[argument.first + k].type,
                                     inputs[argument.first + k]))
                        return nullString();
                continue;
            }
            auto& input = inputs[argument.first];
            if (packed) {
                const auto width = body.params[argument.first].type.width;
                input.resize(kernel::wordsFor(width));
                kernel::readDpiObject(code, width, static_cast<const std::byte*>(address(i)), input);
                continue;
            }
            auto bits = args[i];
            if (direction == 'm') transferDpiScalar(code, address(i), bits, false);
            DpiValue value{.bits = bits};
            if (code == 's') {
                value.text = std::bit_cast<const char*>(static_cast<std::uintptr_t>(bits));
                if (!value.text) return nullString();
            } else if (code == 'p') {
                value.handle = std::bit_cast<void*>(static_cast<std::uintptr_t>(bits));
            }
            input.push_back(dpiResult(code, value));
        }
        // A resumable import owns the export's task activation even if
        // the task only disables an enclosing scope without waiting.
        if (body.mayWait || (a.maySuspend && body.kind == sir::SubroutineKind::Task)) {
            if (!a.maySuspend)
                return fail("kirima-dpi-task-wait: no suspension boundary for DPI-C export '" +
                            std::string(name) + "'");
            auto invocation = std::make_unique<sir::Instr>();
            invocation->op = Op::CallTask;
            invocation->loc = a.site.loc;
            invocation->operands = {Operand::subroutine(sub), a.site.operands.back()};
            const auto& site = *invocation;
            const auto entered = enterTask(a.frame, site, std::move(invocation), {}, &inputs);
            a.entered = entered == Exit::Entered;
            a.failed = !a.entered;
            return 0;
        }
        W4 result{};
        std::vector<std::vector<W4>> outputs;
        const auto exit = callWith(a.frame, a.site, sub, inputs, a.steps, &result, nullptr,
                                   FunctionEntry::DpiExport, writable ? &outputs : nullptr);
        if (exit != Exit::Ret) {
            if (body.kind == sir::SubroutineKind::Task &&
                (exit == Exit::Disabled || exit == Exit::Killed)) {
                // A return to the immediate caller disables just the export.
                // No outputs are copied back on either kind of disable (35.9).
                if (exit == Exit::Disabled && a.frame.unwind &&
                    a.frame.unwind->exit == sir::kNone && unwindsHere(a.frame)) {
                    a.frame.unwind.reset();
                    return 0;
                }
                a.transfer = exit;
                a.disable.disabled = true;
                return 1;
            }
            a.failed = true;
            return 0;
        }
        return finishDpiExport(a, body, name, signature, args, outputs, result);
    }

    std::uint64_t finishDpiExport(DpiActivation& a, const sir::Subroutine& body,
                                  std::string_view name, std::string_view signature,
                                  std::span<std::uint64_t> args,
                                  std::vector<std::vector<W4>>& outputs, W4 result) {
        const auto fail = [&](const std::string& reason) {
            designErrorIn(a.process, a.site, reason);
            a.failed = true;
            return std::uint64_t{0};
        };
        const auto address = [&](std::size_t i) {
            return std::bit_cast<void*>(static_cast<std::uintptr_t>(args[i]));
        };
        const auto encodeScalar = [&](char code, W4 word) -> std::uint64_t {
            if (code == 'l') return (word.a & 1U) | ((word.b & 1U) << 1U);
            if (code == 's') {
                const auto it = a.returnedStrings.emplace(strings_.get(word.a)).first;
                return reinterpret_cast<std::uintptr_t>(it->c_str());
            }
            if (code == 'p') {
                if (word.a >= dpiHandles_.size())
                    return fail("invalid chandle from DPI-C export '" + std::string(name) + "'");
                return reinterpret_cast<std::uintptr_t>(dpiHandles_[word.a]);
            }
            return word.a;
        };
        // Prepare strings and validate handles before the first write to C.
        const auto returned = signature.front() == 'T' ? 0 : encodeScalar(signature.front(), result);
        const auto& formals = dpiExportArguments_.at(&body);
        for (const auto& argument : formals) {
            if (argument.direction() == 'i') continue;
            const auto leaves = sir::dpiLeaves(argument.formal.type);
            for (std::size_t k = 0; k < leaves.size(); ++k) {
                const auto code = leaves[k].code;
                if (code != 's' && code != 'p') continue;
                for (auto& word : outputs[argument.first + k])
                    word.a = encodeScalar(code, word);
            }
        }
        if (a.failed) return 0;
        for (std::size_t i = 0; i < formals.size(); ++i) {
            const auto& argument = formals[i];
            if (argument.direction() == 'i') continue;
            auto* const object = static_cast<std::byte*>(address(i));
            if (argument.byLayout()) {
                const auto& values = argument.layout.values();
                for (std::size_t k = 0; k < values.size(); ++k)
                    writeForeign(values[k], outputs[argument.first + k], object);
                continue;
            }
            const auto code = argument.formal.code();
            const auto width = body.params[argument.first].type.width;
            kernel::writeDpiObject(code, width, outputs[argument.first], object);
        }
        return returned;
    }

    bool callForeignTask(DpiActivation& activation, const InstrInfo& info, const char* file,
                         std::span<DpiValue> args, DpiValue& result) {
        ForeignTaskCall call{*info.dpi, args};
        const auto line = activation.site.loc.line;
        auto fiber = kernel::DpiTask::create(context_, info.dpiScope, file, line,
                                             ForeignTaskCall::run, &call);
        if (!fiber) {
            sched_.outOfMemory();
            return false;
        }
        std::uint64_t reply = 0;
        while (fiber->resume(reply)) {
            const auto& request = fiber->request();
            kernel::DpiScopes::Entry entry(context_, request.scope, file, line,
                                           &activation, invokeDpiExport);
            reply = invokeDpiExport(&activation, request.name, request.signature, request.arguments);
            if (activation.disable.disabled) {
                fiber->cancel();
                activation.disable = fiber->disableState();
                break;
            }
        }
        if (call.error) std::rethrow_exception(call.error);
        result = call.result;
        return !activation.failed;
    }

    bool invalidChandle(const sir::Process& p, const sir::Instr& in) {
        const auto* kind = in.operands[2].text.front() == 'T' ? "task '" : "function '";
        designErrorIn(p, in, std::string("invalid chandle passed to DPI-C ") + kind +
                                 in.operands[1].text + "'");
        return false;
    }

    /// The elements of a value that C has in an argument, in declaration
    /// order. False for a string without an address (H.8.10).
    bool readForeign(const detail::DpiLayout::Value& value, const std::byte* argument,
                     sir::Type type, std::vector<W4>& words) {
        const auto stride = chunksOf(type);
        const auto count = value.count();
        words.resize(count * stride);
        for (std::size_t j = 0; j < count; ++j) {
            const auto word = std::span{words}.subspan(j * stride, stride);
            kernel::readDpiObject(value.code, value.width, argument + value.at(j), word);
            if (value.code == 's') {
                const auto* text = std::bit_cast<const char*>(static_cast<std::uintptr_t>(word[0].a));
                if (!text) return false;
                word[0] = dpiResult('s', {.text = text});
            } else if (value.code == 'p') {
                word[0] = dpiResult('p', {.handle = std::bit_cast<void*>(
                                              static_cast<std::uintptr_t>(word[0].a))});
            }
        }
        return true;
    }

    /// Writes them, the word of a string or a chandle being its address.
    static void writeForeign(const detail::DpiLayout::Value& value, std::span<const W4> words,
                             std::byte* argument) {
        const auto count = value.count();
        for (std::size_t j = 0; j < count; ++j) {
            const auto stride = words.size() / count;
            kernel::writeDpiObject(value.code, value.width, words.subspan(j * stride, stride),
                                   argument + value.at(j));
        }
    }

    /// The layout of the values that SV has in variables of these dimensions.
    template <class Variable> detail::DpiLayout dpiLayout(const detail::DpiArgument& argument, Variable variable) {
        const auto leaves = sir::dpiLeaves(argument.formal.type);
        std::vector<detail::DpiLayout::Value> values;
        for (std::size_t k = 0; k < leaves.size(); ++k) {
            const auto [type, dims] = variable(argument.first + k);
            auto& value = values.emplace_back();
            value.code = sir::dpiValueCode(leaves[k].code);
            value.width = detail::dpiWidth(type);
            for (const auto& dim : dims)
                value.ranges.push_back({static_cast<int>(dim.left), static_cast<int>(dim.right)});
        }
        return {argument.formal.type, std::move(values)};
    }

    /// Lays an array or a structure out as C has it, with what C can read.
    bool prepareDpiAggregate(Frame& f, const sir::Process& p, const sir::Instr& in,
                             DpiArguments& storage, std::size_t i) {
        const auto& argument = (*storage.formals)[i];
        const auto& ops = in.operands;
        kernel::ContainerToken token{};
        kernel::HeapTypeId row{kernel::kNone};
        if (!argument.layout.known()) {
            // One run-time dimension of a dynamic array or a queue.
            const auto var = ops[argument.first].asFrame();
            const auto& frame = bodyFrame(act_.body)[var.index()];
            token = kernel::ContainerToken{frameElem(var, 0).a};
            const auto actual = valueHeapType(frame.type, token);
            if (!heapStatus(f, in, actual.status)) return false;
            row = actual.value;
            const auto size = heap_.size(row, token);
            if (!heapStatus(f, in, size.status)) return false;
            if (size.value > std::numeric_limits<int>::max()) {
                designErrorIn(p, in, "DPI open array length exceeds the C query range");
                return false;
            }
            storage.dynamic.resize(storage.values.size());
            const auto code = argument.formal.code();
            const auto element = sir::dpiArrayElement(d_, frame, argument.formal);
            storage.dynamic[i] = detail::DpiLayout(
                argument.formal.type,
                std::vector<detail::DpiLayout::Value>{
                    {sir::dpiValueCode(code), detail::dpiWidth(element),
                     {{0, static_cast<int>(size.value) - 1, true}}}});
        }
        const auto& layout = storage.layout(i);
        storage.arrays.resize(storage.values.size());
        const auto& first = layout.values().front();
        auto& array = argument.formal.structure()
                          ? storage.arrays[i].emplace(layout.elementBytes(), layout.ranges())
                          : storage.arrays[i].emplace(first.code, first.width, layout.ranges());
        auto* const data = static_cast<std::byte*>(array.data());
        for (std::size_t k = 0; k < argument.count; ++k) {
            const auto var = ops[argument.first + k].asFrame();
            const auto type = sir::dpiArrayElement(d_, bodyFrame(act_.body)[var.index()], argument.formal);
            const auto& value = layout.values()[k];
            std::vector<W4> words(chunksOf(type));
            const auto count = value.count();
            for (std::size_t j = 0; j < count; ++j) {
                if (argument.direction() == 'o') {
                    fillDefault(words.data(), type);
                } else if (argument.layout.known()) {
                    readFrame(var, j, words);
                } else if (!heapStatus(f, in, heap_.read(row, token, j, words))) {
                    return false;
                }
                if (value.code == 's') {
                    const auto& text = storage.strings.emplace_back(strings_.get(words[0].a));
                    words[0].a = std::bit_cast<std::uintptr_t>(text.c_str());
                } else if (value.code == 'p') {
                    if (words[0].a >= dpiHandles_.size()) return invalidChandle(p, in);
                    words[0].a = std::bit_cast<std::uintptr_t>(dpiHandles_[words[0].a]);
                }
                kernel::writeDpiObject(value.code, value.width, words, data + value.at(j));
            }
        }
        const bool open = sir::isDpiArray(argument.formal.direction) &&
                          !sir::isFixedDpiArray(argument.formal.direction);
        storage.values[i].handle = open ? static_cast<void*>(&array) : data;
        return true;
    }

    bool prepareDpi(Frame& f, const sir::Process& p, const sir::Instr& in, const InstrInfo& info, DpiArguments& storage) {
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
        const auto& formals = dpiCalls_[info.dpiCall];
        storage.formals = &formals;
        auto& args = storage.values;
        args.resize(formals.size());
        auto& vectors = storage.vectors;
        if (signature.find_first_of("BL") != std::string::npos) vectors.resize(args.size());
        for (std::size_t i = 0; i < args.size(); ++i) {
            const auto& argument = formals[i];
            if (argument.byLayout()) {
                if (!prepareDpiAggregate(f, p, in, storage, i)) return false;
                continue;
            }
            const char dir = argument.formal.direction, code = argument.formal.code();
            const auto& op = ops[argument.first];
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
                    args[i].text = storage.strings.emplace_back(strings_.get(word.a)).c_str();
                    break;
                case 'p':
                    if (word.a >= dpiHandles_.size()) return invalidChandle(p, in);
                    args[i].handle = dpiHandles_[word.a];
                    break;
                case 'l': args[i].bits = (word.a & 1U) | ((word.b & 1U) << 1U); break;
                default: args[i].bits = word.a; break;
            }
        }
        return true;
    }

    bool copyDpiResult(Frame& f, const sir::Process& p, const sir::Instr& in, DpiArguments& storage,
                       const DpiValue& result) {
        const auto& ops = in.operands;
        const auto& signature = ops[2].text;
        const bool task = signature.front() == 'T';
        const auto name = [&] {
            return std::string(task ? "DPI-C task '" : "DPI-C function '") + ops[1].text + "'";
        };
        if (task && result.bits != 0) {
            context_.report(KIRIMA_REPORT_FATAL, 1,
                            reportSite(in.loc, d_.instance(instanceOf(p)).scopeName),
                            name() + " returned nonzero disable status for an active process");
            return false;
        }
        const auto invalidString = [&] {
            designErrorIn(p, in, "null string from " + name());
            return false;
        };
        if (signature.front() == 's' && !result.text) return invalidString();
        // Read all that C wrote before the first change in SV.
        const auto& formals = *storage.formals;
        std::vector<std::vector<W4>> values(ops.size());
        for (std::size_t i = 0; i < formals.size(); ++i) {
            const auto& argument = formals[i];
            if (argument.direction() == 'i') continue;
            const char code = argument.formal.code();
            if (argument.byLayout()) {
                auto& array = storage.arrays[i];
                if (!array) continue;
                const auto& layout = storage.layout(i);
                const auto* data = static_cast<const std::byte*>(array->data());
                for (std::size_t k = 0; k < argument.count; ++k) {
                    const auto& frame = bodyFrame(act_.body)[ops[argument.first + k].asFrame().index()];
                    if (!readForeign(layout.values()[k], data,
                                     sir::dpiArrayElement(d_, frame, argument.formal),
                                     values[argument.first + k]))
                        return invalidString();
                }
            } else if (code == 'B' || code == 'L') {
                values[argument.first] = storage.vectors[i].result(typeOf(ops[argument.first]).width);
            } else {
                if (code == 's' && !storage.values[i].text) return invalidString();
                values[argument.first] = {dpiResult(code, storage.values[i])};
            }
        }
        if (in.result != sir::kNone) temp(in.result) = dpiResult(signature.front(), result);
        for (std::size_t i = 3; i < ops.size(); ++i) {
            const auto& words = values[i];
            if (words.empty()) continue;  // C has no element to write.
            const auto& op = ops[i];
            const auto& frame = bodyFrame(act_.body)[op.asFrame().index()];
            if (sir::isContainer(frame.type)) {
                // The call owns its range, including through a suspended
                // export. Rebuild a value without touching input aliases.
                const auto value = heap_.fromValues(heapPlan().containers()[frame.type.detail.index()], words);
                if (!heapStatus(f, in, value.status)) return false;
                writeFrame(op.asFrame(), W4{value.value.bits, 0});
                continue;
            }
            const auto stride = chunksOf(frame.type);
            for (std::size_t j = 0; j * stride < words.size(); ++j)
                writeFrame(op.asFrame(), j, std::span{words}.subspan(j * stride, stride));
        }
        return true;
    }

    Exit dpiCall(Frame& frame, const sir::Process& p, const sir::Instr& in, const InstrInfo& info,
                 std::uint64_t& steps) {
        DpiArguments storage;
        if (!prepareDpi(frame, p, in, info, storage)) return Exit::Error;
        const bool task = in.operands[2].text.starts_with('T');
        std::set<std::string, std::less<>> returnedStrings;
        const char* file = info.dpiScope && in.loc.file < d_.sources.size()
                               ? d_.sources[in.loc.file].c_str() : nullptr;
        DpiActivation activation{*this, frame, p, in, steps, info.dpiScope != nullptr, task, false, returnedStrings};
        DpiValue result;
        const At at(*this, here(frame, in));
        if (task && info.dpiScope && hasDpiTaskExport_ && kernel::DpiTask::supported()) {
            if (!callForeignTask(activation, info, file, storage.values, result)) return Exit::Error;
        } else {
            kernel::DpiScopes::Entry entry(context_, info.dpiScope, file, in.loc.line,
                                           &activation, invokeDpiExport, &activation.disable);
            result = info.dpi->call(storage.values);
            if (activation.failed) return Exit::Error;
        }
        if (activation.disable.disabled) {
            checkDisabledImport(frame, in, activation.disable, result);
            return activation.transfer;
        }
        return copyDpiResult(frame, p, in, storage, result) ? Exit::Ret : Exit::Error;
    }

    void cancelDpi(Frame& f, std::unique_ptr<PendingDpi>& slot) {
        if (!slot) return;
        auto pending = std::move(slot);
        pending->fiber->cancel();
        if (pending->call.error) std::rethrow_exception(pending->call.error);
        checkDisabledImport(f, pending->site, pending->fiber->disableState(), pending->call.result);
    }

    void checkDisabledImport(Frame& f, const sir::Instr& in,
                             const kernel::DpiScopes::DisableState& state, const DpiValue& result) {
        if (state.calledExport || result.bits != 1) {
            const auto reason = state.calledExport ? " called another export while disabled" :
                                                     " did not return one after disable";
            context_.report(KIRIMA_REPORT_FATAL, 1,
                            reportSite(in.loc, d_.instance(instanceOf(d_.process(f.process))).scopeName),
                            "DPI-C task '" + in.operands[1].text + "'" + reason);
        }
    }

    Exit pumpDpi(Frame& f, std::unique_ptr<PendingDpi> pending, std::uint64_t& steps,
                 std::uint64_t reply) {
        const auto& p = d_.process(f.process);
        const auto& in = pending->site;
        DpiActivation active{*this, f, p, in, steps, true, true, false, pending->returnedStrings, true};
        while (pending->fiber->resume(reply)) {
            const auto& r = pending->fiber->request();
            kernel::DpiScopes::Entry entry(context_, r.scope, pending->file, in.loc.line,
                                           &active, invokeDpiExport);
            reply = invokeDpiExport(&active, r.name, r.signature, r.arguments);
            if (active.entered) {
                f.calls.back().importer = std::move(pending);
                return Exit::Entered;
            }
            if (active.failed) return Exit::Error;
        }
        if (pending->call.error) std::rethrow_exception(pending->call.error);
        return copyDpiResult(f, p, in, pending->arguments, pending->call.result) ? Exit::Entered : Exit::Error;
    }

    Exit startDpi(Frame& f, const sir::Instr& in, const InstrInfo& info, std::uint64_t& steps) {
        const auto& p = d_.process(f.process);
        resumeAt(f) = in.operands.back().asBlock();
        if (!kernel::DpiTask::supported() || !info.dpi) {
            const auto exit = dpiCall(f, p, in, info, steps);
            return exit == Exit::Ret ? Exit::Entered : exit;
        }
        const char* file = in.loc.file < d_.sources.size() ? d_.sources[in.loc.file].c_str() : nullptr;
        auto pending = std::make_unique<PendingDpi>(in, *info.dpi, file);
        if (!prepareDpi(f, p, in, info, pending->arguments)) return Exit::Error;
        pending->call.arguments = pending->arguments.values;
        pending->fiber = kernel::DpiTask::create(context_, info.dpiScope, file, in.loc.line,
                                                  ForeignTaskCall::run, &pending->call);
        if (!pending->fiber) {
            sched_.outOfMemory();
            return Exit::Error;
        }
        return pumpDpi(f, std::move(pending), steps, 0);
    }
