// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "kirimasim/kernel/context.h"
#include "kirimasim/kernel/heap.h"
#include "kirimasim/kernel/module_path.h"
#include "kirimasim/kernel/vpi_host.h"
#include "kirimasim/kernel/wide.h"
#include "vpi_internal.h"
#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <limits>
#include <new>
#include <stdexcept>
#include <string_view>

namespace {
using Host = kirimasim::kernel::Vpi::Impl;
using Kind = Host::Kind;
bool sameReference(Host& host, vpiHandle left, vpiHandle right);
Host::Object* namedObject(Host& h, std::string_view name) {
    const auto found = h.firstNamed.find(std::string(name));
    return found == h.firstNamed.end() ? nullptr : h.objects[found->second].get();
}
using kirimasim::kernel::instanceType;
using kirimasim::kernel::modulePathDelays;
using kirimasim::kernel::ModulePathTransitionLimits;
using kirimasim::kernel::netType;
using kirimasim::kernel::StrengthError;
using kirimasim::kernel::VpiObjectInfo;
constexpr bool scopeType(int kind) noexcept {
    return kind == vpiClassDefn || kind == vpiPropertyDecl || kind == vpiPackage ||
           kind == vpiClockingBlock || instanceType(kind) || kind == vpiGenScope ||
           kind == vpiNamedBegin || kind == vpiNamedFork || kind == vpiTask || kind == vpiFunction;
}
bool array(const VpiObjectInfo& o) noexcept { return !o.dimensions.empty(); }
bool variableArray(const VpiObjectInfo& o) noexcept {
    return array(o) && !o.binding.net && o.kind != vpiNamedEventArray;
}
bool memory(const VpiObjectInfo& o) noexcept {
    return variableArray(o) && o.dimensions.size() == 1 &&
           kirimasim::kernel::elementType(o) == vpiReg;
}
bool packedBit(const VpiObjectInfo& o) noexcept {
    return o.kind == vpiNetBit || o.kind == vpiRegBit;
}
// The rows of the iteration table whose parent is a scope or NULL: the
// relation and which children it gives (VPI_SPEC.md, "Objects and
// iteration"). The other parents are vectors, arrays and calls.
struct ScopeRow {
    PLI_INT32 relation;
    bool top;  ///< Also from NULL, the top level.
    bool (*gives)(PLI_INT32 relation, const VpiObjectInfo&);
};
bool sameType(PLI_INT32 relation, const VpiObjectInfo& o) {
    return o.kind == relation && !array(o);
}
constexpr std::array<ScopeRow, 60> scopeRows{{
    {vpiPropertyDecl, false, sameType},
    {vpiAssertion, false, sameType},
    {vpiClassDefn, false, sameType},
    {vpiMethods, false,
     [](PLI_INT32, const VpiObjectInfo& o) { return o.kind == vpiTask || o.kind == vpiFunction; }},
    {vpiNamedEvent, false, sameType},
    {vpiNamedEventArray, false,
     [](PLI_INT32, const VpiObjectInfo& o) { return o.kind == vpiNamedEventArray; }},
    {vpiClassVar, false, sameType},
    {vpiVirtualInterfaceVar, false, sameType},
    {vpiPackage, true, sameType},
    {vpiGenScopeArray, false, sameType},
    {vpiClockingBlock, false, sameType},
    {vpiNettypeDecl, false, sameType},
    {vpiModule, true, sameType},
    {vpiInterface, true, sameType},
    {vpiProgram, true, sameType},
    // 37.5 and 37.10: a package is an instance too, but not of a design's
    // hierarchy, and so is a compilation unit.
    {vpiInstance, true,
     [](PLI_INT32, const VpiObjectInfo& o) {
         return instanceType(o.kind) || o.kind == vpiPackage;
     }},
    {vpiGenScope, false, sameType},
    {vpiPort, false, sameType},
    {vpiNamedBegin, false, sameType},
    {vpiNamedFork, false, sameType},
    {vpiTask, false, sameType},
    {vpiFunction, false, sameType},
    {vpiTaskFunc, false,
     [](PLI_INT32, const VpiObjectInfo& o) { return o.kind == vpiTask || o.kind == vpiFunction; }},
    {vpiInternalScope, false, [](PLI_INT32, const VpiObjectInfo& o) { return scopeType(o.kind); }},
    {vpiNet, false, [](PLI_INT32, const VpiObjectInfo& o) { return !array(o) && netType(o.kind); }},
    {vpiBitNet, false, sameType},
    {vpiByteNet, false, sameType},
    {vpiShortIntNet, false, sameType},
    {vpiIntNet, false, sameType},
    {vpiLongIntNet, false, sameType},
    {vpiIntegerNet, false, sameType},
    {vpiTimeNet, false, sameType},
    {vpiRealNet, false, sameType},
    {vpiShortRealNet, false, sameType},
    {vpiEnumNet, false, sameType},
    {vpiStructNet, false, sameType},
    {vpiUnionNet, false, sameType},
    {vpiPackedArrayNet, false, sameType},
    {vpiNetArray, false,
     [](PLI_INT32, const VpiObjectInfo& o) { return array(o) && o.binding.net; }},
    {vpiReg, false, sameType},
    {vpiBitVar, false, sameType},
    {vpiByteVar, false, sameType},
    {vpiShortIntVar, false, sameType},
    {vpiIntVar, false, sameType},
    {vpiLongIntVar, false, sameType},
    {vpiIntegerVar, false, sameType},
    {vpiTimeVar, false, sameType},
    {vpiRealVar, false, sameType},
    {vpiShortRealVar, false, sameType},
    {vpiEnumVar, false, sameType},
    {vpiStructVar, false, sameType},
    {vpiUnionVar, false, sameType},
    {vpiPackedArrayVar, false, sameType},
    {vpiStringVar, false, sameType},
    // A dynamic array, a queue and an associative array are array variables too.
    {vpiRegArray, false,
     [](PLI_INT32, const VpiObjectInfo& o) { return variableArray(o) || o.kind == vpiArrayVar; }},
    {vpiMemory, false, [](PLI_INT32, const VpiObjectInfo& o) { return memory(o); }},
    {vpiVariables, false,
     [](PLI_INT32, const VpiObjectInfo& o) {
         return variableArray(o) || o.kind == vpiArrayVar ||
                (!array(o) && kirimasim::kernel::variableType(o.kind));
     }},
    {vpiParameter, false, sameType},
    // P6 M7: of a module instance only (VPI_SPEC.md, "Module paths, timing
    // checks and their delays").
    {vpiModPath, false, sameType},
    {vpiTchk, false, sameType},
}};
// P6 M7 (37.39, 37.40; VPI_SPEC.md, "Module paths, timing checks and their
// delays"): the relations and properties of a path, a check and their
// terms. Relations that give expressions, and any other, fail.
vpiHandle timingHandle(Host& h, PLI_INT32 relation, const Host::Object& object) {
    const auto& timing = *object.timing;
    const int type = object.info.kind;
    if ((type == vpiModPath || type == vpiTchk) &&
        (relation == vpiModule || relation == vpiInstance)) {
        auto* instance = namedObject(h, object.info.scopeName);
        if (instance && relation == vpiModule && instance->info.kind != vpiModule)
            return vpi_handle(vpiModule, reinterpret_cast<vpiHandle>(instance));
        return instance ? reinterpret_cast<vpiHandle>(instance) : vpiHandle{};
    }
    if ((type == vpiPathTerm && relation == vpiModPath) ||
        (type == vpiTchkTerm && relation == vpiTchk))
        return object.parent;
    if (type == vpiTchk && relation == vpiTchkRefTerm) return timing.reference;
    if (type == vpiTchk && relation == vpiTchkDataTerm)
        return timing.data.empty() ? vpiHandle{} : timing.data.front();
    if (type == vpiModPath && relation == vpiCondition) {
        if (!timing.object.conditional) return vpiHandle{};
        if (!timing.object.condition.empty())
            if (auto* signal = namedObject(h, timing.object.condition))
                return reinterpret_cast<vpiHandle>(signal);
        h.fail("VPI module path condition is not a reflected signal");
        return vpiHandle{};
    }
    if (type == vpiTchk && relation == vpiTchkNotifier) {
        if (timing.object.notifier.empty()) return vpiHandle{};
        auto* notifier = namedObject(h, timing.object.notifier);
        if (!notifier) h.fail("the notifier of this timing check is not reflected");
        return notifier ? reinterpret_cast<vpiHandle>(notifier) : vpiHandle{};
    }
    if ((type == vpiPathTerm || type == vpiTchkTerm) && relation == vpiExpr) {
        const auto& term = timing.term;
        using kirimasim::kernel::VpiTermSelect;
        if (term.select == VpiTermSelect::Part) {
            h.fail("a part-select terminal has no VPI object (part-selects are outside VPI)");
            return vpiHandle{};
        }
        if (term.select == VpiTermSelect::Expression) {
            h.fail("an expression has no VPI object (expressions are not reflected)");
            return vpiHandle{};
        }
        auto* named = namedObject(h, term.object);
        if (!named) {
            h.fail("the object of this terminal is not reflected");
            return vpiHandle{};
        }
        const auto handle = reinterpret_cast<vpiHandle>(named);
        return term.select == VpiTermSelect::Bit
                   ? vpi_handle_by_index(handle, static_cast<PLI_INT32>(term.index))
                   : handle;
    }
    h.fail("unsupported VPI handle relation");
    return vpiHandle{};
}
PLI_INT32 timingProperty(Host& h, PLI_INT32 property, const Host::Object& object) {
    const auto& timing = *object.timing;
    const int type = object.info.kind;
    if (property == vpiType) return type;
    if (property == vpiLineNo) return static_cast<PLI_INT32>(object.info.line);
    if (type == vpiModPath) {
        switch (property) {
            case vpiPathType: return timing.object.pathType;
            case vpiPolarity: return timing.object.polarity;
            case vpiDataPolarity: return timing.object.dataPolarity;
            case vpiModPathHasIfNone: return PLI_INT32(timing.object.ifNone);
            default: break;
        }
    }
    if (type == vpiTchk && property == vpiTchkType) return timing.object.checkType;
    if (type == vpiPathTerm && property == vpiDirection) return timing.term.direction;
    if ((type == vpiPathTerm || type == vpiTchkTerm) && property == vpiEdge)
        return timing.term.edge;
    h.fail("unsupported VPI property");
    return 0;
}
Host* host() noexcept {
    auto* c = kirimasim::kernel::vpiContext();
    if (!c) return nullptr;
    try {
        return &c->vpi().implementation();
    } catch (const std::bad_alloc&) {
        c->scheduler().outOfMemory();
    } catch (const std::length_error&) {
        c->scheduler().outOfMemory();
    } catch (...) {
        c->scheduler().requestEnd(kirimasim::kernel::EndReason::Internal, 1);
    }
    return nullptr;
}
template <class Result, class F>
Result checked(Result failed, F function, bool clear = true) noexcept {
    auto* h = host();
    if (!h) return failed;
    if (clear) {
        h->errorPending = false;
        h->message.clear();
        h->code.clear();
    }
    try {
        // Nested calls (e.g. selection through a list of indices) are one
        // application request. Only its outer boundary reports cbPLIError.
        struct ApiCall {
            Host& host;
            explicit ApiCall(Host& h) : host(h) { ++host.apiDepth; }
            ~ApiCall() { --host.apiDepth; }
        } call(*h);
        if (h->modelSource) h->modelLoad();
        auto result = function(*h);
        if (clear && h->apiDepth == 1 && h->errorPending && !h->notifyingError)
            h->notifyError(cbPLIError, h->message);
        return result;
    } catch (const std::bad_alloc&) {
        h->resourceFailure = true;
        h->context.scheduler().outOfMemory();
        return failed;
    } catch (const std::length_error&) {
        h->resourceFailure = true;
        h->context.scheduler().outOfMemory();
        return failed;
    } catch (...) {
        h->context.scheduler().requestEnd(kirimasim::kernel::EndReason::Internal, 1);
        return failed;
    }
}
}  // namespace
extern "C" vpiHandle vpi_register_systf(const s_vpi_systf_data* data) {
    return checked<vpiHandle>(nullptr, [&](Host& h) {
        if (h.runtime || h.compileEnded || !data || !data->tfname || data->tfname[0] != '$' ||
            !data->calltf) {
            h.registrationError("invalid VPI system routine registration");
            return vpiHandle{};
        }
        const std::string_view name = data->tfname;
        // 36.3.2: timing checks are the exception to built-in overrides.
        constexpr std::string_view checks[] = {"$setup",    "$hold",   "$setuphold", "$recovery",
                                               "$removal",  "$recrem", "$skew",      "$timeskew",
                                               "$fullskew", "$period", "$width",     "$nochange"};
        if (std::ranges::find(checks, name) != std::end(checks)) {
            h.registrationError("VPI cannot override system timing check '" + std::string(name) +
                                "'");
            return vpiHandle{};
        }
        if (std::any_of(h.routines.begin(), h.routines.end(),
                        [&](const auto& r) { return r.description.name == name; })) {
            h.registrationError("duplicate VPI system routine");
            return vpiHandle{};
        }
        Host::Routine routine;
        routine.data = *data;
        routine.description.name = name;
        routine.description.task = data->type == vpiSysTask;
        if (data->type != vpiSysTask && data->type != vpiSysFunc) {
            h.registrationError("invalid VPI routine kind");
            return vpiHandle{};
        }
        if (!routine.description.task) {
            auto& type = routine.description.result;
            type.width = 32;
            type.signedValue = true;
            type.four = true;
            switch (data->sysfunctype) {
                case vpiIntFunc: break;
                case vpiRealFunc: type = {64, false, false, true}; break;
                case vpiTimeFunc: type = {.width = 64, .four = true}; break;
                case vpiSizedFunc:
                case vpiSizedSignedFunc: {
                    type.signedValue = data->sysfunctype == vpiSizedSignedFunc;
                    if (!data->sizetf) break;  // The default width is 32 (36.8.1).
                    PLI_INT32 width = 0;
                    try {
                        width = data->sizetf(data->user_data);
                    } catch (...) {
                        h.registrationError("exception from VPI sizetf");
                        return vpiHandle{};
                    }
                    if (width <= 0) {
                        h.registrationError("invalid VPI function width");
                        return vpiHandle{};
                    }
                    type.width = static_cast<std::uint32_t>(width);
                    break;
                }
                default:
                    h.registrationError("unsupported VPI function result kind");
                    return vpiHandle{};
            }
        }
        const auto id = static_cast<std::uint32_t>(h.routines.size());
        h.routines.push_back(std::move(routine));
        h.routines.back().data.tfname = h.routines.back().description.name.data();
        Host::Object object;
        object.kind = Kind::Routine;
        object.site = id;
        h.routines.back().handle = h.add(std::move(object));
        return h.routines.back().handle;
    });
}
namespace {
Host::Site* systemCallSite(Host& h, vpiHandle handle) {
    const auto* object = h.get(handle);
    if (!object) return nullptr;
    if (object->kind != Kind::Call || object->site >= h.sites.size()) {
        h.fail("VPI user data requires a system task or function call");
        return nullptr;
    }
    return &h.sites[object->site];
}
}  // namespace

extern "C" void* vpi_get_userdata(vpiHandle handle) {
    return checked<void*>(nullptr, [&](Host& h) {
        const auto* site = systemCallSite(h, handle);
        return site ? site->userData : nullptr;
    });
}
extern "C" PLI_INT32 vpi_put_userdata(vpiHandle handle, void* data) {
    return checked<PLI_INT32>(0, [&](Host& h) {
        auto* site = systemCallSite(h, handle);
        if (!site) return 0;
        site->userData = data;
        return 1;
    });
}
extern "C" void vpi_get_systf_info(vpiHandle handle, p_vpi_systf_data data) {
    checked<int>(0, [&](Host& h) {
        const auto* object = h.get(handle);
        if (!object) return 0;
        if (!data || (object->kind != Kind::Routine && object->kind != Kind::Call)) {
            h.fail("VPI system routine query needs a registration or call and an output record");
            return 0;
        }
        const auto index =
            object->kind == Kind::Call ? h.sites[object->site].routine : object->site;
        *data = h.routines[index].data;
        return 1;
    });
}
extern "C" void vpi_get_cb_info(vpiHandle handle, p_cb_data data) {
    checked<int>(0, [&](Host& h) {
        const auto* object = h.get(handle);
        if (!object) return 0;
        if (!data || object->kind != Kind::Callback || object->site >= h.callbacks.size()) {
            h.fail("VPI callback query needs a callback and an output record");
            return 0;
        }
        const auto& cb = *h.callbacks[object->site];
        // The registering application's descriptors can be out of scope.
        // Expose a copy that cannot change subsequent callback delivery.
        *data = cb.data;
        if (cb.data.time) {
            h.queryTime = cb.time;
            data->time = &h.queryTime;
        }
        if (cb.data.value) {
            h.queryValue = {};
            h.queryValue.format = cb.value.format;
            data->value = &h.queryValue;
        }
        return 1;
    });
}
namespace {
/// Where the last index of a name begins, or npos. A string in quotes may have
/// brackets of its own.
std::size_t lastIndex(std::string_view path) {
    if (!path.ends_with(']')) return std::string::npos;
    if (!path.ends_with("\"]") || path.size() < 4) return path.rfind('[');
    for (auto at = path.size() - 3; at > 0; --at) {
        if (path[at] != '"') continue;
        auto before = at;
        while (before > 0 && path[before - 1] == '\\')
            --before;
        if ((at - before) % 2 == 0) return path[at - 1] == '[' ? at - 1 : std::string::npos;
    }
    return std::string::npos;
}
}  // namespace
vpiHandle Host::handleOf(std::string path) {
    // The full name of a package.
    if (path.size() > 2 && path.ends_with("::")) path.resize(path.size() - 2);
    if (auto* object = namedObject(*this, path)) return reinterpret_cast<vpiHandle>(object);
    if (const auto made = modelNamed(path)) return made;
    // Resolve members and declared array indices only after exact (including
    // escaped) names.
    if (const auto bracket = lastIndex(path); bracket != std::string::npos) {
        const auto index = path.substr(bracket + 1, path.size() - bracket - 2);
        path.resize(bracket);
        const auto base = handleOf(std::move(path));
        return base ? elementNamed(base, index) : nullptr;
    }
    if (const auto dot = path.rfind('.'); dot != std::string::npos && dot + 1 < path.size()) {
        const auto member = path.substr(dot + 1);
        path.resize(dot);
        const auto base = handleOf(std::move(path));
        // 37.33, detail 9: a member of the object that a variable refers to.
        if (base && info(base).kind == vpiClassVar) return memberNamed(base, member);
        const auto found = base ? members(base, member) : std::nullopt;
        if (found && !found->empty()) return found->front();
    }
    return nullptr;
}
extern "C" vpiHandle vpi_handle_by_name(PLI_BYTE8* name, vpiHandle scope) {
    return checked<vpiHandle>(nullptr, [&](Host& h) {
        if (!name) {
            h.fail("missing VPI object name");
            return vpiHandle{};
        }
        std::string path = name;
        // 3.12.1: nothing outside a compilation unit names what it declares.
        // The handle of the unit, or of what is in it, tells which one is meant.
        if (!scope) return path.starts_with("$unit") ? vpiHandle{} : h.handleOf(std::move(path));
        if (!h.get(scope)) return vpiHandle{};
        const auto around = h.info(scope);
        if (!around.name.empty())
            path = around.name +
                   (around.kind == vpiPackage || around.kind == vpiClassDefn ? "::" : ".") + path;
        return h.handleOf(std::move(path));
    });
}
extern "C" vpiHandle vpi_handle(PLI_INT32 relation, vpiHandle reference) {
    return checked<vpiHandle>(nullptr, [&](Host& h) {
        if (relation == vpiActiveTimeFormat && !reference) return h.timeFormatHandle();
        if (relation == vpiSysTfCall) {
            if (h.stack.empty()) {
                h.fail("no current VPI system call");
                return vpiHandle{};
            }
            return h.sites[h.stack.back()->site].handle;
        }
        if (const auto target = h.runningRelation(reference, relation)) return *target;
        if (reference) {
            const auto* object = h.get(reference);
            if (!object) return vpiHandle{};
            if (object->kind == Kind::Running) {
                h.fail("unsupported VPI handle relation");
                return vpiHandle{};
            }
            if (relation == vpiUserSystf && object->kind == Kind::Call)
                return h.routines[h.sites[object->site].routine].handle;
            if (relation == vpiUse && object->kind == Kind::Iterator) return object->parent;
            if (object->timing) return timingHandle(h, relation, *object);
            if (const auto target = h.modelRelation(reference, relation)) return *target;
            if (object->kind == Kind::Model) {
                h.fail("unsupported VPI handle relation");
                return vpiHandle{};
            }
            if (relation == vpiClassObj) {
                const auto held = h.heldObject(reference);
                return held ? h.classObject(*held) : vpiHandle{};
            }
        }
        if (relation == vpiLeftRange || relation == vpiRightRange || relation == vpiIndex) {
            if (!h.get(reference)) return vpiHandle{};
            const auto info = h.info(reference);
            if (relation != vpiIndex && info.managed && info.dimensions.empty() &&
                info.kind == vpiArrayVar) {
                // 37.17, detail 6: those of the leftmost dimension, if any.
                const auto ranges = h.ranges(reference);
                return ranges.empty() ? vpiHandle{} : vpi_handle(relation, ranges.front());
            }
            if (relation == vpiIndex && (!info.indexed || h.isMessage(*h.get(reference)))) {
                h.fail("VPI index requires an element handle");
                return vpiHandle{};
            }
            if (const auto* key = relation == vpiIndex ? info.keyed() : nullptr)
                return h.keyConstant(*key);
            Host::Object constant;
            constant.kind = Kind::Constant;
            constant.parent = reference;
            constant.selector = static_cast<std::uint32_t>(relation);
            constant.info.kind = vpiConstant;
            constant.info.type = {32, false, true, false};
            constant.constant =
                relation == vpiIndex ? info.index
                : relation == vpiLeftRange
                    ? (info.dimensions.empty() ? info.left : info.dimensions.front().first)
                    : (info.dimensions.empty() ? info.right : info.dimensions.front().second);
            return h.add(std::move(constant));
        }
        if (relation == vpiInstance || relation == vpiModule) {
            if (!h.get(reference)) return vpiHandle{};
            // Use reflected scope links, including generate and escaped identifiers.
            // The finite bound also terminates a malformed host-supplied scope cycle.
            std::string scope = h.info(reference).scopeName;
            for (std::size_t i = 0; i < h.objects.size() && !scope.empty(); ++i) {
                auto* enclosing = namedObject(h, scope);
                if (!enclosing) break;
                if (relation == vpiModule
                        ? enclosing->info.kind == vpiModule
                        : instanceType(enclosing->info.kind) || enclosing->info.kind == vpiPackage)
                    return reinterpret_cast<vpiHandle>(enclosing);
                scope = enclosing->info.scopeName;
            }
            return vpiHandle{};
        }
        if (relation != vpiScope && relation != vpiParent) {
            h.fail("unsupported VPI handle relation");
            return vpiHandle{};
        }
        auto* object = h.get(reference);
        if (!object) return vpiHandle{};
        // A bound constant retains the reference for identity only.
        if (relation == vpiParent && object->kind != Kind::Constant) {
            // Keep the intermediate selections for vpiIndex, but the parent of
            // an unpacked element is its declaration (37.16, 37.17).
            if (object->parent) {
                auto owner = object->parent;
                if (object->info.packedSelection) {
                    while (const auto* outer = h.get(owner)) {
                        if (!outer->info.packedSelection || !outer->parent) break;
                        owner = outer->parent;
                    }
                } else if (object->info.indexed && !packedBit(object->info)) {
                    while (const auto* outer = h.get(owner)) {
                        if (!outer->info.indexed || !outer->parent) break;
                        owner = outer->parent;
                    }
                }
                return owner;
            }
            if (netType(object->info.kind) || kirimasim::kernel::variableType(object->info.kind) ||
                object->info.kind == vpiArrayVar || object->info.kind == vpiNetArray)
                return vpiHandle{};
        }
        auto name = h.info(reference).name;
        const auto metadata = h.info(reference);
        if (relation == vpiParent && !metadata.parentName.empty())
            name = metadata.parentName;
        else if (!metadata.scopeName.empty())
            name = metadata.scopeName;
        else if (object->kind != Kind::Call) {
            const auto dot = name.rfind('.');
            if (dot == std::string::npos) return vpiHandle{};
            name.resize(dot);
        }
        if (auto* enclosing = namedObject(h, name)) return reinterpret_cast<vpiHandle>(enclosing);
        return vpiHandle{};
    });
}
extern "C" vpiHandle vpi_handle_multi(PLI_INT32 kind, vpiHandle from, vpiHandle to, ...) {
    return checked<vpiHandle>(nullptr, [&](Host& h) {
        if (!h.get(from) || !h.get(to)) return vpiHandle{};
        if (kind != vpiInterModPath) {
            h.fail("vpi_handle_multi gives paths between modules only");
            return vpiHandle{};
        }
        return h.pathBetween(from, to);
    });
}
namespace {
// The edition belongs to an individual API entry, not the design. Thus
// applications compiled for different editions can share a Context.
enum class Edition { V1995, V2001, V2005, SV };
bool legacyVariable(int kind) {
    return kind == vpiIntegerVar || kind == vpiTimeVar || kind == vpiRealVar;
}
int editionType(Edition edition, const VpiObjectInfo& info) {
    if (info.selected) return vpiVarSelect;
    if (edition == Edition::SV) return info.kind;
    if (netType(info.kind)) return vpiNet;
    if (variableArray(info) && legacyVariable(info.elementKind)) return info.elementKind;
    if (edition == Edition::V1995 || edition == Edition::V2001) {
        if (memory(info)) return vpiMemory;
        if (info.indexed && info.kind == vpiReg) return vpiMemoryWord;
    }
    return info.kind;
}
vpiHandle iterate(PLI_INT32 kind, vpiHandle parent, Edition edition) {
    // One table of (parent, relation) to what it gives (VPI_SPEC.md,
    // "Objects and iteration"); a pair outside it fails with a reason.
    return checked<vpiHandle>(nullptr, [&](Host& h) {
        Host::Object iterator;
        iterator.kind = Kind::Iterator;
        iterator.info.kind = vpiIterator;
        // 37.84: what it gives and the object it starts from.
        iterator.selector = static_cast<std::uint32_t>(kind);
        iterator.parent = parent;
        const auto* source = parent ? h.get(parent) : nullptr;
        if (parent && !source) return vpiHandle{};
        const auto info = parent ? h.info(parent) : VpiObjectInfo{};
        const auto unsupported = [&] {
            h.fail("unsupported VPI iteration for this parent");
            return vpiHandle{};
        };
        auto modelled = h.runningItems(parent, kind);
        if (source && source->kind == Kind::Running && !modelled) return unsupported();
        if (source && !modelled) modelled = h.modelItems(parent, kind);
        if (source && !modelled) modelled = h.connections(parent, kind);
        if (!modelled && (kind == vpiAssertion || kind == vpiConcurrentAssertion))
            modelled = h.modelAssertions(parent, kind == vpiConcurrentAssertion);
        if (h.errorPending) return vpiHandle{};
        source = parent ? h.get(parent) : nullptr;
        if (source && source->kind == Kind::Model && !modelled) return unsupported();
        if (modelled) {
            iterator.items = *modelled;
        } else if (!source && (kind == vpiClassDefn || kind == vpiConstraint)) {
            iterator.items = h.modelAll(kind);
        } else if (kind == vpiUserSystf && !source) {
            for (const auto& routine : h.routines)
                if (routine.handle) iterator.items.push_back(routine.handle);
        } else if (kind == vpiSysTfCall && source && source->kind == Kind::Routine) {
            for (const auto& site : h.sites)
                if (site.handle && site.routine == source->site)
                    iterator.items.push_back(site.handle);
        } else if (kind == vpiTimeQueue && !source) {
            std::optional<std::uint64_t> previous;
            for (const auto& row : h.context.scheduler().queuedTimes()) {
                if (previous == row.ticks) continue;
                previous = row.ticks;
                Host::Object queue;
                queue.kind = Kind::TimeQueue;
                queue.info.kind = vpiTimeQueue;
                queue.info.unit = h.precision;
                queue.ticks = row.ticks;
                iterator.items.push_back(h.add(std::move(queue)));
            }
        } else if (kind == vpiCallback && source && source->kind == Kind::TimeQueue) {
            for (const auto& row : h.context.scheduler().queuedTimes()) {
                if (row.ticks == source->ticks && row.callback < h.callbacks.size())
                    iterator.items.push_back(h.callbacks[row.callback]->handle);
            }
        } else if (kind == vpiCallback) {
            for (const auto& cb : h.callbacks) {
                if (!cb->live || !cb->handle) continue;
                const auto target = cb->data.obj;
                if (parent ? target && sameReference(h, parent, target) : !target)
                    iterator.items.push_back(cb->handle);
            }
        } else if (source && source->timing) {
            // The terms of a path (37.39); nothing else iterates from a
            // path, a check or a term.
            const auto& timing = *source->timing;
            if (info.kind == vpiModPath && kind == vpiModPathIn)
                iterator.items = timing.inputs;
            else if (info.kind == vpiModPath && kind == vpiModPathOut)
                iterator.items = timing.outputs;
            else if (info.kind == vpiModPath && kind == vpiModDataPathIn)
                iterator.items = timing.data;
            else if (info.kind == vpiInterModPath && kind == vpiPort)
                iterator.items = {timing.outputs.front(), timing.inputs.front()};
            else
                return unsupported();
        } else if (kind == vpiAttribute && source && source->kind == Kind::Object) {
            iterator.items = source->items;
        } else if (kind == vpiArgument && source && source->kind == Kind::Bound &&
                   info.kind == vpiSysTaskCall) {
            iterator.items = source->items;
        } else if (kind == vpiArgument) {
            if (!source || source->kind != Kind::Call) {
                h.fail("VPI arguments need a call handle");
                return vpiHandle{};
            }
            iterator.items = h.sites[source->site].handles;
        } else if (kind == vpiIndex && source) {
            // Start with the rightmost selection, including a packed bit.
            for (auto current = parent; current;) {
                const auto* selected = h.get(current);
                if (!selected || !selected->info.indexed || h.isMessage(*selected)) break;
                iterator.items.push_back(vpi_handle(vpiIndex, current));
                current = selected->parent;
            }
        } else if (kind == vpiRange) {
            // The packed range of a vector, or the unpacked ranges of an
            // array from the leftmost; a scalar has none.
            if (!source || scopeType(info.kind) || info.kind == vpiParameter ||
                (source->kind != Kind::Object && source->kind != Kind::Bound &&
                 source->kind != Kind::Argument))
                return unsupported();
            iterator.items = h.ranges(parent);
        } else if (kind == vpiMember || kind == vpiElement) {
            // The members of a structure or a union, and the elements of a
            // packed array by one dimension (37.26, 37.18).
            auto parts = kind == vpiMember ? h.members(parent) : h.elements(parent);
            if (h.errorPending) return vpiHandle{};
            if (!parts) return unsupported();
            iterator.items = *std::move(parts);
        } else if (kind == vpiBit) {
            // The bits of a vector net or variable from the left bound.
            if (!source || array(info) || scopeType(info.kind) || info.kind == vpiParameter ||
                info.type.real || info.kind == vpiRange)
                return unsupported();
            // 37.17, detail 12.
            if (info.scalar || !info.type.width || info.structure ||
                (!info.binding.net && info.kind != vpiReg && info.kind != vpiBitVar &&
                 info.kind != vpiStructVar && info.kind != vpiUnionVar &&
                 info.kind != vpiPackedArrayVar))
                return vpiHandle{};
            std::vector<vpiHandle> level{parent};
            while (!packedBit(h.info(level.front()))) {
                iterator.items.clear();
                for (const auto container : level) {
                    const auto [left, right] =
                        std::pair{h.info(container).left, h.info(container).right};
                    for (auto i = left;; i += left <= right ? 1 : -1) {
                        const auto bit = vpi_handle_by_index(container, static_cast<PLI_INT32>(i));
                        if (!bit) return vpiHandle{};
                        iterator.items.push_back(bit);
                        if (i == right) break;
                    }
                }
                level.swap(iterator.items);
            }
            iterator.items = std::move(level);
        } else if (kind == vpiMemoryWord || kind == vpiVarSelect ||
                   (array(info) && (kind == vpiReg || kind == vpiNet || kind == vpiNamedEvent))) {
            // Walk in declaration order with the rightmost dimension fastest.
            const bool held = Host::container(info);
            if (!source || (!array(info) && !held) ||
                (kind == vpiMemoryWord && info.dimensions.size() != 1) ||
                (kind != vpiNet && kind != vpiMemoryWord && info.binding.net) ||
                (kind == vpiNet && !info.binding.net) ||
                (kind == vpiNamedEvent) != (info.kind == vpiNamedEventArray))
                return unsupported();
            std::vector<vpiHandle> level;
            const auto walk = [&](const auto& self, vpiHandle whole) -> bool {
                const auto at = h.info(whole);
                if (Host::container(at))
                    return std::ranges::all_of(h.containerElements(whole),
                                               [&](vpiHandle item) { return self(self, item); }) &&
                           !h.errorPending;
                if (!array(at)) {
                    level.push_back(whole);
                    return true;
                }
                const auto [left, right] = at.dimensions.front();
                for (auto i = left;; i += left <= right ? 1 : -1) {
                    const auto item = vpi_handle_by_index(whole, static_cast<PLI_INT32>(i));
                    if (!item || !self(self, item)) return false;
                    if (i == right) return true;
                }
            };
            if (!walk(walk, parent)) return vpiHandle{};
            if (kind == vpiVarSelect)
                for (auto& item : level) {
                    // The same element, as what 37.19 calls it.
                    Host::Object select;
                    select.kind = Kind::Bound;
                    select.named = false;
                    select.parent = h.get(item)->parent;
                    select.member = h.get(item)->member;
                    select.info = h.get(item)->info;
                    select.info.selected = true;
                    item = h.add(std::move(select));
                }
            iterator.items = std::move(level);
        } else {
            const bool generateMembers = kind == vpiGenScope && info.kind == vpiGenScopeArray;
            const auto row = std::ranges::find(scopeRows, kind, &ScopeRow::relation);
            if (row == scopeRows.end() || (!source && !row->top) ||
                (source && !generateMembers && !scopeType(info.kind)) ||
                (kind == vpiMethods && info.kind != vpiClassDefn) ||
                // 37.12, detail 7: not in a lexical context.
                (kind == vpiVirtualInterfaceVar && info.kind == vpiClassDefn) ||
                ((kind == vpiModPath || kind == vpiTchk) && !instanceType(info.kind)))
                return unsupported();
            const auto asked = [&](const VpiObjectInfo& member) {
                if (edition == Edition::SV || (kind != vpiVariables && kind != vpiRegArray &&
                                               kind != vpiIntNet && !legacyVariable(kind)))
                    return row->gives(kind, member);
                const auto type = editionType(edition, member);
                return kind == vpiVariables ? legacyVariable(type) : kind == type;
            };
            for (const auto i : h.designObjects) {
                const auto& o = *h.objects[i];
                if (!o.live ||
                    (generateMembers ? o.info.generateArray : o.info.scopeName) != info.name)
                    continue;
                if (o.row < h.model.size() && h.modelHidden(h.model[o.row])) continue;
                // A member of a structure is in the structure (37.26).
                if (o.parent) continue;
                if (kind == vpiVirtualInterfaceVar && array(o.info) && o.info.elementKind == kind) {
                    const auto root = reinterpret_cast<vpiHandle>(h.objects[i].get());
                    auto items = vpi_iterate(vpiMemoryWord, root);
                    while (items) {
                        auto element = vpi_scan(items);
                        if (!element) break;
                        iterator.items.push_back(element);
                    }
                    continue;
                }
                if (asked(o.info))
                    iterator.items.push_back(reinterpret_cast<vpiHandle>(h.objects[i].get()));
            }
            if (const auto held = h.modelAutomatics.find(source ? h.get(parent)->row : UINT32_MAX);
                held != h.modelAutomatics.end())
                for (const auto variable : held->second)
                    if (const auto item = h.modelHandle(variable); asked(h.get(item)->info))
                        iterator.items.push_back(item);
            // The tops of the hierarchy come before the packages.
            if (!source && kind == vpiInstance)
                std::ranges::stable_partition(iterator.items, [&](vpiHandle item) {
                    return h.get(item)->info.kind != vpiPackage;
                });
        }
        return iterator.items.empty() ? vpiHandle{} : h.add(std::move(iterator));
    });
}
}  // namespace
extern "C" vpiHandle vpi_iterate(PLI_INT32 kind, vpiHandle parent) {
    return iterate(kind, parent, Edition::SV);
}
extern "C" vpiHandle vpi_scan(vpiHandle iterator) {
    return checked<vpiHandle>(nullptr, [&](Host& h) {
        auto* object = h.get(iterator);
        if (!object || object->kind != Kind::Iterator) {
            h.fail("VPI scan needs an iterator");
            return vpiHandle{};
        }
        if (object->cursor == object->items.size()) {
            h.release(iterator);
            return vpiHandle{};
        }
        return object->items[object->cursor++];
    });
}
extern "C" PLI_INT32 vpi_release_handle(vpiHandle handle) {
    return checked<PLI_INT32>(0, [&](Host& h) {
        auto* object = h.get(handle);
        if (!object) return 0;
        // The handle goes; the write it names stays scheduled (38.34).
        if (object->kind == Kind::Event) object->live = false;
        if (object->kind == Kind::Iterator) h.release(handle);
        return 1;
    });
}
extern "C" PLI_INT32 vpi_free_object(vpiHandle handle) { return vpi_release_handle(handle); }
extern "C" vpiHandle vpi_handle_by_index(vpiHandle handle, PLI_INT32 index) {
    return checked<vpiHandle>(nullptr, [&](Host& h) {
        const auto* source = h.get(handle);
        if (!source) return vpiHandle{};
        if (source->info.kind == vpiPort) return h.portBit(handle, {&index, 1});
        if (source->kind == Kind::Model) return h.modelElement(handle, {&index, 1});
        auto info = h.info(handle);
        if (info.kind == vpiGenScopeArray) {
            for (const auto i : h.designObjects) {
                auto* entry = h.objects[i].get();
                if (entry->live && entry->info.kind == vpiGenScope &&
                    entry->info.generateArray == info.name && entry->info.generateIndex == index)
                    return reinterpret_cast<vpiHandle>(entry);
            }
            return vpiHandle{};
        }
        if (info.dimensions.empty()) {
            if (Host::container(info)) return h.elementAt(handle, index);
            if (info.scalar) return vpiHandle{};
            const auto count = static_cast<std::uint64_t>(std::abs(info.left - info.right)) + 1;
            const bool parts = info.kind == vpiPackedArrayVar || info.kind == vpiPackedArrayNet;
            if (info.type.real ||
                (!info.binding.isSlot && !info.binding.read && info.steps.empty()) ||
                !info.type.width || info.type.width % count ||
                (info.packedRanges.empty() && count != info.type.width)) {
                h.fail("unsupported VPI packed index target");
                return vpiHandle{};
            }
            if (index < std::min(info.left, info.right) || index > std::max(info.left, info.right))
                return vpiHandle{};
            const auto parent = h.lasting(handle);
            info.parentName = info.name;
            info.name += "[" + std::to_string(index) + "]";
            info.index = index;
            info.indexed = true;
            info.entry = info.selected = false;
            info.leafName += "[" + std::to_string(index) + "]";
            const auto width = static_cast<std::uint32_t>(info.type.width / count);
            info.binding.slot.lsb +=
                width * static_cast<std::uint32_t>(info.left >= info.right ? index - info.right
                                                                           : info.right - index);
            info.binding.slot.width = width;
            info.packedSelection = true;
            if (!info.packedRanges.empty()) info.packedRanges.erase(info.packedRanges.begin());
            info.type.width = width;
            info.type.signedValue = false;
            info.scalar = info.packedRanges.empty();
            if (info.scalar) {
                info.kind = info.binding.net ? vpiNetBit : vpiRegBit;
                info.left = info.right = 0;
            } else {
                info.left = info.packedRanges.front().first;
                info.right = info.packedRanges.front().second;
            }
            if (parts) h.shape(info, h.elementOf(handle));
            Host::Object object;
            object.kind = Kind::Bound;
            object.parent = parent;
            object.named = source->named && info.binding.isSlot;
            object.info = std::move(info);
            return h.add(std::move(object));
        }
        const auto [left, right] = info.dimensions.front();
        if (index < std::min(left, right) || index > std::max(left, right)) return vpiHandle{};
        std::uint64_t stride = 1;
        for (std::size_t i = 1; i < info.dimensions.size(); ++i)
            stride *= static_cast<std::uint64_t>(
                          std::abs(info.dimensions[i].first - info.dimensions[i].second)) +
                      1;
        const auto place = static_cast<std::uint64_t>(left <= right ? index - left : left - index);
        if (info.steps.empty())
            info.binding.slot.elem += static_cast<std::uint32_t>(place * stride);
        else {
            // The first element of a row in a container has the highest bits.
            const auto count = static_cast<std::uint64_t>(std::abs(left - right)) + 1;
            info.binding.slot.lsb +=
                static_cast<std::uint32_t>((count - 1 - place) * stride * info.type.width);
            info.binding.slot.width = info.type.width;
        }
        // An element has its element type, a subarray the array's type
        // (VPI_SPEC.md, "Arrays and their elements").
        const int element = kirimasim::kernel::elementType(info);
        info.dimensions.erase(info.dimensions.begin());
        if (info.dimensions.empty()) info.kind = element;
        info.parentName = info.name;
        info.name += "[" + std::to_string(index) + "]";
        info.index = index;
        info.indexed = true;
        info.entry = info.selected = false;
        info.leafName += "[" + std::to_string(index) + "]";
        if (const auto found = h.firstOfName.find(info.name);
            found != h.firstOfName.end() && source->holder() == 0)
            return reinterpret_cast<vpiHandle>(h.objects[found->second].get());
        Host::Object object;
        object.kind = Kind::Bound;
        object.parent = handle;
        object.info = std::move(info);
        return h.add(std::move(object));
    });
}
extern "C" vpiHandle vpi_handle_by_multi_index(vpiHandle handle, PLI_INT32 count,
                                               PLI_INT32* indices) {
    return checked<vpiHandle>(nullptr, [&](Host& h) {
        if (!h.get(handle) || count < 1 || !indices) return vpiHandle{};
        if (h.get(handle)->info.kind == vpiPort)
            return h.portBit(handle, {indices, static_cast<std::size_t>(count)});
        if (h.get(handle)->kind == Kind::Model)
            return h.modelElement(handle, {indices, static_cast<std::size_t>(count)});
        auto current = handle;
        for (PLI_INT32 i = 0; i < count && current; ++i)
            current = vpi_handle_by_index(current, indices[i]);
        return current;
    });
}
namespace {
PLI_INT32 propertyOf(PLI_INT32 property, vpiHandle handle, Edition edition) {
    return checked<PLI_INT32>(0, [&](Host& h) {
        if (!handle && (property == vpiTimeUnit || property == vpiTimePrecision))
            return h.precision;
        auto* object = h.get(handle);
        if (!object) return 0;
        if (property == vpiIsProtected) return 0;  // Only unprotected source is elaborated.
        if (property == vpiIteratorType && object->kind == Kind::Iterator)
            return static_cast<PLI_INT32>(object->selector);
        if (property == vpiConstType && object->kind == Kind::Argument) {
            const auto* arg = h.argument(*object);
            if (arg && arg->constantType) return arg->constantType;
        }
        if (property == vpiOpType && object->kind == Kind::Argument) {
            const auto* arg = h.argument(*object);
            if (arg && arg->operation) return arg->operation;
        }
        if (object->parameter) {
            if (property == vpiLocalParam) return int(object->parameter->local);
            if (property == vpiConstType) return object->parameter->constantType;
        }
        if (object->kind == Kind::Call) {
            if (property == vpiUserDefn) return 1;
            if (property == vpiFuncType && object->info.kind == vpiSysFuncCall)
                return h.routines[h.sites[object->site].routine].data.sysfunctype;
        }
        if (object->kind == Kind::Routine || object->kind == Kind::Callback) {
            if (property == vpiType)
                return object->kind == Kind::Routine ? vpiUserSystf : vpiCallback;
            h.fail("properties of VPI registration handles are unsupported");
            return 0;
        }
        if (object->kind == Kind::Event) {
            // VPI_SPEC.md, "Scheduled events".
            if (property == vpiType) return vpiSchedEvent;
            if (property == vpiScheduled)
                return int(object->site < h.pending.size() && h.pending[object->site].live &&
                           h.pending[object->site].generation ==
                               static_cast<std::uint64_t>(object->constant));
            h.fail("unsupported property of a scheduled VPI event");
            return 0;
        }
        if (object->timing) return timingProperty(h, property, *object);
        if (property == vpiObjId && object->kind != Kind::Model) {
            const auto identity = h.objectIdentity(handle);
            if (identity && *identity > INT32_MAX) h.fail("vpiObjId needs vpi_get64");
            return static_cast<PLI_INT32>(identity.value_or(-1));
        }
        if (object->kind == Kind::Running || object->instance != 0) {
            const auto number = h.runningNumber(*object, property);
            if (number) return *number;
            if (object->kind == Kind::Running) {
                h.fail("unsupported VPI property");
                return 0;
            }
        }
        // The number of inputs of a primitive is not the width of its output, and
        // the size of a function is that of its result.
        if (object->kind == Kind::Model || property != vpiSize || object->info.kind == vpiUdp ||
            object->info.kind == vpiFunction || object->info.kind == vpiGenScopeArray)
            if (const auto number = h.modelNumber(*object, property)) return *number;
        if (const auto usual = h.modelUsual(handle, property)) return *usual;
        if (const auto number = h.aggregateNumber(handle, property)) return *number;
        if (object->kind == Kind::Model) {
            h.fail("unsupported VPI property");
            return 0;
        }
        const auto info = h.info(handle);
        switch (property) {
            case vpiType: return editionType(edition, info);
            case vpiArray: return int(array(info));
            case vpiDirection:
            case vpiPortIndex:
                if (info.kind != vpiPort) {
                    h.fail("VPI port property requires a port");
                    return 0;
                }
                return property == vpiDirection ? info.portDirection : info.portIndex;
            case vpiVirtual: return int(info.virtualMethod);
            case vpiLocalParam: return int(info.localParameter);
            case vpiUnit: return int(info.unitScope);
            case vpiTopModule: return int(info.kind == vpiModule && info.scopeName.empty());
            case vpiCellInstance: return int(info.cell);
            case vpiAutomatic:
                return int(info.automatic || (info.binding.read && !info.binding.isSlot));
            case vpiExpanded: return int(info.expanded);
            case vpiArrayMember:
                return int(info.indexed && !info.packedSelection && !packedBit(info) &&
                           !h.isMessage(*object));
            case vpiConstantSelect:
                // 37.16, detail 23, and 37.17, detail 27.
                return int(info.steps.empty() && !info.automatic &&
                           (info.binding.isSlot || !info.binding.read));
            case vpiIsMemory: return int(memory(info));
            case vpiSize: {
                if (const auto* arg =
                        object->kind == Kind::Argument ? h.argument(*object) : nullptr;
                    arg && arg->value.type.text) {
                    // The characters of a variable, the bits of a constant (37.17, 37.59).
                    if (info.kind != vpiStringVar && info.kind != vpiParameter) {
                        h.fail("VPI size of a string expression is unavailable");
                        return 0;
                    }
                    const auto text = h.argumentText(*arg);
                    return text ? static_cast<int>(text->size()) *
                                      (info.kind == vpiStringVar ? 1 : 8)
                                : 0;
                }
                if (info.managed && !array(info) &&
                    (info.kind == vpiArrayVar || info.kind == vpiStringVar)) {
                    const auto size = h.containerSize(info);
                    if (!size || *size > INT32_MAX) {
                        h.fail("VPI container size unavailable or too large");
                        return 0;
                    }
                    return static_cast<int>(*size);
                }
                if (info.kind == vpiRange)
                    return static_cast<int>(std::abs(info.left - info.right) + 1);
                if (!info.dimensions.empty()) {
                    std::uint64_t size = 1;
                    for (const auto& [l, r] : info.dimensions) {
                        const auto length = static_cast<std::uint64_t>(std::abs(l - r)) + 1;
                        if (length > INT32_MAX / size) {
                            h.fail("VPI array size exceeds integer range");
                            return 0;
                        }
                        size *= length;
                    }
                    return static_cast<int>(size);
                }
                return static_cast<int>(info.type.width);
            }
            case vpiSigned: return int(info.type.signedValue);
            case vpiLineNo: return static_cast<int>(info.line);
            case vpiTimeUnit: return info.unit;
            case vpiTimePrecision: return info.precision;
            case vpiScalar: return int(info.scalar);
            case vpiVector:
                return int(!info.type.real && !info.scalar && !info.structure &&
                           info.type.width > 0);
            default: h.fail("unsupported VPI property"); return 0;
        }
    });
}
}  // namespace
extern "C" PLI_INT32 vpi_get(PLI_INT32 property, vpiHandle handle) {
    return propertyOf(property, handle, Edition::SV);
}
extern "C" PLI_INT64 vpi_get64(PLI_INT32 property, vpiHandle handle) {
    return checked<PLI_INT64>(-1, [&](Host& h) -> PLI_INT64 {
        if (property != vpiObjId) {
            h.fail("unsupported VPI 64-bit property");
            return -1;
        }
        return h.objectIdentity(handle).value_or(-1);
    });
}
namespace {
// 38.12: vpi_get_str gives the value of a property that is a named constant
// as that name, spelled as the public headers do.
struct ConstantName {
    PLI_INT32 property;
    PLI_INT32 value;
    std::string_view name;
};
#define KIRIMASIM_VPI_NAME(property, name) {property, name, #name}
constexpr ConstantName constantNames[] = {
    KIRIMASIM_VPI_NAME(vpiType, vpiTchk),
    KIRIMASIM_VPI_NAME(vpiType, vpiTchkTerm),
    KIRIMASIM_VPI_NAME(vpiType, vpiModPath),
    KIRIMASIM_VPI_NAME(vpiType, vpiPathTerm),
    KIRIMASIM_VPI_NAME(vpiType, vpiClassDefn),
    KIRIMASIM_VPI_NAME(vpiType, vpiExtends),
    KIRIMASIM_VPI_NAME(vpiType, vpiConstraint),
    KIRIMASIM_VPI_NAME(vpiType, vpiConstraintOrdering),
    KIRIMASIM_VPI_NAME(vpiType, vpiDistribution),
    KIRIMASIM_VPI_NAME(vpiType, vpiDistItem),
    KIRIMASIM_VPI_NAME(vpiType, vpiImplication),
    KIRIMASIM_VPI_NAME(vpiType, vpiConstrIf),
    KIRIMASIM_VPI_NAME(vpiType, vpiConstrIfElse),
    KIRIMASIM_VPI_NAME(vpiType, vpiConstrForEach),
    KIRIMASIM_VPI_NAME(vpiType, vpiSoftDisable),
    KIRIMASIM_VPI_NAME(vpiType, vpiPropertyDecl),
    KIRIMASIM_VPI_NAME(vpiType, vpiAssertion),
    KIRIMASIM_VPI_NAME(vpiType, vpiAssert),
    KIRIMASIM_VPI_NAME(vpiType, vpiAssume),
    KIRIMASIM_VPI_NAME(vpiType, vpiCover),
    KIRIMASIM_VPI_NAME(vpiType, vpiRestrict),
    KIRIMASIM_VPI_NAME(vpiType, vpiExpectStmt),
    KIRIMASIM_VPI_NAME(vpiType, vpiPropertySpec),
    KIRIMASIM_VPI_NAME(vpiType, vpiPropertyInst),
    KIRIMASIM_VPI_NAME(vpiType, vpiPropFormalDecl),
    KIRIMASIM_VPI_NAME(vpiType, vpiClockedProp),
    KIRIMASIM_VPI_NAME(vpiType, vpiCaseProperty),
    KIRIMASIM_VPI_NAME(vpiType, vpiCasePropertyItem),
    KIRIMASIM_VPI_NAME(vpiType, vpiSequenceInst),
    KIRIMASIM_VPI_NAME(vpiType, vpiSeqFormalDecl),
    KIRIMASIM_VPI_NAME(vpiType, vpiMulticlockSequenceExpr),
    KIRIMASIM_VPI_NAME(vpiType, vpiClockedSeq),
    KIRIMASIM_VPI_NAME(vpiType, vpiLetExpr),
    KIRIMASIM_VPI_NAME(vpiType, vpiPartSelect),
    KIRIMASIM_VPI_NAME(vpiType, vpiAttribute),
    KIRIMASIM_VPI_NAME(vpiType, vpiClockingBlock),
    KIRIMASIM_VPI_NAME(vpiType, vpiPackage),
    KIRIMASIM_VPI_NAME(vpiType, vpiNettypeDecl),
    KIRIMASIM_VPI_NAME(vpiType, vpiGenScopeArray),
    KIRIMASIM_VPI_NAME(vpiType, vpiGenScope),
    KIRIMASIM_VPI_NAME(vpiType, vpiClassObj),
    KIRIMASIM_VPI_NAME(vpiType, vpiClassVar),
    KIRIMASIM_VPI_NAME(vpiType, vpiVirtualInterfaceVar),
    KIRIMASIM_VPI_NAME(vpiType, vpiNamedEvent),
    KIRIMASIM_VPI_NAME(vpiType, vpiModule),
    KIRIMASIM_VPI_NAME(vpiType, vpiPort),
    KIRIMASIM_VPI_NAME(vpiType, vpiNamedBegin),
    KIRIMASIM_VPI_NAME(vpiType, vpiNamedFork),
    KIRIMASIM_VPI_NAME(vpiType, vpiTask),
    KIRIMASIM_VPI_NAME(vpiType, vpiFunction),
    KIRIMASIM_VPI_NAME(vpiType, vpiParameter),
    KIRIMASIM_VPI_NAME(vpiType, vpiConstant),
    KIRIMASIM_VPI_NAME(vpiType, vpiUdp),
    KIRIMASIM_VPI_NAME(vpiType, vpiNet),
    KIRIMASIM_VPI_NAME(vpiType, vpiIntNet),
    KIRIMASIM_VPI_NAME(vpiType, vpiBitNet),
    KIRIMASIM_VPI_NAME(vpiType, vpiByteNet),
    KIRIMASIM_VPI_NAME(vpiType, vpiShortIntNet),
    KIRIMASIM_VPI_NAME(vpiType, vpiLongIntNet),
    KIRIMASIM_VPI_NAME(vpiType, vpiIntegerNet),
    KIRIMASIM_VPI_NAME(vpiType, vpiTimeNet),
    KIRIMASIM_VPI_NAME(vpiType, vpiRealNet),
    KIRIMASIM_VPI_NAME(vpiType, vpiShortRealNet),
    KIRIMASIM_VPI_NAME(vpiType, vpiEnumNet),
    KIRIMASIM_VPI_NAME(vpiType, vpiStructNet),
    KIRIMASIM_VPI_NAME(vpiType, vpiUnionNet),
    KIRIMASIM_VPI_NAME(vpiType, vpiPackedArrayNet),
    KIRIMASIM_VPI_NAME(vpiType, vpiNetArray),
    KIRIMASIM_VPI_NAME(vpiType, vpiMemory),
    KIRIMASIM_VPI_NAME(vpiType, vpiMemoryWord),
    KIRIMASIM_VPI_NAME(vpiType, vpiNetBit),
    KIRIMASIM_VPI_NAME(vpiType, vpiReg),
    KIRIMASIM_VPI_NAME(vpiType, vpiRegArray),
    KIRIMASIM_VPI_NAME(vpiType, vpiRegBit),
    KIRIMASIM_VPI_NAME(vpiType, vpiIntegerVar),
    KIRIMASIM_VPI_NAME(vpiType, vpiTimeVar),
    KIRIMASIM_VPI_NAME(vpiType, vpiRealVar),
    KIRIMASIM_VPI_NAME(vpiType, vpiShortRealVar),
    KIRIMASIM_VPI_NAME(vpiType, vpiShortIntVar),
    KIRIMASIM_VPI_NAME(vpiType, vpiIntVar),
    KIRIMASIM_VPI_NAME(vpiType, vpiLongIntVar),
    KIRIMASIM_VPI_NAME(vpiType, vpiBitVar),
    KIRIMASIM_VPI_NAME(vpiType, vpiByteVar),
    KIRIMASIM_VPI_NAME(vpiType, vpiEnumVar),
    KIRIMASIM_VPI_NAME(vpiType, vpiStringVar),
    KIRIMASIM_VPI_NAME(vpiType, vpiRange),
    KIRIMASIM_VPI_NAME(vpiType, vpiSysTaskCall),
    KIRIMASIM_VPI_NAME(vpiType, vpiSysFuncCall),
    KIRIMASIM_VPI_NAME(vpiType, vpiContAssign),
    KIRIMASIM_VPI_NAME(vpiType, vpiContAssignBit),
    KIRIMASIM_VPI_NAME(vpiType, vpiGate),
    KIRIMASIM_VPI_NAME(vpiType, vpiSwitch),
    KIRIMASIM_VPI_NAME(vpiType, vpiPrimTerm),
    KIRIMASIM_VPI_NAME(vpiType, vpiGateArray),
    KIRIMASIM_VPI_NAME(vpiType, vpiSwitchArray),
    KIRIMASIM_VPI_NAME(vpiType, vpiUdpArray),
    KIRIMASIM_VPI_NAME(vpiType, vpiModuleArray),
    KIRIMASIM_VPI_NAME(vpiType, vpiInterfaceArray),
    KIRIMASIM_VPI_NAME(vpiType, vpiProgramArray),
    KIRIMASIM_VPI_NAME(vpiType, vpiInterface),
    KIRIMASIM_VPI_NAME(vpiType, vpiProgram),
    KIRIMASIM_VPI_NAME(vpiType, vpiInitial),
    KIRIMASIM_VPI_NAME(vpiType, vpiAlways),
    KIRIMASIM_VPI_NAME(vpiType, vpiFinal),
    KIRIMASIM_VPI_NAME(vpiType, vpiBegin),
    KIRIMASIM_VPI_NAME(vpiType, vpiFork),
    KIRIMASIM_VPI_NAME(vpiType, vpiIf),
    KIRIMASIM_VPI_NAME(vpiType, vpiIfElse),
    KIRIMASIM_VPI_NAME(vpiType, vpiCase),
    KIRIMASIM_VPI_NAME(vpiType, vpiCaseItem),
    KIRIMASIM_VPI_NAME(vpiType, vpiFor),
    KIRIMASIM_VPI_NAME(vpiType, vpiForeachStmt),
    KIRIMASIM_VPI_NAME(vpiType, vpiWhile),
    KIRIMASIM_VPI_NAME(vpiType, vpiRepeat),
    KIRIMASIM_VPI_NAME(vpiType, vpiDoWhile),
    KIRIMASIM_VPI_NAME(vpiType, vpiForever),
    KIRIMASIM_VPI_NAME(vpiType, vpiWait),
    KIRIMASIM_VPI_NAME(vpiType, vpiWaitFork),
    KIRIMASIM_VPI_NAME(vpiType, vpiOrderedWait),
    KIRIMASIM_VPI_NAME(vpiType, vpiDelayControl),
    KIRIMASIM_VPI_NAME(vpiType, vpiEventControl),
    KIRIMASIM_VPI_NAME(vpiType, vpiRepeatControl),
    KIRIMASIM_VPI_NAME(vpiType, vpiEventStmt),
    KIRIMASIM_VPI_NAME(vpiType, vpiAssignment),
    KIRIMASIM_VPI_NAME(vpiType, vpiAssignStmt),
    KIRIMASIM_VPI_NAME(vpiType, vpiDeassign),
    KIRIMASIM_VPI_NAME(vpiType, vpiForce),
    KIRIMASIM_VPI_NAME(vpiType, vpiRelease),
    KIRIMASIM_VPI_NAME(vpiType, vpiDisable),
    KIRIMASIM_VPI_NAME(vpiType, vpiDisableFork),
    KIRIMASIM_VPI_NAME(vpiType, vpiNullStmt),
    KIRIMASIM_VPI_NAME(vpiType, vpiReturnStmt),
    KIRIMASIM_VPI_NAME(vpiType, vpiBreak),
    KIRIMASIM_VPI_NAME(vpiType, vpiContinue),
    KIRIMASIM_VPI_NAME(vpiType, vpiTaskCall),
    KIRIMASIM_VPI_NAME(vpiType, vpiFuncCall),
    KIRIMASIM_VPI_NAME(vpiType, vpiMethodTaskCall),
    KIRIMASIM_VPI_NAME(vpiType, vpiMethodFuncCall),
    KIRIMASIM_VPI_NAME(vpiType, vpiImmediateAssert),
    KIRIMASIM_VPI_NAME(vpiType, vpiImmediateAssume),
    KIRIMASIM_VPI_NAME(vpiType, vpiImmediateCover),
    KIRIMASIM_VPI_NAME(vpiType, vpiOperation),
    KIRIMASIM_VPI_NAME(vpiType, vpiIndexedPartSelect),
    KIRIMASIM_VPI_NAME(vpiType, vpiBitSelect),
    KIRIMASIM_VPI_NAME(vpiType, vpiVarSelect),
    KIRIMASIM_VPI_NAME(vpiType, vpiEnumConst),
    KIRIMASIM_VPI_NAME(vpiType, vpiGenVar),
    KIRIMASIM_VPI_NAME(vpiType, vpiAnyPattern),
    KIRIMASIM_VPI_NAME(vpiType, vpiTaggedPattern),
    KIRIMASIM_VPI_NAME(vpiType, vpiStructPattern),
    KIRIMASIM_VPI_NAME(vpiType, vpiIterator),
    KIRIMASIM_VPI_NAME(vpiType, vpiUserSystf),
    KIRIMASIM_VPI_NAME(vpiType, vpiCallback),
    KIRIMASIM_VPI_NAME(vpiType, vpiTimeQueue),
    KIRIMASIM_VPI_NAME(vpiType, vpiUdpDefn),
    KIRIMASIM_VPI_NAME(vpiType, vpiTableEntry),
    KIRIMASIM_VPI_NAME(vpiType, vpiIODecl),
    KIRIMASIM_VPI_NAME(vpiType, vpiSchedEvent),
    KIRIMASIM_VPI_NAME(vpiType, vpiFrame),
    KIRIMASIM_VPI_NAME(vpiType, vpiThread),
    KIRIMASIM_VPI_NAME(vpiType, vpiParamAssign),
    KIRIMASIM_VPI_NAME(vpiType, vpiDefParam),
    KIRIMASIM_VPI_NAME(vpiType, vpiInterModPath),
    KIRIMASIM_VPI_NAME(vpiType, vpiAliasStmt),
    KIRIMASIM_VPI_NAME(vpiType, vpiSpecParam),
    KIRIMASIM_VPI_NAME(vpiType, vpiLetDecl),
    KIRIMASIM_VPI_NAME(vpiType, vpiSequenceDecl),
    KIRIMASIM_VPI_NAME(vpiType, vpiClockingIODecl),
    KIRIMASIM_VPI_NAME(vpiType, vpiPortBit),
    KIRIMASIM_VPI_NAME(vpiType, vpiRefObj),
    KIRIMASIM_VPI_NAME(vpiType, vpiModport),
    KIRIMASIM_VPI_NAME(vpiType, vpiStructVar),
    KIRIMASIM_VPI_NAME(vpiType, vpiUnionVar),
    KIRIMASIM_VPI_NAME(vpiType, vpiPackedArrayVar),
    KIRIMASIM_VPI_NAME(vpiType, vpiChandleVar),
    KIRIMASIM_VPI_NAME(vpiType, vpiNamedEventArray),
    KIRIMASIM_VPI_NAME(vpiType, vpiLongIntTypespec),
    KIRIMASIM_VPI_NAME(vpiType, vpiShortRealTypespec),
    KIRIMASIM_VPI_NAME(vpiType, vpiByteTypespec),
    KIRIMASIM_VPI_NAME(vpiType, vpiShortIntTypespec),
    KIRIMASIM_VPI_NAME(vpiType, vpiIntTypespec),
    KIRIMASIM_VPI_NAME(vpiType, vpiClassTypespec),
    KIRIMASIM_VPI_NAME(vpiType, vpiStringTypespec),
    KIRIMASIM_VPI_NAME(vpiType, vpiChandleTypespec),
    KIRIMASIM_VPI_NAME(vpiType, vpiEnumTypespec),
    KIRIMASIM_VPI_NAME(vpiType, vpiIntegerTypespec),
    KIRIMASIM_VPI_NAME(vpiType, vpiTimeTypespec),
    KIRIMASIM_VPI_NAME(vpiType, vpiRealTypespec),
    KIRIMASIM_VPI_NAME(vpiType, vpiStructTypespec),
    KIRIMASIM_VPI_NAME(vpiType, vpiUnionTypespec),
    KIRIMASIM_VPI_NAME(vpiType, vpiBitTypespec),
    KIRIMASIM_VPI_NAME(vpiType, vpiLogicTypespec),
    KIRIMASIM_VPI_NAME(vpiType, vpiArrayTypespec),
    KIRIMASIM_VPI_NAME(vpiType, vpiVoidTypespec),
    KIRIMASIM_VPI_NAME(vpiType, vpiPackedArrayTypespec),
    KIRIMASIM_VPI_NAME(vpiType, vpiSequenceTypespec),
    KIRIMASIM_VPI_NAME(vpiType, vpiPropertyTypespec),
    KIRIMASIM_VPI_NAME(vpiType, vpiEventTypespec),
    KIRIMASIM_VPI_NAME(vpiType, vpiInterfaceTypespec),
    KIRIMASIM_VPI_NAME(vpiType, vpiTypespecMember),
    KIRIMASIM_VPI_NAME(vpiType, vpiTypeParameter),
    KIRIMASIM_VPI_NAME(vpiFuncType, vpiIntFunc),
    KIRIMASIM_VPI_NAME(vpiFuncType, vpiRealFunc),
    KIRIMASIM_VPI_NAME(vpiFuncType, vpiTimeFunc),
    KIRIMASIM_VPI_NAME(vpiFuncType, vpiSizedFunc),
    KIRIMASIM_VPI_NAME(vpiFuncType, vpiSizedSignedFunc),
    KIRIMASIM_VPI_NAME(vpiFuncType, vpiOtherFunc),
    KIRIMASIM_VPI_NAME(vpiArrayType, vpiStaticArray),
    KIRIMASIM_VPI_NAME(vpiArrayType, vpiDynamicArray),
    KIRIMASIM_VPI_NAME(vpiArrayType, vpiAssocArray),
    KIRIMASIM_VPI_NAME(vpiArrayType, vpiQueueArray),
    KIRIMASIM_VPI_NAME(vpiRandType, vpiNotRand),
    KIRIMASIM_VPI_NAME(vpiRandType, vpiRand),
    KIRIMASIM_VPI_NAME(vpiRandType, vpiRandC),
    KIRIMASIM_VPI_NAME(vpiVisibility, vpiPublicVis),
    KIRIMASIM_VPI_NAME(vpiVisibility, vpiProtectedVis),
    KIRIMASIM_VPI_NAME(vpiVisibility, vpiLocalVis),
    KIRIMASIM_VPI_NAME(vpiClassType, vpiMailboxClass),
    KIRIMASIM_VPI_NAME(vpiClassType, vpiSemaphoreClass),
    KIRIMASIM_VPI_NAME(vpiClassType, vpiUserDefinedClass),
    KIRIMASIM_VPI_NAME(vpiClassType, vpiProcessClass),
    KIRIMASIM_VPI_NAME(vpiDistType, vpiEqualDist),
    KIRIMASIM_VPI_NAME(vpiDistType, vpiDivDist),
    KIRIMASIM_VPI_NAME(vpiAccessType, vpiExternAcc),
    KIRIMASIM_VPI_NAME(vpiAllocScheme, vpiAutomaticScheme),
    KIRIMASIM_VPI_NAME(vpiAllocScheme, vpiDynamicScheme),
    KIRIMASIM_VPI_NAME(vpiAllocScheme, vpiOtherScheme),
    KIRIMASIM_VPI_NAME(vpiStrength0, vpiSupplyDrive),
    KIRIMASIM_VPI_NAME(vpiStrength0, vpiStrongDrive),
    KIRIMASIM_VPI_NAME(vpiStrength0, vpiPullDrive),
    KIRIMASIM_VPI_NAME(vpiStrength0, vpiWeakDrive),
    KIRIMASIM_VPI_NAME(vpiStrength0, vpiHiZ),
    KIRIMASIM_VPI_NAME(vpiStrength1, vpiSupplyDrive),
    KIRIMASIM_VPI_NAME(vpiStrength1, vpiStrongDrive),
    KIRIMASIM_VPI_NAME(vpiStrength1, vpiPullDrive),
    KIRIMASIM_VPI_NAME(vpiStrength1, vpiWeakDrive),
    KIRIMASIM_VPI_NAME(vpiStrength1, vpiHiZ),
    KIRIMASIM_VPI_NAME(vpiChargeStrength, vpiLargeCharge),
    KIRIMASIM_VPI_NAME(vpiChargeStrength, vpiMediumCharge),
    KIRIMASIM_VPI_NAME(vpiChargeStrength, vpiSmallCharge),
    KIRIMASIM_VPI_NAME(vpiIndexedPartSelectType, vpiPosIndexed),
    KIRIMASIM_VPI_NAME(vpiIndexedPartSelectType, vpiNegIndexed),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiMinusOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiPlusOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiNotOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiBitNegOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiUnaryAndOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiUnaryNandOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiUnaryOrOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiUnaryNorOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiUnaryXorOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiUnaryXNorOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiSubOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiDivOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiModOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiEqOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiNeqOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiCaseEqOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiCaseNeqOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiGtOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiGeOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiLtOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiLeOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiLShiftOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiRShiftOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiAddOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiMultOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiLogAndOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiLogOrOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiBitAndOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiBitOrOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiBitXorOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiBitXNorOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiConditionOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiConcatOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiMultiConcatOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiEventOrOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiNullOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiListOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiMinTypMaxOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiPosedgeOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiNegedgeOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiArithLShiftOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiArithRShiftOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiPowerOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiImplyOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiNonOverlapImplyOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiOverlapImplyOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiUnaryCycleDelayOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiCycleDelayOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiIntersectOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiFirstMatchOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiThroughoutOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiWithinOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiRepeatOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiConsecutiveRepeatOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiGotoRepeatOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiPostIncOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiPreIncOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiPostDecOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiPreDecOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiMatchOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiCastOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiIffOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiWildEqOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiWildNeqOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiStreamLROp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiStreamRLOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiMatchedOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiTriggeredOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiAssignmentPatternOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiMultiAssignmentPatternOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiIfOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiIfElseOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiCompAndOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiCompOrOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiTypeOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiAssignmentOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiAcceptOnOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiRejectOnOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiSyncAcceptOnOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiSyncRejectOnOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiOverlapFollowedByOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiNonOverlapFollowedByOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiNexttimeOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiAlwaysOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiEventuallyOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiUntilOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiUntilWithOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiImpliesOp),
    KIRIMASIM_VPI_NAME(vpiOpType, vpiInsideOp),
    KIRIMASIM_VPI_NAME(vpiPrimType, vpiAndPrim),
    KIRIMASIM_VPI_NAME(vpiPrimType, vpiNandPrim),
    KIRIMASIM_VPI_NAME(vpiPrimType, vpiNorPrim),
    KIRIMASIM_VPI_NAME(vpiPrimType, vpiOrPrim),
    KIRIMASIM_VPI_NAME(vpiPrimType, vpiXorPrim),
    KIRIMASIM_VPI_NAME(vpiPrimType, vpiXnorPrim),
    KIRIMASIM_VPI_NAME(vpiPrimType, vpiBufPrim),
    KIRIMASIM_VPI_NAME(vpiPrimType, vpiNotPrim),
    KIRIMASIM_VPI_NAME(vpiPrimType, vpiBufif0Prim),
    KIRIMASIM_VPI_NAME(vpiPrimType, vpiBufif1Prim),
    KIRIMASIM_VPI_NAME(vpiPrimType, vpiNotif0Prim),
    KIRIMASIM_VPI_NAME(vpiPrimType, vpiNotif1Prim),
    KIRIMASIM_VPI_NAME(vpiPrimType, vpiNmosPrim),
    KIRIMASIM_VPI_NAME(vpiPrimType, vpiPmosPrim),
    KIRIMASIM_VPI_NAME(vpiPrimType, vpiCmosPrim),
    KIRIMASIM_VPI_NAME(vpiPrimType, vpiRnmosPrim),
    KIRIMASIM_VPI_NAME(vpiPrimType, vpiRpmosPrim),
    KIRIMASIM_VPI_NAME(vpiPrimType, vpiRcmosPrim),
    KIRIMASIM_VPI_NAME(vpiPrimType, vpiRtranPrim),
    KIRIMASIM_VPI_NAME(vpiPrimType, vpiRtranif0Prim),
    KIRIMASIM_VPI_NAME(vpiPrimType, vpiRtranif1Prim),
    KIRIMASIM_VPI_NAME(vpiPrimType, vpiTranPrim),
    KIRIMASIM_VPI_NAME(vpiPrimType, vpiTranif0Prim),
    KIRIMASIM_VPI_NAME(vpiPrimType, vpiTranif1Prim),
    KIRIMASIM_VPI_NAME(vpiPrimType, vpiPullupPrim),
    KIRIMASIM_VPI_NAME(vpiPrimType, vpiPulldownPrim),
    KIRIMASIM_VPI_NAME(vpiPrimType, vpiSeqPrim),
    KIRIMASIM_VPI_NAME(vpiPrimType, vpiCombPrim),
    KIRIMASIM_VPI_NAME(vpiNetType, vpiWire),
    KIRIMASIM_VPI_NAME(vpiNetType, vpiWand),
    KIRIMASIM_VPI_NAME(vpiNetType, vpiWor),
    KIRIMASIM_VPI_NAME(vpiNetType, vpiTri),
    KIRIMASIM_VPI_NAME(vpiNetType, vpiTri0),
    KIRIMASIM_VPI_NAME(vpiNetType, vpiTri1),
    KIRIMASIM_VPI_NAME(vpiNetType, vpiTriReg),
    KIRIMASIM_VPI_NAME(vpiNetType, vpiTriAnd),
    KIRIMASIM_VPI_NAME(vpiNetType, vpiTriOr),
    KIRIMASIM_VPI_NAME(vpiNetType, vpiSupply1),
    KIRIMASIM_VPI_NAME(vpiNetType, vpiSupply0),
    KIRIMASIM_VPI_NAME(vpiNetType, vpiNone),
    KIRIMASIM_VPI_NAME(vpiNetType, vpiUwire),
    KIRIMASIM_VPI_NAME(vpiNetType, vpiNettypeNet),
    KIRIMASIM_VPI_NAME(vpiNetType, vpiInterconnect),
    KIRIMASIM_VPI_NAME(vpiConstType, vpiDecConst),
    KIRIMASIM_VPI_NAME(vpiConstType, vpiRealConst),
    KIRIMASIM_VPI_NAME(vpiConstType, vpiBinaryConst),
    KIRIMASIM_VPI_NAME(vpiConstType, vpiOctConst),
    KIRIMASIM_VPI_NAME(vpiConstType, vpiHexConst),
    KIRIMASIM_VPI_NAME(vpiConstType, vpiStringConst),
    KIRIMASIM_VPI_NAME(vpiConstType, vpiIntConst),
    KIRIMASIM_VPI_NAME(vpiConstType, vpiTimeConst),
    KIRIMASIM_VPI_NAME(vpiConstType, vpiOneStepConst),
    KIRIMASIM_VPI_NAME(vpiConstType, vpiUnboundedConst),
    KIRIMASIM_VPI_NAME(vpiConstType, vpiNullConst),
    KIRIMASIM_VPI_NAME(vpiConstType, vpiEnumConst),
    KIRIMASIM_VPI_NAME(vpiConstType, vpiElseConst),
    KIRIMASIM_VPI_NAME(vpiAlwaysType, vpiAlways),
    KIRIMASIM_VPI_NAME(vpiAlwaysType, vpiAlwaysComb),
    KIRIMASIM_VPI_NAME(vpiAlwaysType, vpiAlwaysFF),
    KIRIMASIM_VPI_NAME(vpiAlwaysType, vpiAlwaysLatch),
    KIRIMASIM_VPI_NAME(vpiCaseType, vpiCaseExact),
    KIRIMASIM_VPI_NAME(vpiCaseType, vpiCaseX),
    KIRIMASIM_VPI_NAME(vpiCaseType, vpiCaseZ),
    KIRIMASIM_VPI_NAME(vpiJoinType, vpiJoin),
    KIRIMASIM_VPI_NAME(vpiJoinType, vpiJoinNone),
    KIRIMASIM_VPI_NAME(vpiJoinType, vpiJoinAny),
    KIRIMASIM_VPI_NAME(vpiDirection, vpiInput),
    KIRIMASIM_VPI_NAME(vpiDirection, vpiOutput),
    KIRIMASIM_VPI_NAME(vpiDirection, vpiInout),
    KIRIMASIM_VPI_NAME(vpiDirection, vpiRef),
    KIRIMASIM_VPI_NAME(vpiDirection, vpiMixedIO),
    KIRIMASIM_VPI_NAME(vpiDirection, vpiNoDirection),
};
#undef KIRIMASIM_VPI_NAME
bool namedConstant(PLI_INT32 property) {
    return std::ranges::find(constantNames, property, &ConstantName::property) !=
           std::end(constantNames);
}
std::string_view constantName(PLI_INT32 property, PLI_INT32 value) {
    const auto* found = std::ranges::find_if(constantNames, [&](const auto& row) {
        return row.property == property && row.value == value;
    });
    return found == std::end(constantNames) ? std::string_view{} : found->name;
}
PLI_BYTE8* stringProperty(PLI_INT32 property, vpiHandle handle, Edition edition) {
    return checked<PLI_BYTE8*>(nullptr, [&](Host& h) {
        auto* object = h.get(handle);
        if (!object) return static_cast<char*>(nullptr);
        if (property == vpiName && (object->kind == Kind::Routine || object->kind == Kind::Call)) {
            const auto index =
                object->kind == Kind::Call ? h.sites[object->site].routine : object->site;
            h.scratch = h.routines[index].description.name;
            return h.scratch.data();
        }
        if (object->kind == Kind::Routine || object->kind == Kind::Callback ||
            object->kind == Kind::Event || object->kind == Kind::Running) {
            if (property == vpiType) {
                h.scratch = constantName(vpiType, propertyOf(vpiType, handle, edition));
                return h.scratch.data();
            }
            h.fail(object->kind == Kind::Running
                       ? "unsupported VPI string property"
                       : "properties of VPI registration handles are unsupported");
            return static_cast<char*>(nullptr);
        }
        if (object->timing && property != vpiType) {
            if (property == vpiTchkType && object->info.kind == vpiTchk) {
                switch (object->timing->object.checkType) {
                    case vpiSetup: h.scratch = "vpiSetup"; break;
                    case vpiHold: h.scratch = "vpiHold"; break;
                    case vpiPeriod: h.scratch = "vpiPeriod"; break;
                    case vpiWidth: h.scratch = "vpiWidth"; break;
                    case vpiSkew: h.scratch = "vpiSkew"; break;
                    case vpiRecovery: h.scratch = "vpiRecovery"; break;
                    case vpiNoChange: h.scratch = "vpiNoChange"; break;
                    case vpiSetupHold: h.scratch = "vpiSetupHold"; break;
                    case vpiFullskew: h.scratch = "vpiFullskew"; break;
                    case vpiRecrem: h.scratch = "vpiRecrem"; break;
                    case vpiRemoval: h.scratch = "vpiRemoval"; break;
                    case vpiTimeskew: h.scratch = "vpiTimeskew"; break;
                    default:
                        h.fail("unknown VPI timing check type");
                        return static_cast<char*>(nullptr);
                }
                return h.scratch.data();
            }
            // A path, a check and their terms have a position but no name.
            if (property == vpiFile) {
                h.scratch = object->info.file;
                return h.scratch.data();
            }
            h.fail(property == vpiName || property == vpiFullName
                       ? "this VPI object has no name"
                       : "unsupported VPI string property");
            return static_cast<char*>(nullptr);
        }
        if (property == vpiType && object->kind == Kind::Model) {
            h.scratch = constantName(vpiType, object->info.kind);
            return h.scratch.data();
        }
        if (property != vpiType && namedConstant(property)) {
            const auto value = propertyOf(property, handle, edition);
            if (h.errorPending) return static_cast<char*>(nullptr);
            h.scratch = constantName(property, value);
            return h.scratch.data();
        }
        if (property == vpiIteratorType && object->kind == Kind::Iterator) {
            h.scratch = constantName(vpiType, static_cast<PLI_INT32>(object->selector));
            return h.scratch.data();
        }
        if (property != vpiType) {
            if (object->kind == Kind::Model || (property != vpiName && property != vpiFullName))
                if (auto text = h.modelText(*object, property)) {
                    h.scratch = std::move(*text);
                    return h.scratch.data();
                }
            if (object->kind == Kind::Model) {
                // 37.60: the name of a statement is its label, and most have none.
                if (property != vpiName || !h.unlabelled(*object))
                    h.fail(property == vpiName || property == vpiFullName
                               ? "this VPI object has no name"
                               : "unsupported VPI string property");
                return static_cast<char*>(nullptr);
            }
        }
        if ((property == vpiName || property == vpiDecompile) && h.nameless(*object)) {
            h.fail("a message of a mailbox has no name");
            return static_cast<char*>(nullptr);
        }
        auto info = h.info(handle);
        if (object->kind == Kind::Argument && info.name.empty())
            if (const auto* source = h.modelOf(*object)) {
                info.name = source->declared;
                info.leafName = source->name;
            }
        switch (property) {
            case vpiType:
                h.scratch = constantName(vpiType, editionType(edition, info));
                if (h.scratch.empty()) {
                    h.fail("unsupported VPI type name");
                    return static_cast<char*>(nullptr);
                }
                break;
            case vpiFullName:
                // 37.17, detail 25.
                if (info.owned || (info.name.empty() && object->kind == Kind::Argument)) {
                    h.fail("a member of an object has no full name");
                    return static_cast<char*>(nullptr);
                }
                h.scratch = fullName(info.name);
                // 37.10, detail 6: a module can have the package's name.
                if (info.kind == vpiPackage) h.scratch += "::";
                break;
            case vpiDefName:
                if (info.definition.empty()) {
                    h.fail("VPI definition name unavailable");
                    return static_cast<char*>(nullptr);
                }
                h.scratch = info.definition;
                break;
            case vpiName: {
                if ((info.kind == vpiAssertion && info.name.empty()) ||
                    (info.kind == vpiPort && info.leafName.empty()))
                    return static_cast<char*>(nullptr);
                const auto dot = info.name.rfind('.');
                h.scratch = !info.leafName.empty()     ? info.leafName
                            : dot == std::string::npos ? fullName(info.name)
                                                       : info.name.substr(dot + 1);
                break;
            }
            case vpiFile: h.scratch = info.file; break;
            case vpiDecompile:
                // 37.59: the name of a net, a variable or a constant with one.
                if (h.simple(info.kind) || info.kind == vpiArrayVar) {
                    h.scratch = h.expressionText(handle);
                    break;
                }
                [[fallthrough]];
            default: h.fail("unsupported VPI string property"); return static_cast<char*>(nullptr);
        }
        return h.scratch.data();
    });
}
}  // namespace
extern "C" PLI_BYTE8* vpi_get_str(PLI_INT32 property, vpiHandle handle) {
    return stringProperty(property, handle, Edition::SV);
}
extern "C" void vpi_get_value_array(vpiHandle handle, p_vpi_arrayvalue values, PLI_INT32* indices,
                                    PLI_UINT32 count) {
    const bool ok = checked(
        false, [&](Host& h) { return h.transferArray(handle, values, indices, count, false); });
    if (!ok && values) values->value.rawvals = nullptr;
}
extern "C" void vpi_put_value_array(vpiHandle handle, p_vpi_arrayvalue values, PLI_INT32* indices,
                                    PLI_UINT32 count) {
    checked(false, [&](Host& h) { return h.transferArray(handle, values, indices, count, true); });
}
extern "C" void vpi_get_value(vpiHandle handle, p_vpi_value value) {
    checked(0, [&](Host& h) {
        if (auto* source = h.get(handle); value && source && source->kind == Kind::Argument)
            if (const auto* arg = h.argument(*source); arg && arg->value.type.text) {
                // The only value of a string is its text (38.15).
                const bool own = value->format == vpiObjTypeVal || value->format == vpiStringVal;
                auto text = own ? h.argumentText(*arg) : std::nullopt;
                if (!own) h.fail("VPI value of a string needs vpiStringVal");
                value->format = text ? vpiStringVal : vpiSuppressVal;
                if (!text) return 0;
                h.values.text = *std::move(text);
                value->value.str = h.values.text.data();
                return 0;
            }
        if (const auto row = value ? h.computed(handle) : std::nullopt) {
            // One evaluation for each request, whatever the format (37.3.5).
            auto now = h.evaluate(*row);
            const bool text = now && now->value.type.text;
            if (text && value->format != vpiObjTypeVal && value->format != vpiStringVal)
                h.fail("VPI value of a string needs vpiStringVal");
            else if (text) {
                h.values.text = std::move(now->text);
                value->format = vpiStringVal;
                value->value.str = h.values.text.data();
                return 0;
            }
            auto object = h.get(handle)->info;
            object.scalar = now && now->value.type.width == 1;
            if (!now || text || !h.convert(value, now->value, h.values, object))
                value->format = vpiSuppressVal;
            return 0;
        }
        if (value && (value->format == vpiObjTypeVal || value->format == vpiStringVal)) {
            auto* source = h.get(handle);
            if (source && source->info.managed && source->info.kind == vpiStringVar) {
                const auto bits = h.handleWord(source->info);
                if (!bits) {
                    value->format = vpiSuppressVal;
                    return 0;
                }
                const auto at = source->info.binding.slot;
                const bool automatic = source->info.binding.read != nullptr;
                h.values.text = h.context.strings().get(*bits);
                for (auto it = h.changingStrings.rbegin(); it != h.changingStrings.rend(); ++it)
                    if (!automatic && it->slot.slot == at.slot && it->slot.elem == at.elem) {
                        h.values.text = it->oldValue;
                        break;
                    }
                value->format = vpiStringVal;
                value->value.str = h.values.text.data();
                return 0;
            }
            if (source && source->kind == Kind::Argument) {
                const auto* arg = h.argument(*source);
                if (arg && arg->constantType == vpiStringConst) value->format = vpiStringVal;
            }
            if (source && source->kind == Kind::Model && h.model[source->row].string) {
                h.values.text = *h.model[source->row].string;
                value->format = vpiStringVal;
                value->value.str = h.values.text.data();
                return 0;
            }
            if (source && source->parameter && source->parameter->constantType == vpiStringConst) {
                h.scratch = source->parameter->text;
                value->format = vpiStringVal;
                value->value.str = h.scratch.data();
                return 0;
            }
        }
        auto input = h.read(handle);
        // The object's kind picks vpiObjTypeVal's format, and its binding
        // the strengths of a net, which tell an H or an L from an x.
        const bool x =
            !input.words.empty() && (input.words.front().a & input.words.front().b & 1U) != 0;
        const auto object =
            !h.errorPending && value &&
                    (value->format == vpiObjTypeVal || value->format == vpiStrengthVal ||
                     (value->format == vpiScalarVal && x))
                ? h.info(handle)
                : kirimasim::kernel::VpiObjectInfo{};
        if ((h.errorPending || !h.convert(value, input, h.values, object)) && value)
            value->format = vpiSuppressVal;
        return 0;
    });
}
namespace {
// IEEE 1800-2023 38.3. The location is independent of the path
// used to reach it, its type spelling and its write permissions.
using Binding = kirimasim::kernel::VpiBinding;
bool sameStorage(const Binding& a, const Binding& b) {
    if (a.isSlot != b.isSlot || a.slot.elem != b.slot.elem || a.slot.lsb != b.slot.lsb ||
        a.slot.width != b.slot.width)
        return false;
    if (a.isSlot) return a.slot.slot == b.slot.slot;
    if (!a.owner || a.owner != b.owner || a.sameActivation != b.sameActivation) return false;
    if (a.sameActivation) return a.sameActivation(a, b);
    return a.first == b.first && a.second == b.second && a.generation == b.generation;
}
bool sameObject(const VpiObjectInfo& a, const VpiObjectInfo& b) {
    if (a.steps != b.steps || a.type != b.type) return false;
    const auto &x = a.binding, &y = b.binding;
    // A handle in a slot, such as a string, is never read as bits.
    if (x.isSlot || y.isSlot || x.read || y.read) return sameStorage(x, y);
    return x.slot.slot == y.slot.slot && x.slot.elem == y.slot.elem && x.slot.lsb == y.slot.lsb &&
           x.slot.width == y.slot.width;
}

struct View {
    const Binding* binding;
    std::size_t dimensions;
};
View currentView(Host& host, Host::Object& object) {
    if (object.kind == Kind::Argument) {
        if (const auto* arg = host.argument(object)) {
            // A declaration argument (kind inferred from its binding)
            // can lose its target on an invalid selection.
            if (!arg->kind && !arg->binding.isSlot && !arg->binding.read) return {nullptr, 0};
            return {&arg->binding, 0};
        }
        return {nullptr, 0};
    }
    return {&object.info.binding, object.info.dimensions.size()};
}

bool sameReference(Host& host, vpiHandle left, vpiHandle right) {
    if (const auto place = host.argumentObject(left)) left = place;
    if (const auto place = host.argumentObject(right)) right = place;
    left = host.modelWhole(left);
    right = host.modelWhole(right);
    for (;;) {
        auto* a = host.get(left);
        auto* b = host.get(right);
        if (!a || !b) return false;
        if (a->instance != b->instance) return false;
        if (a->kind == Kind::Model && b->kind == Kind::Model && a->row == b->row)
            return a->constant == b->constant;
        // A member can have the bits of the whole, and an element of a packed
        // array those of the array.
        const auto declared = [](const Host::Object& o) {
            return o.kind == Kind::Object || o.kind == Kind::Bound;
        };
        if (declared(*a) && declared(*b) &&
            (host.typespecMember(*a) != host.typespecMember(*b) ||
             a->info.packedRanges.size() != b->info.packedRanges.size()))
            return false;
        if (!a->info.steps.empty() || !b->info.steps.empty()) {
            const auto& x = a->info.binding;
            const auto& y = b->info.binding;
            // A queue of the design is known by its slot, one of a frame or an
            // object by its owner.
            return a->info.steps == b->info.steps && x.owner == y.owner &&
                   x.slot.slot == y.slot.slot && x.slot.elem == y.slot.elem &&
                   x.slot.lsb == y.slot.lsb && x.slot.width == y.slot.width &&
                   (!x.owner || sameStorage(x, y));
        }
        if (a->kind == Kind::TimeQueue || b->kind == Kind::TimeQueue)
            return a->kind == b->kind && a->ticks == b->ticks;
        if (a->kind == Kind::Constant || b->kind == Kind::Constant || a->info.kind == vpiRange ||
            b->info.kind == vpiRange) {
            if (a->kind != b->kind || a->info.kind != b->info.kind || a->selector != b->selector)
                return false;
            left = a->parent;
            right = b->parent;
            continue;
        }
        const auto x = currentView(host, *a);
        const auto y = currentView(host, *b);
        if (!x.binding || !y.binding || x.dimensions != y.dimensions) return false;
        if (a->info.structure && b->info.structure)
            return a->info.structure->members == b->info.structure->members &&
                   x.binding->slot.elem == y.binding->slot.elem;
        const auto& storage = *x.binding;
        // A handle in a slot, such as a string, is never read as bits.
        if (a->info.managed && b->info.managed && declared(*a) && declared(*b) && !storage.read &&
            !y.binding->read)
            return storage.slot.slot == y.binding->slot.slot &&
                   storage.slot.elem == y.binding->slot.elem;
        if (storage.isSlot || storage.read || storage.rootWidth != 0) {
            if (!sameStorage(storage, *y.binding)) return false;
            if (!storage.isSlot) return true;
            const auto& store = host.context.store();
            return storage.slot.slot.index() < store.size() &&
                   Host::contains(store.layout(storage.slot.slot), storage.slot,
                                  storage.slot.width);
        }
        return a == b;
    }
}
}  // namespace

extern "C" PLI_INT32 vpi_compare_objects(vpiHandle left, vpiHandle right) {
    return checked<PLI_INT32>(0, [&](Host& h) { return sameReference(h, left, right) ? 1 : 0; });
}
extern "C" vpiHandle vpi_put_value(vpiHandle handle, p_vpi_value value, p_vpi_time time,
                                   PLI_INT32 flags) {
    return checked<vpiHandle>(nullptr, [&](Host& h) {
        auto* object = h.get(handle);
        if (!object) return vpiHandle{};
        // vpiReturnEvent is a bit added to the mode (IEEE 1800-2023 38.34).
        const bool returnEvent = (flags & vpiReturnEvent) != 0;
        const PLI_INT32 mode = flags & ~vpiReturnEvent;
        if (object->timing) {
            h.fail("this VPI object has no value");
            return vpiHandle{};
        }
        if (object->kind == Kind::Event) {
            if (mode != vpiCancelEvent) {
                h.fail("a scheduled VPI event takes only vpiCancelEvent");
                return vpiHandle{};
            }
            // Not an error once the write has happened; the handle is freed
            // either way (VPI_SPEC.md, "Scheduled events").
            if (object->site < h.pending.size()) {
                auto& p = h.pending[object->site];
                if (p.live && p.generation == static_cast<std::uint64_t>(object->constant)) {
                    p.live = false;
                    ++p.generation;
                    h.context.scheduler().vpiCanceled();
                }
            }
            object->live = false;
            return vpiHandle{};
        }
        if (mode == vpiCancelEvent) {
            h.fail("vpiCancelEvent needs a vpiSchedEvent handle");
            return vpiHandle{};
        }
        if (object->parameter) {
            h.fail("VPI parameters are read-only");
            return vpiHandle{};
        }
        if (object->kind == Kind::Call) {
            if (mode != vpiNoDelay) {
                h.fail("VPI function result requires no delay");
                return vpiHandle{};
            }
            auto decoded = h.decode(value, object->info.type);
            if (!decoded) return vpiHandle{};
            for (auto i = h.stack.rbegin(); i != h.stack.rend(); ++i)
                if ((*i)->site == object->site) {
                    (*i)->result = std::move(*decoded);
                    return vpiHandle{};
                }
            h.fail("VPI function result outside invocation");
            return vpiHandle{};
        }
        if (h.context.scheduler().inPostponed()) {
            // Any flag: nothing is written or scheduled, and the run goes on
            // (VPI_SPEC.md, "Writes in the read-only part").
            h.fail("VPI write in the read-only region");
            return vpiHandle{};
        }
        auto target = h.info(handle);
        if (h.errorPending) return vpiHandle{};
        if (target.kind == vpiUdp && (mode != vpiNoDelay || returnEvent)) {
            // This is a PLI error (38.34), not a simulation $error.
            h.fail("vpi_put_value on a sequential UDP requires vpiNoDelay");
            h.context.output().message("kirimasim: error: " + h.message);
            return vpiHandle{};
        }
        if (target.kind == vpiNamedEvent) {
            if (!h.runtime || mode != vpiNoDelay || returnEvent) {
                h.fail("VPI named events require an immediate runtime trigger");
                return vpiHandle{};
            }
            const auto bits = h.handleWord(target);
            if (bits && h.context.scheduler().triggerValue({*bits}) !=
                            kirimasim::kernel::ManagedEventError::None)
                h.fail("VPI named event could not be triggered");
            return vpiHandle{};
        }
        if (target.kind == vpiOperation) {
            h.writeConcatenation(handle, value, mode);
            return vpiHandle{};
        }
        if (target.kind == vpiStringVar) target.type.text = true;
        auto decoded =
            mode == vpiReleaseFlag
                ? std::optional{kirimasim::kernel::VpiValue{
                      target.type, std::vector<kirimasim::kernel::W4>(
                                       kirimasim::kernel::wide::chunks(target.type.width))}}
                : h.decode(value, target.type);
        if (!decoded) return vpiHandle{};
        if (mode != vpiReleaseFlag && value && value->format == vpiStrengthVal && !target.scalar &&
            target.kind != vpiBitSelect) {
            h.fail("vpiStrengthVal writes a scalar only");
            return vpiHandle{};
        }
        if (mode == vpiReleaseFlag && target.binding.net && value) {
            // Validate the requested output format without modifying caller storage.
            auto checkedValue = *value;
            const auto current = h.read(target);
            Host::ValueStorage probe;
            if (h.errorPending || !h.convert(&checkedValue, current, probe, target))
                return vpiHandle{};
        }
        if (mode == vpiInertialDelay || mode == vpiTransportDelay ||
            mode == vpiPureTransportDelay) {
            const auto& b = target.binding;
            const bool net = b.netWritable && kirimasim::kernel::writableNet(target.kind);
            if ((!b.isSlot && b.write) || object->holder() != 0) {
                h.fail(object->instance != 0 || target.owned
                           ? "vpi_put_value cannot delay a write to a property of an object"
                           : "vpi_put_value cannot delay a write to an automatic variable");
                return vpiHandle{};
            }
            const bool string = target.type.text && target.managed && !b.read;
            if (!h.runtime || !(net || string || (!b.net && b.writable))) {
                h.fail("unsupported delayed VPI target or phase");
                return vpiHandle{};
            }
            const auto ticks = h.delay(time, target.unit);
            if (!ticks) return vpiHandle{};
            const auto now = h.context.scheduler().time();
            if (*ticks > UINT64_MAX - now) {
                h.fail("VPI write time beyond the largest time");
                return vpiHandle{};
            }
            const auto due = now + *ticks;
            // Inertial removes every pending write on the object, transport
            // those due later than this one, pure transport none (38.34).
            std::erase_if(h.waiting, [&](std::uint32_t i) {
                auto& p = h.pending[i];
                if (!p.live) return true;
                if (mode == vpiPureTransportDelay || !sameObject(p.target, target) ||
                    (mode != vpiInertialDelay && p.due <= due))
                    return false;
                p.live = false;
                ++p.generation;
                h.context.scheduler().vpiCanceled();
                return true;
            });
            if (h.pending.size() >= 0x80000000U) {
                h.fail("VPI pending identifiers exhausted");
                h.context.scheduler().resourceLimit();
                return vpiHandle{};
            }
            const auto id = static_cast<std::uint32_t>(h.pending.size());
            kirimasim::kernel::Strings::Pin text;
            if (target.type.text && h.context.strings().pin(decoded->words.front().a, text) !=
                                        kirimasim::kernel::StringError::None) {
                h.context.scheduler().outOfMemory();
                return vpiHandle{};
            }
            h.pending.push_back({std::move(target), std::move(*decoded), due, std::move(text)});
            h.waiting.push_back(id);
            h.context.scheduler().vpiSchedule(kirimasim::kernel::Region::Active, id + 0x80000000U,
                                              1, *ticks);
            if (!returnEvent) return vpiHandle{};
            Host::Object event;
            event.kind = Kind::Event;
            event.named = false;
            event.site = id;
            event.constant = static_cast<std::int64_t>(h.pending[id].generation);
            event.info.kind = vpiSchedEvent;
            return h.add(std::move(event));
        }
        if (h.write(target, *decoded, mode) && mode == vpiReleaseFlag && value) {
            // 38.34 returns the released value in the caller's requested format.
            const auto released = h.read(target);
            if (h.errorPending || !h.convert(value, released, h.values, target))
                value->format = vpiSuppressVal;
        }
        return vpiHandle{};
    });
}
extern "C" void vpi_get_time(vpiHandle object, p_vpi_time time) {
    checked(0, [&](Host& h) {
        if (!time) {
            h.fail("missing VPI time result");
            return 0;
        }
        const auto* queue = object ? h.get(object) : nullptr;
        const auto ticks =
            queue && queue->kind == Kind::TimeQueue ? queue->ticks : h.context.scheduler().time();
        if (time->type == vpiSimTime) {
            time->high = static_cast<std::uint32_t>(ticks >> 32);
            time->low = static_cast<std::uint32_t>(ticks);
        } else if (time->type == vpiScaledRealTime) {
            const auto unit = object ? h.info(object).unit : h.precision;
            time->real = static_cast<double>(ticks) * std::pow(10.0, h.precision - unit);
        } else
            h.fail("unsupported VPI time result type");
        return 0;
    });
}
// P6 M7 (VPI_SPEC.md, "Module paths, timing checks and their delays";
// IEEE 1800-2023 38.10, 38.32): the checks that reading and writing share.
// Each fails with a reason before anything is read or changed.
namespace {
struct DelayRequest {
    Host::Timing* timing = nullptr;
    const Host::Object* object = nullptr;
    int type = 0, count = 0;
};
std::optional<DelayRequest> delayRequest(Host& h, vpiHandle handle, p_vpi_delay delay) {
    auto* object = h.get(handle);
    if (!object) return std::nullopt;
    const int type = object->timing ? object->info.kind : 0;
    if (type != vpiModPath && type != vpiTchk && type != vpiInterModPath) {
        h.fail("VPI delays need a module path or a timing check");
        return std::nullopt;
    }
    if (!delay || !delay->da) {
        h.fail("VPI delays need a delay descriptor with its array");
        return std::nullopt;
    }
    if (delay->time_type == vpiSuppressTime) {
        h.fail("vpiSuppressTime: a delay has no value to suppress");
        return std::nullopt;
    }
    if (delay->time_type != vpiSimTime && delay->time_type != vpiScaledRealTime) {
        h.fail("unsupported VPI delay time type");
        return std::nullopt;
    }
    if (delay->mtm_flag) {
        h.fail("min:typ:max delays are not kept: --mintypmax selects one value");
        return std::nullopt;
    }
    if (delay->append_flag) {
        h.fail("append_flag has no meaning in kirimasim (VPI_SPEC.md)");
        return std::nullopt;
    }
    const auto& timing = object->timing->object;
    const auto count = delay->no_of_delays;
    if (type == vpiModPath) {
        if (count != 1 && count != 2 && count != 3 && count != 6 && count != 12) {
            h.fail("a module path takes 1, 2, 3, 6 or 12 delays");
            return std::nullopt;
        }
        // The run makes the rows of paths after cbEndOfCompile.
        if (!h.runtime) {
            h.fail("a module path's delays are given from the start of simulation");
            return std::nullopt;
        }
        if (timing.rows.empty()) {
            // A variable port is delayed at the outgoing connection. The
            // variable can have a driver even if there is no such transfer.
            const bool variable = !timing.outputs.empty() &&
                                  std::ranges::all_of(timing.outputs, [&](const auto& term) {
                                      const auto* target = namedObject(h, term.object);
                                      return target && !netType(target->info.kind);
                                  });
            h.fail(
                variable
                    ? "this module path delays nothing: no transfer from the variable output (O12)"
                    : "this module path delays nothing: no driver in its module (O12)");
            return std::nullopt;
        }
    } else if (type == vpiInterModPath) {
        if (count != 2 && count != 3) {
            h.fail("a path between modules takes 2 or 3 delays");
            return std::nullopt;
        }
        if (!h.runtime) {
            h.fail("a path's delays are given from the start of simulation");
            return std::nullopt;
        }
    } else {
        if (delay->pulsere_flag) {
            h.fail("a timing check has no pulse limits");
            return std::nullopt;
        }
        if (count != static_cast<int>(timing.limitCount)) {
            h.fail(timing.limitCount == 1 ? "this timing check has one limit"
                                          : "this timing check has two limits");
            return std::nullopt;
        }
    }
    return DelayRequest{object->timing.get(), object, type, count};
}
}  // namespace

// A module path's delays, the first n of its twelve transitions in the order
// of 30.5.1, with their pulse limits in ticks, or a timing check's limits as
// written. Every check comes before a value is written, so a call that fails
// writes nothing.
namespace {
// The delays of a delay control and of a continuous assignment are those the
// source gives (VPI_SPEC.md, "The object model").
void writtenDelays(Host& h, vpiHandle handle, const std::vector<double>& delays,
                   p_vpi_delay request) {
    if (!request || !request->da || request->mtm_flag || request->append_flag ||
        request->pulsere_flag ||
        (request->time_type != vpiSimTime && request->time_type != vpiScaledRealTime)) {
        h.fail("unsupported VPI delay request for this object");
        return;
    }
    const auto count = request->no_of_delays;
    if (count < 1 || count > (h.get(handle)->info.kind == vpiDelayControl ? 1 : 3)) {
        h.fail("this object has no such number of delays");
        return;
    }
    const auto owner = vpi_handle(vpiInstance, handle);
    const int unit = owner ? h.info(owner).unit : h.precision;
    for (int i = 0; i < count; ++i) {
        // 28.16: one value is every delay, and of two the smaller turns off.
        const double value = delays.empty()       ? 0.0
                             : delays.size() == 1 ? delays.front()
                             : i < static_cast<int>(delays.size())
                                 ? delays[static_cast<std::size_t>(i)]
                                 : std::min(delays[0], delays[1]);
        auto& at = request->da[i];
        at.type = request->time_type;
        if (request->time_type == vpiScaledRealTime) {
            at.real = value;
            continue;
        }
        const auto ticks =
            static_cast<std::uint64_t>(std::llround(value * std::pow(10.0, unit - h.precision)));
        at.high = static_cast<PLI_UINT32>(ticks >> 32);
        at.low = static_cast<PLI_UINT32>(ticks);
    }
}
}  // namespace
extern "C" void vpi_get_delays(vpiHandle handle, p_vpi_delay delay) {
    checked(0, [&](Host& h) {
        if (const auto written = h.modelDelays(handle)) {
            if (!h.errorPending) writtenDelays(h, handle, *written, delay);
            return 0;
        }
        const auto request = delayRequest(h, handle, delay);
        if (!request) return 0;
        const auto& timing = request->timing->object;
        const auto count = request->count;
        // The values in ticks, with their signs: a check's limit as written
        // may be negative.
        std::vector<std::pair<std::uint64_t, bool>> values;
        if (request->type == vpiInterModPath) {
            const auto& scheduler = h.context.scheduler();
            if (request->timing->missing)
                values.resize(static_cast<std::size_t>(count) * (delay->pulsere_flag ? 3 : 1));
            for (std::size_t r = 0; r < timing.rows.size(); ++r) {
                std::vector<std::pair<std::uint64_t, bool>> bit;
                for (unsigned t = 0; t < static_cast<unsigned>(count); ++t) {
                    const auto* row = scheduler.modulePathAt(timing.rows[r]);
                    const auto limits = scheduler.modulePathLimitTicks(timing.rows[r], t);
                    if (!row || !row->delays[t] || !limits) {
                        h.fail("a delay of 2^64 ticks or more has no VPI value");
                        return 0;
                    }
                    bit.emplace_back(*row->delays[t], false);
                    if (!delay->pulsere_flag) continue;
                    bit.emplace_back(limits->first, false);
                    bit.emplace_back(limits->second, false);
                }
                if (!values.empty() && bit != values) {
                    h.fail("the bits of this path have different delays; a path between two bits "
                           "of the ports has its own");
                    return 0;
                }
                values = std::move(bit);
            }
        } else if (request->type == vpiModPath) {
            const auto& scheduler = h.context.scheduler();
            const auto order = timing.rows.front();
            const auto* row = scheduler.modulePathAt(order);
            if (!row) {
                h.fail("this module path has no rows in the run");
                return 0;
            }
            for (int i = 0; i < count; ++i) {
                const auto t = static_cast<unsigned>(i);
                const auto& value = row->delays[t];
                if (!value) {
                    h.fail("a delay of 2^64 ticks or more has no VPI value");
                    return 0;
                }
                values.emplace_back(*value, false);
                if (delay->pulsere_flag) {
                    const auto limits = scheduler.modulePathLimitTicks(order, t);
                    if (!limits) {
                        h.fail("this module path has no rows in the run");
                        return 0;
                    }
                    values.emplace_back(limits->first, false);
                    values.emplace_back(limits->second, false);
                }
            }
        } else {
            for (int i = 0; i < count; ++i) {
                const auto limit = timing.limits[static_cast<std::size_t>(i)];
                if (limit < 0 && delay->time_type == vpiSimTime) {
                    h.fail("a negative limit has no vpiSimTime value");
                    return 0;
                }
                values.emplace_back(limit < 0 ? std::uint64_t{0} - static_cast<std::uint64_t>(limit)
                                              : static_cast<std::uint64_t>(limit),
                                    limit < 0);
            }
        }
        const double scale = std::pow(10.0, h.precision - request->object->info.unit);
        for (std::size_t i = 0; i < values.size(); ++i) {
            auto& at = delay->da[i];
            const auto [ticks, negative] = values[i];
            at.type = delay->time_type;
            if (delay->time_type == vpiSimTime) {
                at.high = static_cast<PLI_UINT32>(ticks >> 32);
                at.low = static_cast<PLI_UINT32>(ticks);
            } else {
                at.real = (negative ? -1.0 : 1.0) * static_cast<double>(ticks) * scale;
            }
        }
        return 0;
    });
}
// The new delays of a module path, spread to the twelve transitions as a
// declaration with that many values spreads them (30.5.1), for every pair of
// bits of the declaration, with the limits given or, without pulsere_flag,
// the limits each transition had, as times (38.32). A scaled value becomes
// ticks rounded as a delay given to vpi_put_value is (SCHEDULER_SPEC 1).
// A timing check's limits become those the run uses and reading gives; with
// negative timing checks, O14 is solved again for its instance (P6 M6 step
// 2b).
extern "C" void vpi_put_delays(vpiHandle handle, p_vpi_delay delay) {
    checked(0, [&](Host& h) {
        const auto request = delayRequest(h, handle, delay);
        if (!request) return 0;
        if (h.context.scheduler().inPostponed()) {
            // VPI_SPEC.md, "Writes in the read-only part".
            h.fail("VPI delay write in the read-only region");
            return 0;
        }
        const int unit = request->object->info.unit;
        if (request->type == vpiTchk) {
            auto& timing = request->timing->object;
            auto limits = timing.limits;
            for (int i = 0; i < request->count; ++i) {
                const auto& at = delay->da[i];
                long double ticks = 0;
                if (delay->time_type == vpiSimTime) {
                    ticks = static_cast<long double>((std::uint64_t{at.high} << 32) | at.low);
                } else {
                    if (!std::isfinite(at.real)) {
                        h.fail("a limit is a finite number");
                        return 0;
                    }
                    ticks = std::round(static_cast<long double>(at.real) *
                                       std::pow(10.0L, unit - h.precision));
                }
                if (std::fabs(ticks) >= std::ldexp(1.0L, 63)) {
                    h.fail("a limit of 2^63 ticks or more has no time");
                    return 0;
                }
                limits[static_cast<std::size_t>(i)] = static_cast<std::int64_t>(ticks);
            }
            const auto error = h.context.scheduler().writeTimingCheckLimits(
                timing.rows.front(), limits, static_cast<unsigned>(request->count));
            if (error == StrengthError::InvalidValue) {
                h.fail("a timing check's limit is not below 0, but the start offset of $nochange "
                       "and, with negative timing checks, the limits of $setuphold and $recrem");
                return 0;
            }
            if (error == StrengthError::ResourceLimit) {
                h.fail("the new limits give delayed signals past the largest time");
                return 0;
            }
            if (error != StrengthError::None) {
                h.fail("the timing check refused the new limits");
                return 0;
            }
            // Reading gives them back as written.
            timing.limits = limits;
            return 0;
        }
        if (request->type == vpiInterModPath && request->timing->missing) {
            h.fail(request->timing->missing);
            return 0;
        }
        const auto per = delay->pulsere_flag ? 3 : 1;
        std::vector<std::uint64_t> given;
        for (int i = 0; i < request->count * per; ++i) {
            const auto& at = delay->da[i];
            if (delay->time_type == vpiSimTime) {
                given.push_back((std::uint64_t{at.high} << 32) | at.low);
                continue;
            }
            if (!std::isfinite(at.real) || at.real < 0) {
                h.fail("a delay is a finite number not below 0");
                return 0;
            }
            const auto ticks =
                std::round(static_cast<long double>(at.real) * std::pow(10.0L, unit - h.precision));
            if (ticks >= std::ldexp(1.0L, 64)) {
                h.fail("a delay of 2^64 ticks or more has no time");
                return 0;
            }
            given.push_back(static_cast<std::uint64_t>(ticks));
        }
        std::vector<std::uint64_t> delays, rejects, errors;
        for (std::size_t i = 0; i < given.size(); i += static_cast<std::size_t>(per)) {
            delays.push_back(given[i]);
            if (per == 3) {
                if (given[i + 2] < given[i + 1]) {
                    h.fail("an error limit is below its reject limit");
                    return 0;
                }
                rejects.push_back(given[i + 1]);
                errors.push_back(given[i + 2]);
            }
        }
        const auto spread = modulePathDelays(delays);
        if (!spread) {
            h.fail("a module path takes 1, 2, 3, 6 or 12 delays");
            return 0;
        }
        std::optional<ModulePathTransitionLimits> limits;
        if (per == 3) {
            const auto reject = modulePathDelays(rejects), error = modulePathDelays(errors);
            if (!reject || !error) {
                h.fail("a module path takes 1, 2, 3, 6 or 12 delays");
                return 0;
            }
            limits.emplace();
            for (std::size_t t = 0; t < 12; ++t) {
                limits->reject[t] = (*reject)[t].value_or(0);
                limits->error[t] = (*error)[t].value_or(0);
            }
        }
        auto& scheduler = h.context.scheduler();
        const auto& rows = request->timing->object.rows;
        auto error = StrengthError::None;
        if (request->type == vpiInterModPath) {
            // 32.4.4: what is written to a load is written to the loads
            // inside it. The limits that nobody has given stay percentages.
            auto points = request->timing->loads;
            const auto below = scheduler.loadPointsBelow(points);
            points.insert(points.end(), below.begin(), below.end());
            for (const auto point : points) {
                const auto had = scheduler.modulePathLimits(*scheduler.loadPointPath(point));
                error = scheduler.writeLoadPoint(point, *spread, limits ? *limits : *had);
                if (error != StrengthError::None) break;
            }
        } else
            error = scheduler.writeModulePathDelays(rows, *spread, limits ? &*limits : nullptr);
        if (error == StrengthError::InvalidValue)
            h.fail("the limits of a delay of 2^64 ticks or more have no time to keep");
        else if (error != StrengthError::None)
            h.fail("the module path's rows refused the new delays");
        return 0;
    });
}
extern "C" vpiHandle vpi_register_cb(p_cb_data data) {
    return checked<vpiHandle>(nullptr, [&](Host& h) {
        if (!data || !data->cb_rtn) {
            h.fail("invalid VPI callback registration");
            return vpiHandle{};
        }
        // An argument is only there during its call: its object stays.
        s_cb_data request = *data;
        if (const auto place = data->obj ? h.argumentObject(data->obj) : nullptr) {
            request.obj = place;
            data = &request;
        }
        // Time callbacks ignore the value descriptor entirely (38.36.2).
        const bool action = data->reason == cbSignal || data->reason == cbError ||
                            data->reason == cbPLIError || data->reason == cbTchkViolation ||
                            data->reason == cbUnresolvedSystf ||
                            Host::assertionSystemReason(data->reason);
        const bool timed = data->reason == cbNextSimTime || Host::callbackRegion(data->reason);
        const bool statement = h.aboutStatement(*data);
        if (h.aboutRunning(*data)) return h.registerRunning(*data);
        if (!timed && !action && data->reason != cbStmt && data->value) {
            switch (data->value->format) {
                case vpiBinStrVal:
                case vpiOctStrVal:
                case vpiDecStrVal:
                case vpiHexStrVal:
                case vpiScalarVal:
                case vpiIntVal:
                case vpiRealVal:
                case vpiStringVal:
                case vpiVectorVal:
                case vpiStrengthVal:
                case vpiTimeVal:
                case vpiObjTypeVal:
                case vpiSuppressVal: break;
                default: h.fail("unsupported VPI callback value format"); return vpiHandle{};
            }
        }
        if (statement) return h.registerStatement(*data);
        if ((data->reason == cbValueChange || data->reason == cbSizeChange) && data->time &&
            data->time->type != vpiSuppressTime && data->time->type != vpiSimTime &&
            data->time->type != vpiScaledRealTime) {
            h.fail("invalid value callback time format");
            return vpiHandle{};
        }
        auto cb = std::make_unique<Host::Callback>();
        cb->globalTime = !data->obj && h.stack.empty();
        cb->target.unit = h.stack.empty() ? h.precision
                          : h.sites[h.stack.back()->site].handle
                              ? h.info(h.sites[h.stack.back()->site].handle).unit
                              : h.precision;
        cb->data = *data;
        if (data->time) {
            cb->time = *data->time;
            cb->data.time = &cb->time;
        }
        if (timed || action)
            cb->data.value = nullptr;
        else if (data->value) {
            cb->value.format = data->value->format;
            cb->data.value = &cb->value;
        }
        if (data->obj && !h.get(data->obj)) return vpiHandle{};
        if (data->obj) {
            cb->target = h.info(data->obj);
            Host::Object bound;
            bound.kind = Kind::Bound;
            bound.info = cb->target;
            bound.parent = h.get(data->obj)->parent;
            bound.named = false;
            cb->data.obj = h.add(std::move(bound));
        }
        std::optional<std::uint64_t> ticks;
        kirimasim::kernel::Region region = kirimasim::kernel::Region::PreActive;
        if (h.assertionsEnded && Host::assertionSystemReason(data->reason)) {
            h.fail("the assertion system has ended");
            return vpiHandle{};
        }
        switch (data->reason) {
            case cbSignal:
                if (!h.runtime || h.finished || !h.observeSignal(data->index)) {
                    h.fail("VPI signal is unavailable or already owned");
                    return vpiHandle{};
                }
                break;
            case cbTchkViolation:
            case cbUnresolvedSystf:
            case cbError:
            case cbPLIError: break;
            case cbEndOfCompile:
                if (h.compileEnded || h.runtime) {
                    h.fail("end-of-compile callback registered after compilation");
                    return vpiHandle{};
                }
                break;
            case cbStartOfSimulation:
            case cbEndOfSimulation:
                if (data->reason == cbStartOfSimulation && h.runtime) {
                    h.fail("start callback registered after simulation started");
                    return vpiHandle{};
                }
                break;
            case cbSizeChange: {
                if (!data->obj || !cb->target.managed || array(cb->target) ||
                    (cb->target.kind != vpiArrayVar && cb->target.kind != vpiStringVar)) {
                    h.fail("VPI size callback requires a dynamic container or string");
                    return vpiHandle{};
                }
                const auto size = h.containerSize(cb->target);
                if (!size) return vpiHandle{};
                cb->lastSize = *size;
                if (const auto token = h.get(data->obj)->instance;
                    token != 0 && !h.watchProperty(*cb, token))
                    return vpiHandle{};
                if (cb->target.kind == vpiStringVar) {
                    const auto bits = h.handleWord(cb->target);
                    if (!bits) return vpiHandle{};
                    cb->lastString = h.context.strings().get(*bits);
                } else
                    h.context.scheduler().observeVpiContainers();
                h.watchWay(*cb);
                break;
            }
            case cbValueChange:
                if (!data->obj) {
                    h.fail("value callback requires an object");
                    return vpiHandle{};
                }
                if (const auto row = h.computed(data->obj)) {
                    if (!h.watchExpression(*cb, *row)) return vpiHandle{};
                    // The expression is no storage that a copy could stand for.
                    cb->data.obj = data->obj;
                    break;
                }
                cb->target = h.info(data->obj);
                if (h.get(data->obj)->instance != 0 && cb->target.dimensions.empty() &&
                    (!cb->target.managed || cb->target.kind == vpiClassVar ||
                     !cb->target.steps.empty())) {
                    if (!h.watchProperty(*cb, h.get(data->obj)->instance)) return vpiHandle{};
                    if (!cb->target.steps.empty()) {
                        if (!h.monitorElement(*cb)) return vpiHandle{};
                        break;
                    }
                    if (cb->target.kind == vpiClassVar)
                        cb->lastHandle = h.handleWord(cb->target).value_or(0);
                    else
                        cb->last = h.read(data->obj);
                    if (h.errorPending) return vpiHandle{};
                    h.context.scheduler().observeVpiContainers();
                    break;
                }
                if ((cb->target.binding.read && !cb->target.binding.isSlot) ||
                    h.get(data->obj)->holder() != 0) {
                    h.fail("vpi_register_cb cannot monitor an automatic variable");
                    return vpiHandle{};
                }
                if (!cb->target.steps.empty()) {
                    if (!h.monitorElement(*cb)) return vpiHandle{};
                    break;
                }
                if (cb->target.kind == vpiClassVar) {
                    const auto bits = h.handleWord(cb->target);
                    if (!bits) return vpiHandle{};
                    cb->lastHandle = *bits;
                    break;
                }
                if (!cb->target.binding.isSlot ||
                    (!cb->target.dimensions.empty() && cb->target.managed)) {
                    h.fail("value callback target has no stable slot");
                    return vpiHandle{};
                }
                if (auto& ranges = cb->target.dimensions; !ranges.empty()) {
                    if (data->value && data->value->format == vpiStrengthVal) {
                        h.fail("strength value callback requires a scalar object");
                        return vpiHandle{};
                    }
                    cb->range = ranges.back();
                    for (const auto& [left, right] : ranges)
                        cb->elements *= static_cast<std::uint64_t>(std::abs(left - right)) + 1;
                    cb->target.kind = kirimasim::kernel::elementType(cb->target);
                    cb->target.indexed = true;
                    ranges.clear();
                    if (cb->target.binding.net) {
                        auto one = cb->target;
                        for (std::uint64_t i = 0; i < cb->elements; ++i) {
                            const auto now = h.read(one);
                            if (h.errorPending) return vpiHandle{};
                            cb->told.insert(cb->told.end(), now.words.begin(), now.words.end());
                            ++one.binding.slot.elem;
                        }
                    }
                    break;
                }
                cb->last = h.read(data->obj);
                if (h.errorPending) return vpiHandle{};
                if (data->value && data->value->format == vpiStrengthVal) {
                    // A strength callback is for a scalar, and on a net of the
                    // strength network it follows every change of strength
                    // (38.36.1; VPI_SPEC.md, "Strength values").
                    if (cb->target.type.width != 1) {
                        h.fail("strength value callback requires a scalar object");
                        return vpiHandle{};
                    }
                    auto at = cb->target.binding.slot;
                    at.width = 1;
                    auto& strengths = h.context.strengths();
                    if (cb->target.binding.net && strengths.registered(at.slot)) {
                        const auto watched =
                            strengths.subscribe(at, &Host::strengthNotice, cb.get());
                        if (watched.error != kirimasim::kernel::StrengthError::None) {
                            h.fail("strength value callback target cannot be watched");
                            return vpiHandle{};
                        }
                        cb->watch = watched.token;
                        cb->host = &h;
                    }
                    h.strengths(cb->target, cb->last, cb->strengths);
                }
                break;
            case cbNextSimTime:
                // P1 VPI contract 4: observe the next actual time slot. The
                // descriptor selects the reported format, never a delay or
                // same-slot request, including registration in Postponed.
                if (!h.timeFormat(data->time)) return vpiHandle{};
                break;
            case cbAfterDelay:
            case cbAtStartOfSimTime:
            case cbNBASynch:
            case cbReadWriteSynch:
            case cbAtEndOfSimTime:
            case cbReadOnlySynch:
                region = *Host::callbackRegion(data->reason);
                ticks = h.callbackDelay(data->reason, data->time, cb->target.unit);
                if (!ticks) return vpiHandle{};
                break;
            default:
                if (Host::assertionSystemReason(data->reason)) break;
                h.fail("unsupported VPI callback reason");
                return vpiHandle{};
        }
        if (h.callbacks.size() >= 0x80000000U) {
            h.context.scheduler().resourceLimit();
            return vpiHandle{};
        }
        const auto id = static_cast<std::uint32_t>(h.callbacks.size());
        cb->ordinal = id;
        h.callbacks.push_back(std::move(cb));
        if (data->reason == cbNextSimTime) h.nextTimeCallbacks.push_back(id);
        if (data->reason == cbValueChange)
            (!h.callbacks[id]->target.steps.empty() ? h.elementCallbacks
             : h.callbacks[id]->cell != 0           ? h.propertyCallbacks
                                                    : h.valueChanges)
                .push_back(id);
        if (data->reason == cbSizeChange) h.sizeChanges.push_back(id);
        Host::Object handle;
        handle.kind = Kind::Callback;
        handle.site = id;
        if (ticks && h.runtime && data->reason != cbNextSimTime)
            h.context.scheduler().vpiSchedule(region, id, 1, *ticks);
        h.callbacks[id]->handle = h.add(std::move(handle));
        return h.callbacks[id]->handle;
    });
}
extern "C" vpiHandle vpi_register_assertion_cb(vpiHandle assertion, PLI_INT32 reason,
                                               vpi_assertion_callback_func* routine,
                                               PLI_BYTE8* userData) {
    return checked<vpiHandle>(nullptr, [&](Host& h) {
        return h.registerAssertion(assertion, reason, routine, userData);
    });
}
extern "C" PLI_INT32 vpi_remove_cb(vpiHandle handle) {
    return checked<PLI_INT32>(0, [&](Host& h) {
        auto* object = h.get(handle);
        if (!object || object->kind != Kind::Callback || object->site >= h.callbacks.size()) {
            h.fail("VPI removal requires a callback handle");
            return 0;
        }
        auto& cb = *h.callbacks[object->site];
        if (!cb.live) return 0;
        cb.live = false;
        ++cb.generation;
        if (cb.assertion) {
            for (const auto& known : h.model[cb.assertion->row].asserts)
                h.watchAssertion(known.site);
            return 1;
        }
        if (cb.onStatements) {
            h.removeStatement(object->site);
            return 1;
        }
        if (cb.onRunning) {
            std::erase(h.runningCallbacks[cb.data.reason], object->site);
            return 1;
        }
        if (cb.data.reason == cbSignal) h.releaseSignal(cb.data.index);
        if (cb.data.reason == cbValueChange) {
            if (h.notifying != 0)
                h.valueChangesStale = true;
            else
                for (auto& ids : {std::ref(h.valueChanges), std::ref(h.elementCallbacks)})
                    std::erase(ids.get(), object->site);
        }
        h.context.scheduler().vpiCanceled();
        if (cb.watch) h.context.strengths().cancel(*std::exchange(cb.watch, std::nullopt));
        return 1;
    });
}
extern "C" PLI_INT32 vpi_get_vlog_info(p_vpi_vlog_info info) {
    return checked<PLI_INT32>(0, [&](Host& h) {
        if (!info) {
            h.fail("missing VPI argv result");
            return 0;
        }
        info->argc = static_cast<std::int32_t>(h.argvPointers.size());
        info->argv = h.argvPointers.data();
        info->product = const_cast<char*>("kirimasim");
        info->version = h.version.data();
        return 1;
    });
}
extern "C" PLI_INT32 vpi_chk_error(p_vpi_error_info info) {
    return checked<PLI_INT32>(
        0,
        [&](Host& h) {
            if (!h.errorPending) return 0;
            if (info) {
                *info = {h.errorState,
                         vpiError,
                         h.message.data(),
                         const_cast<char*>("kirimasim"),
                         h.code.data(),
                         h.errorFile.empty() ? nullptr : h.errorFile.data(),
                         static_cast<PLI_INT32>(h.errorLine)};
            }
            return vpiError;
        },
        false);
}
extern "C" PLI_UINT32 vpi_mcd_open(PLI_BYTE8* file) {
    return checked<PLI_UINT32>(
        0, [&](Host& h) { return file ? h.context.files().openChannel(file) : 0U; });
}
extern "C" PLI_UINT32 vpi_mcd_close(PLI_UINT32 mcd) {
    return checked<PLI_UINT32>(mcd, [&](Host& h) { return h.context.files().closeChannels(mcd); });
}
extern "C" PLI_BYTE8* vpi_mcd_name(PLI_UINT32 cd) {
    return checked<PLI_BYTE8*>(nullptr, [&](Host& h) -> PLI_BYTE8* {
        h.channelName = h.context.files().channelName(cd);
        return h.channelName.empty() ? nullptr : h.channelName.data();
    });
}
extern "C" PLI_INT32 vpi_flush() {
    return checked<PLI_INT32>(1, [](Host& h) { return h.context.output().flushChecked() ? 0 : 1; });
}
extern "C" PLI_INT32 vpi_mcd_flush(PLI_UINT32 mcd) {
    return checked<PLI_INT32>(
        1, [&](Host& h) { return h.context.files().flushChannels(mcd) ? 0 : 1; });
}

namespace {
// Both forms consume the same formatted bytes, once per selected channel.
// Arguments may still point into the previous diagnostic's text.
PLI_INT32 printChannels(PLI_UINT32 mcd, const PLI_BYTE8* format, va_list args) {
    if (!format) return EOF;
    return checked<PLI_INT32>(
        EOF,
        [&](Host& h) {
            h.errorPending = false;
            va_list copy;
            va_copy(copy, args);
            const int size = std::vsnprintf(nullptr, 0, format, copy);
            va_end(copy);
            if (size < 0) return EOF;
            std::vector<char> text(static_cast<std::size_t>(size) + 1);
            va_copy(copy, args);
            const int written = std::vsnprintf(text.data(), text.size(), format, copy);
            va_end(copy);
            if (written != size) return EOF;
            const std::string_view bytes(text.data(), static_cast<std::size_t>(size));
            const bool ok = mcd == 1 ? h.context.output().writeChecked(bytes)
                                     : h.context.files().writeChannels(mcd, bytes);
            return ok ? size : EOF;
        },
        false);
}
}  // namespace

extern "C" PLI_INT32 vpi_printf(const PLI_BYTE8* format, ...) {
    va_list args;
    va_start(args, format);
    const auto result = printChannels(1, format, args);
    va_end(args);
    return result;
}
extern "C" PLI_INT32 vpi_mcd_printf(PLI_UINT32 mcd, PLI_BYTE8* format, ...) {
    va_list args;
    va_start(args, format);
    const auto result = printChannels(mcd, format, args);
    va_end(args);
    return result;
}
extern "C" PLI_INT32 vpi_vprintf(PLI_BYTE8* format, va_list args) {
    return printChannels(1, format, args);
}
extern "C" PLI_INT32 vpi_mcd_vprintf(PLI_UINT32 mcd, PLI_BYTE8* format, va_list args) {
    return printChannels(mcd, format, args);
}
namespace {
PLI_INT32 control(PLI_INT32 operation, va_list& args) {
    return checked<PLI_INT32>(0, [&](Host& x) {
        if (!x.runtime) {
            x.fail("VPI simulation control during compilation");
            return 0;
        }
        if (operation == vpiSetInteractiveScope) {
            const auto scope = va_arg(args, vpiHandle);
            auto* selected = x.get(scope);
            if (!selected || selected->kind != Kind::Object ||
                (!instanceType(selected->info.kind) && selected->info.kind != vpiGenScope)) {
                x.fail("VPI interactive scope requires a module or generate scope");
                return 0;
            }
            x.interactiveScope = scope;
            return 1;
        }
        if (const auto done = x.controlAssertion(operation, args)) return *done;
        if (operation != vpiFinish && operation != vpiStop) {
            x.fail("unsupported VPI control operation");
            return 0;
        }
        const int level = va_arg(args, int);
        ++x.controlSerial;
        x.context.scheduler().requestEnd(operation == vpiFinish
                                             ? kirimasim::kernel::EndReason::Finish
                                             : kirimasim::kernel::EndReason::Stop,
                                         level);
        return 1;
    });
}

}  // namespace
extern "C" PLI_INT32 vpi_control(PLI_INT32 operation, ...) {
    va_list args;
    va_start(args, operation);
    const auto result = control(operation, args);
    va_end(args);
    return result;
}

// Annex L entry points share the same handles and storage. Only property
// values and the membership of variable relations depend on the edition.
#define KIRIMASIM_VPI_VARIANTS(suffix, edition)                                                    \
    extern "C" PLI_INT32 vpi_get##suffix(PLI_INT32 p, vpiHandle h) {                               \
        return propertyOf(p, h, edition);                                                          \
    }                                                                                              \
    extern "C" vpiHandle vpi_iterate##suffix(PLI_INT32 t, vpiHandle h) {                           \
        return iterate(t, h, edition);                                                             \
    }                                                                                              \
    extern "C" vpiHandle vpi_scan##suffix(vpiHandle h) { return vpi_scan(h); }                     \
    extern "C" vpiHandle vpi_handle##suffix(PLI_INT32 t, vpiHandle h) { return vpi_handle(t, h); } \
    extern "C" vpiHandle vpi_handle_by_index##suffix(vpiHandle h, PLI_INT32 i) {                   \
        return vpi_handle_by_index(h, i);                                                          \
    }                                                                                              \
    extern "C" vpiHandle vpi_handle_by_name##suffix(PLI_BYTE8* n, vpiHandle h) {                   \
        return vpi_handle_by_name(n, h);                                                           \
    }                                                                                              \
    extern "C" vpiHandle vpi_handle_by_multi_index##suffix(vpiHandle h, PLI_INT32 n,               \
                                                           PLI_INT32* a) {                         \
        return vpi_handle_by_multi_index(h, n, a);                                                 \
    }                                                                                              \
    extern "C" vpiHandle vpi_handle_multi##suffix(PLI_INT32 t, vpiHandle a, vpiHandle b, ...) {    \
        return vpi_handle_multi(t, a, b, nullptr);                                                 \
    }                                                                                              \
    extern "C" PLI_INT32 vpi_compare_objects##suffix(vpiHandle a, vpiHandle b) {                   \
        return vpi_compare_objects(a, b);                                                          \
    }                                                                                              \
    extern "C" PLI_BYTE8* vpi_get_str##suffix(PLI_INT32 p, vpiHandle h) {                          \
        return stringProperty(p, h, edition);                                                      \
    }                                                                                              \
    extern "C" void vpi_get_value##suffix(vpiHandle h, p_vpi_value v) { vpi_get_value(h, v); }     \
    extern "C" vpiHandle vpi_put_value##suffix(vpiHandle h, p_vpi_value v, p_vpi_time t,           \
                                               PLI_INT32 f) {                                      \
        return vpi_put_value(h, v, t, f);                                                          \
    }                                                                                              \
    extern "C" vpiHandle vpi_register_cb##suffix(p_cb_data d) { return vpi_register_cb(d); }       \
    extern "C" PLI_INT32 vpi_control##suffix(PLI_INT32 op, ...) {                                  \
        va_list args;                                                                              \
        va_start(args, op);                                                                        \
        const auto result = control(op, args);                                                     \
        va_end(args);                                                                              \
        return result;                                                                             \
    }

KIRIMASIM_VPI_VARIANTS(_1364v1995, Edition::V1995)
KIRIMASIM_VPI_VARIANTS(_1364v2001, Edition::V2001)
KIRIMASIM_VPI_VARIANTS(_1364v2005, Edition::V2005)
KIRIMASIM_VPI_VARIANTS(_1800v2005, Edition::SV)
KIRIMASIM_VPI_VARIANTS(_1800v2009, Edition::SV)
KIRIMASIM_VPI_VARIANTS(_1800v2012, Edition::SV)
#undef KIRIMASIM_VPI_VARIANTS

namespace kirimasim::kernel {
void Vpi::linkApi() noexcept {}
}  // namespace kirimasim::kernel
