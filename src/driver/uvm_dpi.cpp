// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "uvm_dpi.h"
#include "kirimasim/kernel/vpi_host.h"
#include "uvm_hdl.h"
#include <map>
#include <regex.h>
#include <string>
#include <variant>
#include <vector>

namespace kirimasim::driver {
namespace {
enum class Op {
    Arg,
    Product,
    Version,
    Deglob,
    Buffer,
    Free,
    Compile,
    Exec,
    CompileExec,
    CompileExecFree
};
using Operation = std::variant<Op, UvmHdl>;
struct Entry {
    std::string_view name, signature;
    Operation op;
};
constexpr Entry functions[] = {
    {"uvm_dpi_get_next_arg_c", "sii", Op::Arg},
    {"uvm_dpi_get_tool_name_c", "s", Op::Product},
    {"uvm_dpi_get_tool_version_c", "s", Op::Version},
    {"uvm_re_deglobbed", "sisib", Op::Deglob},
    {"uvm_re_buffer", "s", Op::Buffer},
    {"uvm_re_free", "vip", Op::Free},
    {"uvm_re_comp", "pisib", Op::Compile},
    {"uvm_re_exec", "iipis", Op::Exec},
    {"uvm_re_compexec", "pisisiboi", Op::CompileExec},
    {"uvm_re_compexecfree", "bisisiboi", Op::CompileExecFree},
    {"uvm_hdl_check_path", "iis", UvmHdl::Check},
    {"uvm_hdl_read", "iisoL", UvmHdl::Read},
    {"uvm_hdl_deposit", "iisiL", UvmHdl::Deposit},
    {"uvm_hdl_force", "iisiL", UvmHdl::Force},
    {"uvm_hdl_release", "iis", UvmHdl::Release},
    {"uvm_hdl_release_and_read", "iismL", UvmHdl::ReleaseRead},
};
bool delimited(std::string_view s) { return s.size() >= 2 && s.front() == '/' && s.back() == '/'; }
std::string expression(std::string_view pattern, bool simplify) {
    if (delimited(pattern)) return std::string(pattern.substr(1, pattern.size() - 2));
    if (!simplify) return std::string(pattern);
    std::string result = "^";
    for (const char ch : pattern) {
        switch (ch) {
            case '*': result += ".*"; break;
            case '?': result += '.'; break;
            case '+': result += ".+"; break;
            default:
                if (std::string_view{R"(\.^$|()[]{})"}.find(ch) != std::string_view::npos)
                    result += '\\';
                result += ch;
        }
    }
    result += '$';
    return result;
}
struct Regex {
    regex_t native{};
    bool compiled = false;
    ~Regex() {
        if (compiled) regfree(&native);
    }
    Regex() = default;
    Regex(const Regex&) = delete;
    Regex& operator=(const Regex&) = delete;
};
}  // namespace

struct UvmDpi::State {
    std::map<void*, std::unique_ptr<Regex>> regexes;
    std::string buffer;
    std::size_t arg = 0;

    struct Call final : vm::DpiFunction {
        State& state;
        Operation op;
        Call(State& s, Operation kind) : state(s), op(kind) {}
        vm::DpiValue call(std::span<vm::DpiValue> args) const override {
            return state.invoke(op, args);
        }
    };

    bool compile(Regex& regex, const char* pattern, bool simplified) {
        const auto text = expression(pattern, simplified);
        const int code = regcomp(&regex.native, text.c_str(), REG_EXTENDED | REG_NOSUB);
        regex.compiled = code == 0;
        if (code) {
            std::vector<char> message(regerror(code, &regex.native, nullptr, 0));
            regerror(code, &regex.native, message.data(), message.size());
            buffer = message.data();
        }
        return regex.compiled;
    }
    vm::DpiValue command(Op op, std::span<vm::DpiValue> args) {
        s_vpi_vlog_info info{};
        if (!vpi_get_vlog_info(&info)) return {.text = ""};
        if (op == Op::Product) return {.text = info.product};
        if (op == Op::Version) return {.text = info.version};
        if (args[0].bits) arg = 0;
        if (arg >= static_cast<std::size_t>(info.argc)) return {.text = ""};
        return {.text = info.argv[arg++]};
    }
    vm::DpiValue invoke(Operation operation, std::span<vm::DpiValue> a) {
        if (const auto* service = std::get_if<UvmHdl>(&operation)) {
            auto* data = a.size() == 2 ? static_cast<svLogicVecVal*>(a[1].handle) : nullptr;
            return {.bits = uvmHdl(*service, a[0].text, data, a.size() == 2 ? a[1].width : 0)};
        }
        const auto op = std::get<Op>(operation);
        switch (op) {
            case Op::Arg:
            case Op::Product:
            case Op::Version: return command(op, a);
            case Op::Buffer: return {.text = buffer.c_str()};
            case Op::Deglob:
                buffer = expression(a[0].text, true);
                if (a[1].bits) buffer = "/" + buffer + "/";
                return {.text = buffer.c_str()};
            case Op::Free: regexes.erase(a[0].handle); return {};
            case Op::Exec: {
                const auto it = regexes.find(a[0].handle);
                return {.bits = static_cast<unsigned>(
                            it == regexes.end()
                                ? REG_NOMATCH
                                : regexec(&it->second->native, a[1].text, 0, nullptr, 0))};
            }
            case Op::CompileExecFree: {
                Regex regex;
                const bool ok = compile(regex, a[0].text, a[2].bits != 0);
                a[3].bits = static_cast<unsigned>(
                    ok ? regexec(&regex.native, a[1].text, 0, nullptr, 0) : REG_NOMATCH);
                return {.bits = ok};
            }
            case Op::Compile:
            case Op::CompileExec: {
                auto regex = std::make_unique<Regex>();
                const bool both = op == Op::CompileExec;
                if (!compile(*regex, a[0].text, a[both ? 2 : 1].bits != 0)) {
                    if (both) a[3].bits = REG_NOMATCH;
                    return {};
                }
                if (both)
                    a[3].bits =
                        static_cast<unsigned>(regexec(&regex->native, a[1].text, 0, nullptr, 0));
                auto* handle = regex.get();
                regexes.emplace(handle, std::move(regex));
                return {.handle = handle};
            }
        }
        return {};
    }
};
UvmDpi::UvmDpi() : state_(std::make_unique<State>()) {}
UvmDpi::~UvmDpi() = default;
std::unique_ptr<vm::DpiFunction> UvmDpi::bind(std::string_view name, std::string_view signature) {
    for (const auto& entry : functions)
        if (entry.name == name && entry.signature == signature)
            return std::make_unique<State::Call>(*state_, entry.op);
    return {};
}
}  // namespace kirimasim::driver
