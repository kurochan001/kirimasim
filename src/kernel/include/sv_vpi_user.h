// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// SystemVerilog extensions for the reflected object kinds, IEEE 1800-2023 Annex M.
#ifndef SV_VPI_USER_H
#define SV_VPI_USER_H
#include "vpi_user.h"

#define vpiLogicVar vpiReg
#define vpiLogicNet vpiNet
#define vpiInstance 745
/* The types of variables and their arrays and bits (VPI_SPEC.md, "Objects
   and iteration"). */
#define vpiLongIntVar 610
#define vpiShortIntVar 611
#define vpiIntVar 612
#define vpiShortRealVar 613
#define vpiByteVar 614
#define vpiStringVar 616
#define vpiEnumVar 617
#define vpiBitVar 620
#define vpiArrayVar vpiRegArray
#define vpiVarBit vpiRegBit
#endif
