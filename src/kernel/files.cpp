// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/kernel/files.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "kirimasim/kernel/scan.h"

namespace kirimasim::kernel {

namespace {

// Native positions are 64-bit even on targets with a 32-bit long.
std::int64_t filePosition(std::FILE* file) {
#ifdef _WIN32
    return _ftelli64(file);
#else
    return ::ftello(file);
#endif
}
int positionFile(std::FILE* file, std::int64_t offset, int origin) {
#ifdef _WIN32
    return _fseeki64(file, offset, origin);
#else
    static_assert(sizeof(off_t) >= sizeof(std::int64_t));
    return ::fseeko(file, offset, origin);
#endif
}

/// The types of Table 21-6, which are C's modes as they are (21.3.1).
constexpr std::array<std::string_view, 15> kTypes{
    "r", "rb", "w", "wb", "a", "ab", "r+", "r+b", "rb+", "w+", "w+b", "wb+", "a+", "a+b", "ab+"};
constexpr std::uint32_t kFdBit = 0x8000'0000U;
constexpr std::uint32_t kLastMcdBit = 30;  // bit 31 marks an fd (21.3.1)

}  // namespace

Files::Files(Output& output, std::FILE* in) : output_(output), rows_(kFdRow + 3) {
    // STDIN reads the Context's stream; STDOUT and STDERR are the Output's,
    // and a read of them fails as of any file that only writes.
    rows_[kFdRow].f = in;
    rows_[kFdRow].owned = false;
    rows_[kFdRow].reads = true;
    rows_[kFdRow].writes = false;
}

Files::~Files() {
    for (const File& r : rows_)
        if (r.f != nullptr && r.owned) std::fclose(r.f);
}

std::uint32_t Files::place(std::uint32_t row, std::FILE* f, std::string name) {
    rows_[row] = File{};
    rows_[row].name = std::move(name);
    rows_[row].f = f;
    rows_[row].serial = ++serial_;
    return row;
}

std::uint32_t Files::openMcd(const std::string& name) {
    std::uint32_t row = 1;
    while (row <= kLastMcdBit && open(row))
        ++row;
    if (row > kLastMcdBit) return 0;
    std::string original = name;
    std::FILE* f = std::fopen(path(name, true).c_str(), "w");
    if (f == nullptr) return 0;
    return 1U << place(row, f, std::move(original));
}

std::uint32_t Files::openFd(const std::string& name, std::string_view type, bool& badType) {
    badType = std::find(kTypes.begin(), kTypes.end(), type) == kTypes.end();
    if (badType) return 0;
    std::uint32_t row = kFdRow + 3;  // after STDIN, STDOUT and STDERR
    while (open(row))
        ++row;
    if (rows_.size() <= row) rows_.resize(std::size_t{row} + 1);
    std::string original = name;
    std::FILE* f = std::fopen(
        path(name, type.front() != 'r' || type.find('+') != std::string_view::npos).c_str(),
        std::string(type).c_str());
    if (f == nullptr) return 0;
    place(row, f, std::move(original));
    // r and the types for update read (SYSTEM_TASKS.md 6.3).
    rows_[row].reads = type.front() == 'r' || type.find('+') != std::string_view::npos;
    rows_[row].writes = type.front() != 'r' || type.find('+') != std::string_view::npos;
    rows_[row].appends = type.front() == 'a';
    return kFdBit | (row - kFdRow);
}

std::uint32_t Files::openChannel(const std::string& name) {
    if (name.empty()) return 0;
    for (std::uint32_t row = 1; row < rows_.size(); ++row) {
        if (!open(row) || rows_[row].name != name) continue;
        if (row <= kLastMcdBit) return 1U << row;
        if (row >= kFdRow + 3) return kFdBit | (row - kFdRow);
    }
    return openMcd(name);
}

std::string_view Files::channelName(std::uint32_t descriptor) const {
    const auto selected = targets({descriptor, 0});
    if (selected.notOpen || selected.out || selected.err || selected.files.size() != 1) return {};
    return rows_[selected.files.front().first].name;
}

FileTargets Files::targets(W4 desc) const {
    FileTargets t;
    const auto a = static_cast<std::uint32_t>(desc.a);
    if (static_cast<std::uint32_t>(desc.b) != 0) {
        t.notOpen = true;  // x or z bits
        return t;
    }
    if ((a & kFdBit) != 0) {
        // STDIN takes no output, as C's stream would not (SYSTEM_TASKS.md 6.1).
        const std::uint32_t n = a & ~kFdBit;
        if (n == 1) {
            t.out = true;
        } else if (n == 2) {
            t.err = true;
        } else if (n >= 3 && open(kFdRow + n)) {
            t.files.emplace_back(kFdRow + n, rows_[kFdRow + n].serial);
        } else if (n != 0) {
            t.notOpen = true;
        }
        return t;
    }
    if (a == 0) t.notOpen = true;
    if ((a & 1U) != 0) t.out = true;
    for (std::uint32_t row = 1; row <= kLastMcdBit; ++row) {
        if (((a >> row) & 1U) == 0) continue;
        if (open(row))
            t.files.emplace_back(row, rows_[row].serial);
        else
            t.notOpen = true;
    }
    return t;
}

void Files::write(const FileTargets& t, std::string_view text) { writeChecked(t, text); }

bool Files::writeChannels(std::uint32_t descriptor, std::string_view text) {
    if ((descriptor & kFdBit) != 0) return false;
    return writeChecked(targets({descriptor, 0}), text);
}

bool Files::writeChecked(const FileTargets& t, std::string_view text) {
    bool ok = !t.notOpen;
    if (text.empty()) return ok;
    if (t.out && !output_.writeChecked(text)) ok = false;
    if (t.err) output_.writeError(text);
    for (const auto& [row, serial] : t.files) {
        if (!open(row) || rows_[row].serial != serial) {
            ok = false;
            continue;
        }
        File& r = rows_[row];
        if (!startWrite(r)) {
            ok = false;
            continue;
        }
        const bool complete = std::fwrite(text.data(), 1, text.size(), r.f) == text.size();
        r.err = complete ? 0 : errno;
        if (!complete) ok = false;
    }
    return ok;
}

bool Files::live(const FileTargets& t) const {
    if (t.out || t.err) return true;
    for (const auto& [row, serial] : t.files)
        if (open(row) && rows_[row].serial == serial) return true;
    return false;
}

bool Files::close(W4 desc) {
    const FileTargets t = targets(desc);
    for (const auto& [row, serial] : t.files)
        closeRow(row);
    return !t.notOpen;
}

bool Files::closeRow(std::uint32_t row) {
    const bool ok = std::fclose(rows_[row].f) == 0;
    rows_[row] = File{};
    return ok;
}

std::uint32_t Files::closeChannels(std::uint32_t descriptor) {
    // Only the bits of successfully closed channels disappear (38.24).
    // File descriptors designate one file even when several bits are set.
    const auto selected = targets({descriptor, 0});
    for (const auto& [row, serial] : selected.files) {
        if (!closeRow(row)) continue;
        if ((descriptor & kFdBit) != 0) return 0;
        descriptor &= ~(1U << row);
    }
    return descriptor;
}

bool Files::flushChannels(std::uint32_t descriptor) {
    const auto selected = targets({descriptor, 0});
    bool ok = !selected.notOpen && (selected.out || !selected.files.empty());
    if (selected.out && !output_.flushChecked()) ok = false;
    for (const auto& [row, serial] : selected.files) {
        auto& file = rows_[row];
        if (!file.writes || file.reading) continue;
        flushFile(file);
        if (file.err != 0) ok = false;
    }
    return ok;
}

void Files::flushFile(File& file) { file.err = std::fflush(file.f) == 0 ? 0 : errno; }

bool Files::flush(W4 desc) {
    const FileTargets t = targets(desc);
    if (t.out) output_.flush();
    for (const auto& [row, serial] : t.files)
        flushFile(rows_[row]);
    return !t.notOpen;
}

void Files::flushAll() {
    output_.flush();
    for (File& r : rows_)
        if (r.f != nullptr && r.writes) flushFile(r);
}

std::optional<std::int32_t> Files::command(const std::optional<std::string>& text) {
    if (!commands_) return std::nullopt;
    flushAll();  // The command may read what the design has written.
    // The clause asks for this function (20.17.1), and one thread runs it.
    // NOLINTNEXTLINE(cert-env33-c,bugprone-command-processor,concurrency-mt-unsafe)
    return static_cast<std::int32_t>(std::system(text ? text->c_str() : nullptr));
}

Files::File* Files::reader(W4 desc, bool& notOpen) {
    notOpen = false;
    const auto a = static_cast<std::uint32_t>(desc.a);
    const std::uint32_t n = a & ~kFdBit;
    // STDIN, STDOUT and STDERR are always there (21.3.1).
    if (static_cast<std::uint32_t>(desc.b) == 0 && (a & kFdBit) != 0 &&
        (n <= 2 || open(kFdRow + n)))
        return &rows_[kFdRow + n];
    notOpen = true;
    return nullptr;
}

bool Files::startRead(File& r) {
    r.err = 0;
    r.appendReady = false;
    if (!r.reads || r.f == nullptr) {
        // What $ungetc pushed back is read all the same; take fails after
        // it (SYSTEM_TASKS.md 6.3).
        if (!r.back.empty()) return true;
        r.err = EBADF;
        return false;
    }
    // C asks for a seek between writing a stream and reading it.
    if (!r.reading && r.writes) std::fseek(r.f, 0, SEEK_CUR);
    r.reading = true;
    return true;
}

bool Files::startWrite(File& r) {
    if (r.appends && !r.appendReady) {
        // Buffered append output must advance from EOF, not the last seek
        // position (21.3.1, 21.3.5). Do this once per write sequence so that
        // consecutive writes keep their buffering.
        errno = 0;
        if (std::fseek(r.f, 0, SEEK_END) != 0 && errno != ESPIPE) {
            r.err = errno != 0 ? errno : EIO;
            return false;
        }
        // Pipes cannot seek, but their append-mode output is still valid.
        r.back.clear();
        r.reading = false;
        r.appendReady = true;
        return true;
    }
    if (!r.reading) return true;
    // Write where the next read would have read; what was pushed back goes.
    if (!r.back.empty()) {
        positionFile(r.f, -static_cast<std::int64_t>(r.back.size()), SEEK_CUR);
        r.back.clear();
    } else {
        std::fseek(r.f, 0, SEEK_CUR);
    }
    r.reading = false;
    return true;
}

int Files::take(File& r) {
    if (!r.back.empty()) {
        const auto c = static_cast<unsigned char>(r.back.back());
        r.back.pop_back();
        return c;
    }
    if (!r.reads || r.f == nullptr) {  // a file that only writes
        r.err = EBADF;
        return -1;
    }
    const int c = std::fgetc(r.f);
    if (c != EOF) {
        if (inputTape_ && &r == &rows_[kFdRow]) std::fputc(c, inputTape_);
        return c;
    }
    if (std::ferror(r.f) != 0) {
        r.err = errno != 0 ? errno : EIO;
        std::clearerr(r.f);
    } else {
        r.end = true;
        if (&r == &rows_[kFdRow]) {
            inputEnded_ = true;
            if (replayPipe_ && !replayPipeEof_) missingReplayInput_ = true;
        }
    }
    return -1;
}

int Files::getChar(W4 desc, bool& notOpen) {
    File* r = reader(desc, notOpen);
    if (r == nullptr || !startRead(*r)) return -1;
    return take(*r);
}

int Files::ungetChar(int c, W4 desc, bool& notOpen) {
    File* r = reader(desc, notOpen);
    if (r == nullptr) return -1;
    // Any open file takes it, one that only writes too (SYSTEM_TASKS.md
    // 6.3): the next reads return it.
    r->appendReady = false;
    r->err = 0;
    r->back.push_back(static_cast<char>(c));
    return 0;
}

void Files::readLine(W4 desc, std::size_t max, std::string& line, bool& notOpen) {
    line.clear();
    File* r = reader(desc, notOpen);
    if (r == nullptr || !startRead(*r)) return;
    while (max == 0 || line.size() < max) {
        const int c = take(*r);
        if (c < 0) break;
        line.push_back(static_cast<char>(c));
        if (c == '\n') break;
    }
}

int Files::scan(W4 desc, std::string_view format, std::vector<ScanValue>& out, bool& notOpen,
                std::span<const std::uint32_t> widths, const ScanCaller& caller) {
    File* r = reader(desc, notOpen);
    if (r == nullptr || !startRead(*r)) return -1;
    class FromFile final : public ScanInput {
    public:
        FromFile(Files& files, File& file) : files_(files), file_(file) {}
        int get() override { return files_.take(file_); }

    private:
        Files& files_;
        File& file_;
    } in(*this, *r);
    std::string unread;
    const int n = scanInput(in, format, out, unread, widths, caller);
    // What the scan looked at and did not use is read next.
    r->back.append(unread.rbegin(), unread.rend());
    return n;
}

void Files::readBytes(W4 desc, std::size_t n, std::string& bytes, bool& notOpen) {
    bytes.clear();
    File* r = reader(desc, notOpen);
    if (r == nullptr || !startRead(*r)) return;
    while (bytes.size() < n) {
        const int c = take(*r);
        if (c < 0) break;
        bytes.push_back(static_cast<char>(c));
    }
}

std::int64_t Files::tell(W4 desc, bool& notOpen) {
    File* r = reader(desc, notOpen);
    if (r == nullptr) return -1;
    r->err = 0;
    if (r->f == nullptr || (replayPipe_ && r == &rows_[kFdRow])) {
        r->err = ESPIPE;  // STDOUT and STDERR are the Output's, with no position here
        return -1;
    }
    const auto p = filePosition(r->f);
    if (p < 0) {
        r->err = errno;
        return -1;
    }
    // Pushed back before the start, a character has no position of its own.
    return std::max<std::int64_t>(0, p - static_cast<std::int64_t>(r->back.size()));
}

int Files::seek(W4 desc, std::int64_t offset, std::int64_t from, bool& notOpen) {
    File* r = reader(desc, notOpen);
    if (r == nullptr) return -1;
    r->err = 0;
    if (r->f == nullptr) {
        r->err = ESPIPE;
        return -1;
    }
    if (from < 0 || from > 2) {
        r->err = EINVAL;
        return -1;
    }
    // The position counts what was pushed back as not read; a seek drops it.
    if (from == 1) {
        const auto unread = static_cast<std::int64_t>(r->back.size());
        if (offset < INT64_MIN + unread) {
            r->err = EOVERFLOW;
            return -1;
        }
        offset -= unread;
    }
    r->back.clear();
    r->appendReady = false;
    const int whence = from == 0 ? SEEK_SET : from == 1 ? SEEK_CUR : SEEK_END;
    if (replayPipe_ && r == &rows_[kFdRow]) {
        r->err = ESPIPE;
        return -1;
    }
    if (positionFile(r->f, offset, whence) != 0) {
        r->err = errno;
        return -1;
    }
    r->end = false;
    r->reading = false;
    return 0;
}

int Files::atEnd(W4 desc, bool& notOpen) {
    const File* r = reader(desc, notOpen);
    return r != nullptr && r->end ? 1 : 0;
}

int Files::error(W4 desc, std::string& text, bool* closed) {
    bool notOpen = false;
    const File* r = reader(desc, notOpen);
    if (closed) *closed = notOpen;
    const int e = r == nullptr ? EBADF : r->err;
    text = e == 0 ? std::string() : std::generic_category().message(e);
    return e;
}

}  // namespace kirimasim::kernel
