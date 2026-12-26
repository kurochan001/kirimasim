// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/* cbValueChange on named events: $watch places a callback on each object that
   its strings name and on each argument that is no string; "<variable>>ev" is
   the event ev of the object in a class variable, and "[n]" after it an
   element. It prints the reason when one is refused. Each call prints the
   time, the object, its index in an array and whether there is a value.
   $unwatch removes the callbacks in the order of their registration, one for
   each call. $again places one whose routine triggers the event that its
   second argument names. */
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <sv_vpi_user.h>
#include <vpi_user.h>

static struct {
    vpiHandle callback, next;
    int array;
    char name[64];
} watched[64];
static int made, removed;

static PLI_INT32 told(p_cb_data data) {
    const int n = (int)(size_t)data->user_data;
    char index[16] = "";
    if (watched[n].array) snprintf(index, sizeof index, " index %d", (int)data->index);
    vpi_printf("%u %s%s %s\n", data->time->low, watched[n].name, index,
               data->value ? "with a value" : "no value");
    if (watched[n].next) {
        s_vpi_value value = {0};
        vpi_put_value(watched[n].next, &value, NULL, vpiNoDelay);
        vpi_printf("%u after the trigger\n", data->time->low);
    }
    return 0;
}
static void place(vpiHandle object, const char* name, vpiHandle next) {
    static s_vpi_time when = {vpiSimTime, 0, 0, 0};
    static s_vpi_value value = {0};
    s_cb_data data = {0};
    s_vpi_error_info error;
    if (!object) {
        vpi_printf("%s: none\n", name);
        return;
    }
    snprintf(watched[made].name, sizeof watched[made].name, "%s", name);
    watched[made].array = vpi_get(vpiType, object) == vpiNamedEventArray;
    watched[made].next = next;
    value.format = vpiBinStrVal;
    data.reason = cbValueChange;
    data.cb_rtn = told;
    data.obj = object;
    data.time = &when;
    data.value = &value;
    data.user_data = (PLI_BYTE8*)(size_t)made;
    watched[made].callback = vpi_register_cb(&data);
    if (watched[made].callback)
        ++made;
    else
        vpi_printf("%s: %s\n", name, vpi_chk_error(&error) ? error.message : "refused");
}
static vpiHandle named(const char* path) {
    char name[64], member[64];
    int index = -1;
    const char* arrow = strchr(path, '>');
    static const PLI_INT32 kinds[] = {vpiNamedEvent, vpiNamedEventArray};
    if (!arrow) return vpi_handle_by_name((PLI_BYTE8*)path, NULL);
    snprintf(name, sizeof name, "%.*s", (int)(arrow - path), path);
    sscanf(arrow + 1, "%63[a-z][%d]", member, &index);
    for (int k = 0; k < 2; ++k) {
        vpiHandle variable = vpi_handle_by_name(name, NULL), one;
        vpiHandle iterator = vpi_iterate(kinds[k], vpi_handle(vpiClassObj, variable));
        while (iterator && (one = vpi_scan(iterator)))
            if (strcmp(vpi_get_str(vpiName, one), member) == 0) {
                vpi_release_handle(iterator);
                return index < 0 ? one : vpi_handle_by_index(one, index);
            }
    }
    return NULL;
}
static PLI_INT32 watch(PLI_BYTE8* data) {
    vpiHandle iterator = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL));
    vpiHandle argument;
    int index = 0;
    (void)data;
    while (iterator && (argument = vpi_scan(iterator))) {
        char label[32], names[1024];
        s_vpi_value value = {0};
        if (vpi_get(vpiType, argument) != vpiConstant) {
            snprintf(label, sizeof label, "argument %d", index++);
            place(argument, label, NULL);
            continue;
        }
        value.format = vpiStringVal;
        vpi_get_value(argument, &value);
        snprintf(names, sizeof names, "%s", value.value.str);
        for (char* path = strtok(names, " "); path; path = strtok(NULL, " "))
            place(named(path), path, NULL);
    }
    return 0;
}
static PLI_INT32 again(PLI_BYTE8* data) {
    vpiHandle iterator = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL));
    vpiHandle first = vpi_scan(iterator);
    (void)data;
    place(first, "again", vpi_scan(iterator));
    vpi_release_handle(iterator);
    return 0;
}
static PLI_INT32 unwatch(PLI_BYTE8* data) {
    (void)data;
    if (removed < made) vpi_remove_cb(watched[removed++].callback);
    return 0;
}
static void enroll(void) {
    static const struct {
        const char* name;
        PLI_INT32 (*routine)(PLI_BYTE8*);
    } tasks[] = {{"$watch", watch}, {"$again", again}, {"$unwatch", unwatch}};
    for (size_t i = 0; i < sizeof tasks / sizeof *tasks; ++i) {
        s_vpi_systf_data data = {vpiSysTask, 0, NULL, tasks[i].routine, NULL, NULL, NULL};
        data.tfname = (PLI_BYTE8*)tasks[i].name;
        vpi_register_systf(&data);
    }
}
void (*vlog_startup_routines[])(void) = {enroll, NULL};
