// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// IEEE 1800-2023 38.16, 38.35. Cross a descending outer range in each transfer.
#include <stddef.h>
#include <vpi_user.h>

static int words(vpiHandle array) {
    PLI_INT32 at[] = {1, -1};
    PLI_BYTE8 bytes[4 * 18] = {0};
    for (int i = 0; i < 4; ++i) {
        bytes[i * 18] = (PLI_BYTE8)(34 + i * 4);
        bytes[i * 18 + 8] = (PLI_BYTE8)0xf9;
        bytes[i * 18 + 9] = 3;
    }
    s_vpi_arrayvalue data = {0};
    data.format = vpiRawFourStateVal;
    data.value.rawvals = bytes;
    vpi_put_value_array(array, &data, at, 4);
    if (vpi_chk_error(NULL)) return 0;
    s_vpi_vecval groups[14] = {{0}};
    groups[0].aval = 51;
    groups[13].aval = 71;
    data.format = vpiVectorVal;
    data.flags = vpiUserAllocFlag;
    data.value.vectors = groups + 1;
    vpi_get_value_array(array, &data, at, 4);
    if (data.value.vectors != groups + 1 || groups[0].aval != 51 || groups[13].aval != 71) return 0;
    for (unsigned i = 0; i < 4; ++i) {
        s_vpi_vecval* p = groups + 1 + i * 3;
        if (p[0].aval != 34 + 4 * i || p[0].bval != 3 || p[1].aval || p[1].bval ||
            p[2].aval != 25 || p[2].bval)
            return 0;
    }
    vpiHandle row = vpi_handle_by_index(array, 0);
    PLI_INT32 column = -2;
    data.format = vpiRawFourStateVal;
    data.flags = 0;
    vpi_get_value_array(row, &data, &column, 2);
    if (!data.value.rawvals || data.value.rawvals[0] != 42 || data.value.rawvals[9] != 3 ||
        data.value.rawvals[18] != 46 || data.value.rawvals[27] != 3)
        return 0;
    vpi_get_value_array(row, &data, &column, 4);
    if (data.value.rawvals || vpi_chk_error(NULL) != vpiError) return 0;
    data.format = vpiRawTwoStateVal;
    vpi_get_value_array(array, &data, at, 4);
    return data.value.rawvals && data.value.rawvals[8] == 25 && data.value.rawvals[9] == 38;
}

static int clocks(vpiHandle array) {
    PLI_INT32 at = 2;
    s_vpi_time times[] = {{vpiSimTime, 1, 9, 0}, {vpiScaledRealTime, 0, 0, 2.0}};
    s_vpi_arrayvalue data = {0};
    data.format = vpiTimeVal;
    data.value.times = times;
    vpi_put_value_array(array, &data, &at, 2);
    if (vpi_chk_error(NULL) != vpiError) return 0;
    vpi_get_value_array(array, &data, &at, 2);
    if (!data.value.times || data.value.times[0].low != 4 || data.value.times[1].low != 5) return 0;
    data.value.times = times;
    data.flags = vpiOneValue | vpiNoDelay;
    vpi_put_value_array(array, &data, &at, 2);
    return !vpi_chk_error(NULL);
}

static int samples(vpiHandle array) {
    PLI_INT32 at = 4;
    float sample[] = {-1.25f, 0.5f};
    s_vpi_arrayvalue data = {0};
    data.format = vpiShortRealVal;
    data.value.shortreals = sample;
    data.flags = vpiInertialDelay;
    vpi_put_value_array(array, &data, &at, 2);
    if (vpi_chk_error(NULL) != vpiError) return 0;
    data.flags = 0;
    vpi_put_value_array(array, &data, &at, 2);
    if (vpi_chk_error(NULL)) return 0;
    data.format = vpiIntVal;
    vpi_get_value_array(array, &data, &at, 2);
    if (data.value.integers || vpi_chk_error(NULL) != vpiError) return 0;
    data.format = vpiShortRealVal;
    vpi_get_value_array(array, &data, &at, 2);
    if (!data.value.shortreals || data.value.shortreals[1] != sample[1]) return 0;
    s_vpi_value scalar = {0};
    scalar.format = vpiRealVal;
    vpi_get_value(vpi_handle_by_index(array, at), &scalar);
    return scalar.value.real == sample[0];
}

static int numbers(void) {
    PLI_INT32 at = 0;
    s_vpi_arrayvalue data = {0};
    PLI_INT16 small[] = {-12, 95};
    vpiHandle pair = vpi_handle_by_name("top.pair", NULL);
    data.format = vpiShortIntVal;
    data.value.shortints = small;
    vpi_put_value_array(pair, &data, &at, 2);
    if (vpi_chk_error(NULL)) return 0;
    data.format = vpiLongIntVal;
    vpi_get_value_array(pair, &data, &at, 2);
    if (!data.value.longints || data.value.longints[0] != -12 || data.value.longints[1] != 95)
        return 0;
    PLI_INT64 counters[] = {-1, 0x100000001LL};
    data.value.longints = counters;
    vpi_put_value_array(vpi_handle_by_name("top.counts", NULL), &data, &at, 2);
    if (vpi_chk_error(NULL)) return 0;
    PLI_REAL64 readings[] = {1.25, -7.5};
    data.format = vpiRealVal;
    data.value.reals = readings;
    vpiHandle levels = vpi_handle_by_name("top.levels", NULL);
    vpi_put_value_array(levels, &data, &at, 2);
    if (vpi_chk_error(NULL)) return 0;
    vpi_get_value_array(levels, &data, &at, 2);
    if (!data.value.reals || data.value.reals[1] != readings[1]) return 0;
    vpiHandle wires = vpi_handle_by_name("top.wires", NULL);
    data.format = vpiIntVal;
    vpi_get_value_array(wires, &data, &at, 2);
    if (!data.value.integers || data.value.integers[0] != 9 || data.value.integers[1] != 33)
        return 0;
    PLI_INT32 deposited[] = {3, 34};
    data.value.integers = deposited;
    vpi_put_value_array(wires, &data, &at, 2);
    if (vpi_chk_error(NULL)) return 0;
    vpi_get_value_array(wires, &data, &at, 2);
    return data.value.integers && data.value.integers[0] == 3 && data.value.integers[1] == 34;
}

static PLI_INT32 exercise(PLI_BYTE8* data) {
    (void)data;
    if (words(vpi_handle_by_name("top.palette", NULL)) &&
        clocks(vpi_handle_by_name("top.clocks", NULL)) &&
        samples(vpi_handle_by_name("top.samples", NULL)) && numbers())
        vpi_printf("sections ok\n");
    return 0;
}

static void start(void) {
    s_vpi_systf_data d = {0};
    d.type = vpiSysTask;
    d.tfname = "$sections";
    d.calltf = exercise;
    vpi_register_systf(&d);
}
void (*vlog_startup_routines[])(void) = {start, NULL};
