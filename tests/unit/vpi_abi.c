// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// Independently observed public SDK ABI facts, 2026-11-01; no SDK dependency.
#include <stddef.h>
#include <stdint.h>
#include <sv_vpi_user.h>
#include <vpi_user.h>
#include <vpi_user.h>
#if !defined(va_start) || !defined(va_arg) || !defined(va_end)
#error "vpi_user.h must supply the variadic macros"
#endif
#ifndef VPI_USER_H
#error "vpi_user.h must provide its public include guard"
#endif
#ifndef SVPI_TYPES
#error "vpi_user.h must guard the 64-bit PLI integer types"
#endif
#ifndef PLI_TYPES
#error "vpi_user.h must guard the common PLI integer types"
#endif
#ifndef VPI_VECVAL
#error "vpi_user.h must advertise its vector word to a following DPI header"
#endif

_Static_assert(vpiPackage == 600, "vpiPackage");
_Static_assert(vpiIntNet == 530, "vpiIntNet");
_Static_assert(vpiClassDefn == 652, "vpiClassDefn");
_Static_assert(vpiMethods == 730, "vpiMethods");
_Static_assert(vpiVirtual == 635, "vpiVirtual");
_Static_assert(vpiPropertyDecl == 655, "vpiPropertyDecl");
_Static_assert(vpiAssertion == 744, "vpiAssertion");
_Static_assert(cbSizeChange == 605, "cbSizeChange");
_Static_assert(vpiClockingBlock == 650, "vpiClockingBlock");
_Static_assert(vpiNettypeDecl == 523, "vpiNettypeDecl");
_Static_assert(vpiArrayMember == 607, "vpiArrayMember");
_Static_assert(vpiClassVar == 615, "vpiClassVar");
_Static_assert(vpiClassObj == 621, "vpiClassObj");
_Static_assert(vpiVirtualInterfaceVar == 728, "vpiVirtualInterfaceVar");
_Static_assert(vpiTopModule == 7, "vpiTopModule");
_Static_assert(vpiCellInstance == 8, "vpiCellInstance");
_Static_assert(vpiDefName == 9, "vpiDefName");
_Static_assert(vpiExpanded == 25, "vpiExpanded");
_Static_assert(vpiAutomatic == 50, "vpiAutomatic");
_Static_assert(vpiIsProtected == 74, "vpiIsProtected");
_Static_assert(vpiIsMemory == 73, "vpiIsMemory");
_Static_assert(vpiConstantSelect == 53, "vpiConstantSelect");
_Static_assert(vpiPartSelect == 42, "vpiPartSelect");
_Static_assert(vpiAttribute == 105, "vpiAttribute");
_Static_assert(vpiObjId == 660, "vpiObjId");
_Static_assert(vpiNamedEvent == 34, "vpiNamedEvent");
_Static_assert(vpiSimNet == 126, "vpiSimNet");
_Static_assert(vpiPrimitive == 103, "vpiPrimitive");
_Static_assert(vpiPrimTerm == 46, "vpiPrimTerm");
_Static_assert(vpiTableEntry == 58, "vpiTableEntry");
_Static_assert(vpiUdp == 65, "vpiUdp");
_Static_assert(vpiUdpDefn == 66, "vpiUdpDefn");
_Static_assert(vpiCondition == 71, "vpiCondition");
_Static_assert(vpiSetInteractiveScope == 69, "vpiSetInteractiveScope");
_Static_assert(vpiPort == 44, "vpiPort");
_Static_assert(vpiPortIndex == 29, "vpiPortIndex");
_Static_assert(vpiArray == 28, "vpiArray");
_Static_assert(vpiInterModPath == 26, "vpiInterModPath");
_Static_assert(vpiActiveTimeFormat == 119, "vpiActiveTimeFormat");
_Static_assert(vpiGenScopeArray == 133, "vpiGenScopeArray");
_Static_assert(vpiTimeQueue == 64, "vpiTimeQueue");
_Static_assert(cbForce == 3, "cbForce");
_Static_assert(cbEndOfRestart == 18, "cbEndOfRestart");
_Static_assert(cbUnresolvedSystf == 24, "cbUnresolvedSystf");
_Static_assert(cbSignal == 29, "cbSignal");
_Static_assert(cbError == 13, "cbError");
_Static_assert(cbTchkViolation == 14, "cbTchkViolation");
_Static_assert(cbPLIError == 28, "cbPLIError");
_Static_assert(vpiPLI == 2, "vpiPLI");

_Static_assert(vpiSysTask == 1, "vpiSysTask");
_Static_assert(vpiSysFunc == 2, "vpiSysFunc");
_Static_assert(vpiIntFunc == 1, "vpiIntFunc");
_Static_assert(vpiRealFunc == 2, "vpiRealFunc");
_Static_assert(vpiTimeFunc == 3, "vpiTimeFunc");
_Static_assert(vpiSizedFunc == 4, "vpiSizedFunc");
_Static_assert(vpiSizedSignedFunc == 5, "vpiSizedSignedFunc");
_Static_assert(vpiType == 1, "vpiType");
_Static_assert(vpiName == 2, "vpiName");
_Static_assert(vpiFullName == 3, "vpiFullName");
_Static_assert(vpiSize == 4, "vpiSize");
_Static_assert(vpiSigned == 65, "vpiSigned");
_Static_assert(vpiFile == 5, "vpiFile");
_Static_assert(vpiLineNo == 6, "vpiLineNo");
_Static_assert(vpiTimeUnit == 11, "vpiTimeUnit");
_Static_assert(vpiTimePrecision == 12, "vpiTimePrecision");
_Static_assert(vpiConstType == 40, "vpiConstType");
_Static_assert(vpiLocalParam == 70, "vpiLocalParam");
_Static_assert(vpiParameter == 41, "vpiParameter");
_Static_assert(vpiBinaryConst == 3, "vpiBinaryConst");
_Static_assert(vpiRealConst == 2, "vpiRealConst");
_Static_assert(vpiStringConst == 6, "vpiStringConst");
_Static_assert(vpiScalar == 17, "vpiScalar");
_Static_assert(vpiVector == 18, "vpiVector");
_Static_assert(vpiModule == 32, "vpiModule");
_Static_assert(vpiReg == 48, "vpiReg");
_Static_assert(vpiNet == 36, "vpiNet");
_Static_assert(vpiIntegerVar == 25, "vpiIntegerVar");
_Static_assert(vpiRealVar == 47, "vpiRealVar");
_Static_assert(vpiMemory == 29, "vpiMemory");
_Static_assert(vpiMemoryWord == 30, "vpiMemoryWord");
_Static_assert(vpiConstant == 7, "vpiConstant");
_Static_assert(vpiSysTfCall == 85, "vpiSysTfCall");
_Static_assert(vpiSysFuncCall == 56, "vpiSysFuncCall");
_Static_assert(vpiSysTaskCall == 57, "vpiSysTaskCall");
_Static_assert(vpiScope == 84, "vpiScope");
_Static_assert(vpiArgument == 89, "vpiArgument");
_Static_assert(vpiParent == 81, "vpiParent");
_Static_assert(vpiLeftRange == 79, "vpiLeftRange");
_Static_assert(vpiRightRange == 83, "vpiRightRange");
_Static_assert(vpiIndex == 78, "vpiIndex");
_Static_assert(vpiIterator == 27, "vpiIterator");
_Static_assert(vpiNetBit == 37, "vpiNetBit");
_Static_assert(vpiRegBit == 49, "vpiRegBit");
_Static_assert(vpiTimeVar == 63, "vpiTimeVar");
_Static_assert(vpiBit == 90, "vpiBit");
_Static_assert(vpiInternalScope == 92, "vpiInternalScope");
_Static_assert(vpiNetArray == 114, "vpiNetArray");
_Static_assert(vpiRange == 115, "vpiRange");
_Static_assert(vpiRegArray == 116, "vpiRegArray");
_Static_assert(vpiLongIntVar == 610, "vpiLongIntVar");
_Static_assert(vpiShortIntVar == 611, "vpiShortIntVar");
_Static_assert(vpiIntVar == 612, "vpiIntVar");
_Static_assert(vpiShortRealVar == 613, "vpiShortRealVar");
_Static_assert(vpiByteVar == 614, "vpiByteVar");
_Static_assert(vpiEnumVar == 617, "vpiEnumVar");
_Static_assert(vpiBitVar == 620, "vpiBitVar");
_Static_assert(vpiArrayVar == vpiRegArray, "vpiArrayVar");
_Static_assert(vpiVarBit == vpiRegBit, "vpiVarBit");
_Static_assert(vpiLogicVar == vpiReg, "vpiLogicVar");
_Static_assert(vpiBinStrVal == 1, "vpiBinStrVal");
_Static_assert(vpiOctStrVal == 2, "vpiOctStrVal");
_Static_assert(vpiDecStrVal == 3, "vpiDecStrVal");
_Static_assert(vpiHexStrVal == 4, "vpiHexStrVal");
_Static_assert(vpiScalarVal == 5, "vpiScalarVal");
_Static_assert(vpiIntVal == 6, "vpiIntVal");
_Static_assert(vpiRealVal == 7, "vpiRealVal");
_Static_assert(vpiStringVal == 8, "vpiStringVal");
_Static_assert(vpiVectorVal == 9, "vpiVectorVal");
_Static_assert(vpiSuppressVal == 13, "vpiSuppressVal");
_Static_assert(vpiObjTypeVal == 12, "vpiObjTypeVal");
_Static_assert(vpi0 == 0, "vpi0");
_Static_assert(vpi1 == 1, "vpi1");
_Static_assert(vpiX == 3, "vpiX");
_Static_assert(vpiZ == 2, "vpiZ");
_Static_assert(vpiSimTime == 2, "vpiSimTime");
_Static_assert(vpiScaledRealTime == 1, "vpiScaledRealTime");
_Static_assert(vpiSuppressTime == 3, "vpiSuppressTime");
_Static_assert(vpiNoDelay == 1, "vpiNoDelay");
_Static_assert(vpiInertialDelay == 2, "vpiInertialDelay");
_Static_assert(vpiTransportDelay == 3, "vpiTransportDelay");
_Static_assert(vpiPureTransportDelay == 4, "vpiPureTransportDelay");
_Static_assert(vpiForceFlag == 5, "vpiForceFlag");
_Static_assert(vpiReleaseFlag == 6, "vpiReleaseFlag");
_Static_assert(vpiReturnEvent == 4096, "vpiReturnEvent");
_Static_assert(cbValueChange == 1, "cbValueChange");
_Static_assert(cbReadWriteSynch == 6, "cbReadWriteSynch");
_Static_assert(cbReadOnlySynch == 7, "cbReadOnlySynch");
_Static_assert(cbNextSimTime == 8, "cbNextSimTime");
_Static_assert(cbAfterDelay == 9, "cbAfterDelay");
_Static_assert(cbStartOfSimulation == 11, "cbStartOfSimulation");
_Static_assert(cbEndOfSimulation == 12, "cbEndOfSimulation");
_Static_assert(cbEndOfCompile == 10, "cbEndOfCompile");
_Static_assert(vpiStop == 66, "vpiStop");
_Static_assert(vpiFinish == 67, "vpiFinish");
_Static_assert(vpiCompile == 1, "vpiCompile");
_Static_assert(vpiRun == 3, "vpiRun");
_Static_assert(vpiNotice == 1, "vpiNotice");
_Static_assert(vpiWarning == 2, "vpiWarning");
_Static_assert(vpiError == 3, "vpiError");
_Static_assert(vpiSystem == 4, "vpiSystem");
_Static_assert(vpiInternal == 5, "vpiInternal");
_Static_assert(sizeof(PLI_INT32) == 4 && (PLI_INT32)-1 < 0, "signed 32-bit PLI");
_Static_assert(sizeof(PLI_UINT32) == 4 && (PLI_UINT32)-1 > 0, "unsigned 32-bit PLI");
// IEEE 1800-2023 38.15 and H.7.7 use the same unsigned 32-bit pair.
_Static_assert(_Generic(((s_vpi_vecval*)0)->aval, uint32_t: 1, default: 0), "aval word type");
_Static_assert(_Generic(((s_vpi_vecval*)0)->bval, uint32_t: 1, default: 0), "bval word type");
_Static_assert(offsetof(s_vpi_vecval, aval) == 0 && offsetof(s_vpi_vecval, bval) == 4,
               "vector word order");
_Static_assert(vpiModPath == 31, "vpiModPath");
_Static_assert(vpiPathTerm == 43, "vpiPathTerm");
_Static_assert(vpiTchk == 61, "vpiTchk");
_Static_assert(vpiTchkTerm == 62, "vpiTchkTerm");
_Static_assert(vpiTchkDataTerm == 86, "vpiTchkDataTerm");
_Static_assert(vpiTchkNotifier == 87, "vpiTchkNotifier");
_Static_assert(vpiTchkRefTerm == 88, "vpiTchkRefTerm");
_Static_assert(vpiModDataPathIn == 94, "vpiModDataPathIn");
_Static_assert(vpiModPathIn == 95, "vpiModPathIn");
_Static_assert(vpiModPathOut == 96, "vpiModPathOut");
_Static_assert(vpiExpr == 102, "vpiExpr");
_Static_assert(vpiDirection == 20, "vpiDirection");
_Static_assert(vpiInput == 1, "vpiInput");
_Static_assert(vpiOutput == 2, "vpiOutput");
_Static_assert(vpiInout == 3, "vpiInout");
_Static_assert(vpiNoDirection == 5, "vpiNoDirection");
_Static_assert(vpiPolarity == 34, "vpiPolarity");
_Static_assert(vpiDataPolarity == 35, "vpiDataPolarity");
_Static_assert(vpiPositive == 1, "vpiPositive");
_Static_assert(vpiNegative == 2, "vpiNegative");
_Static_assert(vpiUnknown == 3, "vpiUnknown");
_Static_assert(vpiEdge == 36, "vpiEdge");
_Static_assert(vpiNoEdge == 0x00, "vpiNoEdge");
_Static_assert(vpiEdge01 == 0x01, "vpiEdge01");
_Static_assert(vpiEdge10 == 0x02, "vpiEdge10");
_Static_assert(vpiEdge0x == 0x04, "vpiEdge0x");
_Static_assert(vpiEdgex1 == 0x08, "vpiEdgex1");
_Static_assert(vpiEdge1x == 0x10, "vpiEdge1x");
_Static_assert(vpiEdgex0 == 0x20, "vpiEdgex0");
_Static_assert(vpiPathType == 37, "vpiPathType");
_Static_assert(vpiPathFull == 1, "vpiPathFull");
_Static_assert(vpiPathParallel == 2, "vpiPathParallel");
_Static_assert(vpiTchkType == 38, "vpiTchkType");
_Static_assert(vpiSetup == 1, "vpiSetup");
_Static_assert(vpiHold == 2, "vpiHold");
_Static_assert(vpiPeriod == 3, "vpiPeriod");
_Static_assert(vpiWidth == 4, "vpiWidth");
_Static_assert(vpiSkew == 5, "vpiSkew");
_Static_assert(vpiRecovery == 6, "vpiRecovery");
_Static_assert(vpiNoChange == 7, "vpiNoChange");
_Static_assert(vpiSetupHold == 8, "vpiSetupHold");
_Static_assert(vpiFullskew == 9, "vpiFullskew");
_Static_assert(vpiRecrem == 10, "vpiRecrem");
_Static_assert(vpiRemoval == 11, "vpiRemoval");
_Static_assert(vpiTimeskew == 12, "vpiTimeskew");
_Static_assert(vpiModPathHasIfNone == 71, "vpiModPathHasIfNone");
_Static_assert(vpiPosedge == 0x0D, "vpiPosedge");
_Static_assert(vpiNegedge == 0x32, "vpiNegedge");
_Static_assert(vpiAnyEdge == 0x3F, "vpiAnyEdge");
#if UINTPTR_MAX == UINT64_MAX
_Static_assert(sizeof(PLI_INT32) == 4, "sizeof_PLI_INT32");
/* 38.16, 38.35 and K.2. Check the types as well as the layout:
   signed and unsigned pointers can have the same size. */
_Static_assert(_Generic((PLI_UBYTE8)0, unsigned char: 1, default: 0), "unsigned byte");
_Static_assert(_Generic((PLI_INT16)0, short: 1, default: 0), "signed short");
_Static_assert(_Generic((PLI_UINT16)0, unsigned short: 1, default: 0), "unsigned short");
_Static_assert(sizeof(s_vpi_arrayvalue) == 16 && offsetof(s_vpi_arrayvalue, format) == 0 &&
                   offsetof(s_vpi_arrayvalue, flags) == 4 && offsetof(s_vpi_arrayvalue, value) == 8,
               "array descriptor");
_Static_assert(vpiUserAllocFlag == 8192 && vpiOneValue == 16384 && vpiPropagateOff == 32768,
               "array transfer flags");
#define CHECK_ARRAY_FIELD(member, type)                                                            \
    _Static_assert(_Generic(((p_vpi_arrayvalue)0)->member, type: 1, default: 0), #member)
CHECK_ARRAY_FIELD(format, PLI_UINT32);
CHECK_ARRAY_FIELD(flags, PLI_UINT32);
CHECK_ARRAY_FIELD(value.shortints, PLI_INT16*);
CHECK_ARRAY_FIELD(value.integers, PLI_INT32*);
CHECK_ARRAY_FIELD(value.longints, PLI_INT64*);
CHECK_ARRAY_FIELD(value.rawvals, PLI_BYTE8*);
CHECK_ARRAY_FIELD(value.vectors, p_vpi_vecval);
CHECK_ARRAY_FIELD(value.times, p_vpi_time);
CHECK_ARRAY_FIELD(value.reals, double*);
CHECK_ARRAY_FIELD(value.shortreals, float*);
#undef CHECK_ARRAY_FIELD
_Static_assert(_Generic((vpiHandle)0, PLI_UINT32*: 1, default: 0), "vpiHandle");
_Static_assert(sizeof(PLI_INT64) == 8, "sizeof_PLI_INT64");
_Static_assert(sizeof(s_vpi_vecval) == 8, "sizeof_s_vpi_vecval");
_Static_assert(sizeof(s_vpi_time) == 24, "sizeof_s_vpi_time");
_Static_assert(sizeof(s_vpi_delay) == 32, "sizeof_s_vpi_delay");
_Static_assert(offsetof(s_vpi_delay, da) == 0 && offsetof(s_vpi_delay, no_of_delays) == 8 &&
                   offsetof(s_vpi_delay, time_type) == 12 &&
                   offsetof(s_vpi_delay, mtm_flag) == 16 &&
                   offsetof(s_vpi_delay, append_flag) == 20 &&
                   offsetof(s_vpi_delay, pulsere_flag) == 24,
               "s_vpi_delay layout");
_Static_assert(sizeof(s_vpi_value) == 16, "sizeof_s_vpi_value");
_Static_assert(sizeof(s_vpi_systf_data) == 48, "sizeof_s_vpi_systf_data");
_Static_assert(sizeof(s_cb_data) == 56, "sizeof_s_cb_data");
_Static_assert(sizeof(s_vpi_error_info) == 48, "sizeof_s_vpi_error_info");
_Static_assert(sizeof(s_vpi_vlog_info) == 32, "sizeof_s_vpi_vlog_info");
_Static_assert(offsetof(s_vpi_systf_data, type) == 0, "offset_s_vpi_systf_data_type");
_Static_assert(offsetof(s_vpi_systf_data, sysfunctype) == 4, "offset_s_vpi_systf_data_sysfunctype");
_Static_assert(offsetof(s_vpi_systf_data, tfname) == 8, "offset_s_vpi_systf_data_tfname");
_Static_assert(offsetof(s_vpi_systf_data, calltf) == 16, "offset_s_vpi_systf_data_calltf");
_Static_assert(offsetof(s_vpi_systf_data, compiletf) == 24, "offset_s_vpi_systf_data_compiletf");
_Static_assert(offsetof(s_vpi_systf_data, sizetf) == 32, "offset_s_vpi_systf_data_sizetf");
_Static_assert(offsetof(s_vpi_systf_data, user_data) == 40, "offset_s_vpi_systf_data_user_data");
_Static_assert(offsetof(s_cb_data, reason) == 0, "offset_s_cb_data_reason");
_Static_assert(offsetof(s_cb_data, cb_rtn) == 8, "offset_s_cb_data_cb_rtn");
_Static_assert(offsetof(s_cb_data, obj) == 16, "offset_s_cb_data_obj");
_Static_assert(offsetof(s_cb_data, time) == 24, "offset_s_cb_data_time");
_Static_assert(offsetof(s_cb_data, value) == 32, "offset_s_cb_data_value");
_Static_assert(offsetof(s_cb_data, index) == 40, "offset_s_cb_data_index");
_Static_assert(offsetof(s_cb_data, user_data) == 48, "offset_s_cb_data_user_data");
_Static_assert(offsetof(s_vpi_time, type) == 0, "offset_s_vpi_time_type");
_Static_assert(offsetof(s_vpi_time, high) == 4, "offset_s_vpi_time_high");
_Static_assert(offsetof(s_vpi_time, low) == 8, "offset_s_vpi_time_low");
_Static_assert(offsetof(s_vpi_time, real) == 16, "offset_s_vpi_time_real");
_Static_assert(offsetof(s_vpi_value, format) == 0, "offset_s_vpi_value_format");
_Static_assert(offsetof(s_vpi_value, value) == 8, "offset_s_vpi_value_value");
_Static_assert(offsetof(s_vpi_error_info, state) == 0, "offset_s_vpi_error_info_state");
_Static_assert(offsetof(s_vpi_error_info, level) == 4, "offset_s_vpi_error_info_level");
_Static_assert(offsetof(s_vpi_error_info, message) == 8, "offset_s_vpi_error_info_message");
_Static_assert(offsetof(s_vpi_error_info, product) == 16, "offset_s_vpi_error_info_product");
_Static_assert(offsetof(s_vpi_error_info, code) == 24, "offset_s_vpi_error_info_code");
_Static_assert(offsetof(s_vpi_error_info, file) == 32, "offset_s_vpi_error_info_file");
_Static_assert(offsetof(s_vpi_error_info, line) == 40, "offset_s_vpi_error_info_line");
_Static_assert(offsetof(s_vpi_vlog_info, argc) == 0, "offset_s_vpi_vlog_info_argc");
_Static_assert(offsetof(s_vpi_vlog_info, argv) == 8, "offset_s_vpi_vlog_info_argv");
_Static_assert(offsetof(s_vpi_vlog_info, product) == 16, "offset_s_vpi_vlog_info_product");
_Static_assert(offsetof(s_vpi_vlog_info, version) == 24, "offset_s_vpi_vlog_info_version");
#endif
_Static_assert(_Generic(&vpi_register_systf, vpiHandle (*)(const s_vpi_systf_data*): 1, default: 0),
               "vpi_register_systf C signature");
_Static_assert(_Generic(&vpi_register_cb, vpiHandle (*)(p_cb_data): 1, default: 0),
               "vpi_register_cb C signature");
_Static_assert(_Generic(&vpi_get64, PLI_INT64 (*)(PLI_INT32, vpiHandle): 1, default: 0),
               "vpi_get64 C signature");
_Static_assert(_Generic(&vpi_handle_multi, vpiHandle (*)(PLI_INT32, vpiHandle, vpiHandle, ...): 1, default: 0),
               "vpi_handle_multi C signature");
_Static_assert(_Generic(&vpi_get, PLI_INT32 (*)(PLI_INT32, vpiHandle): 1, default: 0),
               "vpi_get C signature");
_Static_assert(_Generic(&vpi_get_value, void (*)(vpiHandle, p_vpi_value): 1, default: 0),
               "vpi_get_value C signature");
_Static_assert(_Generic(&vpi_put_value,
                   vpiHandle (*)(vpiHandle, p_vpi_value, p_vpi_time, PLI_INT32): 1,
                   default: 0),
               "vpi_put_value C signature");
_Static_assert(_Generic(&vpi_control, PLI_INT32 (*)(PLI_INT32, ...): 1, default: 0),
               "vpi_control C signature");
