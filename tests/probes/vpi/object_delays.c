/* Copyright (c) 2026 The kirimasim Authors */
/* SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception */
/* The delays of every object that has them (VPI_SPEC.md, "Delays"), read and
   written in every layout of 38.10 and 38.32. The design asks:
     $delays("<object>", count, mtm, pulse, type)
     $set_delays("<object>", count, mtm, pulse, type, "<values>")
     $layouts("<object>"): what every layout gives
     $refused("<object>"): the requests that no object takes
     $terms("<object>"): the expression of each term of a path or a check
   where an object is "gate|net|port|path|check|assign|control|inter|scope
   <where> [...]"; tools/gen_vpi_object_delay_matrix.py holds the designs. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sv_vpi_user.h>
#include <vpi_user.h>

#define VALUES (12 * 9)

struct call {
    char object[128], values[512];
    int number[4];
};

static struct call taken(void) {
    struct call made;
    memset(&made, 0, sizeof made);
    vpiHandle it = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, 0));
    int numbers = 0, texts = 0;
    for (vpiHandle a; it && (a = vpi_scan(it)) != 0;) {
        s_vpi_value value;
        const PLI_INT32 kind = vpi_get(vpiConstType, a);
        value.format = kind == vpiStringConst ? vpiStringVal : vpiIntVal;
        vpi_get_value(a, &value);
        if (kind != vpiStringConst)
            made.number[numbers++] = value.value.integer;
        else if (texts++ == 0)
            snprintf(made.object, sizeof made.object, "%s", value.value.str);
        else
            snprintf(made.values, sizeof made.values, "%s", value.value.str);
    }
    return made;
}

static vpiHandle nth(PLI_INT32 relation, vpiHandle of, int n) {
    vpiHandle it = vpi_iterate(relation, of), found = 0;
    for (vpiHandle h; it && (h = vpi_scan(it)) != 0;)
        if (n-- == 0) found = h;
    return found;
}

/* The object whose name at `relation` of its module the design gives. */
static vpiHandle named(PLI_INT32 relation, const char* path) {
    char module[128];
    snprintf(module, sizeof module, "%s", path);
    char* dot = strrchr(module, '.');
    *dot = 0;
    vpiHandle of = vpi_handle_by_name(module, 0), found = 0;
    /* An element of an array of primitives. */
    char* bracket = strchr(dot + 1, '[');
    if (relation == vpiPrimitive && bracket) {
        const int index = atoi(bracket + 1);
        *bracket = 0;
        vpiHandle arrays = vpi_iterate(vpiPrimitiveArray, of);
        for (vpiHandle h; arrays && (h = vpi_scan(arrays)) != 0;)
            if (strcmp(vpi_get_str(vpiName, h), dot + 1) == 0) found = h;
        return found ? vpi_handle_by_index(found, index) : 0;
    }
    vpiHandle it = vpi_iterate(relation, of);
    for (vpiHandle h; it && (h = vpi_scan(it)) != 0;) {
        const char* name = vpi_get_str(vpiName, h);
        if (name && strcmp(name, dot + 1) == 0) found = h;
    }
    return found;
}

/* The n-th delay control under a statement, in the order of the source. */
static vpiHandle control(vpiHandle statement, int* n) {
    if (!statement) return 0;
    const PLI_INT32 type = vpi_get(vpiType, statement);
    if (type == vpiDelayControl && (*n)-- == 0) return statement;
    if (type == vpiBegin || type == vpiNamedBegin) {
        vpiHandle it = vpi_iterate(vpiStmt, statement), found = 0;
        for (vpiHandle s; it && (s = vpi_scan(it)) != 0;)
            if (!found) found = control(s, n);
        return found;
    }
    if (type == vpiAssignment) return control(vpi_handle(vpiDelayControl, statement), n);
    return type == vpiDelayControl ? control(vpi_handle(vpiStmt, statement), n) : 0;
}

static vpiHandle find(const char* text) {
    char kind[16], first[64] = "", second[64] = "";
    int bit = -1;
    sscanf(text, "%15s %63s %63s %d", kind, first, second, &bit);
    const int n = atoi(second);
    if (strcmp(kind, "gate") == 0) return named(vpiPrimitive, first);
    if (strcmp(kind, "net") == 0 || strcmp(kind, "scope") == 0) return vpi_handle_by_name(first, 0);
    if (strcmp(kind, "port") == 0) {
        vpiHandle port = named(vpiPort, first);
        return port && *second ? nth(vpiBit, port, n) : port;
    }
    vpiHandle module = vpi_handle_by_name(first, 0);
    if (strcmp(kind, "path") == 0) return nth(vpiModPath, module, n);
    if (strcmp(kind, "check") == 0) return nth(vpiTchk, module, n);
    if (strcmp(kind, "assign") == 0) {
        vpiHandle assign = nth(vpiContAssign, module, n);
        return bit < 0 ? assign : nth(vpiBit, assign, bit);
    }
    if (strcmp(kind, "control") == 0) {
        int left = n;
        vpiHandle it = vpi_iterate(vpiProcess, module), found = 0;
        for (vpiHandle p; it && (p = vpi_scan(it)) != 0;)
            if (!found) found = control(vpi_handle(vpiStmt, p), &left);
        return found;
    }
    vpiHandle ports[2] = {named(vpiPort, first), named(vpiPort, second)};
    if (bit >= 0) {
        ports[0] = nth(vpiBit, ports[0], bit);
        ports[1] = nth(vpiBit, ports[1], bit);
    }
    return vpi_handle_multi(vpiInterModPath, ports[0], ports[1]);
}

static int several(int mtm, int pulse) { return (mtm ? 3 : 1) * (pulse ? 3 : 1); }

static void setup(p_vpi_delay delay, p_vpi_time times, int count, int mtm, int pulse, int type) {
    memset(delay, 0, sizeof *delay);
    delay->da = times;
    delay->no_of_delays = count;
    delay->time_type = type;
    delay->mtm_flag = mtm;
    delay->pulsere_flag = pulse;
}

/* The error of the last call, which a call to vpi_printf would clear. */
static const char* error(void) {
    static char message[256];
    s_vpi_error_info info;
    if (!vpi_chk_error(&info)) return 0;
    snprintf(message, sizeof message, "%s", info.message);
    return message;
}

/* One read, whose array holds nothing past its last value. */
static void show(vpiHandle object, int count, int mtm, int pulse, int type) {
    s_vpi_time times[VALUES + 1];
    s_vpi_delay delay;
    const int values = count * several(mtm, pulse);
    memset(times, 0x5a, sizeof times);
    setup(&delay, times, count, mtm, pulse, type);
    vpi_get_delays(object, &delay);
    const char* reason = error();
    if (reason) {
        vpi_printf(" %s\n", reason);
        return;
    }
    for (int i = 0; i < values; ++i)
        if (type == vpiSimTime)
            vpi_printf(" %llu", ((unsigned long long)times[i].high << 32) | times[i].low);
        else
            vpi_printf(" %g", times[i].real);
    for (int i = 0; i <= VALUES; ++i)
        if ((times[i].low == 0x5a5a5a5a && times[i].high == 0x5a5a5a5a &&
             times[i].type == 0x5a5a5a5a) != (i >= values))
            vpi_printf(" (value %d of %d %s)", i, values, i < values ? "missing" : "too many");
    vpi_printf("\n");
}

static PLI_INT32 delays(PLI_BYTE8* user) {
    const struct call call = taken();
    (void)user;
    vpi_printf("%s n=%d%s%s:", call.object, call.number[0], call.number[1] ? " mtm" : "",
               call.number[2] ? " pulse" : "");
    show(find(call.object), call.number[0], call.number[1], call.number[2], call.number[3]);
    return 0;
}

static PLI_INT32 set_delays(PLI_BYTE8* user) {
    const struct call call = taken();
    s_vpi_time times[VALUES];
    s_vpi_delay delay;
    const char* at = call.values;
    const int count = call.number[0];
    (void)user;
    memset(times, 0, sizeof times);
    for (int i = 0; i < count * several(call.number[1], call.number[2]); ++i) {
        char* end;
        const double value = strtod(at, &end);
        at = end;
        times[i].real = value;
        times[i].low = value > 0 ? (PLI_UINT32)value : 0;
    }
    setup(&delay, times, count, call.number[1], call.number[2], call.number[3]);
    vpi_put_delays(find(call.object), &delay);
    const char* reason = error();
    vpi_printf("set %s n=%d%s%s: %s\n", call.object, count, call.number[1] ? " mtm" : "",
               call.number[2] ? " pulse" : "", reason ? reason : "done");
    return 0;
}

static PLI_INT32 layouts(PLI_BYTE8* user) {
    const struct call call = taken();
    vpiHandle object = find(call.object);
    (void)user;
    vpi_printf("%s: type %d\n", call.object, object ? (int)vpi_get(vpiType, object) : 0);
    static const int counts[] = {1, 2, 3, 4, 6, 12};
    for (int c = 0; c < 6; ++c)
        for (int flags = 0; flags < 4; ++flags)
            for (int type = 0; type < 2; ++type) {
                vpi_printf("  n=%d%s%s %s:", counts[c], flags & 1 ? " mtm" : "",
                           flags & 2 ? " pulse" : "", type ? "real" : "ticks");
                show(object, counts[c], flags & 1, flags & 2, type ? vpiScaledRealTime : vpiSimTime);
            }
    return 0;
}

static PLI_INT32 refused(PLI_BYTE8* user) {
    static const struct {
        const char* name;
        int count, type, append, pulse;
        double value;
    } forms[] = {{"appended", 2, vpiSimTime, 1, 0, 1},
                 {"suppressed", 2, vpiSuppressTime, 0, 0, 1},
                 {"no such time type", 2, 9, 0, 0, 1},
                 {"negative", 2, vpiScaledRealTime, 0, 0, -1},
                 {"not a number", 2, vpiScaledRealTime, 0, 0, NAN},
                 {"too large", 2, vpiScaledRealTime, 0, 0, 1e30},
                 {"no delay", 0, vpiSimTime, 0, 0, 1}};
    const struct call call = taken();
    vpiHandle object = find(call.object);
    s_vpi_delay delay;
    s_vpi_time times[VALUES];
    (void)user;
    vpi_printf("%s\n", call.object);
    for (size_t i = 0; i < sizeof forms / sizeof forms[0]; ++i) {
        for (int k = 0; k < VALUES; ++k) {
            times[k].real = forms[i].value;
            times[k].high = 0;
            times[k].low = 1;
        }
        setup(&delay, times, forms[i].count, 0, forms[i].pulse, forms[i].type);
        delay.append_flag = forms[i].append;
        vpi_put_delays(object, &delay);
        const char* reason = error();
        vpi_printf("  %s: %s\n", forms[i].name, reason ? reason : "taken");
    }
    vpi_put_delays(object, 0);
    const char* reason = error();
    vpi_printf("  no descriptor: %s\n", reason ? reason : "taken");
    setup(&delay, 0, 2, 0, 0, vpiSimTime);
    vpi_get_delays(object, &delay);
    reason = error();
    vpi_printf("  no array: %s\n", reason ? reason : "taken");
    return 0;
}

static PLI_INT32 terms(PLI_BYTE8* user) {
    static const struct {
        const char* name;
        PLI_INT32 relation, one;
    } sides[] = {{"in", vpiModPathIn, 0},
                 {"data", vpiModDataPathIn, 0},
                 {"out", vpiModPathOut, 0},
                 {"reference", vpiTchkRefTerm, 1},
                 {"data", vpiTchkDataTerm, 1}};
    const struct call call = taken();
    vpiHandle object = find(call.object);
    const int check = vpi_get(vpiType, object) == vpiTchk;
    (void)user;
    vpi_printf("%s\n", call.object);
    for (size_t i = 0; i < sizeof sides / sizeof sides[0]; ++i) {
        if (sides[i].one != check) continue;
        vpiHandle it = check ? 0 : vpi_iterate(sides[i].relation, object);
        vpiHandle term = check ? vpi_handle(sides[i].relation, object) : it ? vpi_scan(it) : 0;
        for (; term; term = it ? vpi_scan(it) : 0) {
            vpiHandle written = vpi_handle(vpiExpr, term);
            vpi_printf("  %s: %s\n", sides[i].name, vpi_get_str(vpiDecompile, written));
        }
    }
    return 0;
}

/* At the end of compilation, for a design that has "top.early". */
static PLI_INT32 early(p_cb_data data) {
    static const char* const objects[] = {"gate top.g",   "path top.u 0",  "check top.u 0",
                                          "port top.u.a", "assign top 0", "inter top.d.y top.u.a"};
    (void)data;
    if (!vpi_handle_by_name("top.early", 0)) return 0;
    for (size_t i = 0; i < sizeof objects / sizeof objects[0]; ++i) {
        vpiHandle object = find(objects[i]);
        s_vpi_delay delay;
        s_vpi_time times[2] = {{vpiScaledRealTime, 0, 0, 7}, {vpiScaledRealTime, 0, 0, 8}};
        vpi_printf("early %s:", objects[i]);
        show(object, 2, 0, 0, vpiScaledRealTime);
        setup(&delay, times, 2, 0, 0, vpiScaledRealTime);
        vpi_put_delays(object, &delay);
        const char* reason = error();
        vpi_printf("early set %s: %s\n", objects[i], reason ? reason : "done");
    }
    return 0;
}

static void startup(void) {
    static const struct {
        const char* name;
        PLI_INT32 (*call)(PLI_BYTE8*);
    } tasks[] = {{"$delays", delays},
                 {"$set_delays", set_delays},
                 {"$layouts", layouts},
                 {"$refused", refused},
                 {"$terms", terms}};
    for (size_t i = 0; i < sizeof tasks / sizeof tasks[0]; ++i) {
        s_vpi_systf_data data;
        memset(&data, 0, sizeof data);
        data.type = vpiSysTask;
        data.tfname = (PLI_BYTE8*)tasks[i].name;
        data.calltf = tasks[i].call;
        vpi_register_systf(&data);
    }
    s_cb_data compiled;
    memset(&compiled, 0, sizeof compiled);
    compiled.reason = cbEndOfCompile;
    compiled.cb_rtn = early;
    vpi_register_cb(&compiled);
}

void (*vlog_startup_routines[])(void) = {startup, 0};
