// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

/* What an application sees of the objects of classes, and what it hears of
   them (IEEE 1800-2023 37.33, 37.61, 38.36.1; the matrix of
   tools/gen_vpi_class_object_matrix.py).

   $members prints what the object of a class variable has, by the name of the
   variable and by the variable as an argument, which must give one handle.
   $field prints a member by its name behind a variable, and $given one that is
   an argument. $set gives a member a value and $watch hears of its changes.
   $hear hears of every object of a class from there on, and $mourn of the end
   of one. $retain keeps handles to an object and to what it has, and $left tells
   which are left. $refuse asks for what is not allowed. An object is named by
   its class and its member "id". */
#include "sv_vpi_user.h"
#include <stdio.h>
#include <string.h>

static int wrong;

static vpiHandle named(const char* path) { return vpi_handle_by_name((PLI_BYTE8*)path, NULL); }

static int failed(void) {
    s_vpi_error_info error;
    return vpi_chk_error(&error) != 0;
}

/* The arguments of the task that runs. */
static vpiHandle given(int which) {
    vpiHandle items = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL)), item = NULL;
    for (int i = 0; i <= which; ++i)
        item = vpi_scan(items);
    vpi_release_handle(items);
    return item;
}
static const char* text(int which) {
    static char kept[4][128];
    s_vpi_value value = {vpiStringVal, {0}};
    vpi_get_value(given(which), &value);
    snprintf(kept[which], sizeof kept[which], "%s", value.value.str);
    return kept[which];
}

static vpiHandle member(vpiHandle object, PLI_INT32 relation, const char* name) {
    vpiHandle items = vpi_iterate(relation, object), item, found = NULL;
    while (items && (item = vpi_scan(items)))
        if (strcmp(vpi_get_str(vpiName, item), name) == 0) found = item;
    return found;
}

static void print_value(vpiHandle object) {
    s_vpi_value value = {vpiBinStrVal, {0}};
    const int type = vpi_get(vpiType, object);
    vpiHandle inner;
    switch (type) {
        case vpiArrayVar:
        case vpiNamedEventArray: {
            vpiHandle items = vpi_iterate(type == vpiArrayVar ? vpiReg : vpiNamedEvent, object);
            const int size = vpi_get(vpiSize, object);
            vpi_printf(" [%d]", size);
            /* The elements of a container are reached by their indices only. */
            if (type == vpiArrayVar && vpi_get(vpiArrayType, object) != vpiStaticArray)
                for (int i = 0; i < size; ++i)
                    print_value(vpi_handle_by_index(object, i));
            while (items && (inner = vpi_scan(items)))
                print_value(inner);
            return;
        }
        case vpiClassVar: {
            s_vpi_value number = {vpiIntVal, {0}};
            inner = vpi_handle(vpiClassObj, object);
            if (!inner) {
                vpi_printf(" null");
                return;
            }
            vpi_get_value(member(inner, vpiVariables, "id"), &number);
            vpi_printf(" #%d", number.value.integer);
            return;
        }
        case vpiVirtualInterfaceVar:
            inner = vpi_handle(vpiActual, object);
            vpi_printf(" %s", inner ? vpi_get_str(vpiFullName, inner) : "null");
            return;
        case vpiNamedEvent: vpi_printf(" event"); return;
        case vpiChandleVar: vpi_printf(" chandle"); return;
        case vpiStringVar: value.format = vpiStringVal; break;
        case vpiRealVar:
        case vpiShortRealVar: value.format = vpiRealVal; break;
        case vpiIntVar: value.format = vpiDecStrVal; break;
        default: break;
    }
    vpi_get_value(object, &value);
    if (value.format == vpiRealVal)
        vpi_printf(" %g", value.value.real);
    else
        vpi_printf(" %s", value.value.str);
}

/* The class of an object without its scope, and the number that it has. */
static void who(vpiHandle object) {
    s_vpi_value value = {vpiIntVal, {0}};
    vpi_get_value(member(object, vpiVariables, "id"), &value);
    vpi_printf(" %s", vpi_get_str(vpiName, vpi_handle(vpiClassTypespec, object)));
    vpi_printf("#%d", value.value.integer);
}

static void describe(vpiHandle item) {
    const int random = vpi_get(vpiRandType, item);
    const int visible = vpi_get(vpiVisibility, item);
    vpi_printf(" %s", vpi_get_str(vpiName, item));
    vpi_printf(" %s", vpi_get_str(vpiType, item) + 3);
    print_value(item);
    if (visible != vpiPublicVis) vpi_printf(visible == vpiLocalVis ? " local" : " protected");
    if (vpi_get(vpiConstantVariable, item)) vpi_printf(" const");
    if (random != vpiNotRand)
        vpi_printf(" %s%s", random == vpiRand ? "rand" : "randc",
                   vpi_get(vpiIsRandomized, item) ? "" : "-off");
    else if (vpi_get(vpiIsRandomized, item))
        ++wrong;
}

/* A member that each object has: 37.3.7, 37.17, details 25 and 26, 37.61. */
static void check_dynamic(vpiHandle item, vpiHandle prefix) {
    const int scheme = prefix ? vpi_get(vpiAllocScheme, prefix) : vpiDynamicScheme;
    if (vpi_handle(vpiPrefix, item) != prefix || vpi_handle(vpiParent, item) != prefix) ++wrong;
    if (!vpi_get(vpiAutomatic, item) || vpi_get(vpiAllocScheme, item) != scheme) ++wrong;
    if (!vpi_get(vpiHasActual, item)) ++wrong;
    if (failed()) ++wrong;
    if (vpi_get_str(vpiFullName, item)) ++wrong;
    (void)failed();
}

static void show(vpiHandle object) {
    static const struct {
        PLI_INT32 relation;
        const char* name;
    } relations[] = {{vpiVariables, "variables"},    {vpiNamedEvent, "events"},
                     {vpiNamedEventArray, "arrays"}, {vpiVirtualInterfaceVar, "interfaces"},
                     {vpiMethods, "methods"},        {vpiConstraint, "constraints"},
                     {vpiParameter, "parameters"},   {vpiInternalScope, "scopes"}};
    vpi_printf("object");
    who(object);
    vpi_printf("\n");
    if (vpi_get(vpiType, object) != vpiClassObj || !vpi_get(vpiAutomatic, object) ||
        vpi_get(vpiAllocScheme, object) != vpiDynamicScheme || vpi_get(vpiObjId, object) <= 0 ||
        vpi_get64(vpiObjId, object) != vpi_get(vpiObjId, object))
        ++wrong;
    for (unsigned i = 0; i < sizeof relations / sizeof *relations; ++i) {
        const PLI_INT32 relation = relations[i].relation;
        vpiHandle items = vpi_iterate(relation, object), item;
        if (!items) continue;
        vpi_printf(" %s:\n", relations[i].name);
        while ((item = vpi_scan(items))) {
            const int variable = i < 4;
            vpi_printf(" ");
            if (variable) {
                describe(item);
                if (vpi_get(vpiArrayMember, item)) vpi_printf(" element");
                if (vpi_get(vpiAllocScheme, item) == vpiDynamicScheme) {
                    if (!vpi_get(vpiArrayMember, item)) check_dynamic(item, NULL);
                } else
                    vpi_printf(" %s", vpi_get_str(vpiFullName, item));
            } else if (relation == vpiConstraint) {
                vpi_printf(" %s", vpi_get_str(vpiName, item));
                vpi_printf(vpi_get(vpiIsConstraintEnabled, item) ? "" : " off");
                if (vpi_handle(vpiParent, item) != object) ++wrong;
            } else {
                vpiHandle scope = vpi_handle(vpiScope, item);
                vpi_printf(" %s", vpi_get_str(vpiName, item));
                vpi_printf(" %s", vpi_get_str(vpiType, item) + 3);
                vpi_printf(" of %s", scope ? vpi_get_str(vpiName, scope) : "nothing");
            }
            vpi_printf("\n");
        }
    }
    if (failed()) ++wrong;
}

static PLI_INT32 members(PLI_BYTE8* data) {
    static vpiHandle last;
    vpiHandle variable = named(text(0)), object = vpi_handle(vpiClassObj, variable);
    (void)data;
    if (failed()) ++wrong;
    if (vpi_get(vpiType, given(1)) == vpiClassVar && vpi_handle(vpiClassObj, given(1)) != object)
        ++wrong;
    vpi_printf("%s", text(0));
    if (!object) {
        if (vpi_get(vpiObjId, variable) != 0) ++wrong;
        vpi_printf(" null\n");
        return 0;
    }
    if (vpi_get(vpiObjId, variable) != vpi_get(vpiObjId, object)) ++wrong;
    if (object == last) {
        vpi_printf(" the same\n");
        return 0;
    }
    last = object;
    vpi_printf(" ");
    show(object);
    return 0;
}

/* A part is behind the same variable, and its text goes on from that of the
   whole (37.59). */
static void check_part(vpiHandle whole, vpiHandle part) {
    char before[128];
    const char* after;
    (void)failed();
    if (!part) return;
    if (vpi_handle(vpiPrefix, part) != vpi_handle(vpiPrefix, whole)) ++wrong;
    /* An event is no expression. */
    if (vpi_get(vpiType, whole) == vpiNamedEventArray) return;
    snprintf(before, sizeof before, "%s", vpi_get_str(vpiDecompile, whole));
    after = vpi_get_str(vpiDecompile, part);
    if (!strchr(before, '.') || !after || strncmp(after, before, strlen(before)) != 0 ||
        after[strlen(before)] != '[')
        ++wrong;
    if (failed()) ++wrong;
}
static PLI_INT32 field(PLI_BYTE8* data) {
    const char* path = text(0);
    vpiHandle item = named(path);
    (void)data;
    vpi_printf("%s", path);
    if (!item) {
        vpi_printf(" absent\n");
        (void)failed();
        return 0;
    }
    describe(item);
    if (vpi_get(vpiAutomatic, item)) {
        /* The variable before the last name. */
        char before[128];
        vpiHandle prefix;
        snprintf(before, sizeof before, "%s", path);
        *strrchr(before, '.') = '\0';
        prefix = named(before);
        if (!vpi_compare_objects(prefix, vpi_handle(vpiPrefix, item))) ++wrong;
        check_dynamic(item, vpi_handle(vpiPrefix, item));
        if (!vpi_compare_objects(named(path), item)) ++wrong;
        check_part(item, vpi_handle_by_index(item, 0));
    } else
        vpi_printf(" %s", vpi_get_str(vpiFullName, item));
    vpi_printf("\n");
    return 0;
}

/* An expression of the source with a prefix (37.61). */
static PLI_INT32 argument(PLI_BYTE8* data) {
    vpiHandle item = given(0), prefix = vpi_handle(vpiPrefix, item);
    (void)data;
    vpi_printf("%s", vpi_get_str(vpiDecompile, item));
    vpi_printf(
        " behind %s",
        prefix ? vpi_get_str(vpi_get(vpiType, prefix) == vpiClockingBlock ? vpiName : vpiDecompile,
                             prefix)
               : "nothing");
    if (vpi_get(vpiType, item) == vpiMethodFuncCall) vpi_printf(" method of");
    if (prefix) {
        vpi_printf(" %s", vpi_get_str(vpiType, prefix) + 3);
        if (vpi_get(vpiAllocScheme, item) != vpi_get(vpiAllocScheme, prefix)) ++wrong;
        vpi_printf(vpi_get(vpiHasActual, item) ? " actual" : " none");
    }
    vpi_printf("\n");
    if (failed()) ++wrong;
    return 0;
}

static PLI_INT32 set(PLI_BYTE8* data) {
    vpiHandle item = named(text(0));
    const int type = vpi_get(vpiType, item);
    s_vpi_value value = {vpiBinStrVal, {0}};
    (void)data;
    if (type == vpiRealVar) {
        value.format = vpiRealVal;
        sscanf(text(1), "%lf", &value.value.real);
    } else
        value.value.str = (PLI_BYTE8*)text(1);
    vpi_put_value(item, &value, NULL, vpiNoDelay);
    if (failed()) vpi_printf("%s refused\n", text(0));
    return 0;
}

static PLI_INT32 changed(p_cb_data data) {
    vpi_printf("%s:", data->user_data);
    if (data->reason != cbValueChange) ++wrong;
    print_value(data->obj);
    vpi_printf("\n");
    return 0;
}
static PLI_INT32 watch(PLI_BYTE8* data) {
    static char names[8][64];
    static int count;
    s_cb_data info = {0};
    (void)data;
    snprintf(names[count], sizeof names[count], "%s", text(0));
    info.reason = cbValueChange;
    info.cb_rtn = changed;
    info.obj = named(text(0));
    info.user_data = names[count++];
    if (!vpi_register_cb(&info)) vpi_printf("%s refused\n", text(0));
    (void)failed();
    return 0;
}

static PLI_INT32 heard(p_cb_data data) {
    static vpiHandle last;
    vpiHandle object = data->obj;
    /* An object has gone when the application hears of the next. */
    if (data->reason == cbReclaimObj && object != last) {
        if (last && vpi_get(vpiType, last) != 0) ++wrong;
        (void)failed();
        last = object;
    }
    if (data->reason == cbCreateObj ? !data->time : data->time != NULL) ++wrong;
    if (vpi_get(vpiType, object) != vpiClassObj || data->value) ++wrong;
    vpi_printf("%s%s", data->user_data,
               data->reason == cbCreateObj    ? "made"
               : data->reason == cbReclaimObj ? "reclaimed"
                                              : "gone");
    who(object);
    vpi_printf("\n");
    if (failed()) ++wrong;
    return 0;
}
static vpiHandle listen(PLI_INT32 reason, vpiHandle object, const char* prefix) {
    s_vpi_time time = {vpiSimTime, 0, 0, 0};
    s_cb_data info = {0};
    info.reason = reason;
    info.cb_rtn = heard;
    info.obj = object;
    info.time = &time;
    info.user_data = (PLI_BYTE8*)prefix;
    return vpi_register_cb(&info);
}
/* Every object of the class that a variable is declared with. */
static PLI_INT32 hear(PLI_BYTE8* data) {
    vpiHandle type = vpi_handle(vpiClassTypespec, named(text(0)));
    (void)data;
    if (!listen(cbCreateObj, type, "") || !listen(cbReclaimObj, type, "")) ++wrong;
    if (failed()) ++wrong;
    return 0;
}
static PLI_INT32 mourn(PLI_BYTE8* data) {
    vpiHandle object = vpi_handle(vpiClassObj, named(text(0))), cb;
    s_cb_data info = {0};
    (void)data;
    if (!listen(cbEndOfObject, object, "own ")) ++wrong;
    cb = listen(cbReclaimObj, object, "own ");
    vpi_get_cb_info(cb, &info);
    if (info.obj != object || info.reason != cbReclaimObj || failed()) ++wrong;
    return 0;
}

static vpiHandle kept[5];
static PLI_INT32 hold(PLI_BYTE8* data) {
    (void)data;
    kept[0] = vpi_handle(vpiClassObj, named(text(0)));
    kept[1] = member(kept[0], vpiVariables, "id");
    kept[2] = vpi_handle_by_index(kept[1], 0);
    kept[3] = member(kept[0], vpiConstraint, "c");
    kept[4] = vpi_iterate(vpiVariables, kept[0]);
    return 0;
}
static PLI_INT32 left(PLI_BYTE8* data) {
    static const char* const names[] = {"object", "property", "bit", "constraint", "iterator"};
    (void)data;
    vpi_printf("left:");
    for (int i = 0; i < 5; ++i) {
        const int type = kept[i] ? vpi_get(vpiType, kept[i]) : 0;
        if (failed() != (type == 0)) ++wrong;
        if (type) vpi_printf(" %s", names[i]);
    }
    vpi_printf("\n");
    return 0;
}

/* The objects of two variables, and what each of them has. */
static PLI_INT32 apart(PLI_BYTE8* data) {
    static const char* const names[] = {"object", "property", "constraint"};
    vpiHandle parts[2][3];
    (void)data;
    for (int i = 0; i < 2; ++i) {
        parts[i][0] = vpi_handle(vpiClassObj, named(text(i)));
        parts[i][1] = member(parts[i][0], vpiVariables, "id");
        parts[i][2] = member(parts[i][0], vpiConstraint, "c");
    }
    vpi_printf("same:");
    for (int i = 0; i < 3; ++i) {
        if (!vpi_compare_objects(parts[0][i], parts[0][i])) ++wrong;
        if (vpi_compare_objects(parts[0][i], parts[1][i])) vpi_printf(" %s", names[i]);
    }
    vpi_printf("\n");
    if (failed()) ++wrong;
    return 0;
}

/* The first elements of two queues. */
static PLI_INT32 elements(PLI_BYTE8* data) {
    vpiHandle left = vpi_handle_by_index(named(text(0)), 0);
    vpiHandle right = vpi_handle_by_index(named(text(1)), 0);
    (void)data;
    vpi_printf("%s\n", vpi_compare_objects(left, right) ? "same" : "different");
    if (!left || !right || failed()) ++wrong;
    return 0;
}

/* The event, or the object that a variable refers to, that has a name. */
static vpiHandle resource(void) {
    vpiHandle item = named(text(0));
    return vpi_get(vpiType, item) == vpiClassVar ? vpi_handle(vpiClassObj, item) : item;
}
static int by_text(const void* left, const void* right) { return strcmp(left, right); }
/* The threads that wait, each by the name of its first block, in the order of
   the names. */
static PLI_INT32 waiting(PLI_BYTE8* data) {
    char names[8][32];
    int count = 0;
    vpiHandle items = vpi_iterate(vpiWaitingProcesses, resource()), thread;
    (void)data;
    while (items && (thread = vpi_scan(items))) {
        const char* name = vpi_get_str(vpiName, vpi_handle(vpiOrigin, thread));
        if (vpi_get(vpiType, thread) != vpiThread || vpi_get(vpiActive, thread)) ++wrong;
        snprintf(names[count++], sizeof *names, "%s", name ? name : "?");
    }
    qsort(names, (size_t)count, sizeof *names, by_text);
    vpi_printf("%s:%s", text(0), count ? "" : " nobody");
    for (int i = 0; i < count; ++i)
        vpi_printf(" %s", names[i]);
    vpi_printf("\n");
    if (failed()) ++wrong;
    return 0;
}
/* The handle of a first message stands for the first place of the mailbox. */
static vpiHandle place, mailbox;
static PLI_INT32 first(PLI_BYTE8* data) {
    s_vpi_value value = {vpiIntVal, {0}};
    (void)data;
    vpi_get_value(place, &value);
    vpi_printf("first %d\n", value.value.integer);
    if (failed()) ++wrong;
    return 0;
}
static PLI_INT32 messages(PLI_BYTE8* data) {
    vpiHandle whole = resource(), items = vpi_iterate(vpiMessages, whole), item, last = NULL, part;
    const int refused = failed();
    (void)data;
    vpi_printf("%s%s", text(0), refused ? " refused" : items ? " holds" : " is empty");
    for (; items && (item = vpi_scan(items)); last = item) {
        if (!last) {
            /* It is the first message of the same mailbox, or of another one. */
            if (place && vpi_compare_objects(place, item) != (whole == mailbox)) ++wrong;
            if (whole == mailbox && place != item) ++wrong;
            place = item;
            mailbox = whole;
        }
        vpi_printf(" %s", vpi_get_str(vpiType, item) + 3);
        print_value(item);
        if (vpi_handle(vpiParent, item) || (last && vpi_compare_objects(last, item))) ++wrong;
        if (vpi_get(vpiArrayMember, item) || vpi_iterate(vpiIndex, item)) ++wrong;
        if (vpi_handle(vpiIndex, item) || !failed()) ++wrong;
        if (!vpi_handle(vpiTypespec, item) || failed()) ++wrong;
        if (vpi_get_str(vpiName, item) || !failed()) ++wrong;
        if ((part = vpi_handle_by_index(item, 0))) {
            if (!vpi_compare_objects(vpi_handle(vpiParent, part), item)) ++wrong;
            if (failed() || vpi_get_str(vpiName, part) || !failed()) ++wrong;
        }
        (void)failed();
    }
    vpi_printf("\n");
    return 0;
}

static PLI_INT32 refuse(PLI_BYTE8* data) {
    vpiHandle variable = named(text(0)), object = vpi_handle(vpiClassObj, variable);
    vpiHandle type = vpi_handle(vpiClassTypespec, object);
    vpiHandle id = member(object, vpiVariables, "id");
    vpiHandle event = member(object, vpiNamedEvent, "e");
    vpiHandle fixed = member(object, vpiVariables, "k");
    s_vpi_time time = {vpiSimTime, 0, 1, 0};
    s_vpi_value value = {vpiIntVal, {0}};
    s_cb_data change = {0};
    int refused = 0;
    (void)data;
    /* 38.36.1: the class for all of its objects, or one of them. */
    refused += !listen(cbCreateObj, object, "") && failed();
    refused += !listen(cbCreateObj, variable, "") && failed();
    refused += !listen(cbCreateObj, NULL, "") && failed();
    refused += !listen(cbReclaimObj, variable, "") && failed();
    refused += !listen(cbReclaimObj, NULL, "") && failed();
    refused += !listen(cbEndOfObject, type, "") && failed();
    refused += !listen(cbEndOfObject, id, "") && failed();
    refused += !vpi_put_value(id, &value, &time, vpiInertialDelay) && failed();
    change.reason = cbValueChange;
    change.cb_rtn = changed;
    change.obj = fixed;
    vpi_put_value(fixed, &value, NULL, vpiNoDelay);
    refused += failed();
    refused += !vpi_get_str(vpiName, object) && failed();
    refused += !vpi_iterate(vpiMember, object) && failed();
    vpi_get(vpiSize, object);
    refused += failed();
    (void)event;
    vpi_printf("%d refused\n", refused);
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
    } tasks[] = {{"$members", members}, {"$field", field}, {"$given", argument},
                 {"$set", set},         {"$watch", watch}, {"$hear", hear},
                 {"$mourn", mourn},     {"$retain", hold}, {"$left", left},
                 {"$refuse", refuse},   {"$apart", apart},
                 {"$waiting", waiting}, {"$messages", messages}, {"$first", first},
                 {"$elements", elements}};
    s_cb_data data = {0};
    for (unsigned i = 0; i < sizeof tasks / sizeof *tasks; ++i) {
        s_vpi_systf_data task = {vpiSysTask, 0, NULL, NULL, NULL, NULL, NULL};
        task.tfname = (PLI_BYTE8*)tasks[i].name;
        task.calltf = tasks[i].run;
        vpi_register_systf(&task);
    }
    data.reason = cbEndOfSimulation;
    data.cb_rtn = ended;
    vpi_register_cb(&data);
}

void (*vlog_startup_routines[])(void) = {install, NULL};
