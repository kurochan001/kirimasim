// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "kirimasim/kernel/bits.h"
#include "kirimasim/kernel/context.h"
#include "kirimasim/kernel/wide.h"
#include "vpi_internal.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace kirimasim::kernel {
namespace {
// Approved P1 VPI contract 5 / RUNTIME_ABI 9.4 item 4.
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables,custom-kirimasim-global-state)
thread_local Context* currentVpiContext = nullptr;
}  // namespace
Context* vpiContext() noexcept { return currentVpiContext; }
Vpi::Entry::Entry(Context& c) noexcept : previous_(currentVpiContext) { currentVpiContext = &c; }
Vpi::Entry::~Entry() { currentVpiContext = previous_; }
Vpi::Vpi(Context& c) : context_(c) {}
Vpi::~Vpi() = default;
Vpi::Impl& Vpi::implementation() {
    if (!impl_) impl_ = std::make_unique<Impl>(context_);
    return *impl_;
}
bool Vpi::enabled() const noexcept { return impl_ && impl_->observing; }
Vpi::Impl::~Impl() {
    callbacks.clear();
    sites.clear();
    objects.clear();
    routines.clear();
    for (auto i = libraries.rbegin(); i != libraries.rend(); ++i)
        i->second(i->first);
}
void Vpi::Impl::fail(std::string text, std::string id) {
    message = std::move(text);
    code = std::move(id);
    errorPending = true;
}
void Vpi::Impl::runtimeFailure(std::string text, const VpiObjectInfo* site) {
    fail(std::move(text));
    if (!stack.empty()) {
        if (const auto* call = get(sites[stack.back()->site].handle)) site = &call->info;
    }
    ReportSite position{};
    if (site) position = {site->file, site->scopeName, site->line, 0};
    context.scheduler().runtimeError(message, position);
}
void Vpi::reportError(std::string message) { implementation().fail(std::move(message)); }
void Vpi::Impl::registrationError(std::string text) {
    fail(std::move(text), "VPI-REGISTRATION");
    registrationMessage = message;
}
bool Vpi::registrationFailed() const {
    return impl_ && !impl_->resourceFailure && !impl_->registrationMessage.empty();
}
std::string Vpi::error() const {
    if (!impl_) return {};
    if (impl_->resourceFailure) return "VPI resource";
    if (!impl_->registrationMessage.empty()) return impl_->registrationMessage;
    return impl_->errorPending ? impl_->message : std::string{};
}
vpiHandle Vpi::Impl::add(Object object) {
    if (objects.size() >= std::numeric_limits<std::uint32_t>::max() - 1)
        throw std::length_error("VPI object identifiers exhausted");
    const auto index = static_cast<std::uint32_t>(objects.size());
    objects.push_back(std::make_unique<Object>(std::move(object)));
    const Object& made = *objects.back();
    const auto handle = reinterpret_cast<vpiHandle>(objects.back().get());
    handles.emplace(handle, index);
    if (made.kind == Kind::Object || made.kind == Kind::Bound) {
        firstOfName.try_emplace(made.info.name, index);
        if (made.named) firstNamed.try_emplace(made.info.name, index);
    }
    if (made.kind == Kind::Object) designObjects.push_back(index);
    return handle;
}
Vpi::Impl::Object* Vpi::Impl::get(vpiHandle handle) {
    const auto found = handles.find(handle);
    if (found == handles.end() || !objects[found->second]->live) {
        fail("invalid or released VPI handle");
        return nullptr;
    }
    return objects[found->second].get();
}
const VpiArgument* Vpi::Impl::argument(Object& object) {
    for (auto i = stack.rbegin(); i != stack.rend(); ++i)
        if ((*i)->site == object.site && object.argument < (*i)->arguments.size())
            return &(*i)->arguments[object.argument];
    if (object.site < sites.size() && object.argument < sites[object.site].arguments.size())
        return &sites[object.site].arguments[object.argument];
    fail("argument outside its VPI call");
    return nullptr;
}
VpiObjectInfo Vpi::Impl::info(vpiHandle handle) {
    auto* object = get(handle);
    if (!object) return {};
    auto result = object->info;
    if (object->kind == Kind::Argument) {
        const auto* arg = argument(*object);
        if (!arg) return {};
        if (arg->binding.isSlot)
            for (const auto i : designObjects)
                if (objects[i]->info.name == arg->name) {
                    result = objects[i]->info;
                    break;
                }
        result.type = arg->value.type;
        result.binding = arg->binding;
        // An element of an array argument has its element type; any other
        // argument the type of its object (VPI_SPEC.md, "Objects and
        // iteration").
        if (!result.dimensions.empty()) {
            result.kind = elementType(result);
            result.dimensions.clear();
        }
        if (!arg->name.empty()) result.name = arg->name;
        result.kind = arg->kind != 0              ? arg->kind
                      : arg->name.empty()         ? vpiConstant
                      : arg->binding.net          ? vpiNet
                      : variableType(result.kind) ? result.kind
                      : arg->value.type.real      ? vpiRealVar
                                                  : vpiReg;
    }
    return result;
}
bool Vpi::Impl::contains(const SlotLayout& layout, SlotBits at, std::uint32_t width) noexcept {
    return layout.domain != Domain::Handle && at.elem < layout.elements && at.lsb <= layout.width &&
           width <= layout.width - at.lsb;
}
VpiValue Vpi::Impl::read(const VpiObjectInfo& info) {
    if (!info.dimensions.empty()) {
        fail("VPI memory value requires an element handle");
        return {};
    }
    VpiValue out{info.type, std::vector<W4>(wide::chunks(info.type.width))};
    const auto& binding = info.binding;
    if (binding.isSlot) {
        if (binding.slot.slot.index() >= context.store().size()) {
            fail("VPI slot unavailable in this phase");
            return out;
        }
        const auto& layout = context.store().layout(binding.slot.slot);
        if (!contains(layout, binding.slot, info.type.width)) {
            fail("VPI selection is outside its object");
            return out;
        }
        const auto* words = context.store().element(binding.slot.slot, binding.slot.elem);
        const std::size_t stride = layout.domain == Domain::Four ? 2 : 1;
        for (std::uint32_t bit = 0; bit < info.type.width; ++bit) {
            const auto b = bit + binding.slot.lsb;
            out.words[bit / 64].a |= ((words[(b / 64) * stride] >> (b % 64)) & 1U) << (bit % 64);
            if (stride == 2)
                out.words[bit / 64].b |= ((words[(b / 64) * stride + 1] >> (b % 64)) & 1U)
                                         << (bit % 64);
        }
        // VPI represents floating-point scalar values as doubles. A
        // shortreal slot holds only its IEEE 754 binary32 bits.
        if (info.type.real && info.type.width == 32) {
            const auto bits = static_cast<std::uint32_t>(out.words.front().a);
            const double number = std::bit_cast<float>(bits);
            out.words.front().a = std::bit_cast<std::uint64_t>(number);
        }
    } else if (binding.read) {
        if (!binding.read(binding, out.words)) {
            fail("expired VPI argument binding");
            return {};
        }
    } else {
        fail("VPI object has no live value binding");
        return {};
    }
    return out;
}
VpiValue Vpi::Impl::read(vpiHandle handle) {
    auto* object = get(handle);
    if (!object) return {};
    if (object->parameter) return object->parameter->value;
    if (object->kind == Kind::Constant)
        return {{32, false, true, false}, {{static_cast<std::uint64_t>(object->constant), 0}}};
    if (object->kind == Kind::Argument) {
        const auto* arg = argument(*object);
        if (!arg) return {};
        if (arg->binding.isSlot || arg->binding.read) return read(info(handle));
        if (!arg->available) {
            fail(arg->kind == vpiStringVar || arg->kind == vpiArrayVar
                     ? "VPI container value conversion is unsupported"
                     : "VPI expression value is unavailable outside its invocation");
            return {};
        }
        if (!arg->evaluate) return arg->value;
        // IEEE 1800-2023 37.3.5: every read evaluates the whole expression.
        VpiValue out{arg->value.type, std::vector<W4>(wide::chunks(arg->value.type.width))};
        if (!arg->evaluate(arg->context, arg->evaluator, out.words)) {
            fail("VPI argument evaluation failed");
            return {};
        }
        return out;
    }
    if (object->kind == Kind::Call) {
        for (auto i = stack.rbegin(); i != stack.rend(); ++i)
            if ((*i)->site == object->site) return (*i)->result;
        fail("VPI call value outside its invocation");
        return {};
    }
    return read(object->info);
}
bool Vpi::Impl::write(const VpiObjectInfo& target, const VpiValue& value, int flag) {
    if (!target.dimensions.empty()) {
        fail("VPI memory write requires an element handle");
        return false;
    }
    if (!runtime) {
        fail("VPI writes are not allowed during compilation");
        return false;
    }
    // Both scalar and array writes reject the read-only region at entry.
    // Delayed writes run in the Active region.
    const auto& binding = target.binding;
    if (binding.net) {
        // A bit of a writable net takes a deposit, not a force or a release
        // (VPI_SPEC.md, "Bits of a net").
        const bool bit = target.kind == vpiNetBit;
        if (!binding.netWritable || !binding.isSlot || (target.kind != vpiNet && !bit) ||
            (target.indexed && !bit)) {
            fail("VPI net write requires a verified whole physical declaration");
            return false;
        }
        if (bit && flag != vpiNoDelay) {
            fail("VPI force and release of a net bit are unsupported");
            return false;
        }
        const auto kind = flag == vpiNoDelay     ? NetWriteKind::Deposit
                          : flag == vpiForceFlag ? NetWriteKind::Force
                                                 : NetWriteKind::Release;
        if (flag != vpiNoDelay && flag != vpiForceFlag && flag != vpiReleaseFlag) {
            fail("unsupported VPI net-write flag");
            return false;
        }
        auto& scheduler = context.scheduler();
        const bool wasEnding = scheduler.ending();
        const auto result = scheduler.writeNet(binding.slot, value.words, kind);
        if (result.error != StrengthError::None) {
            fail("unsupported or failed VPI physical net write");
            return false;
        }
        return wasEnding || !scheduler.ending();
    }
    if (!binding.writable) {
        fail("VPI write to readonly or unsupported net target");
        return false;
    }
    if (binding.isSlot) {
        auto& scheduler = context.scheduler();
        const auto& at = binding.slot;
        if (at.slot.index() >= context.store().size()) {
            fail("invalid VPI slot target");
            return false;
        }
        const auto& layout = context.store().layout(at.slot);
        if (!contains(layout, at, value.type.width)) {
            fail("VPI write is outside its object");
            return false;
        }
        std::vector<std::uint64_t> words;
        words.reserve(value.words.size() * (layout.domain == Domain::Four ? 2 : 1));
        for (const auto w : value.words) {
            words.push_back(w.a);
            if (layout.domain == Domain::Four) words.push_back(w.b);
        }
        if (value.type.real && value.type.width == 32) {
            const auto number = std::bit_cast<double>(words.front());
            words.front() = std::bit_cast<std::uint32_t>(static_cast<float>(number));
        }
        if (flag == vpiNoDelay)
            scheduler.write(at, words.data());
        else if (flag == vpiForceFlag || flag == vpiReleaseFlag) {
            if (at.lsb != 0 || (at.width != 0 && at.width != layout.width)) {
                fail("partial variable VPI force is unsupported");
                return false;
            }
            scheduler.vpiForce(at, words.data(), flag == vpiReleaseFlag);
        } else {
            fail("unsupported VPI write flag");
            return false;
        }
        return !scheduler.ending();
    }
    if (flag != vpiNoDelay || !binding.write) {
        fail("unsupported write to transient VPI binding");
        return false;
    }
    if (!binding.write(binding, value.words)) {
        fail("expired or readonly VPI binding");
        return false;
    }
    return true;
}
void Vpi::ownLibrary(void* library, void (*close)(void*)) {
    implementation().libraries.emplace_back(library, close);
}
bool Vpi::startup(void (**routines)()) {
    linkApi();
    auto& host = implementation();
    host.observing = true;
    Entry entry(context_);
    try {
        for (auto* p = routines; *p; ++p)
            (*p)();
    } catch (...) {
        host.fail("exception from VPI startup");
    }
    return host.registrationMessage.empty() && !host.errorPending && !host.resourceFailure;
}
std::vector<VpiRoutine> Vpi::routines() const {
    std::vector<VpiRoutine> out;
    if (impl_)
        for (const auto& routine : impl_->routines)
            out.push_back(routine.description);
    return out;
}
void Vpi::configure(std::vector<std::string> argv, std::string version, int precision,
                    bool observe) {
    const bool alreadyObserving = enabled();
    auto& host = implementation();
    host.observing = alreadyObserving || observe;
    host.argv = std::move(argv);
    host.version = std::move(version);
    host.precision = precision;
    host.argvPointers.clear();
    for (auto& arg : host.argv)
        host.argvPointers.push_back(arg.data());
}
vpiHandle Vpi::object(VpiObjectInfo info) {
    Impl::Object row;
    row.info = std::move(info);
    auto& host = implementation();
    const auto handle = host.add(std::move(row));
    const auto& made = host.get(handle)->info;
    if (made.kind == vpiModule || made.kind == vpiGenScope)
        context_.dpiScopes().reflect(made.name, handle);
    return handle;
}
vpiHandle Vpi::parameter(VpiObjectInfo info, VpiValue value, int constantType, bool local,
                         std::string text) {
    Impl::Object row;
    row.info = std::move(info);
    row.parameter = std::make_unique<Impl::Parameter>(
        Impl::Parameter{std::move(value), constantType, local, std::move(text)});
    return implementation().add(std::move(row));
}
vpiHandle Vpi::timingObject(VpiTimingObject object) {
    auto& h = implementation();
    // The object is reached through its instance; it has no name (37.39,
    // 37.40). Its terms are reached through it.
    Impl::Object owner;
    owner.info = object.info;
    owner.named = false;
    owner.timing = std::make_unique<Impl::Timing>();
    const auto handle = h.add(std::move(owner));
    auto& timing = *h.get(handle)->timing;
    const auto term = [&](const VpiTerm& written, int type) {
        Impl::Object made;
        made.kind = Impl::Kind::Bound;
        made.named = false;
        made.parent = handle;
        made.info.kind = type;
        made.info.scopeName = object.info.scopeName;
        made.info.file = object.info.file;
        made.info.line = object.info.line;
        made.timing = std::make_unique<Impl::Timing>();
        made.timing->term = written;
        return h.add(std::move(made));
    };
    for (const auto& input : object.inputs)
        timing.inputs.push_back(term(input, vpiPathTerm));
    for (const auto& output : object.outputs)
        timing.outputs.push_back(term(output, vpiPathTerm));
    const int type = object.info.kind == vpiTchk ? vpiTchkTerm : vpiPathTerm;
    if (object.data) timing.data.push_back(term(*object.data, type));
    if (object.reference) timing.reference = term(*object.reference, vpiTchkTerm);
    timing.object = std::move(object);
    return handle;
}
bool Vpi::compileCall(std::uint32_t site, std::uint32_t routine, std::string scope,
                      std::span<const VpiArgument> arguments, VpiType result, int unit,
                      int precision, std::string file, std::uint32_t line) {
    auto& host = implementation();
    if (routine >= host.routines.size()) {
        host.fail("invalid VPI routine ID");
        return false;
    }
    if (host.sites.size() <= site) host.sites.resize(std::size_t{site} + 1);
    auto& row = host.sites[site];
    if (row.handle) return true;
    if (host.routines[routine].description.result != result) {
        host.fail("VPI call result differs from registered signature");
        return false;
    }
    for (const auto& argument : arguments) {
        if (!argument.declaration) continue;
        const auto& shape = *argument.declaration;
        const auto span = shape.left >= shape.right
                              ? std::uint64_t(shape.left) - std::uint64_t(shape.right)
                              : std::uint64_t(shape.right) - std::uint64_t(shape.left);
        const auto type = argument.value.type;
        if (shape.left < INT32_MIN || shape.left > INT32_MAX || shape.right < INT32_MIN ||
            shape.right > INT32_MAX || type.real || type.width == 0 || span != type.width - 1 ||
            (shape.scalar && (shape.integer || type.width != 1)) ||
            (shape.integer && type.width != 32)) {
            host.fail("invalid VPI argument declaration");
            return false;
        }
    }
    row.routine = routine;
    row.arguments.assign(arguments.begin(), arguments.end());
    row.result = result;
    Impl::Object call;
    call.kind = Impl::Kind::Call;
    call.site = site;
    call.info.name = std::move(scope);
    call.info.type = result;
    call.info.scopeName = call.info.name;
    call.info.parentName = call.info.name;
    call.info.unit = unit;
    call.info.precision = precision;
    call.info.file = std::move(file);
    call.info.line = line;
    call.info.kind = host.routines[routine].description.task ? vpiSysTaskCall : vpiSysFuncCall;
    row.handle = host.add(std::move(call));
    for (std::uint32_t i = 0; i < arguments.size(); ++i) {
        Impl::Object arg;
        arg.kind = Impl::Kind::Argument;
        arg.site = site;
        arg.argument = i;
        arg.info.type = arguments[i].value.type;
        if (const auto& declaration = arguments[i].declaration) {
            const auto& shape = *declaration;
            arg.info.left = shape.left;
            arg.info.right = shape.right;
            arg.info.scalar = shape.scalar;
            if (shape.kind != 0)
                arg.info.kind = shape.kind;
            else if (shape.integer)
                arg.info.kind = vpiIntegerVar;
        }
        arg.info.unit = unit;
        arg.info.precision = precision;
        arg.info.scopeName = host.get(row.handle)->info.scopeName;
        arg.info.file = host.get(row.handle)->info.file;
        arg.info.line = host.get(row.handle)->info.line;
        row.handles.push_back(host.add(std::move(arg)));
    }
    auto& data = host.routines[routine].data;
    if (data.compiletf) {
        Impl::Invocation invocation{
            site, row.arguments, {result, std::vector<W4>(wide::chunks(result.width))}};
        host.stack.push_back(&invocation);
        Entry entry(context_);
        try {
            data.compiletf(data.user_data);
        } catch (...) {
            host.fail("exception from VPI compiletf");
        }
        host.stack.pop_back();
    }
    return host.registrationMessage.empty() && !host.errorPending && !host.resourceFailure;
}
bool Vpi::acceptsArguments(std::uint32_t site,
                           std::span<const VpiArgument> supplied) const noexcept {
    if (!impl_ || site >= impl_->sites.size() || !impl_->sites[site].handle) return false;
    const auto& declared = impl_->sites[site].arguments;
    if (declared.size() != supplied.size()) return false;
    for (std::size_t i = 0; i < declared.size(); ++i)
        if (declared[i].value.type != supplied[i].value.type) return false;
    return true;
}
VpiValue Vpi::call(std::uint32_t site, std::span<const VpiArgument> arguments) {
    auto& host = implementation();
    if (site >= host.sites.size() || !host.sites[site].handle) {
        host.fail("uncompiled VPI call site");
        return {};
    }
    const auto routine = host.sites[site].routine;
    const auto result = host.sites[site].result;
    Impl::Invocation invocation{
        site, arguments, {result, std::vector<W4>(wide::chunks(result.width))}};
    const auto control = host.controlSerial;
    host.stack.push_back(&invocation);
    Entry entry(context_);
    try {
        const auto& data = host.routines[routine].data;
        data.calltf(data.user_data);
    } catch (...) {
        host.runtimeFailure("exception from VPI calltf");
    }
    host.stack.pop_back();
    host.stoppedCall = host.controlSerial != control && context_.scheduler().ending();
    return std::move(invocation.result);
}
bool Vpi::lastCallStopped() const noexcept { return impl_ && impl_->stoppedCall; }
void Vpi::detachBindings(void* owner) noexcept {
    if (!impl_) return;
    const auto detach = [&](VpiBinding& binding) {
        if (binding.owner == owner) {
            binding.owner = nullptr;
            binding.sameActivation = nullptr;
            binding.read = nullptr;
            binding.write = nullptr;
            binding.writable = false;
        }
    };
    for (auto& object : impl_->objects)
        detach(object->info.binding);
    for (auto& site : impl_->sites)
        for (auto& argument : site.arguments)
            detach(argument.binding);
    for (auto& callback : impl_->callbacks)
        detach(callback->target.binding);
    for (auto& pending : impl_->pending)
        detach(pending.target.binding);
}
bool Vpi::endCompile() {
    if (!impl_) return true;
    auto& host = *impl_;
    if (!host.compileEnded) {
        host.compileEnded = true;
        const auto count = host.callbacks.size();
        for (std::uint32_t i = 0; i < count; ++i) {
            if (host.callbacks[i]->data.reason == cbEndOfCompile) dispatch(i, 1);
            if (context_.scheduler().ending() || host.resourceFailure ||
                !host.registrationMessage.empty())
                return false;
        }
    }
    return !context_.scheduler().ending() && !host.resourceFailure &&
           host.registrationMessage.empty();
}
void Vpi::beginRuntime() {
    if (!impl_ || impl_->runtime || !endCompile()) return;
    auto& h = *impl_;
    h.runtime = true;
    for (std::uint32_t i = 0; i < h.callbacks.size(); ++i) {
        auto& cb = *h.callbacks[i];
        if (!cb.live) continue;
        if (cb.globalTime) cb.target.unit = h.precision;
        const auto region = Impl::callbackRegion(cb.data.reason);
        if (!region) continue;
        const auto ticks = h.callbackDelay(cb.data.reason, &cb.time, cb.target.unit);
        if (ticks) context_.scheduler().vpiSchedule(*region, i, cb.generation, *ticks);
    }
}
void Vpi::start() {
    if (!impl_) return;
    impl_->runtime = true;
    const auto count = impl_->callbacks.size();
    for (std::uint32_t i = 0; i < count; ++i)
        if (impl_->callbacks[i]->data.reason == cbStartOfSimulation) dispatch(i, 1);
}
void Vpi::finish() {
    if (!impl_ || impl_->finished) return;
    impl_->finished = true;
    const auto count = impl_->callbacks.size();
    for (std::uint32_t i = 0; i < count; ++i)
        if (impl_->callbacks[i]->data.reason == cbEndOfSimulation) dispatch(i, 1);
}
bool Vpi::watches(SlotId slot) const noexcept {
    if (!impl_) return false;
    for (const auto id : impl_->valueChanges) {
        const auto& cb = *impl_->callbacks[id];
        if (cb.live && cb.target.binding.isSlot && cb.target.binding.slot.slot == slot) return true;
    }
    return false;
}
void Vpi::changed(SlotId slot, std::uint32_t element, const std::uint64_t* words) {
    if (!impl_) return;
    auto& host = *impl_;
    // A callback removed while the list is walked leaves it afterwards; one
    // registered meanwhile hears of the next change.
    struct Telling {
        Impl& host;
        explicit Telling(Impl& h) : host(h) { ++host.notifying; }
        Telling(const Telling&) = delete;
        Telling& operator=(const Telling&) = delete;
        ~Telling() {
            if (--host.notifying != 0 || !host.valueChangesStale) return;
            host.valueChangesStale = false;
            std::erase_if(host.valueChanges,
                          [&](std::uint32_t id) { return !host.callbacks[id]->live; });
        }
    } telling(host);
    const auto count = host.valueChanges.size();
    for (std::size_t k = 0; k < count; ++k) {
        auto& cb = *host.callbacks[host.valueChanges[k]];
        // A watched strength callback hears of the change from its watch.
        if (!cb.live || !cb.target.binding.isSlot || cb.target.binding.slot.slot != slot ||
            cb.target.binding.slot.elem != element || cb.watch)
            continue;
        auto value = host.read(cb.target);
        const auto& layout = context_.store().layout(slot);
        const std::size_t stride = layout.domain == Domain::Four ? 2U : 1U;
        for (std::uint32_t b = 0; b < value.type.width; ++b) {
            const auto at = b + cb.target.binding.slot.lsb;
            const auto mask = std::uint64_t{1} << (b % 64);
            value.words[b / 64].a = (value.words[b / 64].a & ~mask) |
                                    (((words[(at / 64) * stride] >> (at % 64)) & 1U) << (b % 64));
            value.words[b / 64].b =
                (value.words[b / 64].b & ~mask) |
                (stride == 2 ? (((words[(at / 64) * stride + 1] >> (at % 64)) & 1U) << (b % 64))
                             : 0);
        }
        if (std::equal(value.words.begin(), value.words.end(), cb.last.words.begin(),
                       cb.last.words.end(), [](W4 a, W4 b) { return a.a == b.a && a.b == b.b; }))
            continue;
        cb.last = std::move(value);
        host.invoke(cb);
    }
}
void Vpi::Impl::strengthNotice(void* frame, SlotBits, std::span<const StrengthRange>,
                               std::span<const StrengthRange>) noexcept {
    auto& cb = *static_cast<Callback*>(frame);
    if (!cb.live || cb.strengthDue || cb.host == nullptr) return;
    try {
        cb.host->strengthDue.push_back(cb.ordinal);
        cb.strengthDue = true;
    } catch (...) {
        cb.host->resourceFailure = true;
    }
}
void Vpi::strengthsPublished() {
    if (!impl_ || impl_->strengthDue.empty()) return;
    auto& host = *impl_;
    // Called once the publication has ended, so a callback may write nets.
    const auto due = std::exchange(host.strengthDue, {});
    for (const auto id : due) {
        auto& cb = *host.callbacks[id];
        cb.strengthDue = false;
        if (!cb.live) continue;
        auto value = host.read(cb.target);
        std::vector<StrengthRange> now;
        host.strengths(cb.target, value, now);
        if (now == cb.strengths) continue;
        cb.strengths = std::move(now);
        cb.last = std::move(value);
        host.invoke(cb);
    }
}
bool Vpi::scheduledLive(std::uint32_t id, std::uint64_t generation) const noexcept {
    if (!impl_) return false;
    if (id >= 0x80000000U) {
        const auto i = id - 0x80000000U;
        return i < impl_->pending.size() && impl_->pending[i].live &&
               impl_->pending[i].generation == generation;
    }
    return id < impl_->callbacks.size() && impl_->callbacks[id]->live &&
           impl_->callbacks[id]->generation == generation;
}
void Vpi::nextTime() {
    if (!impl_) return;
    // Only registrations since the preceding advance can still be waiting.
    // A canceled handle remains a tombstone until this batch is consumed.
    for (const auto id : impl_->nextTimeCallbacks) {
        const auto& cb = *impl_->callbacks[id];
        if (cb.live) context_.scheduler().vpiSchedule(Region::PreActive, id, cb.generation, 0);
    }
    impl_->nextTimeCallbacks.clear();
}
void Vpi::dispatch(std::uint32_t id, std::uint64_t generation) {
    if (!impl_) return;
    auto& host = *impl_;
    if (id >= 0x80000000U) {
        const auto i = id - 0x80000000U;
        if (i < host.pending.size()) {
            auto& p = host.pending[i];
            if (p.live && p.generation == generation) {
                p.live = false;
                auto update = std::move(p);
                host.write(update.target, update.value, vpiNoDelay);
            }
        }
        return;
    }
    if (id >= host.callbacks.size()) return;
    auto& cb = *host.callbacks[id];
    if (!cb.live || cb.generation != generation) return;
    if (cb.data.reason != cbValueChange) cb.live = false;
    host.invoke(cb);
}
void Vpi::Impl::invoke(Callback& cb) {
    if (cb.data.reason == cbValueChange || cb.data.reason == cbStartOfSimulation ||
        cb.data.reason == cbEndOfSimulation) {
        const auto region = cb.data.reason == cbStartOfSimulation ? Region::PreActive
                            : cb.data.reason == cbEndOfSimulation
                                ? Region::Postponed
                                : context.scheduler().executingRegion();
        if (!context.scheduler().vpiCallbackPoint(region, cb.data.reason == cbEndOfSimulation))
            return;
    }

    auto data = cb.data;
    auto time = cb.time;
    auto value = cb.value;
    if (data.time) {
        time.high = static_cast<std::uint32_t>(context.scheduler().time() >> 32);
        time.low = static_cast<std::uint32_t>(context.scheduler().time());
        if (time.type == vpiScaledRealTime)
            time.real = static_cast<double>(context.scheduler().time()) *
                        std::pow(10.0, precision - cb.target.unit);
        data.time = &time;
    }
    if (data.value) {
        if (value.format != vpiSuppressVal) {
            const auto snapshot = cb.data.reason == cbValueChange ? cb.last : read(cb.target);
            if (errorPending || !convert(&value, snapshot, cb.storage, cb.target))
                value.format = vpiSuppressVal;
        }
        data.value = &value;
    }
    Entry entry(context);
    // A start-of-time-slot callback may ask for another in its own region.
    const int starting = data.reason == cbAtStartOfSimTime ? 1 : 0;
    startCallbacks += starting;
    try {
        context.scheduler().raceEvent(RaceKind::Callback, cb.ordinal,
                                      static_cast<std::uint32_t>(data.reason),
                                      std::as_bytes(std::span(cb.target.name)));
        data.cb_rtn(&data);
    } catch (...) {
        runtimeFailure("exception from VPI callback", &cb.target);
    }
    startCallbacks -= starting;
}
}  // namespace kirimasim::kernel
