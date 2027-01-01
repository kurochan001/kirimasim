// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "kirimasim/kernel/bits.h"
#include "kirimasim/kernel/context.h"
#include "kirimasim/kernel/entry_list.h"
#include "kirimasim/kernel/format.h"
#include "kirimasim/kernel/wide.h"
#include "vpi_internal.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <stdexcept>
#if defined(__unix__) || defined(__APPLE__)
#include <pthread.h>
#include <signal.h>
#endif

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
    clearSignals();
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
    errorState = vpiPLI;
    errorFile.clear();
    errorLine = 0;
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
vpiHandle Vpi::interactiveScope() const noexcept {
    return impl_ ? impl_->interactiveScope : nullptr;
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
    if (object.holder() == 0 && object.parent && object.kind != Kind::Callback)
        if (const auto whole = handles.find(object.parent); whole != handles.end()) {
            object.thread = objects[whole->second]->thread;
            object.frame = objects[whole->second]->frame;
            object.instance = objects[whole->second]->instance;
        }
    object.info.owned = object.info.owned || object.instance != 0;
    if (const auto holder = object.holder(); holder != 0 || object.kind == Kind::Iterator) {
        // Its place is used again, so its handle is a number, which is odd as
        // no address of an object is.
        const auto handle = std::bit_cast<vpiHandle>(passing += 2);
        if (holder != 0) runningParts[holder].push_back(handle);
        auto made = std::make_unique<Object>(std::move(object));
        if (freePlaces.empty()) {
            handles.emplace(handle, static_cast<std::uint32_t>(objects.size()));
            objects.push_back(std::move(made));
        } else {
            handles.emplace(handle, freePlaces.back());
            objects[freePlaces.back()] = std::move(made);
            freePlaces.pop_back();
        }
        return handle;
    }
    const auto index = static_cast<std::uint32_t>(objects.size());
    objects.push_back(std::make_unique<Object>(std::move(object)));
    const Object& made = *objects.back();
    const auto handle = reinterpret_cast<vpiHandle>(objects.back().get());
    handles.emplace(handle, index);
    // Ports are reached through the module. An internal signal of the same
    // name retains its own identity, value and lookup by name.
    if ((made.kind == Kind::Object || made.kind == Kind::Bound) && made.info.kind != vpiPort) {
        firstOfName.try_emplace(made.info.name, index);
        if (made.named) firstNamed.try_emplace(made.info.name, index);
    }
    if (made.kind == Kind::Object) designObjects.push_back(index);
    return handle;
}
/// Ends an object whose handle is a number.
void Vpi::Impl::release(vpiHandle handle) {
    const auto found = handles.find(handle);
    if (found == handles.end()) return;
    auto& object = objects[found->second];
    if (const auto holder = object->holder(); holder != 0)
        if (const auto parts = runningParts.find(holder); parts != runningParts.end())
            // Most go soon after they came.
            if (const auto part = std::find(parts->second.rbegin(), parts->second.rend(), handle);
                part != parts->second.rend())
                parts->second.erase(std::next(part).base());
    freePlaces.push_back(found->second);
    object.reset();
    handles.erase(found);
}
Vpi::Impl::Object* Vpi::Impl::get(vpiHandle handle) {
    const auto found = handles.find(handle);
    if (found == handles.end() || !objects[found->second]->live) {
        fail("invalid or released VPI handle");
        return nullptr;
    }
    return objects[found->second].get();
}
const VpiArgument* Vpi::Impl::argument(const Object& object, bool activeOnly) {
    for (auto i = stack.rbegin(); i != stack.rend(); ++i)
        if ((*i)->site == object.site && object.argument < (*i)->arguments.size())
            return &(*i)->arguments[object.argument];
    if (activeOnly) return nullptr;
    if (object.site < sites.size() && object.argument < sites[object.site].arguments.size())
        return &sites[object.site].arguments[object.argument];
    fail("argument outside its VPI call");
    return nullptr;
}
/// Where an argument is that a call has only the value of: an element of a
/// container, or a part of an object. The source tells the way there.
std::optional<VpiObjectInfo> Vpi::Impl::argumentElement(Object& object) {
    const auto* arg = argument(object);
    const auto* written = modelOf(object);
    if (arg->binding.isSlot || arg->binding.read || arg->reflected || !written) return std::nullopt;
    const Quiet quiet(*this);
    const auto row = static_cast<std::uint32_t>(written - model.data());
    const auto source = modelHandle(row);
    auto found = modelSelect(source);
    if (!found && !errorPending)
        if (const auto place = standsFor(source); place && *place) found = info(*place);
    if (!found ||
        (found->steps.empty() && !found->managed && !found->binding.isSlot && !found->binding.read))
        return std::nullopt;
    return found;
}
/// The object there, that stays when the call is over.
vpiHandle Vpi::Impl::argumentObject(vpiHandle handle) {
    auto* object = get(handle);
    if (!object || object->kind != Kind::Argument || !argumentElement(*object)) return nullptr;
    const Quiet quiet(*this);
    const auto* written = modelOf(*object);
    return selectedNow(modelHandle(static_cast<std::uint32_t>(written - model.data())), false);
}
/// The name and the index of an argument that is a part of a variable or of a
/// net, unless its indices select another part by now.
void Vpi::Impl::nameSelect(VpiObjectInfo& argument, const VpiModelObject& written) {
    const Quiet quiet(*this);
    const auto at = modelSelect(modelHandle(static_cast<std::uint32_t>(&written - model.data())));
    if (!at || !at->binding.isSlot || at->binding.slot.slot != argument.binding.slot.slot ||
        at->binding.slot.elem != argument.binding.slot.elem ||
        at->binding.slot.lsb != argument.binding.slot.lsb)
        return;
    argument.name = at->name;
    argument.leafName = at->leafName;
    argument.parentName = at->parentName;
    argument.scalar = at->scalar;
    argument.indexed = at->indexed;
    argument.index = at->index;
}
/// An argument that names a ref port or a part of one is a reference (37.15).
void Vpi::Impl::nameReference(VpiObjectInfo& argument, const VpiModelObject& written) {
    const auto path = std::ranges::find(written.texts, vpiFullName, &VpiModelText::property);
    argument.kind = vpiRefObj;
    argument.name = path == written.texts.end() ? written.name : path->value;
    argument.leafName = written.name;
}
VpiObjectInfo Vpi::Impl::info(vpiHandle handle) {
    auto found = described(handle);
    // 37.17: whether the union is packed is what its type says.
    if (structured(found.kind) && found.dimensions.empty() && !found.structure)
        found.overlaid = separate(typeOf(handle));
    connectedShape(handle, found);
    return found;
}
VpiObjectInfo Vpi::Impl::described(vpiHandle handle) {
    auto* object = get(handle);
    if (!object) return {};
    if (object->kind == Kind::Model)
        if (auto selected = modelSelect(handle)) return *std::move(selected);
    auto result = object->info;
    if (object->kind == Kind::Argument) {
        const auto* arg = argument(*object);
        if (!arg) return {};
        if (object->info.kind == vpiPartSelect) {
            result.binding = arg->binding;
            result.type = arg->value.type;
            result.name = arg->name;
            if (const auto* written = modelOf(*object); written && written->type == vpiRefObj)
                nameReference(result, *written);
            return result;
        }
        if (auto element = argumentElement(*object)) return *std::move(element);
        if (!arg->reflected && arg->kind == vpiArrayVar) {
            // One of an activation or of an object, during the call.
            result.kind = result.elementKind = vpiArrayVar;
            result.managed = result.automatic = true;
            result.elements = arg->elements;
            result.binding = arg->binding;
            if (!result.binding.read)
                result.binding.read = [](const VpiBinding&, std::span<W4>) { return false; };
            result.name = arg->name;
            return result;
        }
        // A port and its internal signal can share a name. As with
        // vpi_handle_by_name, a value argument denotes the internal signal.
        if (arg->binding.isSlot) {
            const auto found = firstNamed.find(arg->name);
            if (found != firstNamed.end()) result = objects[found->second]->info;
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
        // Without a declared range, the type of the operand has the bounds.
        if (arg->binding.read && result.type.width > 1 &&
            !sites[object->site].arguments[object->argument].declaration)
            shape(result, typeOf(handle));
        if (!arg->name.empty()) result.name = arg->name;
        // The variable of a call has no path before its name.
        if (arg->binding.read && result.leafName.empty()) result.leafName = arg->name;
        result.kind = arg->kind != 0                        ? arg->kind
                      : arg->name.empty() && !arg->variable ? vpiConstant
                      : arg->binding.net          ? (netType(result.kind) ? result.kind : vpiNet)
                      : variableType(result.kind) ? result.kind
                      : arg->value.type.real      ? vpiRealVar
                                                  : vpiReg;
        // What the source has there tells which select or other expression it is.
        const auto* written = modelOf(*object);
        if (written && (written->type == vpiBitSelect || written->type == vpiPartSelect ||
                        written->type == vpiIndexedPartSelect ||
                        (arg->kind != 0 && written->type != vpiVarSelect)))
            result.kind = written->type;
        // A member of a packed structure has a type of its own (37.17).
        else if (arg->binding.isSlot && !result.structure && structured(result.kind))
            shape(result, typeOf(handle));
        if (written && written->type == vpiRefObj)
            nameReference(result, *written);
        else if (written && arg->binding.isSlot)
            nameSelect(result, *written);
        // 37.17, detail 7: an element of an array.
        result.selected = written && written->type == vpiVarSelect && !result.binding.net;
    }
    return result;
}
bool Vpi::Impl::contains(const SlotLayout& layout, SlotBits at, std::uint32_t width) noexcept {
    return layout.domain != Domain::Handle && at.elem < layout.elements && at.lsb <= layout.width &&
           width <= layout.width - at.lsb;
}
std::optional<std::uint64_t> Vpi::Impl::handleWord(const VpiObjectInfo& info) {
    if (info.steps.empty()) return rootWord(info);
    const auto words = elementWords(info);
    return words ? std::optional(words->front().a) : std::nullopt;
}
/// The handle in the variable that an object or the way to it starts from.
std::optional<std::uint64_t> Vpi::Impl::rootWord(const VpiObjectInfo& info) {
    const bool managed = info.managed || !info.steps.empty();
    if (managed && info.binding.read) {
        // The handle itself, of which an element may have its own width.
        auto whole = info.binding;
        whole.slot.lsb = 0;
        whole.rootWidth = whole.slot.width = 64;
        std::array<W4, 1> held{};
        if (whole.read(whole, held)) return held[0].a;
        fail("expired VPI argument binding");
        return std::nullopt;
    }
    const auto& store = context.store();
    const auto& at = info.binding.slot;
    if (!managed || at.slot.index() >= store.size() ||
        store.layout(at.slot).domain != kirimasim::kernel::Domain::Handle ||
        at.elem >= store.layout(at.slot).elements) {
        fail("invalid VPI handle storage");
        return std::nullopt;
    }
    return store.element(at.slot, at.elem)[0];
}
std::optional<std::string> Vpi::Impl::argumentText(const VpiArgument& argument) {
    if (!argument.evaluate) {
        fail("VPI expression value is unavailable outside its invocation");
        return std::nullopt;
    }
    // As for a number, every read evaluates the expression (37.3.5).
    std::array<W4, 1> held{};
    if (!argument.evaluate(argument.context, argument.evaluator, held)) {
        fail("VPI argument evaluation failed");
        return std::nullopt;
    }
    return std::string(context.strings().get(held[0].a));
}
std::optional<std::uint64_t> Vpi::Impl::containerSize(const VpiObjectInfo& info) {
    const auto bits = handleWord(info);
    if (!bits) return std::nullopt;
    if (info.kind == vpiStringVar) return context.strings().get(*bits).size();
    if (*bits == 0) return 0;
    const ContainerToken token{*bits};
    auto& heap = context.heap();
    const auto type = heap.actualType(token);
    if (type) {
        const auto size = heap.size(type.value, token);
        if (size) return size.value;
    }
    fail("invalid VPI container");
    return std::nullopt;
}
VpiValue Vpi::Impl::read(const VpiObjectInfo& info) {
    if (!info.dimensions.empty()) {
        fail("VPI memory value requires an element handle");
        return {};
    }
    if (info.kind == vpiInterconnectArray) {
        // 37.16, detail 30.
        fail("an interconnect array has no value: its elements have");
        return {};
    }
    if ((info.structure && !info.managed) || info.overlaid) {
        fail("an unpacked structure or union has no value of its own");
        return {};
    }
    VpiValue out{info.type, std::vector<W4>(wide::chunks(info.type.width))};
    const auto& binding = info.binding;
    if (!info.steps.empty() && !info.managed) {
        const auto words = elementWords(info);
        if (!words) return {};
        const auto& data = *words;
        for (std::uint32_t bit = 0; bit < info.type.width; ++bit) {
            const auto b = binding.slot.lsb + bit;
            out.words[bit / 64].a |= ((data[b / 64].a >> (b % 64)) & 1U) << (bit % 64);
            out.words[bit / 64].b |= ((data[b / 64].b >> (b % 64)) & 1U) << (bit % 64);
        }
    } else if (binding.isSlot) {
        if (binding.slot.slot.index() >= context.store().size()) {
            fail("VPI slot unavailable in this phase");
            return out;
        }
        const auto& layout = context.store().layout(binding.slot.slot);
        if (!contains(layout, binding.slot, info.type.width)) {
            fail("VPI selection is outside its object");
            return out;
        }
        return slotValue(info, context.store().element(binding.slot.slot, binding.slot.elem));
    } else if (binding.read && !info.managed) {
        if (!binding.read(binding, out.words)) {
            fail("expired VPI argument binding");
            return {};
        }
    } else {
        fail("VPI object has no live value binding");
        return {};
    }
    present(info.type, out);
    return out;
}
/// The value of an object of a slot, from the words of its element.
VpiValue Vpi::Impl::slotValue(const VpiObjectInfo& info, const std::uint64_t* words) {
    VpiValue out{info.type, std::vector<W4>(wide::chunks(info.type.width))};
    const auto at = info.binding.slot;
    const std::size_t stride = context.store().layout(at.slot).domain == Domain::Four ? 2 : 1;
    for (std::uint32_t bit = 0; bit < info.type.width; ++bit) {
        const auto b = bit + at.lsb;
        out.words[bit / 64].a |= ((words[(b / 64) * stride] >> (b % 64)) & 1U) << (bit % 64);
        if (stride == 2)
            out.words[bit / 64].b |= ((words[(b / 64) * stride + 1] >> (b % 64)) & 1U)
                                     << (bit % 64);
    }
    present(info.type, out);
    return out;
}
/// Makes the bits that an object holds the value that VPI has of it.
void Vpi::Impl::present(const VpiType& type, VpiValue& out) {
    // 7.2.1: a two-state member of a four-state packed structure is converted
    // when it is read, as one of a four-state union is.
    if (!type.four)
        for (auto& word : out.words)
            word = {word.a & ~word.b, 0};
    // VPI represents floating-point scalar values as doubles. A shortreal
    // variable holds only its IEEE 754 binary32 bits.
    if (type.real && type.width == 32) {
        const auto bits = static_cast<std::uint32_t>(out.words.front().a);
        const double number = std::bit_cast<float>(bits);
        out.words.front().a = std::bit_cast<std::uint64_t>(number);
    }
}
VpiValue Vpi::Impl::read(vpiHandle handle) {
    auto* object = get(handle);
    if (!object) return {};
    if (object->parameter) return object->parameter->value;
    if (object->kind == Kind::Model) {
        const auto& source = model[object->row];
        if (source.value) return *source.value;
        if (const auto computes = computed(handle)) {
            auto now = evaluate(*computes);
            if (now && now->value.type.text) fail("VPI value of a string needs vpiStringVal");
            return now && !now->value.type.text ? std::move(now->value) : VpiValue{};
        }
        if (const auto selected = modelSelect(handle, true)) return read(*selected);
        if (errorPending) return {};
        if (const auto from = source.reads < model.size() ? modelHandle(source.reads) : nullptr)
            return read(from);
        fail("VPI value of this object is unavailable");
        return {};
    }
    if (object->kind == Kind::Constant)
        return {{32, false, true, false}, {{static_cast<std::uint64_t>(object->constant), 0}}};
    if (object->kind == Kind::Argument) {
        const auto* arg = argument(*object);
        if (!arg) return {};
        if (arg->binding.isSlot || arg->binding.read) return read(info(handle));
        if (!arg->available) {
            fail(arg->constantType == vpiNullConst ? "null has no VPI value"
                 : arg->kind == vpiStringVar || arg->kind == vpiArrayVar
                     ? "VPI container value conversion is unsupported"
                     : "VPI expression value is unavailable outside its invocation");
            return {};
        }
        VpiValue out = arg->value;
        if (arg->evaluate) {
            // IEEE 1800-2023 37.3.5: every read evaluates the whole expression.
            out.words.assign(wide::chunks(out.type.width), {});
            if (!arg->evaluate(arg->context, arg->evaluator, out.words)) {
                fail("VPI argument evaluation failed");
                return {};
            }
        }
        present(out.type, out);
        return out;
    }
    if (object->kind == Kind::Call) {
        for (auto i = stack.rbegin(); i != stack.rend(); ++i)
            if ((*i)->site == object->site) return (*i)->result;
        fail("VPI call value outside its invocation");
        return {};
    }
    if (structured(object->info.kind)) return read(info(handle));
    // Whether an interconnect net has a value is as what it is connected to.
    return read(object->info.interconnect.is() ? info(handle) : object->info);
}
bool Vpi::Impl::wholeElement(const SlotBits& at) const {
    return at.lsb == 0 && (at.width == 0 || at.slot.index() >= context.store().size() ||
                           at.width == context.store().layout(at.slot).width);
}
std::string Vpi::Impl::declaredName(std::string name) const {
    for (auto part = name;;) {
        const auto found = firstNamed.find(part);
        if (found != firstNamed.end() && objects[found->second]->kind == Kind::Object) return part;
        const auto end = part.find_last_of(".[");
        if (end == std::string::npos) return name;
        part.resize(end);
    }
}
/// Whether VPI writes a net through an object.
bool Vpi::Impl::writesNet(const VpiObjectInfo& target) const {
    const auto& binding = target.binding;
    return binding.netWritable && binding.isSlot && writableNet(target.kind) &&
           (!binding.atomic || wholeElement(binding.slot));
}
/// Why VPI cannot force or release an object, as the statements of 10.6.2
/// cannot, or nothing.
const char* Vpi::Impl::unforceable(const VpiObjectInfo& target) {
    const auto& binding = target.binding;
    if (!target.steps.empty())
        return "an element of a dynamic array, a queue or an associative array takes no force";
    if (binding.net) return writesNet(target) ? nullptr : "VPI writes no net through this object";
    if (!binding.isSlot || !binding.writable || target.managed)
        return "VPI forces only a net or a variable of the design";
    if (!wholeElement(binding.slot)) return "a part of a variable takes no force";
    return nullptr;
}
/// 38.34: a concatenation takes the force and the release that the statement
/// gives it. Nothing is written when one of its parts takes none.
void Vpi::Impl::writeConcatenation(vpiHandle handle, p_vpi_value given, PLI_INT32 mode) {
    if (mode != vpiForceFlag && mode != vpiReleaseFlag) {
        fail("an expression takes no value from VPI");
        return;
    }
    std::vector<VpiObjectInfo> parts;
    const auto collect = [&](const auto& self, vpiHandle part) -> bool {
        auto now = info(part);
        const auto* object = errorPending ? nullptr : get(part);
        if (!object) return false;
        if (now.kind == vpiOperation) {
            const auto* source = modelOf(*object);
            if (!source || modelNumber(*object, vpiOpType) != vpiConcatOp) {
                fail("VPI forces no operation but a concatenation");
                return false;
            }
            return std::ranges::all_of(modelTargets(*source, part, vpiOperand),
                                       [&](vpiHandle operand) { return self(self, operand); });
        }
        if (const auto* why = unforceable(now)) {
            fail(why);
            return false;
        }
        parts.push_back(std::move(now));
        return true;
    };
    if (!collect(collect, handle)) return;
    VpiType type{0, true, false, false};
    for (const auto& part : parts)
        type.width += part.type.width;
    std::optional<VpiValue> whole = VpiValue{type, std::vector<W4>(wide::chunks(type.width))};
    if (mode == vpiForceFlag) whole = decode(given, type);
    if (!whole) return;
    // Its last part is in the lowest bits (11.4.12).
    auto above = type.width;
    for (const auto& part : parts) {
        above -= part.type.width;
        VpiValue one{part.type, std::vector<W4>(wide::chunks(part.type.width))};
        for (std::uint32_t bit = 0; bit < part.type.width; ++bit) {
            const auto& from = whole->words[(above + bit) / 64];
            const auto shift = (above + bit) % 64;
            const auto b = part.type.four ? (from.b >> shift) & 1U : 0;
            const auto a =
                part.type.four ? (from.a >> shift) & 1U : ((from.a & ~from.b) >> shift) & 1U;
            one.words[bit / 64].a |= a << (bit % 64);
            one.words[bit / 64].b |= b << (bit % 64);
        }
        if (!write(part, one, mode)) return;
    }
    if (mode == vpiReleaseFlag && given) {
        const auto released = read(handle);
        if (errorPending || !convert(given, released, values, info(handle)))
            given->format = vpiSuppressVal;
    }
}
/// vpiPropagateOff (38.35): what the design reads later, of which nothing
/// that waits for a change hears.
bool Vpi::Impl::writeQuietly(const VpiObjectInfo& target, const VpiValue& value) {
    const auto& at = target.binding.slot;
    if (target.binding.net) {
        fail("vpiPropagateOff is for arrays of variables");
        return false;
    }
    std::vector<std::uint64_t> words;
    const bool four = context.store().layout(at.slot).domain == Domain::Four;
    for (const auto word : value.words) {
        words.push_back(word.a);
        if (four) words.push_back(word.b);
    }
    if (value.type.real && value.type.width == 32) words.front() = binary32(words.front());
    context.scheduler().writeQuietly({at.slot, at.elem, at.lsb, value.type.width}, words.data());
    return true;
}
bool Vpi::Impl::write(const VpiObjectInfo& target, const VpiValue& value, int flag) {
    if (!target.dimensions.empty()) {
        fail("VPI memory write requires an element handle");
        return false;
    }
    if (target.kind == vpiInterconnectArray) {
        fail("an interconnect array has no value: its elements have");
        return false;
    }
    if (!runtime) {
        fail("VPI writes are not allowed during compilation");
        return false;
    }
    // Both scalar and array writes reject the read-only region at entry.
    // Delayed writes run in the Active region.
    const auto& binding = target.binding;
    if (target.kind == vpiUdp) {
        // 38.34: replace only this instance's state and drive, leaving
        // sampled inputs and the delay of subsequent transitions intact.
        auto& scheduler = context.scheduler();
        const auto& udp = target.udp;
        const auto valid = [&](SlotBits at) {
            if (at.slot.index() >= context.store().size() || at.width != 1) return false;
            const auto& layout = context.store().layout(at.slot);
            return layout.domain == Domain::Four && contains(layout, at, 1);
        };
        if (!udp || flag != vpiNoDelay || !binding.isSlot || !valid(binding.slot) ||
            !valid(udp->output) || value.words.size() != 1 ||
            (udp->delayed != UINT32_MAX && !scheduler.hasDelayedDriver(udp->delayed))) {
            fail("invalid sequential UDP write");
            return false;
        }
        const auto bit = value.words.front();
        const std::uint64_t words[]{bit.a & 1U, bit.b & 1U};
        if (udp->delayed != UINT32_MAX) scheduler.cancelDelayedDrive(udp->delayed);
        scheduler.write(binding.slot, words);
        scheduler.write(udp->output, words);
        return true;
    }
    if (!target.steps.empty()) return writeElement(target, value, flag);
    if (target.type.text) {
        // The handle of the text takes the place of the one that is there.
        if (flag != vpiNoDelay) {
            fail("a string takes no force from VPI");
            return false;
        }
        if (!target.managed && !binding.read) {
            fail("this argument has only the value of a string: VPI writes the variable");
            return false;
        }
        if (!binding.writable) {
            fail("VPI write to readonly or unsupported net target");
            return false;
        }
        if (!handleWord(target)) return false;
        auto whole = binding;
        whole.slot.lsb = 0;
        whole.rootWidth = whole.slot.width = 64;
        if (!binding.read)
            context.scheduler().write(whole.slot, &value.words.front().a);
        else if (!binding.write || !binding.write(whole, value.words)) {
            fail("expired or readonly VPI binding");
            return false;
        }
        return !context.scheduler().ending();
    }
    if (binding.net || flag == vpiForceFlag || flag == vpiReleaseFlag)
        if (const auto* why = unforceable(target)) {
            fail(why);
            return false;
        }
    if (binding.net) {
        const auto kind = flag == vpiNoDelay     ? NetWriteKind::Deposit
                          : flag == vpiForceFlag ? NetWriteKind::Force
                                                 : NetWriteKind::Release;
        if (flag != vpiNoDelay && flag != vpiForceFlag && flag != vpiReleaseFlag) {
            fail("unsupported VPI net-write flag");
            return false;
        }
        auto& scheduler = context.scheduler();
        const bool wasEnding = scheduler.ending();
        auto words = value.words;
        if (value.type.real && value.type.width == 32) words.front().a = binary32(words.front().a);
        const auto result = scheduler.writeNet(binding.slot, words, kind, value.strength);
        if (result.error != StrengthError::None) {
            fail("unsupported or failed VPI physical net write");
            return false;
        }
        if (target.throughPort && kind != NetWriteKind::Release &&
            shownBefore.insert(binding.slot.slot.index()).second) {
            const auto net = declaredName(target.name);
            context.output().message("kirimasim: warning: what C code writes to the net " + net +
                                     " also shows on the net before its port; compile with "
                                     "--public=" +
                                     net + " to keep the two apart");
        }
        return wasEnding || !scheduler.ending();
    }
    if (!binding.writable) {
        fail("VPI write to readonly or unsupported net target");
        return false;
    }
    if (target.kind == vpiArrayVar) {
        fail("VPI writes the elements of an array, not the whole");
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
        if (value.type.real && value.type.width == 32) words.front() = binary32(words.front());
        if (flag == vpiNoDelay)
            scheduler.write(at, words.data());
        else if (flag == vpiForceFlag || flag == vpiReleaseFlag)
            scheduler.forceFromVpi(at, words.data(), flag == vpiReleaseFlag);
        else {
            fail("unsupported VPI write flag");
            return false;
        }
        return !scheduler.ending();
    }
    if (flag != vpiNoDelay || !binding.write) {
        fail("unsupported write to transient VPI binding");
        return false;
    }
    auto words = value.words;
    if (value.type.real && value.type.width == 32) words.front().a = binary32(words.front().a);
    if (!binding.write(binding, words)) {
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
bool Vpi::observesUnresolvedTasks() const noexcept {
    return impl_ && std::ranges::any_of(impl_->callbacks, [](const auto& cb) {
               return cb->live && cb->data.reason == cbUnresolvedSystf;
           });
}
std::uint32_t Vpi::unresolvedTask(std::string_view name) {
    auto& host = implementation();
    for (std::uint32_t i = 0; i < host.routines.size(); ++i)
        if (host.routines[i].description.name == name)
            return host.routines[i].data.calltf ? UINT32_MAX : i;
    if (!observesUnresolvedTasks() || name.size() < 2 || name.front() != '$') return UINT32_MAX;
    Impl::Routine task;
    task.description.name = name;
    task.description.task = true;
    const auto id = static_cast<std::uint32_t>(host.routines.size());
    host.routines.push_back(std::move(task));
    return id;
}
std::vector<VpiRoutine> Vpi::routines() const {
    std::vector<VpiRoutine> out;
    if (impl_)
        for (const auto& routine : impl_->routines)
            out.push_back(routine.description);
    return out;
}
void Vpi::setDefaultEdition(VpiEdition edition) { implementation().defaultEdition = edition; }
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
    row.named = !row.info.name.empty() && !row.info.inArray;
    auto& host = implementation();
    const auto handle = host.add(std::move(row));
    const auto& made = host.get(handle)->info;
    if (instanceType(made.kind) || made.kind == vpiGenScope)
        context_.dpiScopes().reflect(made.name, handle);
    return handle;
}
void Vpi::attribute(vpiHandle owner, std::string name, VpiValue value) {
    auto& host = implementation();
    auto* declaration = host.get(owner);
    if (!declaration) return;
    Impl::Object row;
    row.kind = Impl::Kind::Bound;
    row.named = false;
    row.parent = owner;
    row.info.kind = vpiAttribute;
    row.info.name = std::move(name);
    row.info.type = value.type;
    row.info.scalar = value.type.width == 1;
    const int type = value.type.real ? vpiRealConst : vpiBinaryConst;
    row.parameter =
        std::make_unique<Impl::Parameter>(Impl::Parameter{std::move(value), type, false, {}});
    declaration->items.push_back(host.add(std::move(row)));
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
    if (object.info.kind == vpiTchk) {
        for (const auto row : object.rows) {
            if (row >= h.timingChecks.size()) h.timingChecks.resize(std::size_t{row} + 1);
            h.timingChecks[row] = handle;
        }
    }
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
        if (argument.reflected) {
            const auto found = host.firstNamed.find(argument.name);
            if (found == host.firstNamed.end()) {
                host.fail("VPI argument requires a reflected object");
                return false;
            }
        }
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
    if (site < host.modelSites.size() && host.modelSites[site] < host.model.size()) {
        host.get(row.handle)->row = host.modelSites[site];
        host.modelHandles[host.modelSites[site]] = row.handle;
    }
    for (std::uint32_t i = 0; i < arguments.size(); ++i) {
        if (arguments[i].reflected) {
            const auto index = host.firstNamed.at(arguments[i].name);
            row.handles.push_back(reinterpret_cast<vpiHandle>(host.objects[index].get()));
            continue;
        }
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
        if (declared[i].value.type != supplied[i].value.type ||
            declared[i].reflected != supplied[i].reflected)
            return false;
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
        if (data.calltf) {
            data.calltf(data.user_data);
        } else {
            const auto count = host.callbacks.size();
            for (std::size_t i = 0; i < count; ++i) {
                auto& cb = *host.callbacks[i];
                if (!cb.live || cb.data.reason != cbUnresolvedSystf) continue;
                auto name = host.routines[routine].description.name.substr(1);
                host.invoke(cb, nullptr, name.data());
            }
        }
    } catch (...) {
        host.runtimeFailure("exception from VPI calltf");
    }
    host.stack.pop_back();
    host.pollSignals();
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
    if (impl_->running.owner == owner) {
        // The threads are gone with who ran them.
        impl_->running = {};
        while (!impl_->runningParts.empty())
            impl_->releaseRunning(impl_->runningParts.begin()->first);
    }
    if (impl_->classes.owner == owner) {
        impl_->classes = {};
        context_.heap().setObserver({});
    }
    for (auto& object : impl_->objects)
        if (object) detach(object->info.binding);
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
    context_.scheduler().watchAssertions(&Impl::tellAssertion, &h);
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
    if (impl_->runningWanted) impl_->watchRunning();
    impl_->startAssertions();
}
void Vpi::finish() {
    if (!impl_ || impl_->finished) return;
    impl_->finished = true;
    impl_->pollSignals();
    impl_->clearSignals();
    const auto count = impl_->callbacks.size();
    for (std::uint32_t i = 0; i < count; ++i)
        if (impl_->callbacks[i]->data.reason == cbEndOfSimulation) dispatch(i, 1);
    impl_->finishAssertions();
}
void Vpi::timeFormatCall(const TimeFormat& format, bool hasArguments) {
    if (!enabled()) return;
    impl_->timeFormatSnapshot = format;
    impl_->timeFormatArguments = hasArguments;
    impl_->activeTimeFormat = nullptr;
}
vpiHandle Vpi::Impl::timeFormatHandle() {
    if (activeTimeFormat || !timeFormatSnapshot) return activeTimeFormat;
    const auto& format = *timeFormatSnapshot;
    // Materialize only on demand. A retained handle describes its original call.
    Impl::Object call;
    call.kind = Impl::Kind::Bound;
    call.named = false;
    call.info.kind = vpiSysTaskCall;
    call.info.name = "$timeformat";
    const auto add = [&](int number, const std::string* text = nullptr) {
        Impl::Object arg;
        arg.kind = Impl::Kind::Bound;
        arg.named = false;
        arg.info.kind = vpiConstant;
        VpiValue value;
        if (text) {
            value.type = {static_cast<std::uint32_t>(std::max<std::size_t>(1, text->size()) * 8),
                          false, false, false};
            value.words.resize(wide::chunks(value.type.width));
            wide::fromText(value.words.data(), value.type.width, *text);
        } else {
            value.type = {32, false, true, false};
            value.words.push_back({static_cast<std::uint32_t>(number), 0});
        }
        arg.info.type = value.type;
        arg.parameter = std::make_unique<Impl::Parameter>(Impl::Parameter{
            std::move(value), text ? vpiStringConst : vpiBinaryConst, false, text ? *text : ""});
        call.items.push_back(this->add(std::move(arg)));
    };
    if (timeFormatArguments) {
        add(format.unit);
        add(format.decimals);
        add(0, &format.suffix);
        add(format.minWidth);
    }
    activeTimeFormat = this->add(std::move(call));
    return activeTimeFormat;
}
void Vpi::timingViolation(std::uint32_t check) noexcept {
    if (!impl_ || check >= impl_->timingChecks.size()) return;
    if (const auto object = impl_->timingChecks[check]) tellAction(cbTchkViolation, object);
}
void Vpi::interactive(bool entered) noexcept {
    if (impl_) tellAction(entered ? cbEnterInteractive : cbExitInteractive, nullptr);
}
void Vpi::tellAction(int reason, vpiHandle object) noexcept {
    try {
        impl_->action(reason, object);
    } catch (const std::bad_alloc&) {
        context_.scheduler().outOfMemory();
    } catch (const std::length_error&) {
        context_.scheduler().outOfMemory();
    } catch (...) {
        context_.scheduler().requestEnd(EndReason::Internal, 1);
    }
}
void Vpi::Impl::action(int reason, vpiHandle object) {
    // Action registrations persist. Additions during delivery start at the
    // next occurrence, removals take effect immediately (38.36.3).
    const auto count = callbacks.size();
    for (std::size_t i = 0; i < count; ++i) {
        auto& cb = *callbacks[i];
        if (cb.live && cb.data.reason == reason) invoke(cb, object);
    }
}
void Vpi::errorReport(std::string_view text, std::string_view file, std::uint32_t line) {
    if (impl_) impl_->notifyError(cbError, text, file, line);
}
void Vpi::Impl::notifyError(int reason, std::string_view text, std::string_view file,
                            std::uint32_t line) {
    if (notifyingError) return;
    // A callback can call other API routines, including ones that fail.
    // Each observer and the original caller must see the original error.
    const std::string detail(text);
    const std::string source(file);
    const std::string identifier = reason == cbPLIError ? code : "VPI-RUNTIME";
    const auto count = callbacks.size();
    for (std::size_t i = 0; i < count; ++i) {
        auto& cb = *callbacks[i];
        if (!cb.live || cb.data.reason != reason) continue;
        struct Restore {
            Impl& h;
            std::string message, code, file;
            int state;
            std::uint32_t line;
            bool pending;
            ~Restore() {
                h.message = std::move(message);
                h.code = std::move(code);
                h.errorFile = std::move(file);
                h.errorState = state;
                h.errorLine = line;
                h.errorPending = pending;
                h.notifyingError = false;
            }
        } restore{*this,      std::move(message), std::move(code), std::move(errorFile),
                  errorState, errorLine,          errorPending};
        notifyingError = true;
        message = detail;
        code = identifier;
        errorFile = source;
        errorLine = line;
        errorPending = true;
        errorState = reason == cbPLIError ? vpiPLI : vpiRun;
        invoke(cb);
    }
}
void Vpi::Impl::sizeChanged(Callback& cb) {
    std::optional<std::uint64_t> size;
    {
        // An element that is gone has no size, and that is no error.
        const Quiet quiet(*this);
        watchWay(cb);
        size = containerSize(cb.target);
    }
    if (!size) return;
    const bool text = cb.target.kind == vpiStringVar;
    std::string previous;
    if (text) {
        const auto bits = handleWord(cb.target);
        if (!bits) return;
        previous = std::exchange(cb.lastString, std::string(context.strings().get(*bits)));
    }
    if (std::exchange(cb.lastSize, *size) == *size) return;
    cb.last = {{32, false, true, false}, {{*size, 0}}};
    if (text) changingStrings.push_back({cb.target.binding.slot, std::move(previous)});
    invoke(cb);
    if (text) changingStrings.pop_back();
}
bool Vpi::watches(SlotId slot) const noexcept {
    if (!impl_) return false;
    for (const auto& ids : {std::cref(impl_->sizeChanges), std::cref(impl_->elementCallbacks)})
        for (const auto id : ids.get()) {
            const auto& cb = *impl_->callbacks[id];
            if (cb.live && cb.target.binding.slot.slot == slot) return true;
        }
    for (const auto id : impl_->valueChanges) {
        const auto& cb = *impl_->callbacks[id];
        if (cb.live &&
            (!cb.expression ? cb.target.binding.slot.slot == slot : Impl::reads(cb, slot)))
            return true;
    }
    return false;
}
namespace {
bool sameWords(std::span<const W4> a, std::span<const W4> b) {
    return std::ranges::equal(a, b, [](W4 x, W4 y) { return x.a == y.a && x.b == y.b; });
}
/// The index in the rightmost dimension of an array of its nth element.
std::int64_t indexAt(const std::pair<std::int64_t, std::int64_t>& range, std::uint64_t n) {
    const auto [left, right] = range;
    const auto place =
        static_cast<std::int64_t>(n % static_cast<std::uint64_t>(std::abs(left - right) + 1));
    return left <= right ? left + place : left - place;
}
}  // namespace
void Vpi::changed(SlotId slot, std::uint32_t element, const std::uint64_t* words) {
    if (!impl_) return;
    auto& host = *impl_;
    const Impl::Telling telling(host);
    const auto count = host.valueChanges.size();
    const auto sizes = host.sizeChanges.size(), elements = host.elementCallbacks.size();
    for (std::size_t k = 0; k < sizes; ++k) {
        auto& cb = *host.callbacks[host.sizeChanges[k]];
        const auto at = cb.target.binding.slot;
        if (cb.live && at.slot == slot && at.elem == element) host.sizeChanged(cb);
    }
    for (std::size_t k = 0; k < elements; ++k) {
        auto& cb = *host.callbacks[host.elementCallbacks[k]];
        const auto at = cb.target.binding.slot;
        if (cb.live && cb.cell == 0 && at.slot == slot && at.elem == element)
            host.elementChanged(cb);
    }
    for (std::size_t k = 0; k < count; ++k) {
        auto& cb = *host.callbacks[host.valueChanges[k]];
        if (cb.live && cb.expression) {
            host.expressionChanged(cb, slot, element);
            continue;
        }
        // A watched strength callback hears of the change from its watch.
        const auto& at = cb.target.binding.slot;
        if (!cb.live || at.slot != slot || element - at.elem >= cb.elements || cb.watch) continue;
        if (cb.range) {
            cb.target.index = indexAt(*cb.range, element - at.elem);
            cb.last = host.slotValue(cb.target, words);
            if (!cb.told.empty()) {
                const auto size = cb.last.words.size();
                const auto old = std::span(cb.told).subspan((element - at.elem) * size, size);
                if (sameWords(old, cb.last.words)) continue;
                std::ranges::copy(cb.last.words, old.begin());
            }
            host.invoke(cb);
            continue;
        }
        if (cb.target.kind == vpiClassVar) {
            if (std::exchange(cb.lastHandle, words[0]) != words[0]) host.invoke(cb);
            continue;
        }
        auto value = host.slotValue(cb.target, words);
        const bool same = sameWords(value.words, cb.last.words);
        if (!cb.strengths.empty())
            host.tellStrengths(cb, std::move(value));
        else if (!same) {
            cb.last = std::move(value);
            host.invoke(cb);
        }
    }
}
/// A callback on a named event or on an array of them (38.36.1) hears of each
/// trigger of what the variable holds at that time (15.5.1, 15.5.5).
bool Vpi::Impl::watchEvent(Callback& cb, vpiHandle event) {
    const auto& object = *get(event);
    auto& target = cb.target;
    if (object.instance != 0) {
        if (!watchProperty(cb, object.instance)) return false;
    } else if ((target.binding.read && !target.binding.isSlot) || object.holder() != 0) {
        fail("vpi_register_cb cannot monitor an automatic variable");
        return false;
    }
    if (auto& ranges = target.dimensions; !ranges.empty()) {
        cb.range = ranges.back();
        for (const auto& [left, right] : ranges)
            cb.elements *= static_cast<std::uint64_t>(std::abs(left - right)) + 1;
        ranges.clear();
        target.indexed = true;
    }
    target.kind = vpiNamedEvent;
    return handleWord(target).has_value();
}
void Vpi::triggered(EventId event) {
    if (!impl_ || impl_->eventCallbacks.empty()) return;
    auto& host = *impl_;
    const Impl::Telling telling(host);
    const auto count = host.eventCallbacks.size();
    const auto holds = [&](const VpiObjectInfo& variable) {
        const Impl::Quiet quiet(host);
        const auto word = host.handleWord(variable);
        const auto held = host.context.scheduler().resolveEventValue({word.value_or(0)});
        return held && held.value == event;
    };
    for (std::size_t k = 0; k < count; ++k) {
        auto& cb = *host.callbacks[host.eventCallbacks[k]];
        const auto first = cb.target.binding.slot.elem;
        for (std::uint64_t i = 0; i < cb.elements && cb.live; ++i) {
            cb.target.binding.slot.elem = first + static_cast<std::uint32_t>(i);
            if (!holds(cb.target)) continue;
            if (cb.range) cb.target.index = indexAt(*cb.range, i);
            host.invoke(cb);
        }
        cb.target.binding.slot.elem = first;
    }
}
void Vpi::Impl::tellStrengths(Callback& cb, VpiValue value) {
    std::vector<StrengthRange> now;
    strengths(cb.target, value, now);
    if (now == cb.strengths) return;
    cb.strengths = std::move(now);
    cb.last = std::move(value);
    invoke(cb);
}
void Vpi::strengthsChanged(SlotId slot, std::uint32_t element) {
    if (!impl_) return;
    auto& host = *impl_;
    const Impl::Telling telling(host);
    const auto count = host.valueChanges.size();
    for (std::size_t k = 0; k < count; ++k) {
        auto& cb = *host.callbacks[host.valueChanges[k]];
        const auto& at = cb.target.binding.slot;
        if (cb.live && !cb.strengths.empty() && !cb.watch && at.slot == slot && at.elem == element)
            host.tellStrengths(cb, host.read(cb.target));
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
        host.tellStrengths(cb, host.read(cb.target));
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
// POSIX asynchronous notifications are held on the simulation thread.
// Do not replace a process-wide handler, steal a caller's blocked signal,
// or execute a plugin in an asynchronous signal handler.
bool Vpi::Impl::observeSignal(int number) {
#if defined(__unix__) || defined(__APPLE__)
    if (number != SIGTERM && number != SIGHUP && number != SIGUSR1 && number != SIGUSR2)
        return false;
    if (std::ranges::find(observedSignals, number) != observedSignals.end()) return true;
    struct sigaction actionInfo{};
    if (sigaction(number, nullptr, &actionInfo) != 0 || actionInfo.sa_handler != SIG_DFL)
        return false;
    reserveMore(observedSignals);
    sigset_t one, old;
    sigemptyset(&one);
    sigaddset(&one, number);
    if (pthread_sigmask(SIG_BLOCK, &one, &old) != 0 || sigismember(&old, number) != 0) return false;
    observedSignals.push_back(number);
    return true;
#else
    (void)number;
    return false;
#endif
}
void Vpi::Impl::releaseSignal(int number) noexcept {
#if defined(__unix__) || defined(__APPLE__)
    if (!finished && std::ranges::any_of(callbacks, [&](const auto& cb) {
            return cb->live && cb->data.reason == cbSignal && cb->data.index == number;
        }))
        return;
    if (!std::erase(observedSignals, number)) return;
    sigset_t one;
    sigemptyset(&one);
    sigaddset(&one, number);
    pthread_sigmask(SIG_UNBLOCK, &one, nullptr);
#else
    (void)number;
#endif
}
void Vpi::Impl::clearSignals() noexcept {
    if (observedSignals.empty()) return;
    finished = true;
    while (!observedSignals.empty())
        releaseSignal(observedSignals.back());
}
void Vpi::Impl::pollSignals() {
#if defined(__unix__) || defined(__APPLE__)
    if (observedSignals.empty()) return;
    sigset_t pending;
    if (sigpending(&pending) != 0) return;
    const auto signals = observedSignals;
    const auto count = callbacks.size();
    for (int number : signals) {
        if (sigismember(&pending, number) != 1 ||
            std::ranges::find(observedSignals, number) == observedSignals.end())
            continue;
        sigset_t one;
        sigemptyset(&one);
        sigaddset(&one, number);
#if defined(__APPLE__)
        int received = 0;
        if (sigwait(&one, &received) != 0 || received != number) continue;
#else
        const timespec now{};
        if (sigtimedwait(&one, nullptr, &now) != number) continue;
#endif
        for (std::size_t i = 0; i < count; ++i) {
            auto& cb = *callbacks[i];
            if (cb.live && cb.data.reason == cbSignal && cb.data.index == number) invoke(cb);
        }
    }
#endif
}
void Vpi::nextTime() {
    if (!impl_) return;
    impl_->pollSignals();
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
void Vpi::Impl::invoke(Callback& cb, vpiHandle object, char* unresolved) {
    if (cb.data.reason == cbValueChange || cb.data.reason == cbSizeChange || cb.onStatements ||
        cb.onRunning || cb.data.reason == cbStartOfSimulation ||
        cb.data.reason == cbEndOfSimulation) {
        const auto region = cb.data.reason == cbStartOfSimulation ? Region::PreActive
                            : cb.data.reason == cbEndOfSimulation
                                ? Region::Postponed
                                : context.scheduler().executingRegion();
        if (!context.scheduler().vpiCallbackPoint(region, cb.data.reason == cbEndOfSimulation))
            return;
    }

    auto data = cb.data;
    if (unresolved) data.user_data = unresolved;
    if (object) data.obj = object;
    if (cb.onStatements || cb.onRunning) {
        // What is not used at the registration has no value here (38.36.1.1).
        data.index = 0;
        if (cb.time.type == vpiSuppressTime) data.time = nullptr;
    }
    if (data.reason == cbValueChange && cb.target.indexed)
        data.index = static_cast<PLI_INT32>(cb.target.index);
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
    // The value may be that of a select, which looks its object up.
    Entry entry(context);
    // The value of a class variable cannot be obtained, whatever the format of
    // the registration (38.36.1), and an event has none.
    if (data.reason == cbValueChange &&
        (cb.target.kind == vpiClassVar || cb.target.kind == vpiNamedEvent))
        data.value = nullptr;
    if (data.value) {
        if (value.format != vpiSuppressVal) {
            // An error of the application's last call is not one of this value.
            const bool earlier = std::exchange(errorPending, false);
            // Of an assign, deassign, force or release, that of its left side.
            const auto [target, now] =
                cb.onStatements ? leftValue(get(object)->row)
                                : std::pair{cb.target, cb.data.reason == cbValueChange ||
                                                               cb.data.reason == cbSizeChange
                                                           ? cb.last
                                                           : read(cb.target)};
            if (errorPending || !convert(&value, now, cb.storage, target))
                value.format = vpiSuppressVal;
            errorPending = errorPending || earlier;
        }
        data.value = &value;
    }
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
