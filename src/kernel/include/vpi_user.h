// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Independently written declarations for the supported VPI subset.
// ABI facts are checked by separately compiled, original SDK probes.
#ifndef VPI_USER_H
#define VPI_USER_H
#define KIRIMASIM_VPI_USER_H
#include "vpi_compatibility.h"
#include <stdarg.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#ifndef PLI_TYPES
#define PLI_TYPES
typedef char PLI_BYTE8;
typedef uint8_t PLI_UBYTE8;
typedef int16_t PLI_INT16;
typedef uint16_t PLI_UINT16;
typedef int32_t PLI_INT32;
typedef uint32_t PLI_UINT32;
#endif
#ifndef SVPI_TYPES
#define SVPI_TYPES
typedef int64_t PLI_INT64;
typedef uint64_t PLI_UINT64;
#endif
typedef double PLI_REAL64;
/* Opaque token. Only the simulator interprets its address (K.2). */
typedef PLI_UINT32* vpiHandle;
#ifndef VPI_VECVAL
#define VPI_VECVAL
typedef struct t_vpi_vecval {
    PLI_UINT32 aval, bval;
} s_vpi_vecval, *p_vpi_vecval;
#endif
#ifndef VPI_TIME
#define VPI_TIME
typedef struct t_vpi_time {
    PLI_INT32 type;
    PLI_UINT32 high, low;
    double real;
} s_vpi_time, *p_vpi_time;
#define vpiSimTime 2
#define vpiScaledRealTime 1
#define vpiSuppressTime 3
#endif
/* The delays of an object (IEEE 1800-2023 38.10, Figure 38-3). */
typedef struct t_vpi_delay {
    struct t_vpi_time* da;
    PLI_INT32 no_of_delays;
    PLI_INT32 time_type;
    PLI_INT32 mtm_flag;
    PLI_INT32 append_flag;
    PLI_INT32 pulsere_flag;
} s_vpi_delay, *p_vpi_delay;
typedef struct t_vpi_strengthval {
    PLI_INT32 logic;
    PLI_INT32 s0, s1;
} s_vpi_strengthval, *p_vpi_strengthval;
typedef struct t_vpi_value {
    PLI_INT32 format;
    union {
        PLI_BYTE8* str;
        PLI_INT32 scalar, integer;
        double real;
        p_vpi_time time;
        p_vpi_vecval vector;
        p_vpi_strengthval strength;
        PLI_BYTE8* misc;
    } value;
} s_vpi_value, *p_vpi_value;
/* Array data descriptor and transfer flags (38.16, 38.35, K.2). */
typedef struct t_vpi_arrayvalue {
    PLI_UINT32 format, flags;
    union {
        p_vpi_vecval vectors;
        p_vpi_time times;
        PLI_BYTE8* rawvals;
        PLI_INT16* shortints;
        PLI_INT32* integers;
        PLI_INT64* longints;
        float* shortreals;
        PLI_REAL64* reals;
    } value;
} s_vpi_arrayvalue, *p_vpi_arrayvalue;
#define vpiUserAllocFlag 0x2000
#define vpiOneValue 0x4000
#define vpiPropagateOff 0x8000
typedef struct t_vpi_systf_data {
    PLI_INT32 type, sysfunctype;
    PLI_BYTE8* tfname;
    PLI_INT32 (*calltf)(PLI_BYTE8*);
    PLI_INT32 (*compiletf)(PLI_BYTE8*);
    PLI_INT32 (*sizetf)(PLI_BYTE8*);
    PLI_BYTE8* user_data;
} s_vpi_systf_data, *p_vpi_systf_data;
typedef struct t_cb_data {
    PLI_INT32 reason;
    PLI_INT32 (*cb_rtn)(struct t_cb_data*);
    vpiHandle obj;
    p_vpi_time time;
    p_vpi_value value;
    PLI_INT32 index;
    PLI_BYTE8* user_data;
} s_cb_data, *p_cb_data;
typedef struct t_vpi_error_info {
    PLI_INT32 state, level;
    PLI_BYTE8 *message, *product, *code, *file;
    PLI_INT32 line;
} s_vpi_error_info, *p_vpi_error_info;
typedef struct t_vpi_vlog_info {
    PLI_INT32 argc;
    PLI_BYTE8** argv;
    PLI_BYTE8 *product, *version;
} s_vpi_vlog_info, *p_vpi_vlog_info;
#define vpiSysTask 1
#define vpiSysFunc 2
#define vpiIntFunc 1
#define vpiRealFunc 2
#define vpiTimeFunc 3
#define vpiSizedFunc 4
#define vpiSizedSignedFunc 5
#define vpiType 1
#define vpiName 2
#define vpiFullName 3
#define vpiSize 4
#define vpiSigned 65
#define vpiFile 5
#define vpiLineNo 6
#define vpiTimeUnit 11
#define vpiTimePrecision 12
#define vpiTopModule 7
#define vpiCellInstance 8
#define vpiDefName 9
#define vpiExpanded 25
#define vpiAutomatic 50
#define vpiIsProtected 74
#define vpiIsMemory 73
#define vpiConstantSelect 53
#define vpiConstType 40
#define vpiLocalParam 70
#define vpiParameter 41
#define vpiPartSelect 42
#define vpiAttribute 105
/* Annex M property used by vpi_get64. */
#define vpiObjId 660
#define vpiRealConst 2
#define vpiBinaryConst 3
#define vpiStringConst 6
#define vpiScalar 17
#define vpiVector 18
#define vpiModule 32
#define vpiNamedEvent 34
#define vpiSimNet 126
#define vpiPrimitive 103
#define vpiPrimTerm 46
#define vpiTableEntry 58
#define vpiUdp 65
#define vpiUdpDefn 66
#define vpiCondition 71
#define vpiSetInteractiveScope 69
#define vpiPort 44
#define vpiPortIndex 29
#define vpiArray 28
#define vpiInterModPath 26
#define vpiReg 48
#define vpiNet 36
#define vpiIntegerVar 25
#define vpiRealVar 47
#define vpiMemory 29
#define vpiMemoryWord 30
#define vpiConstant 7
#define vpiFuncCall 19
#define vpiOperation 39
#define vpiVarSelect 68
#define vpiBitSelect 106
#define vpiSysTfCall 85
#define vpiUserSystf 67
#define vpiUserDefn 45
#define vpiFuncType 44
#define vpiCallback 107
#define vpiSysFuncCall 56
#define vpiSysTaskCall 57
#define vpiActiveTimeFormat 119
#define vpiScope 84
#define vpiArgument 89
#define vpiVariables 100
#define vpiParent 81
#define vpiLeftRange 79
#define vpiRightRange 83
#define vpiIndex 78
#define vpiNamedBegin 33
#define vpiNamedFork 35
#define vpiTask 59
#define vpiFunction 20
#define vpiGenScopeArray 133
#define vpiGenScope 134
#define vpiIterator 27
#define vpiNetBit 37
#define vpiRegBit 49
/* Objects and relations of P5.6 slice 3 (VPI_SPEC.md, "Objects and
   iteration"), numbered as Annex K numbers them. */
#define vpiTimeVar 63
#define vpiBit 90
#define vpiInternalScope 92
#define vpiNetArray 114
#define vpiRange 115
#define vpiRegArray 116
/* Module paths, timing checks and their terms (P6 M7; VPI_SPEC.md, "Module
   paths, timing checks and their delays"), numbered as Annex K numbers them. */
#define vpiModPath 31
#define vpiPathTerm 43
#define vpiTchk 61
#define vpiTchkTerm 62
#define vpiTchkDataTerm 86
#define vpiTchkNotifier 87
#define vpiTchkRefTerm 88
#define vpiModDataPathIn 94
#define vpiModPathIn 95
#define vpiModPathOut 96
#define vpiExpr 102
#define vpiDirection 20
#define vpiInput 1
#define vpiOutput 2
#define vpiInout 3
#define vpiNoDirection 5
#define vpiPolarity 34
#define vpiDataPolarity 35
#define vpiPositive 1
#define vpiNegative 2
#define vpiUnknown 3
#define vpiEdge 36
#define vpiNoEdge 0x00
#define vpiEdge01 0x01
#define vpiEdge10 0x02
#define vpiEdge0x 0x04
#define vpiEdgex1 0x08
#define vpiEdge1x 0x10
#define vpiEdgex0 0x20
#define vpiPathType 37
#define vpiPathFull 1
#define vpiPathParallel 2
#define vpiTchkType 38
#define vpiSetup 1
#define vpiHold 2
#define vpiPeriod 3
#define vpiWidth 4
#define vpiSkew 5
#define vpiRecovery 6
#define vpiNoChange 7
#define vpiSetupHold 8
#define vpiFullskew 9
#define vpiRecrem 10
#define vpiRemoval 11
#define vpiTimeskew 12
#define vpiModPathHasIfNone 71
#define vpiPosedge (vpiEdgex1 | vpiEdge01 | vpiEdge0x)
#define vpiNegedge (vpiEdgex0 | vpiEdge10 | vpiEdge1x)
#define vpiAnyEdge (vpiPosedge | vpiNegedge)
#define vpiSchedEvent 53
#define vpiTimeQueue 64
#define vpiScheduled 46
#define vpiSupplyDrive 0x80
#define vpiStrongDrive 0x40
#define vpiPullDrive 0x20
#define vpiWeakDrive 0x08
#define vpiLargeCharge 0x10
#define vpiMediumCharge 0x04
#define vpiSmallCharge 0x02
#define vpiHiZ 0x01
#define vpiBinStrVal 1
#define vpiOctStrVal 2
#define vpiDecStrVal 3
#define vpiHexStrVal 4
#define vpiScalarVal 5
#define vpiIntVal 6
#define vpiRealVal 7
#define vpiStringVal 8
#define vpiVectorVal 9
#define vpiStrengthVal 10
#define vpiTimeVal 11
#define vpiSuppressVal 13
#define vpiShortIntVal 14
#define vpiLongIntVal 15
#define vpiShortRealVal 16
#define vpiRawTwoStateVal 17
#define vpiRawFourStateVal 18
#define vpiObjTypeVal 12
#define vpi0 0
#define vpi1 1
#define vpiX 3
#define vpiZ 2
#define vpiNoDelay 1
#define vpiInertialDelay 2
#define vpiTransportDelay 3
#define vpiPureTransportDelay 4
#define vpiForceFlag 5
#define vpiReleaseFlag 6
#define vpiCancelEvent 7
#define vpiReturnEvent 4096
#define cbValueChange 1
#define cbForce 3
#define cbEndOfRestart 18
#define cbUnresolvedSystf 24
#define cbSignal 29
#define cbError 13
#define cbTchkViolation 14
#define cbPLIError 28
#define cbAtStartOfSimTime 5
#define cbReadWriteSynch 6
#define cbReadOnlySynch 7
#define cbNextSimTime 8
#define cbAfterDelay 9
#define cbStartOfSimulation 11
#define cbEndOfSimulation 12
#define cbEndOfCompile 10
#define cbNBASynch 30
#define cbAtEndOfSimTime 31
#define vpiStop 66
#define vpiFinish 67
#define vpiCompile 1
#define vpiPLI 2
#define vpiRun 3
#define vpiNotice 1
#define vpiWarning 2
#define vpiError 3
#define vpiSystem 4
#define vpiInternal 5

// K.2. Only the plugin imports the API and supplies the startup array.
#ifdef KIRIMASIM_VPI_HOST
#define KIRIMASIM_VPI_IMPORT
#define KIRIMASIM_VPI_PARAMS(args) args
#else
#ifndef PLI_EXTERN
#define PLI_EXTERN
#endif
#ifndef PLI_VEXTERN
#define PLI_VEXTERN extern
#endif
#ifndef PLI_DLLISPEC
#if defined(_MSC_VER) || defined(__CYGWIN__) || defined(__MINGW32__)
#define KIRIMASIM_OWNS_VPI_IMPORT
#define PLI_DLLISPEC __declspec(dllimport)
#else
#define PLI_DLLISPEC
#endif
#endif
#ifndef PLI_DLLESPEC
#if defined(_MSC_VER) || defined(__CYGWIN__) || defined(__MINGW32__)
#define KIRIMASIM_OWNS_VPI_EXPORT
#define PLI_DLLESPEC __declspec(dllexport)
#else
#define PLI_DLLESPEC
#endif
#endif
#if defined(PLI_PROTOTYPES) && defined(XXTERN)
#define KIRIMASIM_VPI_IMPORT XXTERN
#else
#define KIRIMASIM_VPI_IMPORT PLI_EXTERN PLI_DLLISPEC
#endif
#if defined(PLI_PROTOTYPES) && defined(PROTO_PARAMS)
#define KIRIMASIM_VPI_PARAMS(args) PROTO_PARAMS(args)
#else
#define KIRIMASIM_VPI_PARAMS(args) args
#endif
#endif

KIRIMASIM_VPI_IMPORT vpiHandle vpi_register_systf KIRIMASIM_VPI_PARAMS((const s_vpi_systf_data*));
KIRIMASIM_VPI_IMPORT void vpi_get_systf_info KIRIMASIM_VPI_PARAMS((vpiHandle, p_vpi_systf_data));
KIRIMASIM_VPI_IMPORT void* vpi_get_userdata KIRIMASIM_VPI_PARAMS((vpiHandle));
KIRIMASIM_VPI_IMPORT PLI_INT32 vpi_put_userdata KIRIMASIM_VPI_PARAMS((vpiHandle, void*));
KIRIMASIM_VPI_IMPORT vpiHandle vpi_register_cb KIRIMASIM_VPI_PARAMS((p_cb_data));
KIRIMASIM_VPI_IMPORT void vpi_get_cb_info KIRIMASIM_VPI_PARAMS((vpiHandle, p_cb_data));
KIRIMASIM_VPI_IMPORT PLI_INT32 vpi_remove_cb KIRIMASIM_VPI_PARAMS((vpiHandle));
KIRIMASIM_VPI_IMPORT vpiHandle vpi_handle KIRIMASIM_VPI_PARAMS((PLI_INT32, vpiHandle));
KIRIMASIM_VPI_IMPORT vpiHandle vpi_handle_multi KIRIMASIM_VPI_PARAMS((PLI_INT32, vpiHandle,
                                                                      vpiHandle, ...));
KIRIMASIM_VPI_IMPORT vpiHandle vpi_handle_by_name KIRIMASIM_VPI_PARAMS((PLI_BYTE8*, vpiHandle));
KIRIMASIM_VPI_IMPORT vpiHandle vpi_handle_by_index KIRIMASIM_VPI_PARAMS((vpiHandle, PLI_INT32));
KIRIMASIM_VPI_IMPORT vpiHandle vpi_handle_by_multi_index KIRIMASIM_VPI_PARAMS((vpiHandle, PLI_INT32,
                                                                               PLI_INT32*));
KIRIMASIM_VPI_IMPORT vpiHandle vpi_iterate KIRIMASIM_VPI_PARAMS((PLI_INT32, vpiHandle));
KIRIMASIM_VPI_IMPORT vpiHandle vpi_scan KIRIMASIM_VPI_PARAMS((vpiHandle));
KIRIMASIM_VPI_IMPORT PLI_INT32 vpi_compare_objects KIRIMASIM_VPI_PARAMS((vpiHandle, vpiHandle));
KIRIMASIM_VPI_IMPORT PLI_INT32 vpi_release_handle KIRIMASIM_VPI_PARAMS((vpiHandle));
KIRIMASIM_VPI_IMPORT PLI_INT32 vpi_free_object KIRIMASIM_VPI_PARAMS((vpiHandle));
KIRIMASIM_VPI_IMPORT PLI_INT64 vpi_get64 KIRIMASIM_VPI_PARAMS((PLI_INT32, vpiHandle));
KIRIMASIM_VPI_IMPORT PLI_INT32 vpi_get KIRIMASIM_VPI_PARAMS((PLI_INT32, vpiHandle));
KIRIMASIM_VPI_IMPORT PLI_BYTE8* vpi_get_str KIRIMASIM_VPI_PARAMS((PLI_INT32, vpiHandle));
KIRIMASIM_VPI_IMPORT void vpi_get_value KIRIMASIM_VPI_PARAMS((vpiHandle, p_vpi_value));
KIRIMASIM_VPI_IMPORT void vpi_get_value_array KIRIMASIM_VPI_PARAMS((vpiHandle, p_vpi_arrayvalue,
                                                                    PLI_INT32*, PLI_UINT32));
KIRIMASIM_VPI_IMPORT void vpi_put_value_array KIRIMASIM_VPI_PARAMS((vpiHandle, p_vpi_arrayvalue,
                                                                    PLI_INT32*, PLI_UINT32));
KIRIMASIM_VPI_IMPORT vpiHandle vpi_put_value KIRIMASIM_VPI_PARAMS((vpiHandle, p_vpi_value,
                                                                   p_vpi_time, PLI_INT32));
KIRIMASIM_VPI_IMPORT void vpi_get_time KIRIMASIM_VPI_PARAMS((vpiHandle, p_vpi_time));
KIRIMASIM_VPI_IMPORT void vpi_get_delays KIRIMASIM_VPI_PARAMS((vpiHandle, p_vpi_delay));
KIRIMASIM_VPI_IMPORT void vpi_put_delays KIRIMASIM_VPI_PARAMS((vpiHandle, p_vpi_delay));
KIRIMASIM_VPI_IMPORT PLI_INT32 vpi_get_vlog_info KIRIMASIM_VPI_PARAMS((p_vpi_vlog_info));
KIRIMASIM_VPI_IMPORT PLI_INT32 vpi_chk_error KIRIMASIM_VPI_PARAMS((p_vpi_error_info));
KIRIMASIM_VPI_IMPORT PLI_UINT32 vpi_mcd_open KIRIMASIM_VPI_PARAMS((PLI_BYTE8*));
KIRIMASIM_VPI_IMPORT PLI_UINT32 vpi_mcd_close KIRIMASIM_VPI_PARAMS((PLI_UINT32));
KIRIMASIM_VPI_IMPORT PLI_BYTE8* vpi_mcd_name KIRIMASIM_VPI_PARAMS((PLI_UINT32));
KIRIMASIM_VPI_IMPORT PLI_INT32 vpi_mcd_printf KIRIMASIM_VPI_PARAMS((PLI_UINT32, PLI_BYTE8*, ...));
KIRIMASIM_VPI_IMPORT PLI_INT32 vpi_mcd_vprintf KIRIMASIM_VPI_PARAMS((PLI_UINT32, PLI_BYTE8*,
                                                                     va_list));
#ifdef __cplusplus
KIRIMASIM_VPI_IMPORT PLI_INT32 vpi_printf KIRIMASIM_VPI_PARAMS((const PLI_BYTE8*, ...));
#else
KIRIMASIM_VPI_IMPORT PLI_INT32 vpi_printf KIRIMASIM_VPI_PARAMS((PLI_BYTE8*, ...));
#endif
KIRIMASIM_VPI_IMPORT PLI_INT32 vpi_vprintf KIRIMASIM_VPI_PARAMS((PLI_BYTE8*, va_list));
KIRIMASIM_VPI_IMPORT PLI_INT32 vpi_flush KIRIMASIM_VPI_PARAMS((void));
KIRIMASIM_VPI_IMPORT PLI_INT32 vpi_mcd_flush KIRIMASIM_VPI_PARAMS((PLI_UINT32));
KIRIMASIM_VPI_IMPORT PLI_INT32 vpi_control KIRIMASIM_VPI_PARAMS((PLI_INT32, ...));
#undef KIRIMASIM_VPI_IMPORT
#undef KIRIMASIM_VPI_PARAMS

#ifndef KIRIMASIM_VPI_HOST
PLI_VEXTERN PLI_DLLESPEC void (*vlog_startup_routines[])(void);
#undef PLI_EXTERN
#undef PLI_VEXTERN
#ifdef PLI_PROTOTYPES
#undef PROTO_PARAMS
#undef XXTERN
#undef EETERN
#undef PLI_PROTOTYPES
#endif
#ifdef KIRIMASIM_OWNS_VPI_IMPORT
#undef PLI_DLLISPEC
#undef KIRIMASIM_OWNS_VPI_IMPORT
#endif
#ifdef KIRIMASIM_OWNS_VPI_EXPORT
#undef PLI_DLLESPEC
#undef KIRIMASIM_OWNS_VPI_EXPORT
#endif
#endif

#ifdef __cplusplus
}
#endif
#endif
