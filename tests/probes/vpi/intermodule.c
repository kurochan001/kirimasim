/* Copyright (c) 2026 The kirimasim Authors */
/* SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception */
/* Paths between modules (VPI_SPEC.md, "Paths between modules"; IEEE 1800-2023
   37.37, 38.10, 38.22, 38.32). A port is named by its instance and its name,
   and a bit of it by the index in its declaration too:

     $paths;                               every path between two ports and
                                           between two bits, and how many pairs
                                           are refused
     $path_read(from, to, n, pulse);       n delays, with their limits or not,
                                           in ticks and in the unit of the load
     $path_write(from, to, scaled, n, pulse, value...);
     $path_wrong(from, to);                the calls that fail

   tools/gen_vpi_intermodule_matrix.py holds the designs and what they print. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sv_vpi_user.h>
#include <vpi_user.h>

#define MOST 512
#define BITS 8

struct port {
    vpiHandle handle;
    char name[256];
    int bit;
};
static struct port ports[MOST];
static int count;

static const char* failure(void) {
    static char text[512];
    s_vpi_error_info info;
    memset(&info, 0, sizeof info);
    if (vpi_chk_error(&info) == 0 || !info.message) return 0;
    snprintf(text, sizeof text, "%s", info.message);
    return text;
}

static void add(vpiHandle handle, const char* scope, const char* name, int bit, int index) {
    struct port* made = &ports[count];
    if (!handle || count == MOST) return;
    made->handle = handle;
    made->bit = bit;
    if (index < 0)
        snprintf(made->name, sizeof made->name, "%s.%s", scope, name);
    else
        snprintf(made->name, sizeof made->name, "%s.%s[%d]", scope, name, index);
    ++count;
}

static void collect(vpiHandle scope) {
    vpiHandle it, next;
    if (vpi_get(vpiType, scope) == vpiModule) {
        char full[200], name[56];
        snprintf(full, sizeof full, "%s", vpi_get_str(vpiFullName, scope));
        for (it = vpi_iterate(vpiPort, scope); it && (next = vpi_scan(it)) != 0;) {
            const int size = vpi_get(vpiSize, next);
            snprintf(name, sizeof name, "%s", vpi_get_str(vpiName, next));
            add(next, full, name, 0, -1);
            if (vpi_get(vpiScalar, next)) add(next, full, name, 1, -1);
            for (int i = 0; vpi_get(vpiVector, next) && i < BITS && size <= BITS; ++i) {
                vpiHandle bit = vpi_handle_by_index(next, i);
                (void)failure();
                add(bit, full, name, 1, i);
            }
            (void)failure();
        }
    }
    for (it = vpi_iterate(vpiInternalScope, scope); it && (next = vpi_scan(it)) != 0;)
        collect(next);
}

static void gather(void) {
    vpiHandle it, top;
    if (count) return;
    for (it = vpi_iterate(vpiModule, 0); it && (top = vpi_scan(it)) != 0;)
        collect(top);
}

static vpiHandle find(const char* name) {
    gather();
    for (int i = 0; i < count; ++i)
        if (strcmp(ports[i].name, name) == 0) return ports[i].handle;
    vpi_printf("no port %s\n", name);
    return 0;
}

/* The path leads to its two ports, and asking again gives the same one. */
static const char* described(vpiHandle path, vpiHandle from, vpiHandle to) {
    int seen = 0;
    vpiHandle it, port;
    if (vpi_get(vpiType, path) != vpiInterModPath) return " of another type";
    for (it = vpi_iterate(vpiPort, path); it && (port = vpi_scan(it)) != 0;) {
        if (vpi_compare_objects(port, from)) seen |= 1;
        if (vpi_compare_objects(port, to)) seen |= 2;
    }
    if (seen != 3) return " without its ports";
    if (!vpi_compare_objects(path, vpi_handle_multi(vpiInterModPath, from, to)))
        return " that is another one each time";
    return "";
}

static PLI_INT32 paths(PLI_BYTE8* user) {
    int refused = 0;
    (void)user;
    gather();
    for (int i = 0; i < count; ++i)
        for (int j = 0; j < count; ++j) {
            vpiHandle path;
            if (ports[i].bit != ports[j].bit) continue;
            path = vpi_handle_multi(vpiInterModPath, ports[i].handle, ports[j].handle);
            if (failure()) {
                refused += !ports[i].bit;
                if (path) vpi_printf("a refused path\n");
            } else if (path)
                vpi_printf("%s%s -> %s%s\n", ports[i].bit ? "bit " : "", ports[i].name,
                           ports[j].name, described(path, ports[i].handle, ports[j].handle));
        }
    vpi_printf("refused %d\n", refused);
    return 0;
}

#define VALUES 40
struct call {
    char from[256], to[256];
    double values[VALUES];
    int given;
    vpiHandle path;
};

static struct call taken(void) {
    struct call made;
    s_vpi_value value;
    vpiHandle it = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, 0)), next;
    memset(&made, 0, sizeof made);
    for (int i = 0; it && (next = vpi_scan(it)) != 0; ++i) {
        value.format = i < 2 ? vpiStringVal : vpiRealVal;
        vpi_get_value(next, &value);
        if (i < 2)
            snprintf(i ? made.to : made.from, sizeof made.to, "%s", value.value.str);
        else if (made.given < VALUES)
            made.values[made.given++] = value.value.real;
    }
    vpiHandle from = find(made.from), to = find(made.to);
    if (from && to) made.path = vpi_handle_multi(vpiInterModPath, from, to);
    if (!made.path) vpi_printf("no path %s -> %s\n", made.from, made.to);
    return made;
}

static void show(vpiHandle path, int n, int pulse) {
    s_vpi_time times[VALUES], scaled[VALUES];
    s_vpi_delay delay;
    const char* wrong;
    memset(times, 0, sizeof times);
    memset(scaled, 0, sizeof scaled);
    memset(&delay, 0, sizeof delay);
    delay.no_of_delays = n;
    delay.pulsere_flag = pulse;
    delay.da = times;
    delay.time_type = vpiSimTime;
    vpi_get_delays(path, &delay);
    if ((wrong = failure()) != 0) {
        vpi_printf(" %s\n", wrong);
        return;
    }
    delay.da = scaled;
    delay.time_type = vpiScaledRealTime;
    vpi_get_delays(path, &delay);
    if ((wrong = failure()) != 0) vpi_printf(" %s", wrong);
    for (int i = 0; i < n * (pulse ? 3 : 1); ++i)
        vpi_printf(" %llu=%g", ((unsigned long long)times[i].high << 32) | times[i].low,
                   scaled[i].real);
    vpi_printf("\n");
}

static PLI_INT32 path_read(PLI_BYTE8* user) {
    const struct call call = taken();
    (void)user;
    if (!call.path) return 0;
    vpi_printf("%s -> %s:", call.from, call.to);
    show(call.path, (int)call.values[0], (int)call.values[1]);
    return 0;
}

static PLI_INT32 path_write(PLI_BYTE8* user) {
    const struct call call = taken();
    s_vpi_time times[VALUES];
    s_vpi_delay delay;
    const int scaled = (int)call.values[0];
    const char* wrong;
    (void)user;
    if (!call.path) return 0;
    memset(times, 0, sizeof times);
    memset(&delay, 0, sizeof delay);
    delay.da = times;
    delay.no_of_delays = (int)call.values[1];
    delay.pulsere_flag = (int)call.values[2];
    delay.time_type = scaled ? vpiScaledRealTime : vpiSimTime;
    for (int i = 3; i < call.given; ++i) {
        times[i - 3].real = call.values[i];
        times[i - 3].low = scaled ? 0 : (PLI_UINT32)call.values[i];
    }
    vpi_put_delays(call.path, &delay);
    if ((wrong = failure()) != 0) vpi_printf("%s -> %s: %s\n", call.from, call.to, wrong);
    return 0;
}

static PLI_INT32 path_wrong(PLI_BYTE8* user) {
    static const struct {
        const char* name;
        int type, mtm, append, count, pulse;
        double first, second, third;
    } forms[] = {
        {"one delay", vpiSimTime, 0, 0, 1, 0, 1, 1, 1},
        {"four delays", vpiSimTime, 0, 0, 4, 0, 1, 1, 1},
        {"six delays", vpiSimTime, 0, 0, 6, 0, 1, 1, 1},
        {"min:typ:max", vpiSimTime, 1, 0, 2, 0, 1, 1, 1},
        {"appended", vpiSimTime, 0, 1, 2, 0, 1, 1, 1},
        {"suppressed", vpiSuppressTime, 0, 0, 2, 0, 1, 1, 1},
        {"negative", vpiScaledRealTime, 0, 0, 2, 0, 1, -1, 1},
        {"not a number", vpiScaledRealTime, 0, 0, 2, 0, NAN, 1, 1},
        {"error below reject", vpiSimTime, 0, 0, 2, 1, 5, 3, 2},
    };
    const struct call call = taken();
    vpiHandle from = find(call.from), to = find(call.to);
    s_vpi_value value;
    (void)user;
    if (!call.path) return 0;
    vpi_printf("%s -> %s\n", call.from, call.to);
    for (size_t i = 0; i < sizeof forms / sizeof forms[0]; ++i) {
        s_vpi_time times[VALUES];
        s_vpi_delay delay;
        memset(times, 0, sizeof times);
        memset(&delay, 0, sizeof delay);
        for (int k = 0; k < VALUES; ++k) {
            const double given = k % 3 == 0   ? forms[i].first
                                 : k % 3 == 1 ? forms[i].second
                                              : forms[i].third;
            times[k].real = given;
            times[k].low = given > 0 ? (PLI_UINT32)given : 0;
        }
        delay.da = times;
        delay.no_of_delays = forms[i].count;
        delay.time_type = forms[i].type;
        delay.mtm_flag = forms[i].mtm;
        delay.append_flag = forms[i].append;
        delay.pulsere_flag = forms[i].pulse;
        vpi_put_delays(call.path, &delay);
        vpi_printf("  %s: %s\n", forms[i].name, failure() ? "refused" : "written");
    }
    vpi_put_delays(call.path, 0);
    vpi_printf("  no descriptor: %s\n", failure() ? "refused" : "written");
    value.format = vpiIntVal;
    vpi_get_value(call.path, &value);
    vpi_printf("  its value: %s\n", failure() ? "refused" : "read");
    vpi_get_str(vpiName, call.path);
    vpi_printf("  its name: %s\n", failure() ? "refused" : "read");
    vpi_printf("  of another kind: %s\n",
               !vpi_handle_multi(vpiModPath, from, to) && failure() ? "refused" : "found");
    vpi_printf("  without a port: %s\n",
               !vpi_handle_multi(vpiInterModPath, from, vpi_handle(vpiModule, to)) && failure()
                   ? "refused"
                   : "found");
    vpi_printf("  a port of another kind: %s\n",
               !vpi_handle_multi(vpiInterModPath, to, from) && failure() ? "refused" : "found");
    vpi_printf("  then:");
    show(call.path, 3, 1);
    return 0;
}

static void startup(void) {
    static const struct {
        const char* name;
        PLI_INT32 (*routine)(PLI_BYTE8*);
    } tasks[] = {{"$paths", paths},
                 {"$path_read", path_read},
                 {"$path_write", path_write},
                 {"$path_wrong", path_wrong}};
    for (size_t i = 0; i < sizeof tasks / sizeof tasks[0]; ++i) {
        s_vpi_systf_data data;
        memset(&data, 0, sizeof data);
        data.type = vpiSysTask;
        data.tfname = (PLI_BYTE8*)tasks[i].name;
        data.calltf = tasks[i].routine;
        vpi_register_systf(&data);
    }
}

void (*vlog_startup_routines[])(void) = {startup, 0};
