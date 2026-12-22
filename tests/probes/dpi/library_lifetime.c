// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// A library can install a thread-exit callback as soon as it is opened,
// before the driver checks any symbols or opens subsequent libraries.
#include <pthread.h>
#include <stdio.h>

static pthread_key_t key;
static int installed;

static void record(const char* event) {
    FILE* file = fopen("lifetime.audit", "a");
    if (file) {
        fprintf(file, "%s\n", event);
        fclose(file);
    }
}

static void thread_exit(void* data) {
    (void)data;
    record("thread exit");
}

__attribute__((constructor)) static void opened(void) {
    record("open");
    if (pthread_key_create(&key, thread_exit) == 0) {
        installed = 1;
        if (pthread_setspecific(key, &key) != 0) record("cannot set key");
    }
}

__attribute__((destructor)) static void closed(void) {
    // If closed early, cancel the callback so the test can report the order.
    if (installed) pthread_key_delete(key);
    record("close");
}

#ifdef PROVIDE_STARTUP
void (*vlog_startup_routines[])(void) = {NULL};
#endif
