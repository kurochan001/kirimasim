// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The reader of SDF files (P6 M6, docs/notes/p6-sdf-proposal.md section 3):
// the syntax of Annex A of IEEE 1497-2001, by recursive descent, and the
// rules on the file itself (single numbers and triples not mixed, 5.4.1;
// PATHPULSEPERCENT values at most 100, 5.4.15). Readings beyond Annex A,
// taken from the standard's own examples: a number may start with its
// decimal point (".6", example 1), and its exponent may be written `E`.

#include <cmath>
#include <cstddef>
#include <cstdlib>  // strtod
#include <new>
#include <string>
#include <utility>

#include "kirimasim/kernel/sdf.h"

namespace kirimasim::kernel::sdf {
namespace {

/// The first error, thrown inside the reader and caught by read().
struct Failure {
    Position at;
    std::string text;
};

bool wordChar(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
           c == '$';
}
bool digit(char c) { return c >= '0' && c <= '9'; }
char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }
bool same(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (lower(a[i]) != lower(b[i])) return false;
    return true;
}

class Reader {
public:
    explicit Reader(std::string_view text) : text_(text) {}

    File file() {
        File f;
        expect('(');
        keyword("DELAYFILE");
        header(f);
        cells(f);
        expect(')');
        skip();
        if (!atEnd()) fail(here(), "text after the end of DELAYFILE");
        return f;
    }

private:
    struct Mark {
        std::size_t pos;
        std::uint32_t line, column;
    };

    std::string_view text_;
    std::size_t pos_ = 0;
    std::uint32_t line_ = 1, column_ = 1;
    char divider_ = '.';
    bool singleSeen_ = false, tripleSeen_ = false;

    [[noreturn]] static void fail(Position at, std::string text) {
        throw Failure{at, std::move(text)};
    }
    Position here() const { return {line_, column_}; }
    Mark mark() const { return {pos_, line_, column_}; }
    void reset(Mark m) {
        pos_ = m.pos;
        line_ = m.line;
        column_ = m.column;
    }
    bool atEnd() const { return pos_ >= text_.size(); }
    char peek(std::size_t k = 0) const { return pos_ + k < text_.size() ? text_[pos_ + k] : '\0'; }
    void advance() {
        if (text_[pos_] == '\n') {
            ++line_;
            column_ = 1;
        } else {
            ++column_;
        }
        ++pos_;
    }

    /// White space and both kinds of comment (1497 3.2.3, 3.2.4).
    void skip() {
        while (!atEnd()) {
            const char c = peek();
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v') {
                advance();
            } else if (c == '/' && peek(1) == '/') {
                // Also with `/` as the divider: no token starts with it.
                while (!atEnd() && peek() != '\n')
                    advance();
            } else if (c == '/' && peek(1) == '*') {
                const auto at = here();
                advance();
                advance();
                while (!atEnd() && !(peek() == '*' && peek(1) == '/'))
                    advance();
                if (atEnd()) fail(at, "a comment that does not end");
                advance();
                advance();
            } else {
                return;
            }
        }
    }
    bool next(char c) {
        skip();
        return peek() == c;
    }
    bool accept(char c) {
        if (!next(c)) return false;
        advance();
        return true;
    }
    void expect(char c) {
        if (accept(c)) return;
        fail(here(), std::string("expected '") + c + "'");
    }

    /// A keyword or other plain word: letters, digits, `_` and `$`.
    std::string word() {
        skip();
        std::string w;
        while (!atEnd() && wordChar(peek())) {
            w += peek();
            advance();
        }
        return w;
    }
    void keyword(std::string_view k) {
        const auto at = here();
        const auto w = word();
        if (!same(w, k)) fail(at, "expected " + std::string(k));
    }
    /// The keyword after an opening parenthesis, without reading either.
    std::string peekKeyword() {
        const auto m = mark();
        std::string w;
        if (accept('(')) w = word();
        reset(m);
        return w;
    }

    std::string qstring() {
        skip();
        const auto at = here();
        if (peek() != '"') fail(at, "expected a quoted string");
        advance();
        std::string s;
        while (!atEnd() && peek() != '"') {
            if (peek() == '\\' && peek(1) == '"') advance();
            s += peek();
            advance();
        }
        if (atEnd()) fail(at, "a quoted string that does not end");
        advance();
        return s;
    }

    /// An identifier (1497 3.2.5): characters, any of them escaped; the
    /// escapes are dropped. No white space is skipped inside.
    std::string identifier() {
        const auto at = here();
        std::string s;
        while (!atEnd()) {
            const char c = peek();
            if (c == '\\') {
                advance();
                if (atEnd()) fail(at, "an escape at the end of the file");
                s += peek();
                advance();
            } else if (wordChar(c)) {
                s += c;
                advance();
            } else {
                break;
            }
        }
        if (s.empty()) fail(at, "expected an identifier");
        return s;
    }
    std::vector<std::string> hierarchical() {
        skip();
        std::vector<std::string> parts{identifier()};
        while (peek() == divider_ && peek(1) != divider_ && !(divider_ == '/' && peek(1) == '*')) {
            advance();
            parts.push_back(identifier());
        }
        return parts;
    }

    std::int64_t integer() {
        skip();
        const auto at = here();
        if (!digit(peek())) fail(at, "expected an integer");
        std::int64_t v = 0;
        while (digit(peek())) {
            if (v > (INT64_MAX - 9) / 10) fail(at, "an integer that is too large");
            v = v * 10 + (peek() - '0');
            advance();
        }
        return v;
    }

    /// A port, net or port instance (A.1.3): a hierarchical identifier, and
    /// [msb] or [msb:lsb] on its last part.
    Port port() {
        skip();
        Port p;
        p.at = here();
        auto parts = hierarchical();
        p.name = std::move(parts.back());
        parts.pop_back();
        p.path = std::move(parts);
        if (accept('[')) {
            p.msb = integer();
            p.lsb = accept(':') ? integer() : *p.msb;
            expect(']');
        }
        return p;
    }

    static Edge edgeOf(std::string_view w) {
        if (same(w, "posedge")) return Edge::Posedge;
        if (same(w, "negedge")) return Edge::Negedge;
        if (w == "01") return Edge::E01;
        if (w == "10") return Edge::E10;
        if (same(w, "0z")) return Edge::E0z;
        if (same(w, "z1")) return Edge::Ez1;
        if (same(w, "1z")) return Edge::E1z;
        if (same(w, "z0")) return Edge::Ez0;
        return Edge::None;
    }
    /// A port_spec: a port instance, or ( edge_identifier port_instance ).
    PortSpec portSpec() {
        PortSpec s;
        if (next('(')) {
            const auto m = mark();
            expect('(');
            const auto at = here();
            s.edge = edgeOf(word());
            if (s.edge == Edge::None) {
                reset(m);
                fail(at, "expected an edge identifier");
            }
            s.port = port();
            expect(')');
            return s;
        }
        s.port = port();
        return s;
    }

    /// A real number (A.1.7), with an optional sign when `sign`.
    double number(bool sign) {
        skip();
        const auto at = here();
        std::string s;
        if (peek() == '+' || peek() == '-') {
            if (!sign) fail(at, "a sign is not allowed in this value");
            s += peek();
            advance();
        }
        bool digits = false;
        while (digit(peek())) {
            s += peek();
            advance();
            digits = true;
        }
        if (peek() == '.' && digit(peek(1))) {
            s += '.';
            advance();
            while (digit(peek())) {
                s += peek();
                advance();
            }
            digits = true;
        }
        if (!digits) fail(at, "expected a number");
        if ((peek() == 'e' || peek() == 'E') &&
            (digit(peek(1)) || ((peek(1) == '+' || peek(1) == '-') && digit(peek(2))))) {
            s += 'e';
            advance();
            if (peek() == '+' || peek() == '-') {
                s += peek();
                advance();
            }
            while (digit(peek())) {
                s += peek();
                advance();
            }
        }
        const double v = std::strtod(s.c_str(), nullptr);
        if (!std::isfinite(v)) fail(at, "a number that is too large");
        return v;
    }
    bool startsNumber() {
        skip();
        const char c = peek();
        return digit(c) || c == '+' || c == '-' || (c == '.' && digit(peek(1)));
    }

    /// value or rvalue (A.1.4): ( ), ( n ) or ( triple ).
    Value value(bool sign) {
        skip();
        Value v;
        v.at = here();
        expect('(');
        if (accept(')')) return v;
        std::optional<double> first;
        if (startsNumber()) first = number(sign);
        if (accept(':')) {
            v.triple = true;
            v.members[0] = first;
            if (startsNumber()) v.members[1] = number(sign);
            expect(':');
            if (startsNumber()) v.members[2] = number(sign);
            if (v.empty()) fail(v.at, "a triple needs at least one number");
        } else {
            if (!first) fail(here(), "expected a number");
            v.members = {first, first, first};
        }
        expect(')');
        (v.triple ? tripleSeen_ : singleSeen_) = true;
        if (singleSeen_ && tripleSeen_)
            fail(v.at, "single numbers and triples are mixed in one file (IEEE 1497-2001 5.4.1)");
        return v;
    }

    /// delval (A.1.4).
    DelayValue delayValue() {
        DelayValue d;
        const auto m = mark();
        expect('(');
        if (next('(')) {
            d.delay = value(true);
            d.reject = value(true);
            d.count = 2;
            if (next('(')) {
                d.error = value(true);
                d.count = 3;
            } else {
                d.error = d.reject;
            }
            expect(')');
            return d;
        }
        reset(m);
        d.delay = value(true);
        return d;
    }
    std::vector<DelayValue> delayValues(std::size_t most) {
        std::vector<DelayValue> list;
        while (next('(')) {
            if (list.size() == most) fail(here(), "too many delay values");
            list.push_back(delayValue());
        }
        // next() left the cursor at what stands where a value should.
        if (list.empty()) fail(here(), "expected a delay value");
        return list;
    }

    /// conditional_port_expr (A.1.5), by the precedence of A.1.10.
    static int precedence(Operator op) {
        switch (op) {
            case Operator::Multiply:
            case Operator::Divide:
            case Operator::Modulo: return 10;
            case Operator::Plus:
            case Operator::Minus: return 9;
            case Operator::ShiftLeft:
            case Operator::ShiftRight: return 8;
            case Operator::Less:
            case Operator::LessEqual:
            case Operator::Greater:
            case Operator::GreaterEqual: return 7;
            case Operator::Equal:
            case Operator::NotEqual:
            case Operator::CaseEqual:
            case Operator::CaseNotEqual: return 6;
            case Operator::And: return 5;
            case Operator::Xor:
            case Operator::Xnor: return 4;
            case Operator::Or: return 3;
            case Operator::LogicalAnd: return 2;
            case Operator::LogicalOr: return 1;
            default: return 0;
        }
    }
    /// The binary operator at the cursor, and its length; none: None.
    std::pair<Operator, std::size_t> binaryAhead() {
        skip();
        const char a = peek(), b = peek(1), c = peek(2);
        switch (a) {
            case '*': return {Operator::Multiply, 1};
            case '/': return {Operator::Divide, 1};
            case '%': return {Operator::Modulo, 1};
            case '+': return {Operator::Plus, 1};
            case '-': return {Operator::Minus, 1};
            case '<':
                if (b == '<') return {Operator::ShiftLeft, 2};
                if (b == '=') return {Operator::LessEqual, 2};
                return {Operator::Less, 1};
            case '>':
                if (b == '>') return {Operator::ShiftRight, 2};
                if (b == '=') return {Operator::GreaterEqual, 2};
                return {Operator::Greater, 1};
            case '=':
                if (b == '=' && c == '=') return {Operator::CaseEqual, 3};
                if (b == '=') return {Operator::Equal, 2};
                return {Operator::None, 0};
            case '!':
                if (b == '=' && c == '=') return {Operator::CaseNotEqual, 3};
                if (b == '=') return {Operator::NotEqual, 2};
                return {Operator::None, 0};
            case '&':
                if (b == '&') return {Operator::LogicalAnd, 2};
                return {Operator::And, 1};
            case '|':
                if (b == '|') return {Operator::LogicalOr, 2};
                return {Operator::Or, 1};
            case '^':
                if (b == '~') return {Operator::Xnor, 2};
                return {Operator::Xor, 1};
            case '~':
                if (b == '^') return {Operator::Xnor, 2};
                return {Operator::None, 0};
            default: return {Operator::None, 0};
        }
    }
    void take(std::size_t n) {
        for (std::size_t i = 0; i < n; ++i)
            advance();
    }
    /// A unary operator at the cursor: + - ! ~ & ~& | ~| ^ ^~ ~^.
    std::pair<Operator, std::size_t> unaryAhead() {
        skip();
        const char a = peek(), b = peek(1);
        switch (a) {
            case '+': return {Operator::Plus, 1};
            case '-': return {Operator::Minus, 1};
            case '!': return {Operator::LogicalNot, 1};
            case '~':
                if (b == '&') return {Operator::Nand, 2};
                if (b == '|') return {Operator::Nor, 2};
                if (b == '^') return {Operator::Xnor, 2};
                return {Operator::BitNot, 1};
            case '&': return {Operator::And, 1};
            case '|': return {Operator::Or, 1};
            case '^':
                if (b == '~') return {Operator::Xnor, 2};
                return {Operator::Xor, 1};
            default: return {Operator::None, 0};
        }
    }
    /// A scalar constant (A.1.8), or none at the cursor.
    std::optional<std::uint64_t> constantAhead() {
        skip();
        const auto m = mark();
        std::string w;
        while (!atEnd() && wordChar(peek())) {
            w += peek();
            advance();
        }
        if (w == "1" && peek() == '\'' && (peek(1) == 'b' || peek(1) == 'B') &&
            (peek(2) == '0' || peek(2) == '1') && !wordChar(peek(3))) {
            const auto v = static_cast<std::uint64_t>(peek(2) - '0');
            take(3);
            return v;
        }
        if (w == "0") return 0;
        if (w == "1") return 1;
        reset(m);
        return std::nullopt;
    }
    /// A signal, or a constant; `b0`, `B0`, `b1` and `B1` stay signals that
    /// may be constants (Node::constantName).
    Node signalOrConstant() {
        skip();
        Node n;
        if (peek() != '\\') {
            if (const auto v = constantAhead()) {
                n.kind = NodeKind::Constant;
                n.value = *v;
                return n;
            }
        }
        n.kind = NodeKind::Signal;
        const bool escaped = peek() == '\\';
        n.signal = port();
        const auto& s = n.signal;
        if (!escaped && s.path.empty() && !s.msb &&
            (s.name == "b0" || s.name == "B0" || s.name == "b1" || s.name == "B1")) {
            n.constantName = true;
            n.value = s.name[1] == '1' ? 1 : 0;
        }
        return n;
    }
    void primary(Expression& e) {
        skip();
        const auto at = here();
        if (accept('(')) {
            expression(e);
            expect(')');
            return;
        }
        if (accept('{')) {
            const std::size_t head = e.size();
            e.push_back({NodeKind::Concat, Operator::None, 0, {}, 0});
            expression(e);
            if (next('{')) {
                // Replication: {count {items}}.
                e[head].kind = NodeKind::Replicate;
                e[head].operands = 2;
                const std::size_t inner = e.size();
                expect('{');
                e.push_back({NodeKind::Concat, Operator::None, 0, {}, 0});
                do {
                    expression(e);
                    ++e[inner].operands;
                } while (accept(','));
                expect('}');
                expect('}');
                return;
            }
            e[head].operands = 1;
            while (accept(',')) {
                expression(e);
                ++e[head].operands;
            }
            expect('}');
            return;
        }
        const auto [op, length] = unaryAhead();
        if (op != Operator::None) {
            take(length);
            e.push_back({NodeKind::Unary, op, 1, {}, 0});
            primary(e);
            return;
        }
        if (atEnd()) fail(at, "expected a condition");
        e.push_back(signalOrConstant());
    }
    /// Precedence climbing over binary operators; `?:` is the lowest and
    /// groups to the right.
    void binary(Expression& e, int least) {
        const std::size_t start = e.size();
        primary(e);
        for (;;) {
            const auto [op, length] = binaryAhead();
            const int p = precedence(op);
            if (op == Operator::None || p < least) break;
            take(length);
            e.insert(e.begin() + static_cast<std::ptrdiff_t>(start),
                     Node{NodeKind::Binary, op, 2, {}, 0});
            binary(e, p + 1);
        }
    }
    void expression(Expression& e) {
        const std::size_t start = e.size();
        binary(e, 1);
        if (accept('?')) {
            e.insert(e.begin() + static_cast<std::ptrdiff_t>(start),
                     Node{NodeKind::Conditional, Operator::None, 3, {}, 0});
            expression(e);
            expect(':');
            expression(e);
        }
    }
    Condition condition() {
        skip();
        Condition c;
        if (peek() == '"') qstring();
        skip();
        c.at = here();
        expression(c.expression);
        return c;
    }
    /// timing_check_condition (A.1.6): a scalar node, inverted, or compared
    /// with a scalar constant.
    Condition checkCondition() {
        skip();
        Condition c;
        if (peek() == '"') qstring();
        skip();
        c.at = here();
        Operator invert = Operator::None;
        if (peek() == '!' && peek(1) != '=') {
            invert = Operator::LogicalNot;
            advance();
        } else if (peek() == '~' && peek(1) != '^') {
            invert = Operator::BitNot;
            advance();
        }
        Node signal = signalOrConstant();
        if (signal.kind != NodeKind::Signal) fail(c.at, "expected a signal");
        if (signal.signal.msb && signal.signal.lsb != signal.signal.msb)
            fail(signal.signal.at, "a timing check condition names one bit");
        if (invert != Operator::None) {
            c.expression.push_back({NodeKind::Unary, invert, 1, {}, 0});
            c.expression.push_back(std::move(signal));
            return c;
        }
        const auto [op, length] = binaryAhead();
        if (op == Operator::Equal || op == Operator::NotEqual || op == Operator::CaseEqual ||
            op == Operator::CaseNotEqual) {
            take(length);
            c.expression.push_back({NodeKind::Binary, op, 2, {}, 0});
            c.expression.push_back(std::move(signal));
            const auto constant = signalOrConstant();
            if (constant.kind != NodeKind::Constant && !constant.constantName)
                fail(constant.signal.at, "expected 0 or 1");
            c.expression.push_back({NodeKind::Constant, Operator::None, 0, {}, constant.value});
            return c;
        }
        c.expression.push_back(std::move(signal));
        return c;
    }

    void header(File& f) {
        // The order of A.1.1.
        static constexpr std::string_view order[] = {
            "DESIGN",  "DATE",    "VENDOR",  "PROGRAM",     "VERSION",
            "DIVIDER", "VOLTAGE", "PROCESS", "TEMPERATURE", "TIMESCALE"};
        skip();
        const auto at = here();
        if (!same(peekKeyword(), "SDFVERSION")) fail(at, "expected (SDFVERSION");
        expect('(');
        keyword("SDFVERSION");
        skip();
        const auto vat = here();
        const auto s = qstring();
        static constexpr std::string_view versions[] = {"1.0", "2.0", "2.1", "3.0", "4.0"};
        for (std::size_t i = 0; i < s.size() && f.version.empty(); ++i)
            for (const auto v : versions)
                if (s.compare(i, v.size(), v) == 0) {
                    f.version = std::string(v);
                    break;
                }
        if (f.version.empty()) fail(vat, "SDFVERSION names no version of SDF");
        expect(')');
        int last = -1;
        for (;;) {
            skip();
            const auto kat = here();
            const auto k = peekKeyword();
            if (same(k, "CELL")) return;
            int found = -1;
            for (int i = 0; i < 10; ++i)
                if (same(k, order[i])) found = i;
            if (found < 0) fail(kat, "expected a header entry or (CELL");
            if (found <= last) fail(kat, "header entries out of order");
            last = found;
            expect('(');
            word();
            if (same(k, "DIVIDER")) {
                skip();
                const char c = peek();
                if (c != '.' && c != '/') fail(here(), "the divider is '.' or '/'");
                advance();
                f.divider = divider_ = c;
            } else if (same(k, "VOLTAGE") || same(k, "TEMPERATURE")) {
                std::optional<double> first;
                if (startsNumber()) first = number(true);
                if (accept(':')) {
                    if (startsNumber()) number(true);
                    expect(':');
                    if (startsNumber()) number(true);
                } else if (!first) {
                    fail(here(), "expected a number");
                }
            } else if (same(k, "TIMESCALE")) {
                f.timescale = timescale();
            } else {
                qstring();
            }
            expect(')');
        }
    }
    int timescale() {
        skip();
        const auto at = here();
        std::string n;
        while (digit(peek()) || peek() == '.') {
            n += peek();
            advance();
        }
        int tens = 0;
        if (n == "1" || n == "1.0")
            tens = 0;
        else if (n == "10" || n == "10.0")
            tens = 1;
        else if (n == "100" || n == "100.0")
            tens = 2;
        else
            fail(at, "the timescale number is 1, 10 or 100");
        const auto uat = here();
        const auto u = word();
        static constexpr std::pair<std::string_view, int> units[] = {
            {"s", 0}, {"ms", -3}, {"us", -6}, {"ns", -9}, {"ps", -12}, {"fs", -15}};
        for (const auto& [name, exponent] : units)
            if (same(u, name)) return exponent + tens;
        fail(uat, "the timescale unit is s, ms, us, ns, ps or fs");
    }

    void cells(File& f) {
        while (same(peekKeyword(), "CELL"))
            f.cells.push_back(cell());
        if (f.cells.empty()) fail(here(), "expected (CELL");
    }
    Cell cell() {
        Cell c;
        skip();
        c.at = here();
        expect('(');
        keyword("CELL");
        expect('(');
        keyword("CELLTYPE");
        c.type = qstring();
        expect(')');
        skip();
        expect('(');
        keyword("INSTANCE");
        skip();
        c.instanceAt = here();
        if (accept('*')) {
            c.form = InstanceForm::All;
        } else if (next(')')) {
            c.form = InstanceForm::Region;
        } else {
            c.instance = hierarchical();
        }
        expect(')');
        while (next('(')) {
            const auto at = here();
            const auto k = peekKeyword();
            expect('(');
            word();
            if (same(k, "DELAY"))
                delays(c);
            else if (same(k, "TIMINGCHECK"))
                checks(c);
            else if (same(k, "LABEL"))
                labels(c);
            else if (same(k, "TIMINGENV"))
                environment();
            else
                fail(at, "expected DELAY, TIMINGCHECK, LABEL or TIMINGENV");
            expect(')');
        }
        expect(')');
        return c;
    }

    void delays(Cell& c) {
        bool any = false;
        while (next('(')) {
            any = true;
            const auto at = here();
            const auto k = peekKeyword();
            expect('(');
            word();
            if (same(k, "ABSOLUTE") || same(k, "INCREMENT")) {
                const bool increment = same(k, "INCREMENT");
                bool one = false;
                while (next('(')) {
                    one = true;
                    Delay d = delayDefinition();
                    d.increment = increment;
                    c.items.emplace_back(std::move(d));
                }
                if (!one) fail(here(), "expected a delay definition");
            } else if (same(k, "PATHPULSE") || same(k, "PATHPULSEPERCENT")) {
                Delay d;
                d.at = at;
                d.kind = same(k, "PATHPULSE") ? DelayKind::PathPulse : DelayKind::PathPulsePercent;
                d.ports = !next('(');
                if (d.ports) {
                    d.from.port = port();
                    d.to = port();
                }
                d.pulse[0] = value(false);
                d.pulseCount = 1;
                if (next('(')) {
                    d.pulse[1] = value(false);
                    d.pulseCount = 2;
                }
                if (d.kind == DelayKind::PathPulsePercent)
                    for (std::uint8_t i = 0; i < d.pulseCount; ++i)
                        for (const auto& m : d.pulse[i].members)
                            if (m && *m > 100.0)
                                fail(d.pulse[i].at,
                                     "a PATHPULSEPERCENT value above 100 (IEEE 1497-2001 5.4.15)");
                c.items.emplace_back(std::move(d));
            } else {
                fail(at, "expected ABSOLUTE, INCREMENT, PATHPULSE or PATHPULSEPERCENT");
            }
            expect(')');
        }
        if (!any) fail(here(), "expected a delay type");
    }
    Delay delayDefinition() {
        Delay d;
        skip();
        d.at = here();
        const auto k = peekKeyword();
        expect('(');
        word();
        if (same(k, "COND")) {
            d.condition = PathCondition::Cond;
            d.cond = condition();
            ioPath(d);
        } else if (same(k, "CONDELSE")) {
            d.condition = PathCondition::CondElse;
            ioPath(d);
        } else if (same(k, "IOPATH")) {
            ioPathBody(d);
        } else if (same(k, "PORT")) {
            d.kind = DelayKind::Port;
            d.to = port();
            d.values = delayValues(12);
        } else if (same(k, "INTERCONNECT")) {
            d.kind = DelayKind::Interconnect;
            d.from.port = port();
            d.to = port();
            d.values = delayValues(12);
        } else if (same(k, "NETDELAY")) {
            d.kind = DelayKind::NetDelay;
            d.to = port();
            d.values = delayValues(12);
        } else if (same(k, "DEVICE")) {
            d.kind = DelayKind::Device;
            d.ports = !next('(');
            if (d.ports) d.to = port();
            d.values = delayValues(12);
        } else {
            fail(d.at, "expected a delay definition");
        }
        expect(')');
        return d;
    }
    void ioPath(Delay& d) {
        skip();
        if (!same(peekKeyword(), "IOPATH")) fail(here(), "expected (IOPATH");
        expect('(');
        word();
        ioPathBody(d);
        expect(')');
    }
    void ioPathBody(Delay& d) {
        d.kind = DelayKind::IoPath;
        d.from = portSpec();
        d.to = port();
        while (same(peekKeyword(), "RETAIN")) {
            expect('(');
            word();
            delayValues(3);
            expect(')');
            d.retain = true;
        }
        d.values = delayValues(12);
    }

    CheckPort checkPort() {
        CheckPort p;
        if (same(peekKeyword(), "COND")) {
            expect('(');
            word();
            p.cond = checkCondition();
            p.spec = portSpec();
            expect(')');
            return p;
        }
        p.spec = portSpec();
        return p;
    }
    void checks(Cell& c) {
        bool any = false;
        while (next('(')) {
            any = true;
            Check t;
            t.at = here();
            const auto k = peekKeyword();
            expect('(');
            word();
            struct Shape {
                std::string_view name;
                CheckKind kind;
                bool two;      ///< Two ports.
                int limits;    ///< 1 or 2.
                bool signed_;  ///< rvalue, not value.
                bool conds;    ///< SCOND and CCOND allowed.
            };
            static constexpr Shape shapes[] = {
                {"SETUP", CheckKind::Setup, true, 1, false, false},
                {"HOLD", CheckKind::Hold, true, 1, false, false},
                {"SETUPHOLD", CheckKind::SetupHold, true, 2, true, true},
                {"RECOVERY", CheckKind::Recovery, true, 1, false, false},
                {"REMOVAL", CheckKind::Removal, true, 1, false, false},
                {"RECREM", CheckKind::RecRem, true, 2, true, true},
                {"SKEW", CheckKind::Skew, true, 1, true, false},
                {"BIDIRECTSKEW", CheckKind::BidirectSkew, true, 2, false, false},
                {"WIDTH", CheckKind::Width, false, 1, false, false},
                {"PERIOD", CheckKind::Period, false, 1, false, false},
                {"NOCHANGE", CheckKind::NoChange, true, 2, true, false},
            };
            const Shape* shape = nullptr;
            for (const auto& s : shapes)
                if (same(k, s.name)) shape = &s;
            if (shape == nullptr) fail(t.at, "expected a timing check");
            t.kind = shape->kind;
            t.first = checkPort();
            if (shape->two) t.second = checkPort();
            t.count = static_cast<std::uint8_t>(shape->limits);
            for (int i = 0; i < shape->limits; ++i)
                t.limits[static_cast<std::size_t>(i)] = value(shape->signed_);
            if (shape->conds) {
                if (same(peekKeyword(), "SCOND")) {
                    expect('(');
                    word();
                    t.scond = checkCondition();
                    expect(')');
                }
                if (same(peekKeyword(), "CCOND")) {
                    expect('(');
                    word();
                    t.ccond = checkCondition();
                    expect(')');
                }
                if ((t.scond || t.ccond) && (t.first.cond || (t.second && t.second->cond)))
                    fail(t.at, "SCOND and CCOND come with ports that have no COND");
            }
            c.items.emplace_back(std::move(t));
            expect(')');
        }
        if (!any) fail(here(), "expected a timing check");
    }

    void labels(Cell& c) {
        bool any = false;
        while (next('(')) {
            any = true;
            const auto at = here();
            const auto k = peekKeyword();
            if (!same(k, "ABSOLUTE") && !same(k, "INCREMENT"))
                fail(at, "expected ABSOLUTE or INCREMENT");
            expect('(');
            word();
            bool one = false;
            while (next('(')) {
                one = true;
                Label l;
                l.increment = same(k, "INCREMENT");
                skip();
                l.at = here();
                expect('(');
                skip();
                l.name = identifier();
                delayValues(12);
                expect(')');
                c.items.emplace_back(std::move(l));
            }
            if (!one) fail(here(), "expected a label");
            expect(')');
        }
        if (!any) fail(here(), "expected ABSOLUTE or INCREMENT");
    }

    /// TIMINGENV (1497 5.7): read for its syntax, then ignored (32.3).
    void environment() {
        bool any = false;
        while (next('(')) {
            any = true;
            const auto at = here();
            const auto k = peekKeyword();
            expect('(');
            word();
            if (same(k, "PATHCONSTRAINT")) {
                if (same(peekKeyword(), "NAME")) {
                    expect('(');
                    word();
                    if (next('"')) qstring();
                    expect(')');
                }
                port();
                port();
                while (!next('('))
                    port();
                value(true);
                value(true);
            } else if (same(k, "PERIODCONSTRAINT")) {
                port();
                value(false);
                if (same(peekKeyword(), "EXCEPTION")) {
                    expect('(');
                    word();
                    bool one = false;
                    while (same(peekKeyword(), "INSTANCE")) {
                        one = true;
                        expect('(');
                        word();
                        if (!accept('*') && !next(')')) hierarchical();
                        expect(')');
                    }
                    if (!one) fail(here(), "expected (INSTANCE");
                    expect(')');
                }
            } else if (same(k, "SUM") || same(k, "DIFF")) {
                const bool sum = same(k, "SUM");
                int paths = 0;
                while (next('(') && !startsValue()) {
                    expect('(');
                    port();
                    port();
                    expect(')');
                    ++paths;
                }
                if (paths < 2) fail(here(), "expected two constraint paths");
                if (!sum && paths != 2) fail(here(), "DIFF takes two constraint paths");
                value(sum);
                if (next('(')) value(sum);
            } else if (same(k, "SKEWCONSTRAINT")) {
                portSpec();
                value(false);
            } else if (same(k, "ARRIVAL") || same(k, "DEPARTURE")) {
                if (next('(')) portSpec();
                port();
                for (int i = 0; i < 4; ++i)
                    value(true);
            } else if (same(k, "SLACK")) {
                port();
                for (int i = 0; i < 4; ++i)
                    value(true);
                if (startsNumber()) number(false);
            } else if (same(k, "WAVEFORM")) {
                port();
                number(false);
                const auto first = peekEdgeWord();
                if (first != "posedge" && first != "negedge") fail(here(), "expected an edge pair");
                while (next('(')) {
                    for (int half = 0; half < 2; ++half) {
                        const auto e = peekEdgeWord();
                        const bool want = (half == 0) == (first == "posedge");
                        if (e != (want ? "posedge" : "negedge"))
                            fail(here(), "an edge pair alternates posedge and negedge");
                        expect('(');
                        word();
                        number(true);
                        if (startsNumber()) number(true);
                        expect(')');
                    }
                }
            } else {
                fail(at, "expected a timing environment entry");
            }
            expect(')');
        }
        if (!any) fail(here(), "expected a timing environment entry");
    }
    bool startsValue() {
        const auto m = mark();
        bool v = false;
        if (accept('(')) v = next(')') || startsNumber() || next(':');
        reset(m);
        return v;
    }
    std::string peekEdgeWord() {
        auto w = peekKeyword();
        for (auto& c : w)
            c = lower(c);
        return w;
    }
};

}  // namespace

ReadResult read(std::string_view text) noexcept {
    ReadResult result;
    try {
        Reader reader(text);
        result.file = reader.file();
        return result;
    } catch (const Failure& failure) {
        result.file.reset();
        result.at = failure.at;
        try {
            result.error = failure.text;
            return result;
        } catch (...) {
            result.at = {};  // copying the text ran out of memory
        }
    } catch (...) {
        // Out of memory, bad_alloc or length_error: the reader throws
        // nothing else besides its failures.
        result.file.reset();
    }
    try {
        result.error = "out of memory";
    } catch (...) {
        result.error.clear();  // not reached: small strings hold the text
    }
    return result;
}

}  // namespace kirimasim::kernel::sdf
