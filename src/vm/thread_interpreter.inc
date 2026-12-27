// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// Private Interpreter methods: the threads of a run and their frames for VPI
// (IEEE 1800-2023 37.43, 37.44, 38.36.1; VPI_SPEC.md, "Threads and frames").
// Until an application asks for one, nothing here runs. From then on the VM
// executes everything and notes each scope that begins and ends.

/// The rows of the object model by the instructions of the bodies.
struct ThreadRows {
    struct Body {
        std::uint32_t scope = sir::kNone;    ///< Its procedure or routine.
        std::uint32_t first = sir::kNone;    ///< Its outermost statement.
        std::uint32_t control = sir::kNone;  ///< The event control that is its triggers.
        /// By block, the statement from an instruction on.
        std::vector<std::vector<std::pair<std::uint32_t, std::uint32_t>>> statements;
    };
    std::vector<Body> bodies;
    std::map<const sir::Instr*, std::uint32_t> calls;
    std::vector<bool> blocks;  ///< The rows that are scopes in a body.
    /// The automatic variables of each scope.
    std::map<std::uint32_t, std::vector<std::uint32_t>> automatics;
    std::map<std::uint64_t, Frame*> threads;
};
std::unique_ptr<ThreadRows> threadRows_;
std::uint64_t lastThread_ = 0;  ///< Of threads and frames.
/// The instruction at which the running thread is while an application may
/// look at it, and the statement when it is known to be that one.
struct Position {
    const Frame* frame = nullptr;
    BodyId body{0};
    const sir::Instr* in = nullptr;
    std::uint32_t row = sir::kNone;
};
Position position_;
/// The instruction of a call by a method's own name, of which `call` gets a copy.
const sir::Instr* calling_ = nullptr;
struct At {
    Interpreter& vm;
    Position before;
    At(Interpreter& interpreter, Position now)
        : vm(interpreter), before(std::exchange(interpreter.position_, now)) {}
    ~At() { vm.position_ = before; }
    At(const At&) = delete;
    At& operator=(const At&) = delete;
};
Position here(const Frame& f, const sir::Instr& in, std::uint32_t row = sir::kNone) const {
    return {&f, act_.body, &in, row};
}

/// The threads that wait for an event.
std::vector<std::uint64_t> threadsWaiting(kernel::EventId event) {
    watchThreads();
    std::vector<std::uint64_t> threads;
    for (const auto process : sched_.waitingFor(event))
        for (const auto& [number, frame] : threadRows_->threads)
            if (frame->kernelId == process) threads.push_back(number);
    return threads;
}

/// The instruction of a call, of which `site` may be a copy.
const sir::Instr* takeCall(const sir::Instr& site) {
    const auto* in = std::exchange(calling_, nullptr);
    return in != nullptr ? in : &site;
}

BodyId bodyAt(const sir::Owner& body) const {
    return body.kind == sir::Owner::Kind::Process ? bodyOfProcess(body.asProcess())
                                                  : bodyOf(body.asSubroutine());
}
const sir::Instr& instrAt(const sir::ModelPlace& place) const {
    return bodyBlocks(bodyAt(place.body))[place.block.index()].instrs[place.instr];
}
bool isThread(const Frame& f) const {
    return d_.process(f.process).parent.kind != sir::Owner::Kind::None ||
           threadRows_->bodies[bodyOfProcess(f.process).index()].scope != sir::kNone;
}
/// A final procedure, whose thread is there from its execution on.
bool isFinal(const Frame& f) const { return d_.process(f.process).kind == sir::ProcessKind::Final; }
/// Whether a row is another one or in it.
bool rowIn(std::uint32_t row, std::uint32_t scope) const {
    while (row != sir::kNone && row != scope)
        row = d_.objectModel[row].scope;
    return row == scope;
}

void watchThreads() {
    if (threadRows_) return;
    threadRows_ = std::make_unique<ThreadRows>();
    auto& rows = *threadRows_;
    rows.bodies.resize(info_.size());
    rows.blocks.resize(d_.objectModel.size());
    const auto mark = [&](const sir::ModelPlace& place, std::uint32_t row) {
        auto& blocks = rows.bodies[bodyAt(place.body).index()].statements;
        if (blocks.empty()) blocks.resize(bodyBlocks(bodyAt(place.body)).size());
        blocks[place.block.index()].emplace_back(place.instr, row);
    };
    // Where a statement goes on is after all that began there, and a
    // statement before those in it.
    std::map<const sir::Instr*, std::map<std::uint32_t, std::array<bool, 3>>> scopes;
    // The statement that has another in it. One that disables a block only
    // names it.
    std::vector<std::uint32_t> around(d_.objectModel.size(), sir::kNone);
    for (const auto& execution : d_.modelExecutions)
        if (const auto& row = d_.objectModel[execution.row];
            !execution.places.empty() && row.type != vpiDisable)
            for (const auto& link : row.links)
                for (const auto one : link.rows)
                    around[one] = execution.row;
    const auto within = [&](std::uint32_t row, sir::Owner body) {
        return around[row] != sir::kNone &&
               std::ranges::contains(executionOf(around[row]).places, bodyAt(body),
                                     [&](const auto& place) { return bodyAt(place.body); });
    };
    for (const auto& execution : d_.modelExecutions) {
        const auto r = execution.row;
        const auto type = d_.objectModel[r].type;
        if (!execution.homes.empty()) rows.automatics[d_.objectModel[r].scope].push_back(r);
        for (const auto& place : execution.places) {
            auto& body = rows.bodies[bodyAt(place.body).index()];
            if (body.first == sir::kNone && !within(r, place.body)) body.first = r;
            if (place.instr == sir::ModelPlace::kStart)
                body.control = r;
            else
                mark(place, r);
        }
        for (const auto& place : execution.calls)
            rows.calls[&instrAt(place)] = r;
        const bool routine = type == vpiTask || type == vpiFunction;
        if (routine || type == vpiInitial || type == vpiAlways || type == vpiFinal)
            for (const auto& place : execution.begins)
                rows.bodies[bodyAt(place.body).index()].scope = r;
        else if (!execution.begins.empty()) {
            rows.blocks[r] = true;
            for (const auto& place : execution.places)
                scopes[&instrAt(place)][r][std::size_t(ScopeMark::Start)] = true;
            for (const auto& place : execution.ends)
                scopes[&instrAt(place)][r][std::size_t(ScopeMark::End)] = true;
        }
        if (routine || rows.blocks[r])
            for (const auto& place : execution.begins)
                scopes[&instrAt(place)][r][std::size_t(ScopeMark::Begin)] = true;
    }
    for (const auto& execution : d_.modelExecutions)
        for (const auto& place : execution.resumes)
            mark(place, execution.row);
    for (auto& body : rows.bodies)
        for (auto& block : body.statements)
            std::ranges::stable_sort(block, {}, &std::pair<std::uint32_t, std::uint32_t>::first);
    for (std::uint32_t body = 0; body < info_.size(); ++body)
        for (std::uint32_t b = 0; b < info_[body].size(); ++b)
            for (std::size_t k = 0; k < info_[body][b].size(); ++k) {
                const auto& in = bodyBlocks(BodyId{body})[b].instrs[k];
                const auto& words = scalarBlocks_[body][b];
                const auto known = scopes.find(&in);
                // A function that gives back what it gets has a frame too.
                const bool shortened =
                    in.op == Op::Call && std::ranges::any_of(words, [&](const auto& word) {
                        return word.source == &in && word.op == ScalarOp::IdentityCall;
                    });
                const auto& starts = rows.bodies[body].statements;
                const bool statement =
                    !starts.empty() &&
                    std::ranges::binary_search(starts[b], static_cast<std::uint32_t>(k), {},
                                               &std::pair<std::uint32_t, std::uint32_t>::first);
                if (known == scopes.end() && !shortened && !statement) continue;
                auto& entry = watchInstruction(BodyId{body}, b, k);
                entry.kept = true;
                if (known != scopes.end()) entry.scopes = inOrder(known->second);
            }
    if (!std::exchange(interpretsAll_, true))
        for (auto& f : frames_)
            interpretFrame(f);
    for (auto& f : frames_) {
        if (f.finished || f.released || isFinal(f) || !isThread(f)) continue;
        rows.threads.emplace(f.thread, &f);
        noteFrames(f);
    }
}
/// What happens to scopes at one instruction, in the order of execution: those
/// that began earlier end, the innermost first; then each that begins, and
/// ends when it holds nothing that takes an instruction, with those in it.
std::vector<std::pair<std::uint32_t, ScopeMark>>
inOrder(const std::map<std::uint32_t, std::array<bool, 3>>& marks) const {
    std::vector<std::pair<std::uint32_t, ScopeMark>> order;
    const auto begins = [](const std::array<bool, 3>& at) { return at[0] || at[1]; };
    for (auto it = marks.rbegin(); it != marks.rend(); ++it)
        if (!begins(it->second)) order.emplace_back(it->first, ScopeMark::End);
    std::vector<std::uint32_t> open;
    for (const auto& [row, at] : marks) {
        if (!begins(at)) continue;
        for (; !open.empty() && !rowIn(row, open.back()); open.pop_back())
            order.emplace_back(open.back(), ScopeMark::End);
        if (at[0]) order.emplace_back(row, ScopeMark::Start);
        if (at[1]) order.emplace_back(row, ScopeMark::Begin);
        if (at[2]) open.push_back(row);
    }
    for (; !open.empty(); open.pop_back())
        order.emplace_back(open.back(), ScopeMark::End);
    return order;
}

/// The statement that executes at an instruction of a body.
std::uint32_t statementAt(BodyId body, const sir::Instr* in) const {
    const auto& blocks = threadRows_->bodies[body.index()].statements;
    for (std::size_t b = 0; b < blocks.size(); ++b) {
        const auto& instrs = bodyBlocks(body)[b].instrs;
        if (instrs.empty() || std::less<>{}(in, &instrs.front()) ||
            std::less<>{}(&instrs.back(), in))
            continue;
        const auto at = static_cast<std::uint32_t>(in - instrs.data());
        const auto after = std::ranges::upper_bound(
            blocks[b], at, {}, &std::pair<std::uint32_t, std::uint32_t>::first);
        return after == blocks[b].begin() ? sir::kNone : std::prev(after)->second;
    }
    return sir::kNone;
}
/// The instruction after which an activation goes on at a block: the one wait
/// or call of a task that names it.
const sir::Instr* waitBefore(BodyId body, sir::BlockId resume) const {
    for (const auto& block : bodyBlocks(body)) {
        if (block.instrs.empty()) continue;
        const auto& in = block.instrs.back();
        if (in.op != Op::Br && in.op != Op::BrIf && !in.operands.empty() &&
            in.operands.back().kind == Operand::Kind::Block &&
            in.operands.back().asBlock() == resume)
            return &in;
    }
    return nullptr;
}
/// The instruction of a call in its body, of which the site may be a copy with
/// the method that it reached.
const sir::Instr* callIn(BodyId body, const sir::Instr* site) const {
    if (site == nullptr) return nullptr;
    for (const auto& block : bodyBlocks(body))
        for (const auto& in : block.instrs)
            if (&in == site ||
                (in.result == site->result && in.loc.file == site->loc.file &&
                 in.loc.line == site->loc.line && in.loc.column == site->loc.column &&
                 in.operands.size() == site->operands.size() && threadRows_->calls.contains(&in)))
                return &in;
    return nullptr;
}

/// Finds out the frames of a thread from where it stands.
void noteFrames(Frame& f) {
    f.records.clear();
    const auto& rows = *threadRows_;
    const auto process = bodyOfProcess(f.process);
    const bool runs = &f == running_;
    if (!f.begun && !runs) {
        // It waits at its first event control, or has not executed yet.
        f.begun = f.kernelId != kernel::kNone && threadsStarted_ &&
                  (rows.bodies[process.index()].control != sir::kNone || f.block.index() != 0 ||
                   !f.calls.empty());
        f.noted = true;
        if (!f.begun) return;
    }
    if (runs && position_.frame != &f) return;  // Not known until it goes on.
    f.begun = f.noted = true;
    struct Activation {
        BodyId body;
        VarsId vars;
        std::uint32_t calls, sync;
        const sir::Instr* at;  ///< Where it stands.
    };
    std::vector<Activation> held;
    const auto stands = [&](BodyId body, sir::BlockId resume) {
        return resume.index() == 0 ? nullptr : waitBefore(body, resume);
    };
    held.push_back({process, f.varsId, 0, 0, stands(process, f.block)});
    for (std::uint32_t i = 0; i < f.calls.size(); ++i)
        held.push_back({f.calls[i].body, f.calls[i].varsId, i + 1, 0,
                        stands(f.calls[i].body, f.calls[i].block)});
    for (std::uint32_t i = 0; runs && i < f.syncCalls.size(); ++i) {
        const auto& call = f.syncCalls[i];
        held.back().at = callIn(held.back().body, call.site);
        held.push_back(
            {call.body, call.varsId, static_cast<std::uint32_t>(f.calls.size()), i + 1, nullptr});
    }
    if (runs) held.back().at = position_.in;
    const sir::Instr* site = nullptr;
    for (std::size_t i = 0; i < held.size(); ++i) {
        const auto& one = held[i];
        const auto& body = rows.bodies[one.body.index()];
        const auto scopes = f.records.empty() ? 0 : f.records.back().scopes;
        const auto note = [&](std::uint32_t row, bool block, std::uint32_t kept) {
            f.records.push_back({++lastThread_, row, one.vars, one.body, one.calls, one.sync, kept,
                                 block, true, block ? nullptr : site, one.at});
        };
        if (body.scope != sir::kNone) note(body.scope, false, scopes);
        const bool exact = runs && i + 1 == held.size() && position_.row != sir::kNone;
        const auto statement = exact               ? position_.row
                               : one.at == nullptr ? body.control
                                                   : statementAt(one.body, one.at);
        std::vector<std::uint32_t> around;
        for (auto row = statement; row != sir::kNone && row != body.scope;
             row = d_.objectModel[row].scope)
            if (rows.blocks[row] && !(exact && row == statement) &&
                std::ranges::any_of(executionOf(row).places, [&](const auto& place) {
                    return bodyAt(place.body) == one.body;
                }))
                around.push_back(row);
        for (; !around.empty(); around.pop_back()) {
            auto kept = f.records.empty() ? 0 : f.records.back().scopes;
            const auto& enter = instrAt(executionOf(around.back()).places.front());
            if (enter.op == Op::ScopeEnter)
                for (std::uint32_t k = 0; k < f.scopes.size(); ++k)
                    if (f.scopes[k].scope == enter.operands[0].id) kept = k + 1;
            note(around.back(), true, kept);
        }
        site = one.at;
    }
}

/// A new thread: a procedure at the start of the simulation, or a branch of a
/// fork when the fork executes.
void threadCreated(Frame& f) {
    if (!isThread(f)) return;
    threadRows_->threads.emplace(f.thread, &f);
    f.noted = true;
    vpi_.atThread(kernel::VpiThreadEvent::Created, f.thread, 0);
}
/// The frame of a procedure begins with its execution.
void beginThread(Frame& f) {
    f.begun = true;
    const auto body = bodyOfProcess(f.process);
    const auto scope = threadRows_->bodies[body.index()].scope;
    if (scope == sir::kNone) return;
    f.records.push_back({++lastThread_, scope, f.varsId, body, 0, 0, 0, false, true, nullptr});
    tellFrame(kernel::VpiThreadEvent::FrameBegins, f, f.records.back().id);
}
/// A thread executes for the first time, or goes on.
[[gnu::noinline, gnu::cold]] std::optional<kernel::Status> enterThread(Frame& f) {
    if (!isThread(f)) return std::nullopt;
    const auto body = f.calls.empty() ? bodyOfProcess(f.process) : f.calls.back().body;
    const auto resume = f.calls.empty() ? f.block : f.calls.back().block;
    const At at(*this, {&f, body, waitBefore(body, resume),
                        resume.index() == 0 ? threadRows_->bodies[body.index()].control
                                            : std::uint32_t{sir::kNone}});
    if (isFinal(f)) threadCreated(f);
    if (!f.noted) noteFrames(f);
    if (f.begun)
        vpi_.atThread(kernel::VpiThreadEvent::Entered, f.thread, 0);
    else
        beginThread(f);
    if (sched_.ending()) return kernel::Status::Stop;
    return std::nullopt;
}
/// The procedures that first wait at their list of triggers are there from the
/// start, before any other executes.
bool threadsStarted_ = false;
void startThreads() {
    threadsStarted_ = true;
    if (!threadRows_) return;
    for (auto& f : frames_)
        if (!f.finished && !f.released && isThread(f) && !f.begun && f.noted &&
            threadRows_->bodies[bodyOfProcess(f.process).index()].control != sir::kNone) {
            const At at(*this, {&f, bodyOfProcess(f.process), nullptr,
                                threadRows_->bodies[bodyOfProcess(f.process).index()].control});
            beginThread(f);
            if (sched_.ending()) return;
        }
}
/// A routine is about to execute its body.
[[gnu::noinline, gnu::cold]] void enterRoutine(Frame& f, BodyId body, VarsId vars,
                                               const sir::Instr* site) {
    if (&f != running_ || f.finished || !f.noted || !isThread(f)) return;
    const auto scope = threadRows_->bodies[body.index()].scope;
    if (scope == sir::kNone) return;
    f.records.push_back({++lastThread_, scope, vars, body,
                         static_cast<std::uint32_t>(f.calls.size()),
                         static_cast<std::uint32_t>(f.syncCalls.size()),
                         static_cast<std::uint32_t>(f.scopes.size()), false, false, site});
}
/// Ends the frames of a thread that are deeper than these numbers of calls of
/// tasks, of calls and of scopes that a disable can end.
[[gnu::noinline, gnu::cold]] void endFrames(Frame& f, std::size_t calls, std::size_t sync,
                                            std::size_t scopes) {
    if (!f.noted) return;
    while (!f.records.empty()) {
        const auto& last = f.records.back();
        if (last.calls < calls ||
            (last.calls == calls && last.sync <= sync && last.scopes <= scopes))
            return;
        endFrame(f);
    }
}
/// The frame that begins or ends now: no statement of it executes.
std::uint64_t edge_ = 0;
void tellFrame(kernel::VpiThreadEvent event, const Frame& f, std::uint64_t id) {
    const auto outer = std::exchange(edge_, id);
    vpi_.atThread(event, f.thread, id);
    edge_ = outer;
}
void endFrame(Frame& f) {
    const auto id = f.records.back().id;
    if (!sched_.ending()) tellFrame(kernel::VpiThreadEvent::FrameEnds, f, id);
    f.records.pop_back();
}
/// A routine has executed its body, and its variables are still there.
[[gnu::noinline, gnu::cold]] bool leaveRoutine(Frame& f) {
    const At at(*this, {});
    if (!f.syncCalls.empty())
        endFrames(f, f.calls.size(), f.syncCalls.size() - 1, SIZE_MAX);
    else
        endFrames(f, f.calls.size() - 1, SIZE_MAX, SIZE_MAX);
    return !sched_.ending();
}
/// The frames of a thread end, and then the thread.
[[gnu::noinline, gnu::cold]] void endThread(Frame& f) {
    if (!isThread(f)) return;
    std::optional<At> at;
    if (&f == running_) at.emplace(*this, Position{});
    while (!f.records.empty())
        endFrame(f);
    if (!sched_.ending()) vpi_.atThread(kernel::VpiThreadEvent::Ends, f.thread, 0);
    threadRows_->threads.erase(f.thread);
}
/// A block of the running thread starts, has initialized its declarations or
/// ends, or a routine has initialized its own.
void scopeAt(Frame& f, std::uint32_t row, ScopeMark mark, const sir::Instr& in) {
    if (&f != running_ || f.finished || !f.noted || !isThread(f)) return;
    if (mark == ScopeMark::Start) {
        // A loop starts its next iteration in the scope that it has.
        for (auto at = f.records.rbegin(); at != f.records.rend() && at->calls == f.calls.size() &&
                                           at->sync == f.syncCalls.size();
             ++at)
            if (at->scope == row) return;
        f.records.push_back(
            {++lastThread_, row, act_.varsId, act_.body, static_cast<std::uint32_t>(f.calls.size()),
             static_cast<std::uint32_t>(f.syncCalls.size()),
             static_cast<std::uint32_t>(f.scopes.size()) + (in.op == Op::ScopeEnter ? 1U : 0U),
             true, false, nullptr});
        return;
    }
    if (f.records.empty() || f.records.back().scope != row) return;
    if (mark == ScopeMark::End) return endFrame(f);
    if (std::exchange(f.records.back().begun, true)) return;
    tellFrame(kernel::VpiThreadEvent::FrameBegins, f, f.records.back().id);
}

// What an application asks for.
Frame* threadOf(std::uint64_t id) const {
    if (!threadRows_) return nullptr;
    const auto found = threadRows_->threads.find(id);
    return found == threadRows_->threads.end() || found->second->finished ? nullptr : found->second;
}
std::uint64_t runningThread() const {
    return threadRows_ && running_ != nullptr && !running_->finished && isThread(*running_)
               ? running_->thread
               : 0;
}
std::vector<std::uint64_t> threadsUnder(std::uint64_t parent) const {
    std::vector<std::uint64_t> made;
    for (const auto& [id, f] : threadRows_->threads)
        if (!f->finished && (parent == 0 || (f->parent != nullptr && f->parent->thread == parent)))
            made.push_back(id);
    return made;
}
std::optional<kernel::VpiThreadView> threadView(std::uint64_t id) {
    auto* f = threadOf(id);
    if (f == nullptr) return std::nullopt;
    if (!f->noted) noteFrames(*f);
    kernel::VpiThreadView view;
    if (f->parent != nullptr && threadOf(f->parent->thread) != nullptr)
        view.parent = f->parent->thread;
    view.origin = threadRows_->bodies[bodyOfProcess(f->process).index()].first;
    view.active = f == running_;
    view.known = f->noted;
    for (const auto& record : f->records)
        view.frames.push_back(record.id);
    return view;
}
std::optional<kernel::VpiFrameView> frameView(std::uint64_t thread, std::uint64_t id) const {
    const auto* f = threadOf(thread);
    if (f == nullptr) return std::nullopt;
    const auto record = std::ranges::find(f->records, id, &Frame::Record::id);
    if (record == f->records.end()) return std::nullopt;
    kernel::VpiFrameView view;
    view.scope = record->scope;
    if (const auto held = threadRows_->automatics.find(record->scope);
        held != threadRows_->automatics.end())
        for (const auto row : held->second)
            if (std::ranges::any_of(executionOf(row).homes, [&](const auto& home) {
                    return bodyAt(home.body) == record->body;
                }))
                view.automatics.push_back(row);
    const auto called = [&](const Frame::Record& of) {
        const auto call = threadRows_->calls.find(of.site);
        return call == threadRows_->calls.end() ? std::uint32_t{sir::kNone} : call->second;
    };
    view.origin = record->block ? record->scope
                  : record == f->records.begin() && record->site == nullptr
                      ? d_.objectModel[record->scope].scope
                      : called(*record);
    if (id == edge_) {
        if (record->block) view.statement = record->scope;
        return view;
    }
    if (const auto next = std::next(record); next != f->records.end()) {
        view.statement = next->block             ? next->scope
                         : next->site == nullptr ? std::uint32_t{sir::kNone}
                                                 : statementAt(record->body, next->site);
        return view;
    }
    // The innermost: the statement that the thread executes or waits in.
    if (f == running_ && position_.frame == f) {
        if (position_.body == record->body)
            view.statement = position_.row != sir::kNone ? position_.row
                             : position_.in != nullptr   ? statementAt(record->body, position_.in)
                                                         : std::uint32_t{sir::kNone};
    } else if (f != running_) {
        const auto body = f->calls.empty() ? bodyOfProcess(f->process) : f->calls.back().body;
        const auto resume = f->calls.empty() ? f->block : f->calls.back().block;
        if (body == record->body) {
            const auto* wait = resume.index() == 0 ? nullptr : waitBefore(body, resume);
            view.statement = wait != nullptr ? statementAt(body, wait)
                                             : threadRows_->bodies[body.index()].control;
        }
    } else if (record->at != nullptr)
        view.statement = statementAt(record->body, record->at);
    else
        view.known = false;
    return view;
}
/// A variable of a type, without its place.
kernel::VpiVariableView storageView(const sir::Type& type, std::span<const sir::ArrayDim> dims,
                                    bool readonly) {
    kernel::VpiVariableView view;
    view.type = foreignType(type);
    view.kind = managedKind(type);
    view.elements = containerElements(type);
    for (const auto& dim : dims)
        view.dimensions.emplace_back(dim.left, dim.right);
    auto& b = view.binding;
    b.writable = !readonly &&
                 (view.kind == 0 || type.kind == sir::TypeKind::String || sir::isContainer(type));
    // Text, handles and events are words of the VM.
    b.rootWidth = b.slot.width = view.kind != 0 ? 64 : view.type.width;
    b.owner = this;
    return view;
}
/// The storage of an automatic variable of a frame.
std::optional<kernel::VpiVariableView> variableView(std::uint64_t thread, std::uint64_t id,
                                                    std::uint32_t row) {
    const auto* f = threadOf(thread);
    if (f == nullptr) return std::nullopt;
    const auto record = std::ranges::find(f->records, id, &Frame::Record::id);
    if (record == f->records.end()) return std::nullopt;
    const auto& homes = executionOf(row).homes;
    const auto home = std::ranges::find_if(
        homes, [&](const auto& at) { return bodyAt(at.body) == record->body; });
    kernel::VpiVariableView view;
    if (home == homes.end()) return view;  // One without a place.
    const auto& variable = bodyFrame(record->body)[home->variable.index()];
    const bool reference = variable.type.kind == sir::TypeKind::Ref;
    view =
        storageView(reference ? variable.target : variable.type, variable.dims, variable.readonly);
    auto& b = view.binding;
    b.write = &writeForeignBinding;
    b.sameActivation = &sameForeignActivation;
    if (!reference) {
        b.read = &readFrameVariable;
        b.first = std::uint64_t{record->vars.index()} << 32U | home->variable.index();
        b.generation = varSets_[record->vars.index()].referenceGeneration;
        return view;
    }
    // A ref argument is what it refers to, which may be anywhere.
    W4 r{};
    if (framePlace(record->body, record->vars, home->variable).read({&r, 1}) !=
            kernel::ActivationError::None ||
        isHeapRef(r)) {
        b = {};
        return view;
    }
    // `const ref` is a matter of the reference (13.5.2).
    b.writable = b.writable && !readonlyRef(r);
    if (isFrameRef(r)) {
        b.read = &readForeignBinding;
        b.first = r.a;
        b.second = r.b;
        b.generation = isScopedRef(r) ? 0 : detail::OrdinaryReference::generation(r);
        return view;
    }
    const bool writable = b.writable;
    b = {};
    b.isSlot = view.kind == 0;
    b.writable = writable;
    b.rootWidth = foreignType(d_.slot(refSlot(r)).type).width;
    b.slot = {kernelSlot(refSlot(r)), refElem(r), 0, view.type.width};
    return view;
}
/// What a dynamic array, a queue or an associative array holds, down to
/// elements that are no such arrays (SIR_SPEC.md 5.8).
std::vector<kernel::VpiElements> containerElements(sir::Type type) const {
    std::vector<kernel::VpiElements> levels;
    while (sir::isContainer(type)) {
        const auto& row = d_.types[type.detail.index()];
        auto& level = levels.emplace_back();
        level.kind = managedKind(row.value);
        level.type = foreignType(row.value);
        if (row.fixedRow) {
            level.type = foreignType(row.fixedRow->leaf);
            for (const auto& [left, right] : row.fixedRow->dims)
                level.dimensions.emplace_back(left, right);
            if (level.dimensions.empty())
                level.dimensions.emplace_back(row.fixedRow->left, row.fixedRow->right);
        }
        level.associative = row.kind == sir::TypeEntryKind::Assoc;
        // Only a number or a string is an index that VPI can say.
        const auto part = level.associative ? row.keyParts.front() : sir::voidType();
        if (row.keyParts.size() == 1 &&
            (sir::isIntegral(part) || part.kind == sir::TypeKind::String))
            level.key = foreignType(part);
        type = row.value;
    }
    return levels;
}
/// The VPI type of a variable that is a handle, or 0.
static int managedKind(const sir::Type& type) {
    return sir::isContainer(type)                         ? vpiArrayVar
           : type.kind == sir::TypeKind::String           ? vpiStringVar
           : type.kind == sir::TypeKind::Event            ? vpiNamedEvent
           : type.kind == sir::TypeKind::Class            ? vpiClassVar
           : type.kind == sir::TypeKind::VirtualInterface ? vpiVirtualInterfaceVar
           : type.kind == sir::TypeKind::Chandle          ? vpiChandleVar
                                                          : 0;
}
kernel::VpiThreads vpiThreads() {
    return {
        .owner = this,
        .watch = [](void* vm) { static_cast<Interpreter*>(vm)->watchThreads(); },
        .running = [](void* vm) { return static_cast<const Interpreter*>(vm)->runningThread(); },
        .threads =
            [](void* vm, std::uint64_t parent) {
                return static_cast<const Interpreter*>(vm)->threadsUnder(parent);
            },
        .thread = [](void* vm,
                     std::uint64_t id) { return static_cast<Interpreter*>(vm)->threadView(id); },
        .frame =
            [](void* vm, std::uint64_t thread, std::uint64_t frame) {
                return static_cast<const Interpreter*>(vm)->frameView(thread, frame);
            },
        .variable =
            [](void* vm, std::uint64_t thread, std::uint64_t frame, std::uint32_t row) {
                return static_cast<Interpreter*>(vm)->variableView(thread, frame, row);
            },
        .waiting =
            [](void* vm, kernel::EventId event) {
                return static_cast<Interpreter*>(vm)->threadsWaiting(event);
            }};
}
