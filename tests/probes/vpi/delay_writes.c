/* Copyright (c) 2026 The kirimasim Authors */
/* SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception */
/* vpi_put_delays on module paths and timing checks (VPI_SPEC.md, "Module
   paths, timing checks and their delays"). The plusarg +writes=<file> names
   a script, one command per line, whose paths and checks are named by their
   line in the source (a path, else a check):

     write <time> <line> sim|scaled <pulse> <n> <value>...   write, print ok or refused
     read <time> <line>        print a path's twelve delays with their limits, in ticks
     tread <time> <line> <n>   print a check's n limits, as reals in its module's unit
     errors <line>             the calls that fail on a path, at the start, then a read
     terrors <line> <n>        the same on a check with n limits
     compile <line>            a write of 5 ticks at the end of compilation
     readonly <time> <line>    a write of 5 ticks in the read-only part of that time

   Time 0 is the start of simulation; a later time is a cbAfterDelay from it.
   tools/gen_vpi_delay_write_matrix.py holds the designs, the scripts and the
   lines they print. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sv_vpi_user.h>
#include <vpi_user.h>

#define MOST 36
#define COMMANDS 256
#define SENTINEL 0x5a5a5a5au

struct command {
    char kind[16];
    unsigned long long time;
    int line;
    int scaled, pulse, count;
    double values[MOST];
};

static struct command commands[COMMANDS];
static int command_count;

static int refused(void) {
    s_vpi_error_info info;
    memset(&info, 0, sizeof info);
    return vpi_chk_error(&info) != 0 && info.message != 0 && info.message[0] != 0;
}

/* How the last call ended: ok, or refused with the part of its reason that
   the scripts tell apart. Taken once, before another VPI call clears it. */
static const char* outcome(void) {
    s_vpi_error_info info;
    memset(&info, 0, sizeof info);
    if (vpi_chk_error(&info) == 0 || info.message == 0 || info.message[0] == 0) return "ok";
    if (strstr(info.message, "start of simulation")) return "refused before the start";
    if (strstr(info.message, "read-only")) return "refused in the read-only part";
    if (strstr(info.message, "--negative-timing-checks=on")) return "refused as solved";
    return "refused";
}

/* The path or check of type `type` on `line`, in any module instance. */
static vpiHandle find_in(vpiHandle scope, int type, int line) {
    vpiHandle found = 0;
    if (vpi_get(vpiType, scope) == vpiModule) {
        vpiHandle it = vpi_iterate(type, scope);
        for (vpiHandle o; it && (o = vpi_scan(it)) != 0;)
            if (!found && vpi_get(vpiLineNo, o) == line) found = o;
    }
    vpiHandle it = vpi_iterate(vpiInternalScope, scope);
    for (vpiHandle s; it && (s = vpi_scan(it)) != 0;)
        if (!found) found = find_in(s, type, line);
    return found;
}

static vpiHandle find(int type, int line) {
    vpiHandle found = 0;
    vpiHandle it = vpi_iterate(vpiModule, 0);
    for (vpiHandle top; it && (top = vpi_scan(it)) != 0;)
        if (!found) found = find_in(top, type, line);
    return found;
}

static void fill(s_vpi_time* da) {
    for (int i = 0; i < MOST; ++i) {
        da[i].type = (PLI_INT32)SENTINEL;
        da[i].high = da[i].low = SENTINEL;
        da[i].real = -7.0;
    }
}

static vpiHandle find_any(int line) {
    vpiHandle path = find(vpiModPath, line);
    return path ? path : find(vpiTchk, line);
}

/* A check's n limits, read again from a fresh iteration. */
static void show_check(unsigned long long time, int line, int n) {
    s_vpi_time da[MOST];
    s_vpi_delay delay;
    fill(da);
    memset(&delay, 0, sizeof delay);
    delay.da = da;
    delay.no_of_delays = n;
    delay.time_type = vpiScaledRealTime;
    vpi_get_delays(find(vpiTchk, line), &delay);
    printf("tread %llu %d:", time, line);
    if (refused()) {
        printf(" refused\n");
        return;
    }
    for (int i = 0; i < n; ++i)
        printf(" %g", da[i].real);
    printf("\n");
}

/* Each call on a check that fails, then its limits, which none changed. */
static void check_errors(const struct command* c, vpiHandle check) {
    struct {
        const char* name;
        int time_type, mtm, count, pulse;
        double last;
        int huge;
    } forms[] = {
        {"count", vpiSimTime, 0, c->count + 1, 0, 1, 0},
        {"pulse", vpiSimTime, 0, c->count, 1, 1, 0},
        {"mtm", vpiSimTime, 1, c->count, 0, 1, 0},
        {"suppress", vpiSuppressTime, 0, c->count, 0, 1, 0},
        {"negative", vpiScaledRealTime, 0, c->count, 0, -1, 0},
        {"not a number", vpiScaledRealTime, 0, c->count, 0, NAN, 0},
        {"infinite", vpiScaledRealTime, 0, c->count, 0, INFINITY, 0},
        {"past 2^63 ticks", vpiSimTime, 0, c->count, 0, 1, 1},
    };
    for (size_t i = 0; i < sizeof forms / sizeof forms[0]; ++i) {
        s_vpi_time da[MOST];
        s_vpi_delay delay;
        memset(da, 0, sizeof da);
        memset(&delay, 0, sizeof delay);
        delay.da = da;
        delay.no_of_delays = forms[i].count;
        delay.time_type = forms[i].time_type;
        delay.mtm_flag = forms[i].mtm;
        delay.pulsere_flag = forms[i].pulse;
        /* Every value 1, but the last one written. */
        const int n = forms[i].count * (forms[i].pulse ? 3 : 1);
        for (int k = 0; k < n && k < MOST; ++k) {
            const int last = k == c->count - 1;
            da[k].type = forms[i].time_type;
            da[k].real = last ? forms[i].last : 1;
            da[k].low = 1;
            if (last && forms[i].huge) {
                da[k].high = 0x80000000u;
                da[k].low = 0;
            }
        }
        vpi_put_delays(check, &delay);
        printf("terrors: %s %s\n", forms[i].name, refused() ? "refused" : "accepted");
    }
    show_check(0, c->line, c->count);
}

static void show(const char* what, unsigned long long time, int line, vpiHandle path) {
    s_vpi_time da[MOST];
    s_vpi_delay delay;
    fill(da);
    memset(&delay, 0, sizeof delay);
    delay.da = da;
    delay.no_of_delays = 12;
    delay.time_type = vpiSimTime;
    delay.pulsere_flag = 1;
    vpi_get_delays(path, &delay);
    printf("%s %llu %d:", what, time, line);
    if (refused()) {
        printf(" refused\n");
        return;
    }
    for (int i = 0; i < 36; i += 3) {
        printf(" %llu", ((unsigned long long)da[i].high << 32) | da[i].low);
        printf(",%llu", ((unsigned long long)da[i + 1].high << 32) | da[i + 1].low);
        printf(",%llu", ((unsigned long long)da[i + 2].high << 32) | da[i + 2].low);
    }
    printf("\n");
}

/* The descriptor of a write: its values as the command gives them. Each
   element's type is the other time type, which the call ignores, as
   time_type gives the form (proposal section 4). */
static void describe(const struct command* c, s_vpi_time* da, s_vpi_delay* delay) {
    memset(delay, 0, sizeof *delay);
    delay->da = da;
    delay->no_of_delays = c->count;
    delay->time_type = c->scaled ? vpiScaledRealTime : vpiSimTime;
    delay->pulsere_flag = c->pulse;
    for (int i = 0; i < c->count * (c->pulse ? 3 : 1) && i < MOST; ++i) {
        memset(&da[i], 0, sizeof da[i]);
        if (c->scaled) {
            da[i].type = vpiSimTime;
            da[i].real = c->values[i];
        } else {
            const unsigned long long ticks = (unsigned long long)c->values[i];
            da[i].type = vpiScaledRealTime;
            da[i].high = (PLI_UINT32)(ticks >> 32);
            da[i].low = (PLI_UINT32)ticks;
        }
    }
}

/* Each call that fails, then the path's delays, which none changed. */
static void errors(const struct command* c, vpiHandle path) {
    s_vpi_time da[MOST];
    s_vpi_delay delay;
    struct command one = {{0}, 0, 0, 0, 0, 1, {5}};
    vpiHandle instance = vpi_handle(vpiModule, path);
    vpiHandle in = vpi_iterate(vpiModPathIn, path);
    vpiHandle term = in ? vpi_scan(in) : 0;
    if (in && term) vpi_release_handle(in);
    struct {
        const char* name;
        vpiHandle target;
        int time_type, mtm, append, count, pulse;
        double first, second, third;
    } forms[] = {
        {"instance", instance, vpiSimTime, 0, 0, 1, 0, 5, 0, 0},
        {"term", term, vpiSimTime, 0, 0, 1, 0, 5, 0, 0},
        {"suppress", path, vpiSuppressTime, 0, 0, 1, 0, 5, 0, 0},
        {"time type 7", path, 7, 0, 0, 1, 0, 5, 0, 0},
        {"mtm", path, vpiSimTime, 1, 0, 1, 0, 5, 0, 0},
        {"append", path, vpiSimTime, 0, 1, 1, 0, 5, 0, 0},
        {"count 0", path, vpiSimTime, 0, 0, 0, 0, 5, 0, 0},
        {"count 4", path, vpiSimTime, 0, 0, 4, 0, 5, 0, 0},
        {"count 13", path, vpiSimTime, 0, 0, 13, 0, 5, 0, 0},
        {"error below reject", path, vpiSimTime, 0, 0, 1, 1, 5, 3, 2},
        {"negative", path, vpiScaledRealTime, 0, 0, 1, 0, -1, 0, 0},
        {"not a number", path, vpiScaledRealTime, 0, 0, 1, 0, NAN, 0, 0},
        {"infinite", path, vpiScaledRealTime, 0, 0, 1, 0, INFINITY, 0, 0},
        {"past 2^64 ticks", path, vpiScaledRealTime, 0, 0, 1, 0, 1e30, 0, 0},
    };
    vpi_put_delays(path, NULL);
    printf("errors: no descriptor %s\n", refused() ? "refused" : "accepted");
    describe(&one, da, &delay);
    delay.da = NULL;
    vpi_put_delays(path, &delay);
    printf("errors: no array %s\n", refused() ? "refused" : "accepted");
    for (size_t i = 0; i < sizeof forms / sizeof forms[0]; ++i) {
        memset(da, 0, sizeof da);
        memset(&delay, 0, sizeof delay);
        delay.da = da;
        delay.no_of_delays = forms[i].count;
        delay.time_type = forms[i].time_type;
        delay.mtm_flag = forms[i].mtm;
        delay.append_flag = forms[i].append;
        delay.pulsere_flag = forms[i].pulse;
        const double given[3] = {forms[i].first, forms[i].second, forms[i].third};
        for (int k = 0; k < 3; ++k) {
            da[k].type = forms[i].time_type;
            da[k].real = given[k];
            da[k].low = (PLI_UINT32)(given[k] > 0 && given[k] < 4e9 ? given[k] : 0);
        }
        vpi_put_delays(forms[i].target, &delay);
        printf("errors: %s %s\n", forms[i].name, refused() ? "refused" : "accepted");
    }
    show("read", 0, c->line, path);
}

static void perform(const struct command* c, unsigned long long now) {
    if (strcmp(c->kind, "tread") == 0) {
        show_check(now, c->line, c->count);
        return;
    }
    if (strcmp(c->kind, "terrors") == 0) {
        check_errors(c, find(vpiTchk, c->line));
        return;
    }
    vpiHandle target = find_any(c->line);
    if (!target) {
        printf("%s %llu %d: no path or check\n", c->kind, now, c->line);
        return;
    }
    if (strcmp(c->kind, "read") == 0) {
        show("read", now, c->line, target);
    } else if (strcmp(c->kind, "errors") == 0) {
        errors(c, target);
    } else {
        s_vpi_time da[MOST];
        s_vpi_delay delay;
        describe(c, da, &delay);
        vpi_put_delays(target, &delay);
        const char* result = outcome();
        printf("%s %llu %d: %s\n", c->kind, now, c->line, result);
    }
}

/* A command at a later time, or in the read-only part of its time. */
static PLI_INT32 later(p_cb_data data) {
    const struct command* c = (const struct command*)data->user_data;
    perform(c, c->time);
    fflush(stdout);
    return 0;
}

static void request(int reason, struct command* c) {
    s_vpi_time time;
    s_cb_data cb;
    memset(&time, 0, sizeof time);
    memset(&cb, 0, sizeof cb);
    time.type = vpiSimTime;
    time.high = (PLI_UINT32)(c->time >> 32);
    time.low = (PLI_UINT32)c->time;
    cb.reason = reason;
    cb.cb_rtn = later;
    cb.time = &time;
    cb.user_data = (PLI_BYTE8*)c;
    vpi_register_cb(&cb);
}

static PLI_INT32 start(p_cb_data data) {
    (void)data;
    for (int i = 0; i < command_count; ++i) {
        struct command* c = &commands[i];
        if (strcmp(c->kind, "compile") == 0) continue;
        if (strcmp(c->kind, "readonly") == 0)
            request(cbReadOnlySynch, c);
        else if (c->time > 0)
            request(cbAfterDelay, c);
        else
            perform(c, 0);
    }
    fflush(stdout);
    return 0;
}

static void load(const char* name) {
    FILE* file = fopen(name, "r");
    if (!file) {
        printf("no script %s\n", name);
        return;
    }
    char text[1024];
    while (command_count < COMMANDS && fgets(text, sizeof text, file)) {
        struct command* c = &commands[command_count];
        memset(c, 0, sizeof *c);
        char* word = strtok(text, " \n");
        if (!word) continue;
        snprintf(c->kind, sizeof c->kind, "%s", word);
        if (strcmp(c->kind, "write") == 0 || strcmp(c->kind, "read") == 0 ||
            strcmp(c->kind, "readonly") == 0 || strcmp(c->kind, "tread") == 0)
            c->time = strtoull(strtok(NULL, " \n"), NULL, 10);
        c->line = atoi(strtok(NULL, " \n"));
        if (strcmp(c->kind, "tread") == 0 || strcmp(c->kind, "terrors") == 0)
            c->count = atoi(strtok(NULL, " \n"));
        if (strcmp(c->kind, "readonly") == 0 || strcmp(c->kind, "compile") == 0) {
            /* One delay of 5 ticks, which the call refuses for its time. */
            c->count = 1;
            c->values[0] = 5;
        }
        if (strcmp(c->kind, "write") == 0) {
            c->scaled = strcmp(strtok(NULL, " \n"), "scaled") == 0;
            c->pulse = atoi(strtok(NULL, " \n"));
            c->count = atoi(strtok(NULL, " \n"));
            for (int i = 0; i < MOST; ++i) {
                const char* value = strtok(NULL, " \n");
                if (!value) break;
                c->values[i] = strtod(value, NULL);
            }
        }
        ++command_count;
    }
    fclose(file);
}

static PLI_INT32 end_of_compile(p_cb_data data) {
    (void)data;
    s_vpi_vlog_info info;
    memset(&info, 0, sizeof info);
    if (vpi_get_vlog_info(&info))
        for (int i = 0; i < info.argc; ++i)
            if (strncmp(info.argv[i], "+writes=", 8) == 0) load(info.argv[i] + 8);
    for (int i = 0; i < command_count; ++i)
        if (strcmp(commands[i].kind, "compile") == 0) {
            const struct command c = commands[i];
            vpiHandle target = find_any(c.line);
            s_vpi_time da[MOST];
            s_vpi_delay delay;
            describe(&c, da, &delay);
            vpi_put_delays(target, &delay);
            const char* result = outcome();
            printf("compile %d: %s\n", c.line, result);
        }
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
