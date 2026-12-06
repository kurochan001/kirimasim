// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "child_process.h"

#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>

#include "process_environment.h"

namespace kirimasim::driver {

Child invoke(std::vector<std::string> args) {
    int fds[2];
    if (pipe(fds) != 0) return {errno, 0, {}};
    posix_spawn_file_actions_t actions;
    int err = posix_spawn_file_actions_init(&actions);
    const bool initialized = err == 0;
    if (!err) err = posix_spawn_file_actions_addclose(&actions, fds[0]);
    if (!err) err = posix_spawn_file_actions_adddup2(&actions, fds[1], STDOUT_FILENO);
    if (!err) err = posix_spawn_file_actions_adddup2(&actions, fds[1], STDERR_FILENO);
    if (!err) err = posix_spawn_file_actions_addclose(&actions, fds[1]);
    pid_t pid{};
    std::vector<char*> argv;
    argv.reserve(args.size() + 1);
    for (auto& s : args)
        argv.push_back(s.data());
    argv.push_back(nullptr);
    if (!err) err = posix_spawnp(&pid, argv[0], &actions, nullptr, argv.data(), childEnvironment());
    if (initialized) posix_spawn_file_actions_destroy(&actions);
    close(fds[1]);
    std::string log;
    char buffer[4096];
    while (!err) {
        const auto count = read(fds[0], buffer, sizeof(buffer));
        if (count == 0) break;
        if (count < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (log.size() < 65536)
            log.append(buffer, std::min<std::size_t>(count, 65536 - log.size()));
    }
    close(fds[0]);
    int status = 0;
    if (!err) {
        while (waitpid(pid, &status, 0) < 0) {
            if (errno != EINTR) {
                err = errno;
                break;
            }
        }
    }
    return {err, WIFEXITED(status) ? WEXITSTATUS(status) : 1, std::move(log)};
}

}  // namespace kirimasim::driver
