/* Copyright (c) 2026 The kirimasim Authors
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 *
 * Walks structures, unions and arrays by their members and elements (IEEE
 * 1800-2023 37.16 to 37.18, 37.22, 37.26). $walk(object) prints each part,
 * $invert(object) writes the opposite of its value to each number that has no
 * parts, $watch(object) counts the value changes of each part, and $counts
 * prints the parts that changed. An object is a name, or an argument itself.
 * $variables prints what the scope of the call declares. */
#include <stdio.h>
#include <string.h>
#include <sv_vpi_user.h>

enum { WALK, INVERT, WATCH };
static struct {
    char name[128];
    int count;
} watched[256];
static int watches;

static const char* text(PLI_INT32 property, vpiHandle h) {
    const char* s = h ? vpi_get_str(property, h) : NULL;
    return s ? s : "-";
}
static int number(vpiHandle h) {
    s_vpi_value v;
    v.format = vpiIntVal;
    vpi_get_value(h, &v);
    return v.value.integer;
}
static int structured(int kind) {
    return kind == vpiStructVar || kind == vpiStructNet || kind == vpiUnionVar ||
           kind == vpiUnionNet;
}
static int is_packed(int kind) { return kind == vpiPackedArrayVar || kind == vpiPackedArrayNet; }
static int is_array(int kind) { return kind == vpiArrayVar || kind == vpiNetArray; }
/* The elements of a static array at once are those that it gives one by one.
 * What a container holds is given one by one only (VPI_SPEC.md). */
static void section(vpiHandle h) {
    PLI_INT32 first[8];
    s_vpi_arrayvalue all = {0};
    s_vpi_error_info info;
    vpiHandle it, one;
    int depth = 0, kind;
    for (one = h; one; one = vpi_handle(vpiParent, one)) {
        kind = vpi_get(vpiType, one);
        if (is_array(kind) && vpi_get(vpiArrayType, one) != vpiStaticArray) return;
    }
    it = vpi_iterate(vpiRange, h);
    while (it && (one = vpi_scan(it))) {
        if (!vpi_handle(vpiLeftRange, one)) return;
        first[depth++] = number(vpi_handle(vpiLeftRange, one));
    }
    one = vpi_handle_by_multi_index(h, depth, first);
    kind = vpi_get(vpiType, one);
    all.format = kind == vpiRealVar ? vpiRealVal : vpiVectorVal;
    vpi_get_value_array(h, &all, first, (PLI_UINT32)vpi_get(vpiSize, h));
    if (vpi_chk_error(&info)) {
        if (kind != vpiStringVar && !is_array(kind) &&
            !(structured(kind) && !vpi_get(vpiPacked, one)))
            vpi_printf(" but not at once: %s", info.message);
        return;
    }
    it = vpi_iterate(vpiVarSelect, h);
    for (int i = 0, next = 0; it && (one = vpi_scan(it)); ++i) {
        s_vpi_value v;
        const int words = (vpi_get(vpiSize, one) + 31) / 32;
        int same = 1;
        v.format = (int)all.format;
        vpi_get_value(one, &v);
        if (kind == vpiRealVar)
            same = v.value.real == all.value.reals[i];
        else
            for (int k = 0; k < words; ++k, ++next)
                same = same && v.value.vector[k].aval == all.value.vectors[next].aval &&
                       v.value.vector[k].bval == all.value.vectors[next].bval;
        if (!same) vpi_printf(" but %s has another value at once", text(vpiName, one));
    }
}
static void print(vpiHandle h, int kind, int depth, int named) {
    vpiHandle it, one, type = vpi_handle(vpiTypespec, h);
    vpi_printf("%*s%s:", 2 * depth, "", text(vpiName, h));
    vpi_printf(" %s", text(vpiType, h));
    vpi_printf(" of %s", text(vpiName, type));
    if (kind != vpiStringVar) vpi_printf(" size %d", (int)vpi_get(vpiSize, h));
    if (!is_array(kind))
        vpi_printf(" scalar %d vector %d", (int)vpi_get(vpiScalar, h), (int)vpi_get(vpiVector, h));
    if (structured(kind) || is_packed(kind)) vpi_printf(" packed %d", (int)vpi_get(vpiPacked, h));
    if (structured(kind) && vpi_get(vpiTagged, h)) vpi_printf(" tagged");
    if (structured(kind) && vpi_get(vpiSoft, h)) vpi_printf(" soft");
    if (vpi_get(vpiStructUnionMember, h)) vpi_printf(" member");
    if (vpi_get(vpiPackedArrayMember, h)) vpi_printf(" element");
    one = vpi_handle(vpiParent, h);
    if (one) vpi_printf(" in %s", text(vpiName, one));
    if (one && vpi_compare_objects(one, h)) vpi_printf(" which it is");
    it = vpi_iterate(vpiRange, h);
    if (it) vpi_printf(" ");
    while (it && (one = vpi_scan(it))) {
        /* The bounds of a dimension without elements are NULL. */
        vpiHandle left = vpi_handle(vpiLeftRange, one);
        if (left)
            vpi_printf("[%d:%d]", number(left), number(vpi_handle(vpiRightRange, one)));
        else
            vpi_printf("[]");
    }
    if (!is_array(kind) && !(structured(kind) && !vpi_get(vpiPacked, h))) {
        s_vpi_value v;
        v.format = kind == vpiRealVar || kind == vpiShortRealVar || kind == vpiRealNet ||
                           kind == vpiShortRealNet
                       ? vpiRealVal
                   : kind == vpiStringVar ? vpiStringVal
                                          : vpiHexStrVal;
        vpi_get_value(h, &v);
        if (v.format == vpiSuppressVal)
            vpi_printf(" without a value");
        else if (v.format == vpiRealVal)
            vpi_printf(" = %g", v.value.real);
        else
            vpi_printf(" = %s", v.value.str);
    } else {
        s_vpi_value v;
        s_vpi_error_info info;
        v.format = vpiIntVal;
        vpi_get_value(h, &v);
        if (!vpi_chk_error(&info))
            vpi_printf(" with a value");
        else if ((kind == vpiStructVar || kind == vpiUnionVar) &&
                 strcmp(info.message, "an unpacked structure or union has no value of its own"))
            vpi_printf(" but not since it is a structure: %s", info.message);
        if (kind == vpiStructVar || kind == vpiUnionVar) {
            s_vpi_time soon = {vpiSimTime, 0, 1, 0};
            v.format = vpiIntVal;
            v.value.integer = 1;
            vpi_put_value(h, &v, NULL, vpiNoDelay);
            if (!vpi_chk_error(&info)) vpi_printf(" but takes one");
            vpi_put_value(h, &v, &soon, vpiInertialDelay);
            if (!vpi_chk_error(&info)) vpi_printf(" but takes one later");
        }
    }
    if (is_array(kind) && named) section(h);
    if (named) {
        /* The full name leads back to the object. */
        char full[256];
        snprintf(full, sizeof full, "%s", text(vpiFullName, h));
        one = vpi_handle_by_name(full, NULL);
        if (!one || !vpi_compare_objects(one, h)) vpi_printf(" but not by %s", full);
    }
    vpi_printf("\n");
}
static void invert(vpiHandle h, int kind) {
    s_vpi_value v;
    char digits[128];
    if (kind == vpiRealVar || kind == vpiShortRealVar) {
        v.format = vpiRealVal;
        vpi_get_value(h, &v);
        v.value.real = -v.value.real;
    } else {
        v.format = vpiBinStrVal;
        vpi_get_value(h, &v);
        snprintf(digits, sizeof digits, "%s", v.value.str);
        for (char* c = digits; *c; ++c) *c = *c == '0' ? '1' : *c == '1' ? '0' : *c;
        v.value.str = digits;
    }
    vpi_put_value(h, &v, NULL, vpiNoDelay);
}
static PLI_INT32 changed(p_cb_data data) {
    ++watched[(size_t)data->user_data].count;
    return 0;
}
static void watch(vpiHandle h) {
    s_vpi_time never = {vpiSuppressTime, 0, 0, 0};
    s_vpi_value nothing;
    s_cb_data cb = {0};
    nothing.format = vpiSuppressVal;
    snprintf(watched[watches].name, sizeof watched[0].name, "%s", text(vpiFullName, h));
    cb.reason = cbValueChange;
    cb.cb_rtn = changed;
    cb.obj = h;
    cb.time = &never;
    cb.value = &nothing;
    cb.user_data = (PLI_BYTE8*)(size_t)watches++;
    vpi_register_cb(&cb);
}
static void visit(vpiHandle h, int depth, int action, int named) {
    const int kind = vpi_get(vpiType, h);
    vpiHandle it, one;
    if (action == WALK) print(h, kind, depth, named);
    if (action == WATCH && !is_array(kind) && !(structured(kind) && !vpi_get(vpiPacked, h)))
        watch(h);
    if (structured(kind) || is_packed(kind)) {
        int first = 1;
        it = vpi_iterate(structured(kind) ? vpiMember : vpiElement, h);
        while (it && (one = vpi_scan(it))) {
            if (is_packed(kind) && first &&
                !vpi_compare_objects(
                    one, vpi_handle_by_index(h, number(vpi_handle(vpiLeftRange, h)))))
                vpi_printf("the first element has no index\n");
            /* The other members of a union have the same bits. */
            if (action != INVERT || first || (kind != vpiUnionVar && kind != vpiUnionNet))
                visit(one, depth + 1, action, named);
            first = 0;
        }
    } else if (is_array(kind)) {
        vpiHandle bound = vpi_handle(vpiLeftRange, h);
        const int left = bound ? number(bound) : 0;
        const int right = bound ? number(vpi_handle(vpiRightRange, h)) : 0;
        for (int i = left; bound; i += left <= right ? 1 : -1) {
            visit(vpi_handle_by_index(h, i), depth + 1, action, named);
            if (i == right) break;
        }
    } else if (action == INVERT && kind != vpiStringVar)
        invert(h, kind); /* A string takes no value yet (VPI_SPEC.md). */
}
/* A net, or an array of nets, is among those of its scope and has a type. */
static void net(vpiHandle h, int kind) {
    const int array = kind == vpiNetArray;
    vpiHandle it, one = NULL;
    if (!array && kind != vpiStructNet && kind != vpiUnionNet && kind != vpiPackedArrayNet) return;
    it = vpi_iterate(array ? vpiNetArray : vpiNet, vpi_handle(vpiScope, h));
    while (it && (one = vpi_scan(it)) && !vpi_compare_objects(one, h)) {}
    if (!one) vpi_printf("not among the nets of its scope\n");
    if (vpi_get(vpiNetType, h) <= 0) vpi_printf("without a net type\n");
}
static PLI_INT32 run(PLI_BYTE8* data) {
    vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
    vpiHandle h = vpi_scan(vpi_iterate(vpiArgument, call));
    const int given = vpi_get(vpiType, h) != vpiConstant;
    /* A variable of a call has no full name to look for. */
    const int named = !given || !vpi_get(vpiAutomatic, h);
    if (!given) {
        s_vpi_value v;
        v.format = vpiStringVal;
        vpi_get_value(h, &v);
        h = vpi_handle_by_name(v.value.str, NULL);
    }
    if (!h)
        vpi_printf("not found\n");
    else
        visit(h, 0, (int)(size_t)data, named);
    if (h && !given && (int)(size_t)data == WALK) net(h, vpi_get(vpiType, h));
    s_vpi_error_info info;
    if (vpi_chk_error(&info)) vpi_printf("error left: %s\n", info.message);
    return 0;
}
static PLI_INT32 variables(PLI_BYTE8* data) {
    vpiHandle scope = vpi_handle(vpiScope, vpi_handle(vpiSysTfCall, NULL)), one;
    vpiHandle it = vpi_iterate(vpiVariables, scope);
    (void)data;
    vpi_printf("variables:");
    while (it && (one = vpi_scan(it))) vpi_printf(" %s", text(vpiName, one));
    vpi_printf("\n");
    return 0;
}
static PLI_INT32 counts(PLI_BYTE8* data) {
    (void)data;
    vpi_printf("changed:");
    for (int i = 0; i < watches; ++i) {
        if (watched[i].count) vpi_printf(" %s", watched[i].name);
        if (watched[i].count > 1) vpi_printf("*%d", watched[i].count);
        watched[i].count = 0;
    }
    vpi_printf("\n");
    return 0;
}
static void start(void) {
    static const struct {
        const char* name;
        PLI_INT32 (*run)(PLI_BYTE8*);
        int action;
    } tasks[] = {{"$walk", run, WALK},
                 {"$invert", run, INVERT},
                 {"$watch", run, WATCH},
                 {"$counts", counts, 0},
                 {"$variables", variables, 0}};
    for (unsigned i = 0; i < sizeof tasks / sizeof *tasks; ++i) {
        s_vpi_systf_data t = {0};
        t.type = vpiSysTask;
        t.tfname = (char*)tasks[i].name;
        t.calltf = tasks[i].run;
        t.user_data = (PLI_BYTE8*)(size_t)tasks[i].action;
        vpi_register_systf(&t);
    }
}
void (*vlog_startup_routines[])(void) = {start, 0};
