/* Copyright (c) 2026 The kirimasim Authors
   SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception */
/* What drives and loads the nets and variables of a design, and its ports
   (IEEE 1800-2023 37.13 to 37.16, 37.21, 37.46), for
   tools/gen_vpi_connection_matrix.py. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sv_vpi_user.h"

enum { MANY = 64, LONG = 200 };

static const char *text(PLI_INT32 property, vpiHandle object) {
    static char kept[8][LONG];
    static int next;
    char *out = kept[next = (next + 1) % 8];
    const char *got = object ? vpi_get_str(property, object) : NULL;
    snprintf(out, LONG, "%s", got ? got : "-");
    return out;
}

static int position(vpiHandle whole, vpiHandle bit) {
    vpiHandle bits = vpi_iterate(vpiBit, whole), each;
    int at = 0, found = -1;
    while (bits && (each = vpi_scan(bits)) != NULL) {
        if (vpi_compare_objects(each, bit)) found = at;
        ++at;
    }
    return found;
}

static void describe(vpiHandle object, char *out) {
    vpiHandle whole = vpi_handle(vpiParent, object);
    const PLI_INT32 type = vpi_get(vpiType, object);
    switch (type) {
        case vpiContAssign:
            snprintf(out, LONG, "assign %s", text(vpiDecompile, vpi_handle(vpiLhs, object)));
            break;
        case vpiContAssignBit:
            snprintf(out, LONG, "assign %s bit %d", text(vpiDecompile, vpi_handle(vpiLhs, whole)),
                     (int)vpi_get(vpiOffset, object));
            if (position(whole, object) != vpi_get(vpiOffset, object)) strcat(out, " MISPLACED");
            break;
        case vpiPrimTerm:
            snprintf(out, LONG, "term %s.%d", text(vpiName, vpi_handle(vpiPrimitive, object)),
                     (int)vpi_get(vpiTermIndex, object));
            break;
        case vpiPort:
            snprintf(out, LONG, "port %s.%s", text(vpiName, vpi_handle(vpiModule, object)),
                     text(vpiName, object));
            break;
        case vpiPortBit:
            snprintf(out, LONG, "port %s.%s bit %d", text(vpiName, vpi_handle(vpiModule, object)),
                     text(vpiName, whole), position(whole, object));
            break;
        case vpiForce:
            snprintf(out, LONG, "force %s", text(vpiDecompile, vpi_handle(vpiLhs, object)));
            break;
        case vpiAssignStmt:
            snprintf(out, LONG, "hold %s", text(vpiDecompile, vpi_handle(vpiLhs, object)));
            break;
        default: snprintf(out, LONG, "other %s", text(vpiType, object));
    }
}

static int order(const void *a, const void *b) { return strcmp(a, b); }

static const struct {
    PLI_INT32 relation;
    const char *name;
} relations[] = {{vpiDriver, "drivers"},     {vpiLoad, "loads"},
                 {vpiLocalDriver, "local drivers"}, {vpiLocalLoad, "local loads"},
                 {vpiPorts, "ports"},        {vpiPortInst, "port instances"},
                 {vpiPrimTerm, "terminals"}, {vpiContAssign, "assigns"}};

static vpiHandle named(const char *name) {
    vpiHandle scope = vpi_handle(vpiScope, vpi_handle(vpiSysTfCall, NULL));
    vpiHandle object = NULL;
    for (; scope && !object; scope = vpi_handle(vpiScope, scope))
        object = vpi_handle_by_name((PLI_BYTE8 *)name, scope);
    return object;
}

static vpiHandle argument(vpiHandle *arguments, char *out) {
    vpiHandle given = *arguments ? vpi_scan(*arguments) : NULL;
    s_vpi_value value = {vpiStringVal, {0}};
    if (!given) {
        *arguments = NULL;
        return NULL;
    }
    vpi_get_value(given, &value);
    snprintf(out, LONG, "%s", value.value.str);
    return given;
}

/* $meets("names"...): the relations of each that give something. */
static PLI_INT32 meets(PLI_BYTE8 *unused) {
    vpiHandle arguments = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL));
    char name[LONG];
    (void)unused;
    while (argument(&arguments, name)) {
        vpiHandle object = named(name);
        size_t i;
        if (!object) {
            vpi_printf("  %s: not found\n", name);
            continue;
        }
        for (i = 0; i < sizeof relations / sizeof *relations; ++i) {
            char found[MANY][LONG];
            int count = 0, k;
            vpiHandle items = vpi_iterate(relations[i].relation, object), item;
            while (items && (item = vpi_scan(items)) != NULL)
                if (count < MANY) describe(item, found[count++]);
            if (!count) continue;
            qsort(found, (size_t)count, LONG, order);
            vpi_printf("  %s %s:", name, relations[i].name);
            for (k = 0; k < count; ++k)
                vpi_printf("%s %s", k ? "," : "", found[k]);
            vpi_printf("\n");
        }
    }
    return 0;
}

static void connection(const char *label, vpiHandle object) {
    vpiHandle actual;
    if (!object) {
        vpi_printf(" %s -", label);
        return;
    }
    if (vpi_get(vpiType, object) != vpiRefObj) {
        vpi_printf(" %s %s", label, text(vpiDecompile, object));
        return;
    }
    actual = vpi_handle(vpiActual, object);
    vpi_printf(" %s %s->%s", label, text(vpiName, object), text(vpiFullName, actual));
}

static const char *direction(vpiHandle object) {
    switch (vpi_get(vpiDirection, object)) {
        case vpiInput: return "in";
        case vpiOutput: return "out";
        case vpiInout: return "inout";
        case vpiRef: return "ref";
        default: return "none";
    }
}

/* $ports("instances"...): every port and declaration, and the bits of a port
   with what they join. */
static PLI_INT32 ports(PLI_BYTE8 *unused) {
    vpiHandle arguments = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL));
    char name[LONG];
    (void)unused;
    while (argument(&arguments, name)) {
        vpiHandle instance = named(name), items, item;
        items = instance ? vpi_iterate(vpiPort, instance) : NULL;
        vpi_printf("  %s:%s\n", name, items ? "" : " no ports");
        while (items && (item = vpi_scan(items)) != NULL) {
            vpiHandle bits, bit;
            vpi_printf("    %d %s %s size %d%s%s%s%s", (int)vpi_get(vpiPortIndex, item),
                       text(vpiName, item), direction(item), (int)vpi_get(vpiSize, item),
                       vpi_get(vpiScalar, item) == 1 ? " scalar" : "",
                       vpi_get(vpiVector, item) == 1 ? " vector" : "",
                       vpi_get(vpiConnByName, item) ? " by-name" : "",
                       vpi_get(vpiExplicitName, item) ? " explicit" : "");
            if (vpi_get(vpiPortType, item) != vpiPort)
                vpi_printf(" %s", vpi_get(vpiPortType, item) == vpiInterfacePort ? "interface"
                                                                                 : "modport");
            connection("above", vpi_handle(vpiHighConn, item));
            connection("below", vpi_handle(vpiLowConn, item));
            vpi_printf("\n");
            bits = vpi_iterate(vpiBit, item);
            while (bits && (bit = vpi_scan(bits)) != NULL) {
                vpi_printf("      bit");
                connection("above", vpi_handle(vpiHighConn, bit));
                connection("below", vpi_handle(vpiLowConn, bit));
                vpi_printf("%s\n", vpi_compare_objects(vpi_handle(vpiParent, bit), item)
                                       ? ""
                                       : " LOST");
            }
        }
        items = instance ? vpi_iterate(vpiIODecl, instance) : NULL;
        while (items && (item = vpi_scan(items)) != NULL) {
            vpiHandle object = vpi_handle(vpiExpr, item);
            vpi_printf("    declares %s %s", direction(item), text(vpiName, item));
            if (vpi_handle(vpiModport, item)) vpi_printf(" !modport");
            if (vpi_get(vpiType, object) == vpiRefObj)
                vpi_printf(" reference");
            else
                vpi_printf(" size %d%s %s", (int)vpi_get(vpiSize, item),
                           vpi_get(vpiSigned, item) ? " signed" : "", text(vpiName, object));
            vpi_printf("\n");
        }
    }
    return 0;
}

/* $nets("names"...): how each was declared. */
static PLI_INT32 nets(PLI_BYTE8 *unused) {
    vpiHandle arguments = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL));
    static const struct {
        PLI_INT32 property;
        const char *name;
    } flags[] = {{vpiNetDeclAssign, "assigned"},
                 {vpiImplicitDecl, "implicit"},
                 {vpiExplicitScalared, "scalared"},
                 {vpiExplicitVectored, "vectored"}};
    static const struct {
        PLI_INT32 property;
        const char *name;
    } levels[] = {{vpiStrength0, "0"}, {vpiStrength1, "1"}, {vpiChargeStrength, "charge"}};
    char name[LONG];
    size_t i;
    (void)unused;
    while (argument(&arguments, name)) {
        vpiHandle net = named(name);
        vpi_printf("  %s: %s", name, text(vpiNetType, net));
        for (i = 0; i < sizeof flags / sizeof *flags; ++i)
            if (vpi_get(flags[i].property, net)) vpi_printf(" %s", flags[i].name);
        for (i = 0; i < sizeof levels / sizeof *levels; ++i)
            if (vpi_get(levels[i].property, net) != vpiUndefined)
                vpi_printf(" %s:%s", levels[i].name, text(levels[i].property, net));
        vpi_printf("%s\n", vpi_get(vpiLineNo, net) == 0 ? " nowhere" : "");
    }
    return 0;
}

static void startup(void) {
    static struct {
        const char *name;
        PLI_INT32 (*call)(PLI_BYTE8 *);
    } tasks[] = {{"$meets", meets}, {"$ports", ports}, {"$nets", nets}};
    size_t i;
    for (i = 0; i < sizeof tasks / sizeof *tasks; ++i) {
        s_vpi_systf_data data;
        memset(&data, 0, sizeof data);
        data.type = vpiSysTask;
        data.tfname = (PLI_BYTE8 *)tasks[i].name;
        data.calltf = tasks[i].call;
        vpi_register_systf(&data);
    }
}

void (*vlog_startup_routines[])(void) = {startup, NULL};
