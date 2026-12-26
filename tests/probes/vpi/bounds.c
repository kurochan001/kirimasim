// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/* The bounds of objects: $bounds prints, for each argument and for each object
   that the string at the end of the call names, its size, sign, scalar and
   vector flags, its bounds, its bits by index and by name, and what the object
   holds after its left bit has been inverted through its name. */
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <sv_vpi_user.h>
#include <vpi_user.h>

static void text(vpiHandle object, char* out, size_t size) {
    s_vpi_value value = {0};
    value.format = vpiBinStrVal;
    vpi_get_value(object, &value);
    snprintf(out, size, "%s", value.value.str ? value.value.str : "none");
}
static int bound(PLI_INT32 which, vpiHandle object, int* out) {
    s_vpi_value value = {0};
    vpiHandle expression = vpi_handle(which, object);
    if (!expression) return 0;
    value.format = vpiIntVal;
    vpi_get_value(expression, &value);
    *out = value.value.integer;
    return 1;
}
static void describe(const char* label, const char* path, vpiHandle object) {
    char value[80];
    int left = 0, right = 0;
    if (!object) {
        vpi_printf("%s: none\n", label);
        return;
    }
    text(object, value, sizeof value);
    vpi_printf("%s: value %s size %d signed %d scalar %d vector %d", label, value,
               (int)vpi_get(vpiSize, object), (int)vpi_get(vpiSigned, object),
               (int)vpi_get(vpiScalar, object), (int)vpi_get(vpiVector, object));
    if (!vpi_get(vpiVector, object)) {
        vpi_printf("\n");
        return;
    }
    if (!bound(vpiLeftRange, object, &left) || !bound(vpiRightRange, object, &right)) {
        vpi_printf(" no bounds\n");
        return;
    }
    vpi_printf(" bounds %d %d bits", left, right);
    for (int step = left < right ? 1 : -1, i = left; i != right + step; i += step) {
        vpiHandle bit = vpi_handle_by_index(object, i);
        if (bit) text(bit, value, sizeof value);
        vpi_printf(" %s", bit ? value : "none");
    }
    if (path) {
        char name[256];
        vpiHandle bit;
        vpi_printf(" names");
        for (int step = left < right ? 1 : -1, i = left; i != right + step; i += step) {
            snprintf(name, sizeof name, "%s[%d]", path, i);
            bit = vpi_handle_by_name(name, NULL);
            if (bit) text(bit, value, sizeof value);
            vpi_printf(" %s", bit ? value : "none");
        }
        snprintf(name, sizeof name, "%s[%d]", path, left);
        bit = vpi_handle_by_name(name, NULL);
        if (bit) {
            s_vpi_value put = {0};
            text(bit, value, sizeof value);
            put.format = vpiScalarVal;
            put.value.scalar = value[0] == '1' ? vpi0 : vpi1;
            vpi_put_value(bit, &put, NULL, vpiNoDelay);
            text(object, value, sizeof value);
            vpi_printf(" then %s", value);
        }
    }
    vpi_printf("\n");
}
static PLI_INT32 called(PLI_BYTE8* data) {
    vpiHandle iterator = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL));
    vpiHandle argument;
    int index = 0;
    (void)data;
    while (iterator && (argument = vpi_scan(iterator))) {
        char label[16], names[1024];
        s_vpi_value value = {0};
        if (vpi_get(vpiType, argument) != vpiConstant) {
            snprintf(label, sizeof label, "%d", index++);
            describe(label, NULL, argument);
            continue;
        }
        value.format = vpiStringVal;
        vpi_get_value(argument, &value);
        snprintf(names, sizeof names, "%s", value.value.str);
        for (char* path = strtok(names, " "); path; path = strtok(NULL, " "))
            describe(path, path, vpi_handle_by_name(path, NULL));
    }
    return 0;
}
static void enroll(void) {
    s_vpi_systf_data data = {vpiSysTask, 0, "$bounds", called, NULL, NULL, NULL};
    vpi_register_systf(&data);
}
void (*vlog_startup_routines[])(void) = {enroll, NULL};
