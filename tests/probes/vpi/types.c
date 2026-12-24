/* Copyright (c) 2026 The kirimasim Authors
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 *
 * Prints the types that the object model gives (IEEE 1800-2023 37.25, 37.26,
 * 37.28): $typeof("name", ...) the whole type of each object, $typedefs the
 * typedefs of the calling module, $params("instance", ...) its parameters and
 * what assigns to them. A name starting with "port ", "result " or "io " is
 * looked for among the ports of an instance, the results of functions and
 * the arguments of tasks. */
#include <stdio.h>
#include <string.h>
#include <sv_vpi_user.h>

static const char* text(PLI_INT32 property, vpiHandle h) {
    const char* s = vpi_get_str(property, h);
    return s ? s : "-";
}
static int number(vpiHandle h) {
    s_vpi_value v;
    v.format = vpiIntVal;
    vpi_get_value(h, &v);
    return v.value.integer;
}
static void range(vpiHandle r) {
    vpiHandle left = vpi_handle(vpiLeftRange, r), right = vpi_handle(vpiRightRange, r);
    if (!left && !right)
        vpi_printf("[]");
    else
        vpi_printf("[%d:%d]", number(left), number(right));
    if (vpi_get(vpiType, r) == vpiRange) vpi_printf("/%d", (int)vpi_get(vpiSize, r));
}
static void type(vpiHandle t, int depth, const char* label) {
    vpi_printf("%*s%s", 2 * depth, "", label);
    if (!t) {
        vpi_printf("none\n");
        return;
    }
    const int kind = vpi_get(vpiType, t);
    vpi_printf("%s", text(vpiType, t));
    vpi_printf(" %s", text(vpiName, t));
    vpiHandle alias = vpi_handle(vpiTypedefAlias, t);
    if (alias) {
        vpi_printf(" of %s", text(vpiType, alias));
        vpi_printf(" %s", text(vpiName, alias));
    }
    const int packed = kind == vpiLogicTypespec || kind == vpiBitTypespec ||
                       kind == vpiPackedArrayTypespec;
    if (packed) vpi_printf(" vector %d", (int)vpi_get(vpiVector, t));
    if (packed || kind == vpiArrayTypespec) {
        vpiHandle it = vpi_iterate(vpiRange, t), one;
        if (it) vpi_printf(" ranges ");
        while (it && (one = vpi_scan(it))) range(one);
        vpi_printf(" outer ");
        range(t);
    }
    if (kind == vpiArrayTypespec) vpi_printf(" %s", text(vpiArrayType, t));
    if (kind == vpiStructTypespec || kind == vpiUnionTypespec)
        vpi_printf(" packed %d tagged %d soft %d", (int)vpi_get(vpiPacked, t),
                   (int)vpi_get(vpiTagged, t), (int)vpi_get(vpiSoft, t));
    vpi_printf("\n");
    if (packed || kind == vpiArrayTypespec)
        if (vpi_get(vpiVector, t) != 0 || kind == vpiArrayTypespec)
            type(vpi_handle(vpiElemTypespec, t), depth + 1, "element ");
    if (kind == vpiArrayTypespec && vpi_get(vpiArrayType, t) == vpiAssocArray)
        type(vpi_handle(vpiIndexTypespec, t), depth + 1, "index ");
    if (kind == vpiEnumTypespec) {
        type(vpi_handle(vpiBaseTypespec, t), depth + 1, "base ");
        vpiHandle it = vpi_iterate(vpiEnumConst, t), one;
        while (it && (one = vpi_scan(it)))
            vpi_printf("%*s%s = %d\n", 2 * depth + 2, "", text(vpiName, one), number(one));
    }
    if (kind == vpiStructTypespec || kind == vpiUnionTypespec) {
        vpiHandle it = vpi_iterate(vpiTypespecMember, t), one;
        while (it && (one = vpi_scan(it))) {
            char label2[64];
            vpiHandle first = vpi_handle(vpiExpr, one);
            char value[16] = "";
            if (first) snprintf(value, sizeof value, " = %d", number(first));
            snprintf(label2, sizeof label2, "member %s%s ", text(vpiName, one), value);
            type(vpi_handle(vpiTypespec, one), depth + 1, label2);
        }
    }
}
static vpiHandle among(PLI_INT32 relation, vpiHandle owner, const char* name) {
    vpiHandle it = vpi_iterate(relation, owner), one;
    while (it && (one = vpi_scan(it)))
        if (!strcmp(text(vpiName, one), name)) return one;
    return NULL;
}
static vpiHandle find(const char* asked, vpiHandle scope) {
    char owner[64];
    const char* space = strchr(asked, ' ');
    if (!space) return vpi_handle_by_name((char*)asked, scope);
    const char* dot = strchr(space, '.');
    snprintf(owner, sizeof owner, "%.*s", dot ? (int)(dot - space - 1) : 60, space + 1);
    vpiHandle h = vpi_handle_by_name(owner, scope);
    if (!strncmp(asked, "result", 6)) return vpi_handle(vpiReturn, h);
    return among(asked[0] == 'p' ? vpiPort : vpiIODecl, h, dot + 1);
}
static vpiHandle next(vpiHandle arguments, char* out, size_t size) {
    s_vpi_value v;
    vpiHandle one = arguments ? vpi_scan(arguments) : NULL;
    if (!one) return NULL;
    v.format = vpiStringVal;
    vpi_get_value(one, &v);
    snprintf(out, size, "%s", v.value.str);
    return one;
}
static PLI_INT32 types(PLI_BYTE8* data) {
    char name[64];
    (void)data;
    vpiHandle call = vpi_handle(vpiSysTfCall, NULL), it = vpi_iterate(vpiArgument, call);
    while (next(it, name, sizeof name)) {
        vpiHandle h = find(name, vpi_handle(vpiScope, call));
        char label[80];
        snprintf(label, sizeof label, "%s: ", name);
        if (!h)
            vpi_printf("%s not found\n", name);
        else
            type(vpi_handle(vpiTypespec, h), 0, label);
    }
    if (vpi_chk_error(NULL)) vpi_printf("error left\n");
    return 0;
}
static PLI_INT32 typedefs(PLI_BYTE8* data) {
    (void)data;
    vpiHandle module = vpi_handle(vpiModule, vpi_handle(vpiSysTfCall, NULL));
    vpiHandle it = vpi_iterate(vpiTypedef, module), one;
    vpi_printf("typedefs:");
    while (it && (one = vpi_scan(it)))
        vpi_printf(" %s%s", text(vpiName, one),
                   vpi_compare_objects(vpi_handle(vpiInstance, one), module) ? "" : "?");
    vpi_printf("\n");
    return 0;
}
static void given(const char* label, vpiHandle e) {
    if (!e)
        vpi_printf(" %s none", label);
    else if (vpi_get(vpiType, e) == vpiConstant || vpi_get(vpiType, e) == vpiOperation)
        vpi_printf(" %s %s", label, text(vpiDecompile, e));
    else
        vpi_printf(" %s %s", label, text(vpiType, e));
}
static PLI_INT32 params(PLI_BYTE8* data) {
    char name[64];
    (void)data;
    vpiHandle call = vpi_handle(vpiSysTfCall, NULL), it = vpi_iterate(vpiArgument, call);
    while (next(it, name, sizeof name)) {
        vpiHandle u = vpi_handle_by_name(name, vpi_handle(vpiScope, call)), one;
        vpiHandle list = vpi_iterate(vpiParameter, u);
        while (list && (one = vpi_scan(list))) {
            vpi_printf("%s.%s", name, text(vpiName, one));
            vpi_printf(" %s local %d", text(vpiType, one), (int)vpi_get(vpiLocalParam, one));
            vpiHandle t = vpi_handle(vpiTypespec, one);
            vpi_printf(" type %s", text(vpiType, t));
            if (vpi_get(vpiType, one) == vpiParameter) {
                vpi_printf(" value %d bounds ", number(one));
                range(one);
            }
            given("default", vpi_handle(vpiExpr, one));
            vpi_printf("\n");
        }
        list = vpi_iterate(vpiParamAssign, u);
        while (list && (one = vpi_scan(list))) {
            vpi_printf("%s assigns %s", name, text(vpiName, vpi_handle(vpiLhs, one)));
            vpi_printf(" by name %d", (int)vpi_get(vpiConnByName, one));
            given("value", vpi_handle(vpiRhs, one));
            vpi_printf("\n");
        }
        list = vpi_iterate(vpiDefParam, vpi_handle(vpiModule, call));
        while (list && (one = vpi_scan(list)))
            if (vpi_compare_objects(vpi_handle(vpiScope, vpi_handle(vpiLhs, one)), u)) {
                vpi_printf("defparam %s", text(vpiName, vpi_handle(vpiLhs, one)));
                given("value", vpi_handle(vpiRhs, one));
                vpi_printf("\n");
            }
    }
    return 0;
}
static void start(void) {
    static const struct {
        const char* name;
        PLI_INT32 (*run)(PLI_BYTE8*);
    } tasks[] = {{"$typeof", types}, {"$typedefs", typedefs}, {"$params", params}};
    for (unsigned i = 0; i < sizeof tasks / sizeof *tasks; ++i) {
        s_vpi_systf_data t = {0};
        t.type = vpiSysTask;
        t.tfname = (char*)tasks[i].name;
        t.calltf = tasks[i].run;
        vpi_register_systf(&t);
    }
}
void (*vlog_startup_routines[])(void) = {start, 0};
