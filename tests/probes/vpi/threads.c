// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

/* What an application sees of the threads of a run and of their frames, and
   what it hears of them (IEEE 1800-2023 37.43, 37.44, 38.36.1; the matrix of
   tools/gen_vpi_thread_matrix.py).

   The parameter top.WAY says "started" to hear of every thread and frame from
   the start of the simulation on, or "loaded" to ask for it before there is a
   design. $all does so from there on, and $show prints all threads with their
   frames, as each change of top.n does after $watch. $own hears of the end of
   its thread and its frame. $keep keeps handles to them and to a variable, and
   $left tells which are left. $vars prints the variables of its frame, $put
   gives one a value, and $refuse asks for what is not allowed. $declared
   prints what a scope declares, and what its declarations have without a
   frame; "here" is the scope that the innermost frame is of. A thread or a
   frame has the number of its first appearance. */
#include "sv_vpi_user.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static vpiHandle seen[2][8192];
static int count[2], wrong;

static unsigned now(void) {
    s_vpi_time time = {vpiSimTime, 0, 0, 0};
    vpi_get_time(NULL, &time);
    return time.low;
}

static int number(vpiHandle object) {
    const int frame = vpi_get(vpiType, object) == vpiFrame;
    int i;
    for (i = 0; i < count[frame]; ++i)
        if (seen[frame][i] == object) break;
    if (i == count[frame]) seen[frame][count[frame]++] = object;
    if (!vpi_compare_objects(object, seen[frame][i])) ++wrong;
    return i + 1;
}

/* A statement by its type and line, another object by its type. */
static void where(const char* word, vpiHandle object) {
    vpi_printf(" %s ", word);
    if (!object)
        vpi_printf("nothing");
    else if (vpi_get(vpiType, object) == vpiModule)
        vpi_printf("Module");
    else {
        vpi_printf("%s", vpi_get_str(vpiType, object) + 3);
        vpi_printf(":%d", vpi_get(vpiLineNo, object));
    }
}

static void variables(vpiHandle frame) {
    vpiHandle items = vpi_iterate(vpiAutomatics, frame), item;
    const char* between = "";
    vpi_printf(" {");
    while (items && (item = vpi_scan(items))) {
        s_vpi_value value = {vpiIntVal, {0}};
        if (vpi_handle(vpiFrame, item) != frame || !vpi_get(vpiAutomatic, item) ||
            !vpi_get(vpiHasActual, item) || vpi_get(vpiAllocScheme, item) != vpiAutomaticScheme)
            ++wrong;
        vpi_get_value(item, &value);
        vpi_printf("%s%s", between, vpi_get_str(vpiName, item));
        vpi_printf("=%d", value.value.integer);
        between = " ";
    }
    vpi_printf("}");
}

static void show_frames(vpiHandle thread, vpiHandle frame, int innermost) {
    vpiHandle parent = vpi_handle(vpiParent, frame);
    if (parent) show_frames(thread, parent, 0);
    vpi_printf(" F%d", number(frame));
    where("from", vpi_handle(vpiOrigin, frame));
    where("at", vpi_handle(vpiStmt, frame));
    variables(frame);
    if (vpi_handle(vpiThread, frame) != thread || vpi_get(vpiActive, frame) != innermost) ++wrong;
}

static PLI_INT32 show(PLI_BYTE8* data) {
    vpiHandle threads = vpi_iterate(vpiThread, NULL), thread;
    int active = 0;
    (void)data;
    vpi_printf("@%u\n", now());
    while (threads && (thread = vpi_scan(threads))) {
        vpiHandle parent = vpi_handle(vpiParent, thread), frame = vpi_handle(vpiFrame, thread);
        if (vpi_get(vpiActive, thread)) {
            ++active;
            if (vpi_handle(vpiFrame, NULL) != frame) ++wrong;
        }
        if (parent) {
            /* It is one of the children of its parent. */
            vpiHandle children = vpi_iterate(vpiThread, parent), child;
            int found = 0;
            while (children && (child = vpi_scan(children)))
                found += child == thread;
            if (found != 1) ++wrong;
        }
        vpi_printf(" T%d%s of", number(thread), vpi_get(vpiActive, thread) ? "*" : "");
        if (parent)
            vpi_printf(" T%d", number(parent));
        else
            vpi_printf(" none");
        where("from", vpi_handle(vpiOrigin, thread));
        if (frame) show_frames(thread, frame, 1);
        vpi_printf("\n");
    }
    if (active != 1) ++wrong;
    return 0;
}

static int block(vpiHandle frame) {
    const int origin = vpi_get(vpiType, vpi_handle(vpiOrigin, frame));
    return origin == vpiBegin || origin == vpiNamedBegin || origin == vpiFork ||
           origin == vpiNamedFork || origin == vpiFor || origin == vpiForeachStmt;
}

static PLI_INT32 heard(p_cb_data data) {
    const char* own = data->user_data;
    const int frame = vpi_get(vpiType, data->obj) == vpiFrame;
    const char* what = data->reason == cbStartOfThread  ? "start"
                       : data->reason == cbEnterThread  ? "enter"
                       : data->reason == cbStartOfFrame ? "begin"
                       : data->reason == cbEndOfObject  ? "gone"
                                                        : "end";
    if (data->value || data->index ||
        (data->reason == cbEndOfObject ? data->time != NULL
                                       : !data->time || data->time->low != now()))
        ++wrong;
    vpi_printf("@%u %s%s ", now(), own, what);
    if (!frame) {
        vpi_printf("T%d", number(data->obj));
        where("from", vpi_handle(vpiOrigin, data->obj));
        /* All its frames have ended. */
        if ((data->reason == cbEndOfThread || data->reason == cbEndOfObject) &&
            vpi_handle(vpiFrame, data->obj))
            ++wrong;
    } else {
        vpiHandle thread = vpi_handle(vpiThread, data->obj);
        vpi_printf("F%d of", number(data->obj));
        vpi_printf(" T%d", number(thread));
        where("from", vpi_handle(vpiOrigin, data->obj));
        variables(data->obj);
        if (vpi_handle(vpiFrame, thread) != data->obj) ++wrong;
        /* No statement of it executes: a block, a for or a foreach does. */
        if (vpi_handle(vpiStmt, data->obj) !=
            (block(data->obj) ? vpi_handle(vpiOrigin, data->obj) : NULL))
            ++wrong;
    }
    vpi_printf("\n");
    return 0;
}

static vpiHandle hear(PLI_INT32 reason, vpiHandle object, const char* own) {
    s_vpi_time time = {vpiSimTime, 0, 0, 0};
    s_cb_data data = {0};
    data.reason = reason;
    data.cb_rtn = heard;
    data.obj = object;
    data.time = &time;
    data.user_data = (PLI_BYTE8*)own;
    return vpi_register_cb(&data);
}

static PLI_INT32 all(PLI_BYTE8* data) {
    static const PLI_INT32 reasons[] = {cbStartOfThread, cbEnterThread, cbEndOfThread,
                                        cbStartOfFrame, cbEndOfFrame};
    static vpiHandle placed[5];
    (void)data;
    for (int i = 0; i < 5; ++i) {
        s_cb_data info = {0};
        if (placed[i]) {
            /* The second time, no more. */
            if (!vpi_remove_cb(placed[i])) ++wrong;
            placed[i] = NULL;
            continue;
        }
        placed[i] = hear(reasons[i], NULL, "");
        if (!placed[i]) {
            ++wrong;
            continue;
        }
        vpi_get_cb_info(placed[i], &info);
        if (info.reason != reasons[i] || info.obj || info.cb_rtn != heard) ++wrong;
    }
    return 0;
}

static PLI_INT32 own(PLI_BYTE8* data) {
    vpiHandle frame = vpi_handle(vpiFrame, NULL), cb;
    vpiHandle threads = vpi_iterate(vpiThread, NULL), thread;
    s_cb_data info = {0};
    (void)data;
    while ((thread = vpi_scan(threads)))
        if (vpi_get(vpiActive, thread)) break;
    vpi_release_handle(threads);
    hear(cbEndOfObject, thread, "own ");
    hear(cbEndOfThread, thread, "own ");
    cb = hear(cbEnterThread, thread, "own ");
    vpi_get_cb_info(cb, &info);
    if (info.obj != thread) ++wrong;
    if (!frame) return 0;
    cb = hear(cbEndOfFrame, frame, "own ");
    hear(cbEndOfObject, frame, "own ");
    vpi_get_cb_info(cb, &info);
    if (info.obj != frame || vpi_handle(vpiThread, frame) != thread) ++wrong;
    return 0;
}

static vpiHandle find(const char* name) {
    vpiHandle frame = vpi_handle(vpiFrame, NULL);
    vpiHandle items = vpi_iterate(vpiAutomatics, frame), item, found = NULL;
    while (items && (item = vpi_scan(items)))
        if (strcmp(vpi_get_str(vpiName, item), name) == 0) found = item;
    return found;
}

static const char* argument(int which) {
    static char text[2][64];
    vpiHandle items = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL)), item = NULL;
    s_vpi_value value = {vpiStringVal, {0}};
    for (int i = 0; i <= which; ++i)
        item = vpi_scan(items);
    vpi_release_handle(items);
    vpi_get_value(item, &value);
    snprintf(text[which], sizeof text[which], "%s", value.value.str);
    return text[which];
}

/* The object of a name such as a[1] or s.f in the innermost frame. */
static vpiHandle part(const char* path) {
    char name[64];
    const size_t length = strcspn(path, "[.");
    vpiHandle object;
    snprintf(name, sizeof name, "%.*s", (int)length, path);
    object = find(name);
    path += length;
    while (object && *path) {
        if (*path == '[') {
            int index = 0;
            sscanf(path, "[%d]", &index);
            object = vpi_handle_by_index(object, index);
            path = strchr(path, ']') + 1;
        } else {
            const size_t field = strcspn(path + 1, "[.");
            vpiHandle items = vpi_iterate(vpiMember, object), item, found = NULL;
            snprintf(name, sizeof name, "%.*s", (int)field, path + 1);
            while (items && (item = vpi_scan(items)))
                if (strcmp(vpi_get_str(vpiName, item), name) == 0) found = item;
            object = found;
            path += field + 1;
        }
    }
    return object;
}

static vpiHandle kept[5];
static PLI_INT32 keep(PLI_BYTE8* data) {
    (void)data;
    kept[0] = vpi_handle(vpiFrame, NULL);
    kept[1] = vpi_handle(vpiThread, kept[0]);
    kept[2] = find("a");
    kept[3] = vpi_handle_by_index(kept[2], 0);
    kept[4] = vpi_iterate(vpiAutomatics, kept[0]);
    return 0;
}
static PLI_INT32 left(PLI_BYTE8* data) {
    static const char* const names[] = {"frame", "thread", "variable", "bit", "iterator"};
    s_vpi_error_info error;
    (void)data;
    vpi_printf("@%u", now());
    for (int i = 0; i < 5; ++i) {
        const int type = vpi_get(vpiType, kept[i]);
        const int failed = vpi_chk_error(&error) != 0;
        if (failed != (type == 0)) ++wrong;
        if (type) vpi_printf(" %s", names[i]);
    }
    vpi_printf("\n");
    return 0;
}

static void print_value(vpiHandle object) {
    s_vpi_value value = {vpiObjTypeVal, {0}};
    const int type = vpi_get(vpiType, object);
    if (type == vpiArrayVar || type == vpiNamedEventArray) {
        vpiHandle items = vpi_iterate(type == vpiArrayVar ? vpiReg : vpiNamedEvent, object), item;
        vpi_printf(" [%d]", vpi_get(vpiSize, object));
        while (items && (item = vpi_scan(items)))
            print_value(item);
        return;
    }
    if (type == vpiRealVar || type == vpiShortRealVar)
        value.format = vpiRealVal;
    else if (type == vpiStringVar)
        value.format = vpiStringVal;
    else
        value.format = vpiBinStrVal;
    vpi_get_value(object, &value);
    if (value.format == vpiSuppressVal)
        vpi_printf(" none");
    else if (value.format == vpiRealVal)
        vpi_printf(" %g", value.value.real);
    else
        vpi_printf(" %s", value.value.str);
}

static PLI_INT32 vars(PLI_BYTE8* data) {
    vpiHandle items = vpi_iterate(vpiAutomatics, vpi_handle(vpiFrame, NULL)), item;
    (void)data;
    while (items && (item = vpi_scan(items))) {
        vpi_printf("%s ", vpi_get_str(vpiName, item));
        vpi_printf("%s", vpi_get_str(vpiType, item) + 3);
        print_value(item);
        vpi_printf("\n");
    }
    return 0;
}

static PLI_INT32 one(PLI_BYTE8* data) {
    const char* path = argument(0);
    vpiHandle object = part(path);
    (void)data;
    vpi_printf("%s", path);
    if (!object) {
        vpi_printf(" absent\n");
        return 0;
    }
    vpi_printf(" %s", vpi_get_str(vpiType, object) + 3);
    vpi_printf(" size=%d", vpi_get(vpiSize, object));
    print_value(object);
    vpi_printf("\n");
    return 0;
}

static int in_order(const void* a, const void* b) { return strcmp(a, b); }

static PLI_INT32 declared(PLI_BYTE8* data) {
    static const PLI_INT32 relations[] = {vpiVariables, vpiNamedEvent, vpiNamedEventArray};
    const char* path = argument(0);
    const int here = strcmp(path, "here") == 0;
    vpiHandle scope = here ? vpi_handle(vpiOrigin, vpi_handle(vpiFrame, NULL))
                           : vpi_handle_by_name((PLI_BYTE8*)path, NULL);
    char lines[32][80];
    int found = 0, i;
    (void)data;
    for (i = 0; i < 3; ++i) {
        vpiHandle items = vpi_iterate(relations[i], scope), item;
        while (items && (item = vpi_scan(items))) {
            const int automatic = vpi_get(vpiAutomatic, item);
            s_vpi_value value = {vpiIntVal, {0}};
            s_vpi_error_info error;
            int failed;
            char* to = lines[found++];
            to += sprintf(to, "%s", vpi_get_str(vpiName, item));
            to += sprintf(to, " %s", vpi_get_str(vpiType, item) + 3);
            sprintf(to, automatic ? " automatic" : " static");
            if (vpi_get(vpiHasActual, item) == automatic ||
                vpi_get(vpiAllocScheme, item) != (automatic ? vpiAutomaticScheme : vpiOtherScheme))
                ++wrong;
            if (!vpi_compare_objects(vpi_handle(vpiScope, item), scope)) ++wrong;
            if (!here && !vpi_compare_objects(
                             item, vpi_handle_by_name(vpi_get_str(vpiFullName, item), NULL)))
                ++wrong;
            if (vpi_chk_error(&error)) ++wrong;
            if (vpi_get(vpiType, item) != vpiIntVar) continue;
            vpi_get_value(item, &value);
            failed = vpi_chk_error(&error) != 0;
            if (failed != automatic) ++wrong;
        }
    }
    qsort(lines, found, sizeof *lines, in_order);
    for (i = 0; i < found; ++i)
        vpi_printf("%s\n", lines[i]);
    return 0;
}

static PLI_INT32 put(PLI_BYTE8* data) {
    vpiHandle object = part(argument(0));
    const int type = vpi_get(vpiType, object);
    s_vpi_value value = {vpiBinStrVal, {0}};
    s_vpi_error_info error;
    (void)data;
    if (type == vpiRealVar || type == vpiShortRealVar) {
        value.format = vpiRealVal;
        sscanf(argument(1), "%lf", &value.value.real);
    } else
        value.value.str = (PLI_BYTE8*)argument(1);
    vpi_put_value(object, &value, NULL, vpiNoDelay);
    if (vpi_chk_error(&error)) vpi_printf("%s refused\n", argument(0));
    return 0;
}

static PLI_INT32 changed(p_cb_data data) {
    (void)data;
    ++wrong;
    return 0;
}
static PLI_INT32 shown(p_cb_data data) {
    (void)data;
    return show(NULL);
}
static PLI_INT32 watch(PLI_BYTE8* data) {
    s_cb_data info = {0};
    (void)data;
    info.reason = cbValueChange;
    info.cb_rtn = shown;
    info.obj = vpi_handle_by_name((PLI_BYTE8*)"top.n", NULL);
    if (!vpi_register_cb(&info)) ++wrong;
    return 0;
}

static PLI_INT32 refuse(PLI_BYTE8* data) {
    vpiHandle frame = vpi_handle(vpiFrame, NULL), thread = vpi_handle(vpiThread, frame);
    vpiHandle variable = find("a"), declared = vpi_handle_by_name((PLI_BYTE8*)"top.n", NULL);
    s_vpi_time time = {vpiSimTime, 0, 1, 0};
    s_vpi_value value = {vpiIntVal, {0}};
    s_vpi_error_info error;
    s_cb_data change = {0};
    vpiHandle own = vpi_scan(vpi_iterate(vpiVariables, vpi_handle(vpiOrigin, frame)));
    int refused = 0;
    (void)data;
    refused += !hear(cbStartOfThread, thread, "") && vpi_chk_error(&error);
    refused += !hear(cbStartOfFrame, frame, "") && vpi_chk_error(&error);
    refused += !hear(cbEnterThread, frame, "") && vpi_chk_error(&error);
    refused += !hear(cbEndOfThread, frame, "") && vpi_chk_error(&error);
    refused += !hear(cbEndOfFrame, thread, "") && vpi_chk_error(&error);
    refused += !hear(cbEndOfFrame, declared, "") && vpi_chk_error(&error);
    refused += !hear(cbEndOfObject, NULL, "") && vpi_chk_error(&error);
    /* 37.43, details 2 and 3. */
    change.reason = cbValueChange;
    change.cb_rtn = changed;
    change.obj = variable;
    refused += !vpi_register_cb(&change) && vpi_chk_error(&error);
    refused += !vpi_put_value(variable, &value, &time, vpiInertialDelay) && vpi_chk_error(&error);
    refused += !vpi_handle(vpiScope, frame) && vpi_chk_error(&error);
    refused += !vpi_iterate(vpiAutomatics, thread) && vpi_chk_error(&error);
    refused += !vpi_get_str(vpiName, frame) && vpi_chk_error(&error);
    vpi_printf("%d refused\n", refused);
    /* A declaration is in no frame and has no value of its own. */
    if (vpi_handle(vpiFrame, declared) || vpi_chk_error(&error) ||
        !vpi_get(vpiHasActual, declared) || strcmp(vpi_get_str(vpiName, own), "a") ||
        !vpi_get(vpiAutomatic, own) || vpi_get(vpiHasActual, own) || vpi_handle(vpiFrame, own))
        ++wrong;
    return 0;
}

static PLI_INT32 started(p_cb_data data) {
    s_vpi_value value = {vpiStringVal, {0}};
    (void)data;
    vpi_get_value(vpi_handle_by_name((PLI_BYTE8*)"top.WAY", NULL), &value);
    if (strcmp(value.value.str, "started") == 0) all(NULL);
    return 0;
}

static PLI_INT32 ended(p_cb_data data) {
    (void)data;
    if (wrong) vpi_printf("%d wrong\n", wrong);
    return 0;
}

static void install(void) {
    static const struct {
        const char* name;
        PLI_INT32 (*run)(PLI_BYTE8*);
    } tasks[] = {{"$show", show},     {"$all", all},     {"$own", own},          {"$keep", keep},
                 {"$left", left},     {"$vars", vars},   {"$one", one},          {"$put", put},
                 {"$refuse", refuse}, {"$watch", watch}, {"$declared", declared}};
    FILE* source = fopen("design.sv", "r");
    char line[256];
    s_cb_data data = {0};
    for (unsigned i = 0; i < sizeof tasks / sizeof *tasks; ++i) {
        s_vpi_systf_data task = {vpiSysTask, 0, NULL, NULL, NULL, NULL, NULL};
        task.tfname = (PLI_BYTE8*)tasks[i].name;
        task.calltf = tasks[i].run;
        vpi_register_systf(&task);
    }
    data.reason = cbStartOfSimulation;
    data.cb_rtn = started;
    vpi_register_cb(&data);
    data.reason = cbEndOfSimulation;
    data.cb_rtn = ended;
    vpi_register_cb(&data);
    while (source && fgets(line, sizeof line, source))
        if (strstr(line, "WAY = \"loaded\"")) all(NULL);
    if (source) fclose(source);
}

void (*vlog_startup_routines[])(void) = {install, NULL};
