// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Compile-time selection of the C linkage names (36.12.2.1, Annex L).
#ifndef VPI_COMPATIBILITY_H
#define VPI_COMPATIBILITY_H
#ifndef KIRIMASIM_VPI_HOST
// Check the application's choice before sharing the 2012 ABI (36.12.2.1).
#if 1 < defined(VPI_COMPATIBILITY_VERSION_1364v1995) +                                             \
            defined(VPI_COMPATIBILITY_VERSION_1364v2001) +                                         \
            defined(VPI_COMPATIBILITY_VERSION_1364v2005) +                                         \
            defined(VPI_COMPATIBILITY_VERSION_1800v2005) +                                         \
            defined(VPI_COMPATIBILITY_VERSION_1800v2009) +                                         \
            defined(VPI_COMPATIBILITY_VERSION_1800v2012) +                                         \
            defined(VPI_COMPATIBILITY_VERSION_1800v2017) +                                         \
            defined(VPI_COMPATIBILITY_VERSION_1800v2023)
#error "Choose only one VPI_COMPATIBILITY_VERSION selector"
#endif
#if defined(VPI_COMPATIBILITY_VERSION_1364v1995) && VPI_COMPATIBILITY_VERSION_1364v1995
#define KIRIMASIM_VPI_EDITION _1364v1995
#elif defined(VPI_COMPATIBILITY_VERSION_1364v2001) && VPI_COMPATIBILITY_VERSION_1364v2001
#define KIRIMASIM_VPI_EDITION _1364v2001
#elif defined(VPI_COMPATIBILITY_VERSION_1364v2005) && VPI_COMPATIBILITY_VERSION_1364v2005
#define KIRIMASIM_VPI_EDITION _1364v2005
#elif defined(VPI_COMPATIBILITY_VERSION_1800v2005) && VPI_COMPATIBILITY_VERSION_1800v2005
#define KIRIMASIM_VPI_EDITION _1800v2005
#elif defined(VPI_COMPATIBILITY_VERSION_1800v2009) && VPI_COMPATIBILITY_VERSION_1800v2009
#define KIRIMASIM_VPI_EDITION _1800v2009
#elif (defined(VPI_COMPATIBILITY_VERSION_1800v2012) && VPI_COMPATIBILITY_VERSION_1800v2012) ||     \
    (defined(VPI_COMPATIBILITY_VERSION_1800v2017) && VPI_COMPATIBILITY_VERSION_1800v2017) ||       \
    (defined(VPI_COMPATIBILITY_VERSION_1800v2023) && VPI_COMPATIBILITY_VERSION_1800v2023)
#define KIRIMASIM_VPI_EDITION _1800v2012
#endif
#ifdef KIRIMASIM_VPI_EDITION
#define KIRIMASIM_VPI_JOIN_(name, suffix) name##suffix
#define KIRIMASIM_VPI_JOIN(name, suffix) KIRIMASIM_VPI_JOIN_(name, suffix)
#define vpi_get KIRIMASIM_VPI_JOIN(vpi_get, KIRIMASIM_VPI_EDITION)
#define vpi_get_str KIRIMASIM_VPI_JOIN(vpi_get_str, KIRIMASIM_VPI_EDITION)
#define vpi_get_value KIRIMASIM_VPI_JOIN(vpi_get_value, KIRIMASIM_VPI_EDITION)
#define vpi_put_value KIRIMASIM_VPI_JOIN(vpi_put_value, KIRIMASIM_VPI_EDITION)
#define vpi_handle KIRIMASIM_VPI_JOIN(vpi_handle, KIRIMASIM_VPI_EDITION)
#define vpi_handle_multi KIRIMASIM_VPI_JOIN(vpi_handle_multi, KIRIMASIM_VPI_EDITION)
#define vpi_handle_by_name KIRIMASIM_VPI_JOIN(vpi_handle_by_name, KIRIMASIM_VPI_EDITION)
#define vpi_handle_by_index KIRIMASIM_VPI_JOIN(vpi_handle_by_index, KIRIMASIM_VPI_EDITION)
#define vpi_handle_by_multi_index                                                                  \
    KIRIMASIM_VPI_JOIN(vpi_handle_by_multi_index, KIRIMASIM_VPI_EDITION)
#define vpi_iterate KIRIMASIM_VPI_JOIN(vpi_iterate, KIRIMASIM_VPI_EDITION)
#define vpi_scan KIRIMASIM_VPI_JOIN(vpi_scan, KIRIMASIM_VPI_EDITION)
#define vpi_register_cb KIRIMASIM_VPI_JOIN(vpi_register_cb, KIRIMASIM_VPI_EDITION)
#define vpi_compare_objects KIRIMASIM_VPI_JOIN(vpi_compare_objects, KIRIMASIM_VPI_EDITION)
#define vpi_control KIRIMASIM_VPI_JOIN(vpi_control, KIRIMASIM_VPI_EDITION)
#endif
#endif
#endif
