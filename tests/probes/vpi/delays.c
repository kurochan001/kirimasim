/* Copyright (c) 2026 The kirimasim Authors */
/* SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception */
/* vpi_get_delays on module paths and timing checks (VPI_SPEC.md, "Module
   paths, timing checks and their delays"). At the end of compilation it
   reads the first path and the first check of each module instance, where
   a path's delays are not given yet and a check's limits are. At the start
   of simulation it reads every path and check of every module instance; the
   first path or check of each instance also takes the calls that fail.
   tools/gen_vpi_delay_matrix.py holds the designs and the lines they print. */
#include <stdio.h>
#include <string.h>
#include <sv_vpi_user.h>
#include <vpi_user.h>

#define MOST 36
#define SENTINEL 0x5a5a5a5au

static int refused(void) {
    s_vpi_error_info info;
    memset(&info, 0, sizeof info);
    return vpi_chk_error(&info) != 0 && info.message != 0 && info.message[0] != 0;
}

/* Whether the last call failed for the reason that names `words`. */
static int refused_for(const char* words) {
    s_vpi_error_info info;
    memset(&info, 0, sizeof info);
    return vpi_chk_error(&info) != 0 && info.message != 0 && strstr(info.message, words) != 0;
}

static void fill(s_vpi_time* da) {
    for (int i = 0; i < MOST; ++i) {
        da[i].type = (PLI_INT32)SENTINEL;
        da[i].high = da[i].low = SENTINEL;
        da[i].real = -7.0;
    }
}

static int untouched(const s_vpi_time* da) {
    for (int i = 0; i < MOST; ++i)
        if (da[i].type != (PLI_INT32)SENTINEL || da[i].high != SENTINEL || da[i].low != SENTINEL ||
            da[i].real != -7.0)
            return 0;
    return 1;
}

/* One read: its values, or that it was refused and wrote nothing. */
static void read(const char* what, int line, vpiHandle object, int n, PLI_INT32 type, int pulse,
                 int show_pulse) {
    s_vpi_time da[MOST];
    fill(da);
    s_vpi_delay delay;
    memset(&delay, 0, sizeof delay);
    delay.da = da;
    delay.no_of_delays = n;
    delay.time_type = type;
    delay.pulsere_flag = pulse;
    vpi_get_delays(object, &delay);
    printf("%s %d n=%d %s", what, line, n, type == vpiSimTime ? "sim" : "scaled");
    if (show_pulse) printf(" pulse=%d", pulse);
    printf(":");
    if (refused()) {
        printf(" refused untouched=%d\n", untouched(da));
        return;
    }
    for (int i = 0; i < n * (pulse ? 3 : 1); ++i) {
        if (da[i].type != type) printf(" (type %d)", (int)da[i].type);
        if (type == vpiSimTime)
            printf(" %llu", ((unsigned long long)da[i].high << 32) | da[i].low);
        else
            printf(" %.6g", da[i].real);
    }
    printf("\n");
}

static void path(vpiHandle object) {
    static const int counts[] = {1, 2, 3, 6, 12};
    const int line = (int)vpi_get(vpiLineNo, object);
    for (int k = 0; k < 5; ++k)
        for (int type = 0; type < 2; ++type)
            for (int pulse = 0; pulse < 2; ++pulse)
                read("path", line, object, counts[k], type == 0 ? vpiSimTime : vpiScaledRealTime,
                     pulse, 1);
}

/* The number of limits of a check: the count that a read takes. */
static int limits(vpiHandle object) {
    s_vpi_time da[MOST];
    s_vpi_delay delay;
    memset(&delay, 0, sizeof delay);
    delay.da = da;
    delay.time_type = vpiScaledRealTime;
    for (int n = 1; n <= 2; ++n) {
        delay.no_of_delays = n;
        vpi_get_delays(object, &delay);
        if (!refused()) return n;
    }
    return 0;
}

static void check(vpiHandle object) {
    const int count = limits(object);
    const int line = (int)vpi_get(vpiLineNo, object);
    read("check", line, object, count, vpiSimTime, 0, 0);
    read("check", line, object, count, vpiScaledRealTime, 0, 0);
    read("check", line, object, 3 - count, vpiSimTime, 0, 0);
    read("check", line, object, count, vpiSimTime, 1, 1);
}

/* The calls that fail, on an instance and on a path or check. */
static void errors(vpiHandle instance, vpiHandle object) {
    s_vpi_time da[MOST];
    s_vpi_delay delay;
    /* A term of the path or check: not an object with delays. */
    vpiHandle term = 0;
    if (vpi_get(vpiType, object) == vpiModPath) {
        vpiHandle in = vpi_iterate(vpiModPathIn, object);
        term = in ? vpi_scan(in) : 0;
        if (in && term) vpi_release_handle(in);
    } else {
        term = vpi_handle(vpiTchkRefTerm, object);
    }
    struct {
        const char* name;
        vpiHandle target;
        int time_type, mtm, append, count;
    } forms[] = {
        {"instance", instance, vpiSimTime, 0, 0, 1},    {"term", term, vpiSimTime, 0, 0, 1},
        {"suppress", object, vpiSuppressTime, 0, 0, 1}, {"time type 7", object, 7, 0, 0, 1},
        {"mtm", object, vpiSimTime, 1, 0, 1},           {"append", object, vpiSimTime, 0, 1, 1},
        {"count 0", object, vpiSimTime, 0, 0, 0},       {"count 4", object, vpiSimTime, 0, 0, 4},
        {"count 13", object, vpiSimTime, 0, 0, 13},
    };
    vpi_get_delays(object, NULL);
    printf("errors: no descriptor %s\n", refused() ? "refused" : "accepted");
    memset(&delay, 0, sizeof delay);
    delay.no_of_delays = 1;
    delay.time_type = vpiSimTime;
    vpi_get_delays(object, &delay);
    printf("errors: no array %s\n", refused() ? "refused" : "accepted");
    for (size_t i = 0; i < sizeof forms / sizeof forms[0]; ++i) {
        fill(da);
        memset(&delay, 0, sizeof delay);
        delay.da = da;
        delay.no_of_delays = forms[i].count;
        delay.time_type = forms[i].time_type;
        delay.mtm_flag = forms[i].mtm;
        delay.append_flag = forms[i].append;
        vpi_get_delays(forms[i].target, &delay);
        const int failed = refused();
        printf("errors: %s %s untouched=%d\n", forms[i].name, failed ? "refused" : "accepted",
               untouched(da));
    }
}

static void walk(vpiHandle scope) {
    if (vpi_get(vpiType, scope) == vpiModule) {
        vpiHandle first = 0;
        vpiHandle paths = vpi_iterate(vpiModPath, scope);
        vpiHandle checks = vpi_iterate(vpiTchk, scope);
        if (paths || checks) printf("instance %s\n", vpi_get_str(vpiFullName, scope));
        for (vpiHandle p; paths && (p = vpi_scan(paths)) != 0;) {
            if (!first) first = p;
            path(p);
        }
        for (vpiHandle c; checks && (c = vpi_scan(checks)) != 0;) {
            if (!first) first = c;
            check(c);
        }
        if (first) errors(scope, first);
    }
    vpiHandle it = vpi_iterate(vpiInternalScope, scope);
    for (vpiHandle s; it && (s = vpi_scan(it)) != 0;)
        walk(s);
}

/* At the end of compilation: the first path, whose delays the run has not
   made yet, and the first check, whose limits it has. */
static void compiled(vpiHandle scope) {
    if (vpi_get(vpiType, scope) == vpiModule) {
        vpiHandle paths = vpi_iterate(vpiModPath, scope);
        vpiHandle path = paths ? vpi_scan(paths) : 0;
        if (path) {
            s_vpi_time da[MOST];
            s_vpi_delay delay;
            fill(da);
            memset(&delay, 0, sizeof delay);
            delay.da = da;
            delay.no_of_delays = 1;
            delay.time_type = vpiSimTime;
            vpi_get_delays(path, &delay);
            /* The reason first: another VPI call clears it. */
            const int early = refused_for("start of simulation");
            printf("compile path %d: %s untouched=%d\n", (int)vpi_get(vpiLineNo, path),
                   early ? "refused before the start" : "read", untouched(da));
            vpi_release_handle(paths);
        }
        vpiHandle checks = vpi_iterate(vpiTchk, scope);
        vpiHandle first = checks ? vpi_scan(checks) : 0;
        if (first) {
            read("compile check", (int)vpi_get(vpiLineNo, first), first, limits(first),
                 vpiScaledRealTime, 0, 0);
            vpi_release_handle(checks);
        }
    }
    vpiHandle it = vpi_iterate(vpiInternalScope, scope);
    for (vpiHandle s; it && (s = vpi_scan(it)) != 0;) compiled(s);
}

static PLI_INT32 end_of_compile(p_cb_data data) {
    (void)data;
    vpiHandle it = vpi_iterate(vpiModule, 0);
    for (vpiHandle top; it && (top = vpi_scan(it)) != 0;) compiled(top);
    fflush(stdout);
    return 0;
}

static PLI_INT32 start(p_cb_data data) {
    (void)data;
    vpiHandle it = vpi_iterate(vpiModule, 0);
    for (vpiHandle top; it && (top = vpi_scan(it)) != 0;)
        walk(top);
    fflush(stdout);
    return 0;
}

static void startup(void) {
    s_cb_data cb;
    memset(&cb, 0, sizeof cb);
    cb.reason = cbEndOfCompile;
    cb.cb_rtn = end_of_compile;
    vpi_register_cb(&cb);
    cb.reason = cbStartOfSimulation;
    cb.cb_rtn = start;
    vpi_register_cb(&cb);
}

void (*vlog_startup_routines[])(void) = {startup, 0};
