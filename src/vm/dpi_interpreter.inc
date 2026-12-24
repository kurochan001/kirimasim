// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

    // Tokens keep C pointer identity local to this simulation (RUNTIME_ABI 9.6).
    std::vector<void*> dpiHandles_{nullptr};
    bool dpiScopesInitialized_ = false;
    bool hasDpiTaskExport_ = false;
    using DpiExportKey = std::pair<std::string_view, std::string_view>;
    std::map<DpiExportKey, sir::SubroutineId> dpiExports_;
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
        if (signature != body.dpiSignature || args.size() != body.params.size())
            return fail("DPI-C export signature mismatch for '" + std::string(name) + "'");
        const auto address = [&](std::size_t i) {
            return std::bit_cast<void*>(static_cast<std::uintptr_t>(args[i]));
        };
        std::vector<std::vector<W4>> inputs(args.size());
        bool writable = false;
        for (std::size_t i = 0; i < args.size(); ++i) {
            const auto direction = signature[2 * i + 1], code = signature[2 * i + 2];
            const bool packed = code == 'B' || code == 'L';
            writable |= direction != 'i';
            if ((packed || direction != 'i') && !address(i))
                return fail("null argument address passed to DPI-C export '" + std::string(name) + "'");
            if (direction == 'o') continue;
            if (packed) {
                const auto width = body.params[i].type.width;
                const std::size_t count = (width - 1U) / 32U + 1U;
                inputs[i].resize(kernel::wordsFor(width));
                if (code == 'B')
                    kernel::fromCVector<svBitVecVal>({static_cast<const svBitVecVal*>(address(i)), count},
                                                     width, inputs[i]);
                else
                    kernel::fromCVector<svLogicVecVal>({static_cast<const svLogicVecVal*>(address(i)), count},
                                                       width, inputs[i]);
                continue;
            }
            auto bits = args[i];
            if (direction == 'm') transferDpiScalar(code, address(i), bits, false);
            DpiValue value{.bits = bits};
            if (code == 's') {
                value.text = std::bit_cast<const char*>(static_cast<std::uintptr_t>(bits));
                if (!value.text)
                    return fail("null string passed to DPI-C export '" + std::string(name) + "'");
            } else if (code == 'p') {
                value.handle = std::bit_cast<void*>(static_cast<std::uintptr_t>(bits));
            }
            inputs[i].push_back(dpiResult(code, value));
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
        for (std::size_t i = 0; i < outputs.size(); ++i) {
            const auto code = signature[2 * i + 2];
            if (!outputs[i].empty() && code != 'B' && code != 'L')
                outputs[i][0].a = encodeScalar(code, outputs[i][0]);
        }
        if (a.failed) return 0;
        for (std::size_t i = 0; i < outputs.size(); ++i) {
            if (outputs[i].empty()) continue;
            const auto code = signature[2 * i + 2];
            const auto width = body.params[i].type.width;
            if (code == 'B' || code == 'L') {
                const std::size_t count = (width - 1U) / 32U + 1U;
                if (code == 'B')
                    kernel::toCVector<svBitVecVal>(outputs[i], width,
                                                   {static_cast<svBitVecVal*>(address(i)), count});
                else
                    kernel::toCVector<svLogicVecVal>(outputs[i], width,
                                                     {static_cast<svLogicVecVal*>(address(i)), count});
            } else {
                transferDpiScalar(code, address(i), outputs[i][0].a, true);
            }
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
        auto& args = storage.values;
        args.resize(signature.size() / 2);
        // Own the source strings through copy-out. C may return an argument
        // pointer, and interning another string can relocate the kernel pool.
        auto& strings = storage.strings;
        strings.resize(args.size());
        auto& vectors = storage.vectors;
        auto& arrays = storage.arrays;
        if (signature.find_first_of("BL") != std::string::npos) vectors.resize(args.size());
        for (std::size_t i = 0; i < args.size(); ++i) {
            const char dir = signature[2 * i + 1], code = signature[2 * i + 2];
            const auto& op = ops[i + 3];
            if (sir::isDpiArray(dir)) {
                if (arrays.empty()) arrays.resize(args.size());
                const auto& frame = bodyFrame(act_.body)[op.asFrame().index()];
                const auto element = sir::dpiArrayElement(d_, frame, dir);
                const bool dynamic = frame.dims.empty();
                kernel::ContainerToken token{};
                kernel::HeapTypeId type{kernel::kNone};
                std::vector<kernel::DpiRange> ranges;
                auto n = sir::elementCount(frame);
                if (dynamic) {
                    token = kernel::ContainerToken{frameElem(op.asFrame(), 0).a};
                    const auto actual = valueHeapType(frame.type, token);
                    if (!heapStatus(f, in, actual.status)) return false;
                    type = actual.value;
                    const auto size = heap_.size(type, token);
                    if (!heapStatus(f, in, size.status)) return false;
                    if (size.value > std::numeric_limits<int>::max()) {
                        designErrorIn(p, in, "DPI open array length exceeds the C query range");
                        return false;
                    }
                    n = size.value;
                    ranges.push_back({0, static_cast<int>(n) - 1, true});
                } else {
                    ranges.reserve(frame.dims.size());
                    for (const auto dim : frame.dims)
                        ranges.push_back({static_cast<int>(dim.left), static_cast<int>(dim.right)});
                }
                const auto width = element.kind == sir::TypeKind::Real ? 64U :
                                   element.kind == sir::TypeKind::ShortReal ? 32U : element.width;
                auto& array = arrays[i].emplace(code, width, std::move(ranges));
                const auto def = sir::isFourState(element) ? W4{UINT64_MAX, UINT64_MAX} : W4{};
                std::vector<W4> words(chunksOf(element), def);
                for (std::size_t j = 0; j < n; ++j) {
                    if (sir::dpiDirection(dir) != 'o') {
                        if (!dynamic) readFrame(op.asFrame(), j, words);
                        else if (!heapStatus(f, in, heap_.read(type, token, j, words))) return false;
                    }
                    array.setFromSV(j, words);
                }
                args[i].handle = sir::isFixedDpiArray(dir) ? array.data() : &array;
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
        auto& args = storage.values;
        auto& arrays = storage.arrays;
        auto& vectors = storage.vectors;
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
            if (sir::dpiDirection(direction) == 'i') continue;
            const auto& op = ops[i + 3];
            const char code = signature[2 * i + 2];
            if (sir::isDpiArray(direction)) {
                auto& array = arrays[i];
                if (!array) {
                    fail(p, "missing DPI-C array output storage");
                    return false;
                }
                const auto& frame = bodyFrame(act_.body)[op.asFrame().index()];
                if (frame.dims.empty()) {
                    // The call owns its range, including through a suspended
                    // export. Rebuild a value without touching input aliases.
                    const auto count = array->range(1)->size();
                    const auto stride = chunksOf(sir::dpiArrayElement(d_, frame, direction));
                    std::vector<W4> data;
                    if (count > data.max_size() / stride)
                        return heapStatus(f, in, {kernel::HeapError::ResourceLimit});
                    data.resize(count * stride);
                    for (std::size_t j = 0; j < count; ++j)
                        array->getForSV(j, std::span{data}.subspan(j * stride, stride));
                    const auto value = heap_.fromValues(heapPlan().containers()[frame.type.detail.index()], data);
                    if (!heapStatus(f, in, value.status)) return false;
                    writeFrame(op.asFrame(), W4{value.value.bits, 0});
                    continue;
                }
                std::vector<W4> words(chunksOf(frame.type));
                const auto n = sir::elementCount(frame);
                for (std::size_t j = 0; j < n; ++j) {
                    array->getForSV(j, words);
                    writeFrame(op.asFrame(), j, words);
                }
            } else if (code == 'B' || code == 'L')
                writeFrame(op.asFrame(), 0, vectors[i].result(typeOf(op).width));
            else
                writeFrame(op.asFrame(), dpiResult(code, args[i]));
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
