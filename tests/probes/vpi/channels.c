// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// IEEE 1800-2023 38.5, 38.24-30, 38.41. Use the same files as the SV caller.
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>

static int via_list(PLI_UINT32 mask, PLI_BYTE8* format, ...) {
    va_list args;
    va_start(args, format);
    int count = mask ? vpi_mcd_vprintf(mask, format, args) : vpi_vprintf(format, args);
    va_end(args);
    return count;
}

static PLI_UINT32 next_descriptor(vpiHandle it) {
    s_vpi_value value = {0};
    value.format = vpiIntVal;
    vpi_get_value(vpi_scan(it), &value);
    return (PLI_UINT32)value.value.integer;
}

static int contents(const char* name, const char* expected) {
    FILE* file = fopen(name, "r");
    if (!file) return 0;
    char buf[64];
    size_t n = fread(buf, 1, sizeof buf, file);
    fclose(file);
    return n == strlen(expected) && memcmp(buf, expected, n) == 0;
}

static int matches(PLI_UINT32 cd, const char* expected) {
    const char* name = vpi_mcd_name(cd);
    return name && !strcmp(name, expected);
}

static PLI_INT32 channels(PLI_BYTE8* data) {
    (void)data;
    vpiHandle it = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, NULL));
    PLI_UINT32 a = next_descriptor(it);
    PLI_UINT32 fd = next_descriptor(it);
    vpi_scan(it);
    PLI_UINT32 b = vpi_mcd_open("second.log");
    if (!a || !b || a == b || (b & (b - 1)) || !matches(a, "first.log") ||
        !matches(fd, "stream.log") || !matches(b, "second.log") || vpi_mcd_name(a | b))
        return 0;
    if (vpi_mcd_open("first.log") != a || vpi_mcd_open("second.log") != b) return 0;
    if (vpi_mcd_printf(a | b, "%02d", 7) != 2 || via_list(b | 1, "/%s\n", "end") != 5) return 0;
    if (vpi_mcd_printf(fd, "wrong") != EOF || vpi_mcd_flush(a | b) != 0 ||
        !contents("first.log", "prefix07") || !contents("second.log", "07/end\n"))
        return 0;
    if (vpi_mcd_close(fd) != 0 || vpi_mcd_name(fd)) return 0;
    if (vpi_mcd_close(b | 1) != 1 || vpi_mcd_name(b) || vpi_mcd_flush(b) == 0 ||
        vpi_mcd_printf(b, "closed") != EOF || vpi_mcd_close(a | b) != b)
        return 0;
    if (via_list(0, "n=%d\n", 42) != 5 || vpi_flush() != 0) return 0;
    if (!contents("current.log", "/end\nn=42\n")) return 0;
    vpi_printf("complete\n");
    return 0;
}

static void start(void) {
    s_vpi_systf_data d = {0};
    d.type = vpiSysTask;
    d.tfname = "$channels";
    d.calltf = channels;
    vpi_register_systf(&d);
}
void (*vlog_startup_routines[])(void) = {start, NULL};
