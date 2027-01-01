// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// The object model of VPI (VPI_SPEC.md, "The object model"): the rows that
// front made of the design, given to an application as the diagrams of IEEE
// 1800-2023 clause 37 connect them. Nothing here knows a construct; the one
// table says which arrows each type of object has.
#include "vpi_internal.h"
#include <algorithm>
#include <bit>
#include <cstdlib>
#include <map>
#include <span>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace kirimasim::kernel {
namespace {
constexpr bool callType(int type) noexcept {
    return type == vpiTaskCall || type == vpiSysTaskCall || type == vpiMethodTaskCall ||
           type == vpiFuncCall || type == vpiSysFuncCall || type == vpiMethodFuncCall;
}
constexpr bool primitiveArrayType(int type) noexcept {
    return type == vpiGateArray || type == vpiSwitchArray || type == vpiUdpArray;
}
constexpr bool instanceArrayType(int type) noexcept {
    return type == vpiModuleArray || type == vpiInterfaceArray || type == vpiProgramArray;
}
// 37.31, 37.32: a class as the source defines it, and one with its parameters.
constexpr bool classType(int type) noexcept {
    return type == vpiClassDefn || type == vpiClassTypespec;
}
// A scope without a name, which no full name shows.
constexpr bool unnamedScope(int type) noexcept {
    return type == vpiBegin || type == vpiFork || type == vpiFor || type == vpiForeachStmt;
}
bool expressionType(int type) noexcept {
    return netType(type) || variableType(type) || type == vpiOperation || type == vpiConstant ||
           type == vpiParameter || type == vpiEnumConst || type == vpiPartSelect ||
           type == vpiIndexedPartSelect || type == vpiBitSelect || type == vpiVarSelect ||
           type == vpiRegBit || type == vpiNetBit || type == vpiGenVar || type == vpiFuncCall ||
           type == vpiSysFuncCall || type == vpiMethodFuncCall;
}
// 37.25.
constexpr bool typespecType(int type) noexcept {
    return (type >= vpiLongIntTypespec && type <= vpiEnumTypespec) ||
           (type >= vpiIntegerTypespec && type <= vpiVoidTypespec) ||
           type == vpiPackedArrayTypespec || type == vpiSequenceTypespec ||
           type == vpiPropertyTypespec || type == vpiEventTypespec || type == vpiInterfaceTypespec;
}
constexpr bool patternType(int type) noexcept {
    return type == vpiAnyPattern || type == vpiTaggedPattern || type == vpiStructPattern;
}

// The scopes that what they hold can ask for by their type.
constexpr bool scopeOnly(PLI_INT32 relation) noexcept {
    return relation == vpiGenScope || relation == vpiClockingBlock || relation == vpiInterface ||
           relation == vpiModport || relation == vpiProgram;
}

// 37.3.1: an arrow without a label is followed by the type of its target, or
// by the class that the diagram draws around it.
bool gives(PLI_INT32 relation, int type) {
    if (relation == type) return true;
    switch (relation) {
        case vpiStmt: return statementType(type);
        case vpiConcurrentAssertion: return concurrentType(type);
        // The conditions of a case item are expressions, ranges or patterns
        // (37.72).
        case vpiExpr: return expressionType(type) || patternType(type) || type == vpiRange;
        case vpiPattern: return patternType(type);
        case vpiProcess: return processType(type);
        case vpiPrimitive: return primitiveType(type);
        case vpiPrimitiveArray: return primitiveArrayType(type);
        case vpiInstanceArray: return instanceArrayType(type);
        case vpiInstance: return instanceType(type) || type == vpiPackage;
        case vpiVariables: return variableType(type) || type == vpiArrayVar;
        case vpiNet: return netType(type);
        case vpiTaskFunc: return type == vpiTask || type == vpiFunction;
        case vpiTypespec: return typespecType(type);
        case vpiParameter: return type == vpiTypeParameter;
        default: return false;
    }
}

// The types that share arrows, one name for each set.
enum class From : std::uint8_t {
    Scope,
    Instance,
    Primitive,
    Array,
    Body,
    Block,
    Conditional,
    Wait,
    Check,
    Concurrent,
    Matched,
    Changing,
    Selection,
    Element,
    Call,
    Prefixed,
    FunctionCall,
    TaskCall,
    Port,
    Variable,
    Typed,
    Type,
    Class,
    ConstraintItem,
    Attributed,
    One,  ///< Only the type that the row names.
};
bool from(From set, int only, int type) {
    switch (set) {
        case From::Scope: return scopeRow(type);
        case From::Instance: return instanceType(type);
        case From::Primitive: return primitiveType(type);
        case From::Array: return primitiveArrayType(type) || instanceArrayType(type);
        case From::Body:
            return processType(type) || type == vpiTask || type == vpiFunction ||
                   type == vpiForever || type == vpiCaseItem || type == vpiEventControl ||
                   type == vpiDelayControl || type == vpiForeachStmt || type == vpiOrderedWait;
        case From::Block:
            return type == vpiBegin || type == vpiNamedBegin || type == vpiFork ||
                   type == vpiNamedFork;
        case From::Conditional:
            return type == vpiIf || type == vpiIfElse || type == vpiWhile || type == vpiRepeat ||
                   type == vpiDoWhile || type == vpiWait || type == vpiFor;
        case From::Wait: return type == vpiIfElse || type == vpiOrderedWait;
        case From::Check: return assertionType(type) || type == vpiExpectStmt;
        case From::Concurrent: return concurrentType(type);
        // 37.54: an expression where a sequence can be, or a formal argument.
        case From::Matched:
            return expressionType(type) || type == vpiSequenceInst || type == vpiSeqFormalDecl ||
                   type == vpiPropFormalDecl;
        case From::Changing:
            return type == vpiContAssign || type == vpiAssignment || type == vpiAssignStmt ||
                   type == vpiForce || type == vpiDeassign || type == vpiRelease;
        case From::Selection:
            return type == vpiPartSelect || type == vpiIndexedPartSelect || type == vpiBitSelect ||
                   type == vpiVarSelect || netType(type);
        // An element of an array of nets is a net (37.16).
        case From::Element: return type == vpiBitSelect || type == vpiVarSelect || netType(type);
        case From::Call: return callType(type);
        // 37.61.
        case From::Prefixed:
            return callType(type) || type == vpiNamedEvent || type == vpiNamedEventArray ||
                   (expressionType(type) && type != vpiOperation && type != vpiConstant);
        case From::FunctionCall: return type == vpiFuncCall || type == vpiMethodFuncCall;
        case From::TaskCall: return type == vpiTaskCall || type == vpiMethodTaskCall;
        case From::Port: return type == vpiPort || type == vpiPortBit;
        case From::Variable:
            return variableType(type) || type == vpiArrayVar || type == vpiChandleVar;
        case From::Typed:
            return from(From::Variable, only, type) || netType(type) || type == vpiNetArray ||
                   type == vpiRegBit || type == vpiNetBit || type == vpiParameter ||
                   type == vpiEnumConst || type == vpiBitSelect || type == vpiVarSelect ||
                   type == vpiPartSelect || type == vpiIndexedPartSelect || type == vpiOperation ||
                   type == vpiPort || type == vpiIODecl || type == vpiTaggedPattern ||
                   type == vpiTypespecMember || type == vpiTypeParameter || type == vpiNamedEvent ||
                   type == vpiNamedEventArray;
        case From::Type: return typespecType(type) || type == vpiTypeParameter;
        case From::Class: return classType(type);
        case From::ConstraintItem:
            return type == vpiImplication || type == vpiConstrIf || type == vpiConstrIfElse ||
                   type == vpiConstrForEach;
        // 37.83.
        case From::Attributed:
            return instanceType(type) || type == vpiPackage || type == vpiPort || netType(type) ||
                   type == vpiNetArray || from(From::Variable, only, type) ||
                   type == vpiNamedEvent || type == vpiNamedEventArray || type == vpiPrimTerm ||
                   type == vpiPathTerm || type == vpiModPath || type == vpiTchk ||
                   type == vpiParamAssign || type == vpiSpecParam || type == vpiTask ||
                   type == vpiFunction || primitiveType(type) || type == vpiTableEntry ||
                   statementType(type) || processType(type) || type == vpiOperation ||
                   concurrentType(type) || type == vpiSequenceDecl || type == vpiPropertyDecl ||
                   type == vpiClockingBlock || type == vpiClassDefn || type == vpiConstraint;
        case From::One: return type == only;
    }
    return false;
}

enum : unsigned { kNoArrow = 0, kOne = 1, kMany = 2 };
struct Arrow {
    From set;
    PLI_INT32 relation;
    unsigned ways;
    int only = 0;
};
// The arrows of the diagrams: from which types, by which relation, to one
// object (vpi_handle) or to many (vpi_iterate). One that leads nowhere in the
// design gives NULL; a relation outside the table is an error.
constexpr Arrow arrows[] = {
    {From::Scope, vpiContAssign, kMany},
    {From::Scope, vpiProcess, kMany},
    {From::Scope, vpiInitial, kMany},
    {From::Scope, vpiAlways, kMany},
    {From::Scope, vpiFinal, kMany},
    {From::Scope, vpiPrimitive, kMany},
    {From::Scope, vpiGate, kMany},
    {From::Scope, vpiSwitch, kMany},
    {From::Scope, vpiUdp, kMany},
    {From::Scope, vpiPrimitiveArray, kMany},
    {From::Scope, vpiGateArray, kMany},
    {From::Scope, vpiSwitchArray, kMany},
    {From::Scope, vpiUdpArray, kMany},
    {From::Scope, vpiInstanceArray, kMany},
    {From::Scope, vpiModuleArray, kMany},
    {From::Scope, vpiInterfaceArray, kMany},
    {From::Scope, vpiProgramArray, kMany},
    {From::Instance, vpiInstanceArray, kOne},
    {From::Instance, vpiModuleArray, kOne},
    {From::Instance, vpiInterfaceArray, kOne},
    {From::Instance, vpiProgramArray, kOne},
    {From::Instance, vpiIndex, kOne | kMany},
    {From::Attributed, vpiAttribute, kMany},
    {From::One, vpiParent, kOne, vpiAttribute},
    {From::Primitive, vpiPrimTerm, kMany},
    {From::One, vpiUdpDefn, kOne, vpiUdp},
    {From::One, vpiUdpDefn, kOne, vpiIODecl},
    {From::One, vpiUdpDefn, kOne, vpiTableEntry},
    {From::One, vpiUdpDefn, kOne, vpiInitial},
    {From::One, vpiIODecl, kMany, vpiUdpDefn},
    {From::One, vpiTableEntry, kMany, vpiUdpDefn},
    {From::One, vpiInitial, kOne, vpiUdpDefn},
    {From::Primitive, vpiDelay, kOne},
    {From::Primitive, vpiIndex, kOne | kMany},
    {From::Primitive, vpiPrimitiveArray, kOne},
    {From::Primitive, vpiGateArray, kOne},
    {From::Primitive, vpiSwitchArray, kOne},
    {From::Primitive, vpiUdpArray, kOne},
    {From::Array, vpiRange, kMany},
    {From::Array, vpiPrimitive, kMany},
    {From::Array, vpiGate, kMany},
    {From::Array, vpiSwitch, kMany},
    {From::Array, vpiUdp, kMany},
    {From::Array, vpiInstance, kMany},
    {From::Array, vpiModule, kMany},
    {From::Array, vpiInterface, kMany},
    {From::Array, vpiProgram, kMany},
    {From::Array, vpiLeftRange, kOne},
    {From::Array, vpiRightRange, kOne},
    {From::Array, vpiDelay, kOne},
    {From::Array, vpiExpr, kOne},
    {From::Array, vpiParamAssign, kMany},
    {From::Body, vpiStmt, kOne},
    {From::Block, vpiStmt, kMany},
    {From::Conditional, vpiCondition, kOne},
    {From::Conditional, vpiStmt, kOne},
    {From::Wait, vpiElseStmt, kOne},
    {From::One, vpiExpr, kOne, vpiImmediateAssert},
    {From::One, vpiExpr, kOne, vpiImmediateAssume},
    {From::One, vpiExpr, kOne, vpiImmediateCover},
    {From::Concurrent, vpiClockingEvent, kOne},
    {From::Concurrent, vpiClockingBlock, kOne},
    {From::Concurrent, vpiProperty, kOne},
    {From::Concurrent, vpiPropertySpec, kOne},
    {From::Concurrent, vpiPropertyInst, kOne},
    {From::One, vpiPropertySpec, kOne, vpiExpectStmt},
    {From::One, vpiPropertySpec, kOne, vpiPropertyDecl},
    {From::One, vpiVariables, kMany, vpiPropertyDecl},
    {From::One, vpiPropFormalDecl, kMany, vpiPropertyDecl},
    {From::One, vpiExpr, kOne, vpiPropFormalDecl},
    {From::One, vpiTypespec, kOne, vpiPropFormalDecl},
    {From::One, vpiPropertyDecl, kOne, vpiPropertyInst},
    {From::One, vpiDisableCondition, kOne, vpiPropertyInst},
    {From::One, vpiArgument, kMany, vpiPropertyInst},
    {From::One, vpiClockingEvent, kOne, vpiPropertySpec},
    {From::One, vpiDisableCondition, kOne, vpiPropertySpec},
    {From::One, vpiPropertyExpr, kOne, vpiPropertySpec},
    {From::One, vpiClockingEvent, kOne, vpiClockedProp},
    {From::One, vpiPropertyExpr, kOne, vpiClockedProp},
    {From::One, vpiCondition, kOne, vpiCaseProperty},
    {From::One, vpiCasePropertyItem, kMany, vpiCaseProperty},
    {From::One, vpiExpr, kMany, vpiCasePropertyItem},
    {From::One, vpiPropertyExpr, kOne, vpiCasePropertyItem},
    {From::One, vpiExpr, kOne, vpiSequenceDecl},
    {From::One, vpiVariables, kMany, vpiSequenceDecl},
    {From::One, vpiSeqFormalDecl, kMany, vpiSequenceDecl},
    {From::One, vpiExpr, kOne, vpiSeqFormalDecl},
    {From::One, vpiTypespec, kOne, vpiSeqFormalDecl},
    {From::One, vpiSequenceDecl, kOne, vpiSequenceInst},
    {From::One, vpiArgument, kMany, vpiSequenceInst},
    {From::One, vpiClockedSeq, kMany, vpiMulticlockSequenceExpr},
    {From::One, vpiClockingEvent, kOne, vpiClockedSeq},
    {From::One, vpiExpr, kOne, vpiClockedSeq},
    {From::Matched, vpiMatchItem, kMany},
    {From::One, vpiExpr, kOne | kMany, vpiLetDecl},
    {From::One, vpiSeqFormalDecl, kMany, vpiLetDecl},
    {From::One, vpiLetDecl, kOne, vpiLetExpr},
    {From::One, vpiArgument, kMany, vpiLetExpr},
    {From::Check, vpiStmt, kOne},
    {From::Check, vpiElseStmt, kOne},
    {From::Changing, vpiLhs, kOne},
    {From::Selection, vpiParent, kOne},
    {From::Element, vpiIndex, kOne | kMany},
    {From::Call, vpiArgument, kMany},
    {From::Prefixed, vpiPrefix, kOne},
    {From::One, vpiWith, kOne, vpiMethodFuncCall},
    {From::FunctionCall, vpiFunction, kOne},
    {From::TaskCall, vpiTask, kOne},
    {From::Instance, vpiPort, kMany},
    {From::Instance, vpiIODecl, kMany},
    {From::One, vpiIODecl, kMany, vpiTask},
    {From::One, vpiIODecl, kMany, vpiFunction},
    {From::One, vpiExpr, kOne, vpiIODecl},
    {From::One, vpiRange, kMany, vpiIODecl},
    {From::One, vpiLeftRange, kOne, vpiIODecl},
    {From::One, vpiRightRange, kOne, vpiIODecl},
    {From::Typed, vpiTypespec, kOne},
    {From::One, vpiTypespec, kOne, vpiNettypeDecl},
    {From::One, vpiWith, kOne, vpiNettypeDecl},
    {From::One, vpiNetTypedefAlias, kOne, vpiNettypeDecl},
    {From::Variable, vpiExpr, kOne},
    {From::Scope, vpiTypedef, kMany},
    {From::Scope, vpiImport, kMany},
    {From::Scope, vpiLetDecl, kMany},
    {From::Scope, vpiClockingBlock, kMany},
    {From::Scope, vpiSequenceDecl, kMany},
    {From::Scope, vpiPropertyDecl, kMany},
    {From::Scope, vpiAliasStmt, kMany},
    {From::Instance, vpiClassDefn, kMany},
    {From::One, vpiClassDefn, kMany, vpiPackage},
    {From::One, vpiClassDefn, kMany, vpiGenScope},
    {From::One, vpiClassDefn, kMany, vpiClassDefn},
    {From::Class, vpiMethods, kMany},
    {From::Class, vpiConstraint, kMany},
    {From::Class, vpiInternalScope, kMany},
    {From::One, vpiVirtualInterfaceVar, kMany, vpiClassTypespec},
    {From::Class, vpiExtends, kOne},
    {From::One, vpiClassTypespec, kMany, vpiClassDefn},
    {From::One, vpiDerivedClasses, kMany, vpiClassDefn},
    {From::One, vpiClassTypespec, kOne, vpiExtends},
    {From::One, vpiArgument, kMany, vpiExtends},
    {From::One, vpiClassDefn, kOne, vpiClassTypespec},
    {From::One, vpiParamAssign, kMany, vpiClassTypespec},
    {From::One, vpiClassTypespec, kOne, vpiParamAssign},
    {From::One, vpiParent, kOne, vpiVirtualInterfaceVar},
    {From::One, vpiIndex, kOne | kMany, vpiVirtualInterfaceVar},
    {From::One, vpiConstraintItem, kMany, vpiConstraint},
    {From::One, vpiSolveBefore, kMany, vpiConstraintOrdering},
    {From::One, vpiSolveAfter, kMany, vpiConstraintOrdering},
    {From::One, vpiExpr, kOne, vpiDistribution},
    {From::One, vpiDistItem, kMany, vpiDistribution},
    {From::One, vpiDistribution, kOne, vpiDistItem},
    {From::One, vpiValueRange, kOne, vpiDistItem},
    {From::One, vpiWeight, kOne, vpiDistItem},
    {From::ConstraintItem, vpiConstraintExpr, kMany},
    {From::One, vpiCondition, kOne, vpiImplication},
    {From::One, vpiCondition, kOne, vpiConstrIf},
    {From::One, vpiCondition, kOne, vpiConstrIfElse},
    {From::One, vpiElseConst, kMany, vpiConstrIfElse},
    {From::One, vpiVariables, kOne, vpiConstrForEach},
    {From::One, vpiLoopVars, kMany, vpiConstrForEach},
    {From::One, vpiExpr, kOne, vpiSoftDisable},
    {From::Instance, vpiSpecParam, kMany},
    {From::Instance, vpiFsm, kMany},
    {From::One, vpiFsmStateExpression, kOne, vpiFsm},
    {From::One, vpiFsmStates, kMany, vpiFsm},
    {From::Instance, vpiDefaultClocking, kOne},
    {From::Instance, vpiDefaultDisableIff, kOne},
    {From::One, vpiGlobalClocking, kOne, vpiModule},
    {From::One, vpiGlobalClocking, kOne, vpiInterface},
    {From::One, vpiModport, kMany, vpiInterface},
    {From::One, vpiIODecl, kMany, vpiModport},
    {From::One, vpiInterfaceTfDecl, kMany, vpiInterface},
    {From::One, vpiTask, kOne | kMany, vpiInterfaceTfDecl},
    {From::One, vpiFunction, kOne | kMany, vpiInterfaceTfDecl},
    {From::One, vpiClockingEvent, kOne, vpiClockingBlock},
    {From::One, vpiInputSkew, kOne, vpiClockingBlock},
    {From::One, vpiOutputSkew, kOne, vpiClockingBlock},
    {From::One, vpiClockingIODecl, kMany, vpiClockingBlock},
    {From::One, vpiInputSkew, kOne, vpiClockingIODecl},
    {From::One, vpiOutputSkew, kOne, vpiClockingIODecl},
    {From::One, vpiExpr, kOne, vpiClockingIODecl},
    {From::One, vpiLhs, kOne, vpiAliasStmt},
    {From::One, vpiRhs, kOne, vpiAliasStmt},
    {From::One, vpiGenVar, kOne, vpiGenScopeArray},
    {From::One, vpiGenScopeArray, kMany, vpiGenVar},
    {From::One, vpiGenScopeArray, kOne, vpiGenScope},
    {From::One, vpiIndex, kOne | kMany, vpiGenScope},
    {From::One, vpiExpr, kOne, vpiVirtualInterfaceVar},
    {From::One, vpiParent, kOne, vpiInterfaceTypespec},
    {From::One, vpiParamAssign, kMany, vpiInterfaceTypespec},
    {From::One, vpiInterfaceTypespec, kOne, vpiParamAssign},
    {From::Instance, vpiTypespec, kMany},
    {From::One, vpiTypespec, kMany, vpiPackage},
    {From::Scope, vpiParameter, kMany},
    {From::Instance, vpiParamAssign, kMany},
    {From::Instance, vpiDefParam, kMany},
    {From::One, vpiDefParam, kMany, vpiGenScope},
    {From::One, vpiExpr, kOne, vpiParameter},
    {From::One, vpiLeftRange, kOne, vpiParameter},
    {From::One, vpiRightRange, kOne, vpiParameter},
    {From::One, vpiExpr, kOne, vpiTypeParameter},
    {From::One, vpiLhs, kOne, vpiParamAssign},
    {From::One, vpiRhs, kOne, vpiParamAssign},
    {From::One, vpiLhs, kOne, vpiDefParam},
    {From::One, vpiRhs, kOne, vpiDefParam},
    {From::One, vpiReturn, kOne, vpiFunction},
    {From::One, vpiLeftRange, kOne, vpiFunction},
    {From::One, vpiRightRange, kOne, vpiFunction},
    {From::Type, vpiTypedefAlias, kOne},
    {From::Type, vpiElemTypespec, kOne},
    {From::Type, vpiLeftRange, kOne},
    {From::Type, vpiRightRange, kOne},
    {From::Type, vpiRange, kMany},
    {From::One, vpiIndexTypespec, kOne, vpiArrayTypespec},
    {From::One, vpiBaseTypespec, kOne, vpiEnumTypespec},
    {From::One, vpiEnumConst, kMany, vpiEnumTypespec},
    {From::One, vpiEnumTypespec, kOne, vpiEnumConst},
    {From::One, vpiTypespecMember, kMany, vpiStructTypespec},
    {From::One, vpiTypespecMember, kMany, vpiUnionTypespec},
    {From::One, vpiExpr, kOne, vpiTypespecMember},
    {From::Port, vpiHighConn, kOne},
    {From::Port, vpiLowConn, kOne},
    {From::One, vpiBit, kMany, vpiPort},
    {From::One, vpiParent, kOne, vpiPortBit},
    {From::One, vpiActual, kOne, vpiRefObj},
    {From::One, vpiParent, kOne, vpiRefObj},
    {From::One, vpiTypespec, kOne, vpiRefObj},
    {From::One, vpiPort, kOne, vpiRefObj},
    {From::One, vpiIODecl, kOne, vpiRefObj},
    {From::One, vpiRhs, kOne, vpiContAssign},
    {From::One, vpiDelay, kOne, vpiContAssign},
    {From::One, vpiDelay, kOne, vpiContAssignBit},
    {From::One, vpiBit, kMany, vpiContAssign},
    {From::One, vpiParent, kOne, vpiContAssignBit},
    {From::One, vpiExpr, kOne, vpiPrimTerm},
    {From::One, vpiPrimitive, kOne, vpiPrimTerm},
    {From::One, vpiGate, kOne, vpiPrimTerm},
    {From::One, vpiSwitch, kOne, vpiPrimTerm},
    {From::One, vpiUdp, kOne, vpiPrimTerm},
    {From::One, vpiRhs, kOne, vpiAssignment},
    {From::One, vpiDelayControl, kOne, vpiAssignment},
    {From::One, vpiEventControl, kOne, vpiAssignment},
    {From::One, vpiRepeatControl, kOne, vpiAssignment},
    {From::One, vpiRhs, kOne, vpiAssignStmt},
    {From::One, vpiRhs, kOne, vpiForce},
    {From::One, vpiForInitStmt, kOne | kMany, vpiFor},
    {From::One, vpiForIncStmt, kOne | kMany, vpiFor},
    {From::One, vpiVariables, kOne, vpiForeachStmt},
    {From::One, vpiLoopVars, kMany, vpiForeachStmt},
    {From::One, vpiCondition, kOne, vpiCase},
    {From::One, vpiCaseItem, kMany, vpiCase},
    {From::One, vpiExpr, kMany, vpiCaseItem},
    {From::One, vpiCondition, kMany, vpiOrderedWait},
    {From::One, vpiDelay, kOne, vpiDelayControl},
    {From::One, vpiCondition, kOne, vpiEventControl},
    {From::One, vpiExpr, kOne, vpiRepeatControl},
    {From::One, vpiEventControl, kOne, vpiRepeatControl},
    {From::One, vpiNamedEvent, kOne, vpiEventStmt},
    {From::One, vpiExpr, kOne, vpiDisable},
    {From::One, vpiCondition, kOne, vpiReturnStmt},
    {From::One, vpiOperand, kMany, vpiOperation},
    {From::One, vpiPattern, kOne, vpiTaggedPattern},
    {From::One, vpiPattern, kMany, vpiStructPattern},
    {From::One, vpiLeftRange, kOne, vpiRange},
    {From::One, vpiRightRange, kOne, vpiRange},
    {From::One, vpiLeftRange, kOne, vpiPartSelect},
    {From::One, vpiRightRange, kOne, vpiPartSelect},
    {From::One, vpiBaseExpr, kOne, vpiIndexedPartSelect},
    {From::One, vpiWidthExpr, kOne, vpiIndexedPartSelect},
};
unsigned arrowsOf(int type, PLI_INT32 relation) {
    unsigned ways = kNoArrow;
    for (const auto& arrow : arrows)
        if (arrow.relation == relation && from(arrow.set, arrow.only, type)) ways |= arrow.ways;
    if ((unnamedScope(type) || classType(type)) &&
        (relation == vpiVariables || relation == vpiNamedEvent || relation == vpiNamedEventArray ||
         (variableType(relation) && relation != vpiVirtualInterfaceVar)))
        ways |= kMany;
    if (classType(type) &&
        (relation == vpiTaskFunc || relation == vpiTask || relation == vpiFunction))
        ways |= kMany;
    return ways;
}
}  // namespace

void Vpi::model(ModelSource source, ModelEffect effect, ModelInstance instance, ModelWatch watch,
                void* owner) {
    implementation().modelSource = source;
    implementation().modelEffect = effect;
    implementation().modelInstance = instance;
    implementation().modelWatch = watch;
    implementation().modelOwner = owner;
}

void Vpi::Impl::modelLoad() {
    std::exchange(modelSource, nullptr)(modelOwner, model, modelFiles);
    modelHandles.assign(model.size(), nullptr);
    // kirimasim: unordered-ok looked up by name only
    std::unordered_map<std::string_view, std::uint32_t> reflected;
    // A port may have the name of a net in its module: it is known by its
    // module and its place in the list.
    std::map<std::pair<std::string_view, int>, std::uint32_t> ports;
    for (const auto i : designObjects)
        if (const auto& object = *objects[i]; object.info.kind == vpiPort)
            ports.try_emplace({object.info.scopeName, object.info.portIndex}, i);
        else if (object.named)
            reflected.try_emplace(object.info.name, i);
    const auto attach = [&](std::uint32_t row, std::uint32_t object) {
        objects[object]->row = row;
        modelHandles[row] = reinterpret_cast<vpiHandle>(objects[object].get());
    };
    // 37.39, 37.40: the terms of a path or a check are in the order of the rows.
    for (std::uint32_t i = 0; i < objects.size(); ++i) {
        const auto& object = *objects[i];
        if (!object.timing || object.timing->object.model >= model.size()) continue;
        const auto row = object.timing->object.model;
        attach(row, i);
        const auto terms = [&](int relation, std::span<const vpiHandle> handles) {
            const auto found =
                std::ranges::find(model[row].links, relation, &VpiModelLink::relation);
            if (found == model[row].links.end() || found->rows.size() != handles.size()) return;
            for (std::size_t t = 0; t < handles.size(); ++t) {
                get(handles[t])->row = found->rows[t];
                modelHandles[found->rows[t]] = handles[t];
            }
        };
        const bool check = object.info.kind == vpiTchk;
        terms(vpiModPathIn, object.timing->inputs);
        terms(vpiModPathOut, object.timing->outputs);
        terms(check ? vpiTchkDataTerm : vpiModDataPathIn, object.timing->data);
        if (object.timing->reference) terms(vpiTchkRefTerm, {&object.timing->reference, 1});
    }
    for (std::uint32_t i = 0; i < model.size(); ++i) {
        if (model[i].type == vpiPort && model[i].scope < model.size()) {
            const auto index =
                std::ranges::find(model[i].numbers, vpiPortIndex, &VpiModelNumber::property);
            if (index == model[i].numbers.end()) continue;
            const auto known =
                ports.find({model[model[i].scope].declared, static_cast<int>(index->value)});
            if (known != ports.end()) attach(i, known->second);
            continue;
        }
        if (const auto site = model[i].site; site != UINT32_MAX) {
            if (modelSites.size() <= site) modelSites.resize(std::size_t{site} + 1, UINT32_MAX);
            modelSites[site] = i;
            if (site < sites.size() && sites[site].handle) {
                get(sites[site].handle)->row = i;
                modelHandles[i] = sites[site].handle;
            }
        }
        const auto& declared = model[i].declared;
        if (declared.empty()) continue;
        modelNames.emplace(declared, i);
        if (const auto known = reflected.find(declared); known != reflected.end())
            attach(i, known->second);
        else if (model[i].scope < model.size() && !modelHidden(model[i]) &&
                 std::ranges::contains(model[i].numbers, vpiAutomatic, &VpiModelNumber::property) &&
                 (variableType(model[i].type) || model[i].type == vpiArrayVar ||
                  model[i].type == vpiNamedEvent || model[i].type == vpiNamedEventArray))
            modelAutomatics[model[i].scope].push_back(i);
    }
}

const VpiModelObject* Vpi::Impl::modelOf(const Object& object) {
    if (object.kind == Kind::Argument) {
        // What the source gives at that place in the call.
        const auto call = object.site < modelSites.size() ? modelSites[object.site] : UINT32_MAX;
        if (call >= model.size()) return nullptr;
        const auto& links = model[call].links;
        const auto given = std::ranges::find(links, vpiArgument, &VpiModelLink::relation);
        return given == links.end() || object.argument >= given->rows.size()
                   ? nullptr
                   : &model[given->rows[object.argument]];
    }
    return object.row < model.size() ? &model[object.row] : nullptr;
}

vpiHandle Vpi::Impl::writtenReference(vpiHandle handle, bool comparing) {
    const auto* object = get(handle);
    if (!object || object->kind != Kind::Argument) return handle;
    const auto* source = modelOf(*object);
    if (!source || source->type != vpiRefObj) return handle;
    // 38.3: a formal has no fixed actual. Compare its current binding,
    // even when the two formals have different write permissions.
    if (comparing && linked(*source, vpiActual) == UINT32_MAX) return handle;
    return modelHandle(static_cast<std::uint32_t>(source - model.data()));
}

bool Vpi::Impl::modelHidden(const VpiModelObject& source) const {
    return source.scope < model.size() && unnamedScope(model[source.scope].type);
}

bool Vpi::Impl::occurrence(std::uint32_t row) const {
    return row < model.size() && model[row].reads < model.size() &&
           model[model[row].reads].type == model[row].type;
}

vpiHandle Vpi::Impl::modelWhole(vpiHandle handle) {
    const auto* object = get(handle);
    return object && occurrence(object->row) ? modelHandle(model[object->row].reads) : handle;
}

vpiHandle Vpi::Impl::modelMake(std::uint32_t row) {
    const auto& source = model[row];
    Object made;
    if (occurrence(row))
        if (const auto whole = modelHandle(source.reads)) {
            const auto& object = *get(whole);
            made.kind = object.kind;
            made.info = object.info;
            made.named = false;
            made.parent = object.parent;
            made.items = object.items;
            made.member = object.member;
            if (object.parameter) made.parameter = std::make_unique<Parameter>(*object.parameter);
            made.row = row;
            return add(std::move(made));
        }
    made.kind = Kind::Model;
    made.named = false;
    made.row = row;
    made.info.kind = source.type;
    made.info.scalar = source.type == vpiAttribute && source.value && source.value->type.width == 1;
    made.info.line = source.line;
    if (source.file < modelFiles.size()) made.info.file = modelFiles[source.file];
    return add(std::move(made));
}

vpiHandle Vpi::Impl::modelCopy(std::uint32_t row, vpiHandle owner, std::uint32_t position) {
    const auto made = modelMake(row);
    get(made)->parent = owner;
    get(made)->constant = position;
    return made;
}

vpiHandle Vpi::Impl::modelHandle(std::uint32_t row) {
    if (row >= model.size()) return nullptr;
    if (modelHandles[row]) return modelHandles[row];
    const auto& source = model[row];
    if (!source.declared.empty() && !modelHidden(source)) {
        // An object that reflection knows is the same object here.
        const Quiet quiet(*this);
        if (const auto known = handleOf(source.declared)) return modelHandles[row] = known;
    }
    return modelHandles[row] = modelMake(row);
}

vpiHandle Vpi::Impl::modelNamed(std::string_view path) {
    // Primitives, arrays, type parameters and what a class declares have a full
    // name and no other reflection.
    const auto found = modelNames.find(std::string(path));
    if (found == modelNames.end()) return nullptr;
    const int type = model[found->second].type;
    const auto scope = model[found->second].scope;
    const bool member = scope < model.size() && model[scope].type == vpiClassDefn;
    if (!member && type != vpiClassDefn && !primitiveType(type) && !primitiveArrayType(type) &&
        !instanceArrayType(type) && type != vpiTypeParameter && type != vpiModport &&
        type != vpiLetDecl && type != vpiSequenceDecl && type != vpiPropertyDecl &&
        type != vpiSpecParam && !assertionType(type)) {
        const auto automatics = modelAutomatics.find(scope);
        if (automatics == modelAutomatics.end() ||
            !std::ranges::contains(automatics->second, found->second))
            return nullptr;
    }
    auto& made = modelHandles[found->second];
    if (!made) made = modelMake(found->second);
    return made;
}

std::vector<vpiHandle> Vpi::Impl::modelTargets(const VpiModelObject& source, vpiHandle self,
                                               PLI_INT32 relation) {
    std::vector<vpiHandle> items;
    // An arrow with the label comes before those that a type tells apart.
    const bool labelled = std::ranges::contains(source.links, relation, &VpiModelLink::relation);
    for (const auto& link : source.links) {
        if (link.relation != relation && (labelled || link.relation != 0)) continue;
        if (link.copies != 0 && link.relation == relation && !link.rows.empty()) {
            for (std::uint32_t i = 0; i < link.copies; ++i)
                items.push_back(modelCopy(link.rows.front(), self, i));
            continue;
        }
        for (const auto row : link.rows) {
            const auto target = modelHandle(row);
            const auto* object = target ? get(target) : nullptr;
            if (object && (link.relation == relation || gives(relation, object->info.kind)))
                items.push_back(target);
        }
    }
    return items;
}

std::optional<bool> Vpi::Impl::holdsArray(const VpiModelObject& source, vpiHandle target) {
    const auto* array = get(target);
    if (!instanceArrayType(array->info.kind) || !scopeRow(source.type)) return std::nullopt;
    return &model[model[array->row].scope] == &source;
}

vpiHandle Vpi::Impl::modelClass(vpiHandle reference, const VpiModelObject& source,
                                PLI_INT32 relation) {
    // 37.33: the class that a variable was declared with. The class of what a
    // class holds is an arrow back (37.31, 37.32).
    if (source.type == vpiClassVar && relation == vpiClassTypespec)
        return modelRelation(reference, vpiTypespec).value_or(nullptr);
    for (auto row = source.scope; row < model.size(); row = model[row].scope) {
        const auto& scope = model[row];
        if (scope.type == relation) return modelHandle(row);
        if (scope.type != vpiClassTypespec) continue;
        const auto definition = modelTargets(scope, nullptr, vpiClassDefn);
        return definition.empty() ? vpiHandle{} : definition.front();
    }
    return nullptr;
}

std::optional<std::vector<vpiHandle>> Vpi::Impl::modelAssertions(vpiHandle reference,
                                                                 bool concurrent) {
    // A saved design of an earlier version may have no rows.
    if (model.empty() || (reference ? !scopeRow(get(reference)->info.kind) : concurrent))
        return std::nullopt;
    if (!modelAssertionsKnown) {
        modelAssertionsKnown = true;
        for (std::uint32_t row = 0; row < model.size(); ++row)
            if (const int type = model[row].type; assertionType(type))
                modelAssertionRows.push_back(row);
            else if ((type == vpiPropertyInst || type == vpiSequenceInst) &&
                     model[row].scope < model.size() &&
                     model[model[row].scope].type != vpiPropertyDecl &&
                     model[model[row].scope].type != vpiSequenceDecl)
                // 37.49: what an assertion uses, but not what a declaration does.
                modelAssertionRows.push_back(row);
    }
    const auto* object = reference ? get(reference) : nullptr;
    const auto place = object ? object->row : UINT32_MAX;
    std::vector<vpiHandle> items;
    for (const auto row : modelAssertionRows) {
        auto scope = model[row].scope;
        if (concurrent) {
            // 37.12: those that the scope itself has.
            if (scope == place && concurrentType(model[row].type))
                items.push_back(modelHandle(row));
            continue;
        }
        // 39.3.1: all in the design, or all in an instance or another scope,
        // but not those of the instances in it.
        while (reference && scope != place && scope < model.size() &&
               !instanceType(model[scope].type))
            scope = model[scope].scope;
        if (!reference || scope == place) items.push_back(modelHandle(row));
    }
    return items;
}

bool Vpi::Impl::tableEntryValue(const Object& entry, s_vpi_value& value) {
    if (value.format != vpiStringVal && value.format != vpiVectorVal) {
        fail("a table entry gives only vpiStringVal and vpiVectorVal");
        return false;
    }
    const auto written = modelText(entry, vpiDecompile).value_or(std::string{});
    if (value.format == vpiStringVal) {
        values.text = written;
        value.value.str = values.text.data();
        return true;
    }
    // Two characters for each symbol, the second one NUL unless it is an edge
    // with two values, and four symbols in an element from aval's upper half.
    values.vector.clear();
    std::size_t symbols = 0;
    for (std::size_t at = 0; at < written.size(); ++at) {
        std::uint32_t symbol = static_cast<unsigned char>(written[at]) * 256U;
        if (written[at] == ' ' || written[at] == ':') continue;
        if (written[at] == '(') {
            symbol = static_cast<unsigned char>(written[at + 1]) * 256U +
                     static_cast<unsigned char>(written[at + 2]);
            at += 3;
        }
        if (symbols % 4 == 0) values.vector.push_back({});
        auto& to = values.vector.back();
        const auto place = symbol << (symbols % 2 == 0 ? 16 : 0);
        (symbols % 4 < 2 ? to.aval : to.bval) |= static_cast<PLI_UINT32>(place);
        ++symbols;
    }
    value.value.vector = values.vector.data();
    return true;
}
std::vector<vpiHandle> Vpi::Impl::modelAll(PLI_INT32 type) {
    // 37.31, 37.34, 37.36: from NULL, the classes, the constraints that they
    // define and the definitions of the primitives.
    std::vector<vpiHandle> items;
    for (std::uint32_t row = 0; row < model.size(); ++row)
        if (model[row].type == type &&
            (type == vpiClassDefn || type == vpiUdpDefn ||
             (model[row].scope < model.size() && model[model[row].scope].type == vpiClassDefn)))
            items.push_back(modelHandle(row));
    return items;
}

vpiHandle Vpi::Impl::heldInterface(vpiHandle reference) {
    // 37.29: the interface or the modport that a variable stands for now.
    const auto at = info(reference);
    const auto held = handleWord(at);
    if (!held || !modelInstance) return nullptr;
    auto name = modelInstance(modelOwner, *held);
    if (name.empty()) return nullptr;
    const auto type = modelRelation(reference, vpiTypespec);
    if (type && *type && modelNumber(*get(*type), vpiIsModPort) == 1)
        name += "." + modelText(*get(*type), vpiDefName).value_or(std::string{});
    return handleOf(std::move(name));
}

std::optional<vpiHandle> Vpi::Impl::modelRelation(vpiHandle reference, PLI_INT32 relation) {
    reference = writtenReference(reference);
    const auto* object = get(reference);
    if (object && object->info.kind == vpiVirtualInterfaceVar && relation == vpiActual)
        return heldInterface(reference);
    if (object && relation == vpiPrefix && (arrowsOf(object->info.kind, relation) & kOne) != 0)
        return prefixOf(reference);
    if (object && scopeOnly(relation) && object->kind != Kind::Iterator &&
        (arrowsOf(object->info.kind, relation) & kOne) == 0) {
        // 37.6, 37.7, 37.13, 37.48, 37.85: what a scope holds has an arrow back to it.
        const auto scope = vpi_handle(vpiScope, reference);
        return scope && get(scope)->info.kind == relation ? scope : vpiHandle{};
    }
    const auto* source = object ? modelOf(*object) : nullptr;
    if (relation == vpiTypespec && object && object->info.interconnect.is())
        if (const auto type = interconnectTypespec(*object)) return type;
    if (!source) {
        if (relation != vpiTypespec || !object || !object->parent) return std::nullopt;
        if (const auto field = typespecMember(*object); field != UINT32_MAX) {
            const auto types = modelTargets(model[field], reference, vpiTypespec);
            return types.empty() ? vpiHandle{} : types.front();
        }
        // An element has the type of its array or vector without a dimension.
        if (!object->info.indexed) return std::nullopt;
        const auto whole = modelRelation(object->parent, vpiTypespec);
        return whole && *whole ? modelRelation(*whole, vpiElemTypespec) : whole;
    }
    // A call and a variable of a loop are in a scope that need not have a name.
    if (relation == vpiScope && source->scope < model.size() &&
        (object->kind == Kind::Call || object->kind == Kind::Object ||
         object->kind == Kind::Argument || object->holder() != 0))
        return modelHandle(source->scope);
    if (relation == vpiProcess && statementType(source->type)) return modelProcess(*source);
    // 37.47: the bits of an assignment have its delay.
    if (relation == vpiDelay && source->type == vpiContAssignBit)
        return object->parent ? modelRelation(object->parent, relation) : std::nullopt;
    // 37.16: a net has the delay of its declaration.
    if (relation == vpiDelay && netType(object->info.kind)) {
        const auto delay = modelTargets(*source, reference, relation);
        return delay.empty() ? vpiHandle{} : delay.front();
    }
    if (classType(relation) && (arrowsOf(object->info.kind, relation) & kOne) == 0)
        return modelClass(reference, *source, relation);
    if (object->kind == Kind::Model) {
        // 37.14: even a port without a reflected signal belongs to its instance.
        if (relation == vpiParent && source->type == vpiPort) return modelHandle(source->scope);
        if (relation == vpiScope || relation == vpiModule || relation == vpiInstance ||
            (relation == vpiTaskFunc && (source->type == vpiRefObj || source->type == vpiIODecl))) {
            for (auto row = source->scope; row < model.size(); row = model[row].scope) {
                const auto scope = modelHandle(row);
                if (!scope) return vpiHandle{};
                const int type = get(scope)->info.kind;
                if (relation == vpiScope || gives(relation, type)) return scope;
                if (get(scope)->kind != Kind::Model) return vpi_handle(relation, scope);
            }
            return vpiHandle{};
        }
    }
    if (relation == vpiParent && !object->parent)
        if (const auto whole = linked(*source, vpiParent); whole != UINT32_MAX)
            return modelHandle(whole);
    // What reflection knows about a declared net and its place is there.
    if ((arrowsOf(object->kind == Kind::Argument ? source->type : object->info.kind, relation) &
         kOne) == 0 ||
        (netType(object->info.kind) && object->kind != Kind::Model && relation != vpiTypespec))
        return std::nullopt;
    if (relation == vpiParent && object->parent) return object->parent;
    if (object->info.kind == vpiPortBit) return portBitConnection(reference, relation);
    if (object->info.kind == vpiIODecl && (relation == vpiLeftRange || relation == vpiRightRange)) {
        // 37.13, detail 4.
        const auto type = modelTargets(*source, reference, vpiTypespec);
        return type.empty() ? vpiHandle{} : modelRelation(type.front(), relation);
    }
    auto items = modelTargets(*source, reference, relation);
    std::erase_if(items, [&](vpiHandle item) { return holdsArray(*source, item) == true; });
    return items.empty() ? vpiHandle{} : items.front();
}

std::optional<std::vector<vpiHandle>> Vpi::Impl::modelItems(vpiHandle reference,
                                                            PLI_INT32 relation) {
    const auto* object = get(reference);
    const auto* source = object ? modelOf(*object) : nullptr;
    if (object && relation == vpiAttribute && from(From::Attributed, 0, object->info.kind)) {
        // A use of an object is the object, and a part of one has none.
        if (source && occurrence(object->row)) source = &model[source->reads];
        auto items = source ? modelTargets(*source, reference, relation) : std::vector<vpiHandle>{};
        // A design saved by an earlier version has them with the declaration.
        return items.empty() && object->kind == Kind::Object ? object->items : items;
    }
    // An argument is what the source has there.
    if (!source ||
        (arrowsOf(object->kind == Kind::Argument ? source->type : object->info.kind, relation) &
         kMany) == 0 ||
        (netType(object->info.kind) && object->kind != Kind::Model))
        return std::nullopt;
    // The arguments of a call that is running are its own handles: they follow
    // the storage of that activation.
    if (object->kind == Kind::Call && relation == vpiArgument) return std::nullopt;
    if (object->info.kind == vpiIODecl && relation == vpiRange) {
        const auto type = modelTargets(*source, reference, vpiTypespec);
        return type.empty() ? std::vector<vpiHandle>{} : modelItems(type.front(), relation);
    }
    auto items = modelTargets(*source, reference, relation);
    std::erase_if(items, [&](vpiHandle item) { return holdsArray(*source, item) == false; });
    return items;
}

std::uint32_t Vpi::Impl::holderOf(std::uint32_t row) {
    if (modelOwners.empty()) {
        modelOwners.assign(model.size(), UINT32_MAX);
        for (std::uint32_t i = 0; i < model.size(); ++i)
            for (const auto& link : model[i].links) {
                // A disable statement names a block, and does not hold it. Nor
                // does an attribute hold what it belongs to.
                if (link.relation == vpiExpr || link.relation == vpiParent) continue;
                // The specializations of a class name the statements of its
                // definition, and neither hold them.
                for (const auto row : link.rows)
                    if (modelOwners[row] == UINT32_MAX &&
                        (model[row].scope == i || model[row].scope == model[i].scope) &&
                        (statementType(model[row].type) || model[row].type == vpiCaseItem ||
                         model[row].type == vpiRepeatControl))
                        modelOwners[row] = i;
            }
    }
    return modelOwners[row];
}

vpiHandle Vpi::Impl::modelProcess(const VpiModelObject& statement) {
    // A statement of a task or a function is in no process. No design is
    // deeper than it has rows.
    auto row = holderOf(static_cast<std::uint32_t>(&statement - model.data()));
    for (std::size_t steps = 0; row < model.size() && steps < model.size(); ++steps) {
        if (processType(model[row].type)) return modelHandle(row);
        row = holderOf(row);
    }
    return nullptr;
}

/// The value of the index of a select, which has none for its place alone if
/// it has side effects.
VpiValue Vpi::Impl::indexNow(vpiHandle expression, bool effects) {
    const auto* index = get(expression);
    if (!effects && index && index->kind == Kind::Model && model[index->row].effects) {
        fail("the index of this select has side effects: only its value can be asked for");
        return {};
    }
    return read(expression);
}

/// The object that a select, a member or a property of the source is now.
vpiHandle Vpi::Impl::selectedNow(vpiHandle handle, bool effects) {
    if (modelSelect(handle, effects)) {
        const auto& items = get(handle)->items;
        return items.empty() ? nullptr : items.front();
    }
    if (errorPending) return nullptr;
    return standsFor(handle).value_or(nullptr);
}

std::optional<VpiObjectInfo> Vpi::Impl::modelSelect(vpiHandle handle, bool effects) {
    auto* object = get(handle);
    if (!object || object->kind != Kind::Model) return std::nullopt;
    const auto type = object->info.kind;
    const bool part = type == vpiPartSelect || type == vpiIndexedPartSelect;
    const auto& source = model[object->row];
    if (source.declared.empty() && !source.name.empty() &&
        (variableType(type) || type == vpiArrayVar) &&
        std::ranges::contains(source.links, vpiParent, &VpiModelLink::relation)) {
        // A member of an element that is selected while the design runs.
        const auto above = modelTargets(source, handle, vpiParent);
        const auto whole = above.empty() ? nullptr : selectedNow(above.front(), effects);
        const auto found = whole ? members(whole, source.name) : std::nullopt;
        if (!found || found->empty()) return std::nullopt;
        get(handle)->items = *found;
        return info(found->front());
    }
    if (!part && type != vpiBitSelect && type != vpiVarSelect &&
        (!netType(type) ||
         std::ranges::find(source.links, vpiIndex, &VpiModelLink::relation) == source.links.end()))
        return std::nullopt;
    const auto parents = modelTargets(source, handle, vpiParent);
    if (parents.empty()) return std::nullopt;
    // An index without a value now selects nothing now.
    const auto number = [&](vpiHandle expression) -> std::optional<PLI_INT32> {
        const auto value = indexNow(expression, effects);
        if (errorPending || value.words.empty() || value.type.real) return std::nullopt;
        for (const auto& word : value.words)
            if (word.b != 0) return std::nullopt;
        const auto width = value.type.width;
        auto bits = value.words.front().a;
        if (value.type.signedValue && width < 64 && ((bits >> (width - 1)) & 1U) != 0)
            bits |= ~std::uint64_t{0} << width;
        const auto wide = static_cast<std::int64_t>(bits);
        if (wide < INT32_MIN || wide > INT32_MAX) return std::nullopt;
        return static_cast<PLI_INT32>(wide);
    };
    const auto outside = [&]() -> std::optional<VpiObjectInfo> {
        if (!errorPending) fail("a VPI select has no object while its index is outside or unknown");
        return std::nullopt;
    };
    if (!part) {
        auto indices = modelTargets(source, handle, vpiIndex);
        auto selected = parents.front();
        // A bit of a selected element: that element first.
        if (get(selected)->kind == Kind::Model) selected = selectedNow(selected, effects);
        if (!selected) return std::nullopt;
        // What the same indices gave the last time serves again.
        const auto before = std::exchange(get(handle)->items, {});
        std::vector<vpiHandle> way;
        for (auto index = indices.rbegin(); index != indices.rend(); ++index) {
            const auto at = info(selected);
            const auto last = way.size() + 1 < before.size() ? before[way.size() + 1] : nullptr;
            const auto* same = last && get(last)->parent == selected ? &get(last)->info : nullptr;
            vpiHandle next = nullptr;
            if (container(at)) {
                const auto step = stepNow(at.elements.front(), *index, effects);
                if (!step) return outside();
                const bool there = holds(at, *step);
                next = !there                                ? nullptr
                       : same && same->steps.back() == *step ? last
                                                             : containerElement(selected, *step);
            } else if (const auto value = number(*index); !value)
                return outside();
            else
                next = same && same->index == *value ? last : vpi_handle_by_index(selected, *value);
            if (!next) return outside();
            way.push_back(selected = next);
        }
        way.insert(way.begin(), selected);
        get(handle)->items = std::move(way);
        auto result = info(selected);
        if (type == vpiVarSelect)
            result.selected = true;
        else
            result.kind = type;
        return result;
    }
    const auto whole = get(parents.front())->kind == Kind::Model
                           ? selectedNow(parents.front(), effects)
                           : parents.front();
    if (!whole) return std::nullopt;
    auto result = info(whole);
    const auto first =
                   modelTargets(source, handle, type == vpiPartSelect ? vpiLeftRange : vpiBaseExpr),
               second = modelTargets(source, handle,
                                     type == vpiPartSelect ? vpiRightRange : vpiWidthExpr);
    if (first.empty() || second.empty() || !result.dimensions.empty() || result.managed ||
        result.type.real)
        return std::nullopt;
    const auto a = number(first.front()), b = number(second.front());
    if (!a || !b) return outside();
    std::int64_t left = *a, right = *b;
    if (type == vpiIndexedPartSelect) {
        const bool up = modelNumber(*get(handle), vpiIndexedPartSelectType) == vpiPosIndexed;
        const std::int64_t low = up ? *a : std::int64_t{*a} - *b + 1, high = low + *b - 1;
        left = result.left >= result.right ? high : low;
        right = result.left >= result.right ? low : high;
    }
    const auto low = std::min(result.left, result.right),
               high = std::max(result.left, result.right);
    if (std::min(left, right) < low || std::max(left, right) > high) return outside();
    // Of a packed array the range chooses elements (11.5.1).
    const auto element = result.type.width / static_cast<std::uint32_t>(high - low + 1);
    result.binding.slot.lsb +=
        element * static_cast<std::uint32_t>(result.left >= result.right ? right - result.right
                                                                         : result.right - right);
    result.type.width = result.binding.slot.width =
        element * static_cast<std::uint32_t>(std::abs(left - right) + 1);
    if (!result.packedRanges.empty()) result.packedRanges.front() = {left, right};
    result.type.signedValue = false;
    result.kind = type;
    result.left = left;
    result.right = right;
    return result;
}

vpiHandle Vpi::Impl::modelElement(vpiHandle array, std::span<const PLI_INT32> indices) {
    const auto* object = get(array);
    if (!object || object->kind != Kind::Model) return nullptr;
    const auto type = object->info.kind;
    if (!primitiveArrayType(type) && !instanceArrayType(type)) {
        fail("VPI index requires an array or a vector");
        return nullptr;
    }
    // The elements are in declaration order, the last dimension the fastest.
    const auto& source = model[object->row];
    std::size_t position = 0, dimension = 0;
    std::vector<std::uint32_t> elements;
    for (const auto& link : source.links) {
        if (link.relation != 0) continue;
        for (const auto row : link.rows) {
            if (model[row].type != vpiRange) {
                elements.push_back(row);
                continue;
            }
            const auto left = read(modelTargets(model[row], nullptr, vpiLeftRange).front());
            const auto right = read(modelTargets(model[row], nullptr, vpiRightRange).front());
            const auto l = static_cast<std::int32_t>(left.words.front().a);
            const auto r = static_cast<std::int32_t>(right.words.front().a);
            if (dimension == indices.size()) {
                fail("VPI index of an array of instances needs every dimension");
                return nullptr;
            }
            const auto index = indices[dimension++];
            if (index < std::min(l, r) || index > std::max(l, r)) return nullptr;
            position = position * static_cast<std::size_t>(std::abs(std::int64_t{l} - r) + 1) +
                       static_cast<std::size_t>(std::abs(std::int64_t{index} - l));
        }
    }
    return dimension == indices.size() && position < elements.size()
               ? modelHandle(elements[position])
               : nullptr;
}

std::optional<PLI_INT32> Vpi::Impl::modelNumber(const Object& object, PLI_INT32 property) {
    const auto* source = modelOf(object);
    if (!source) return std::nullopt;
    if (object.kind == Kind::Model) {
        if (property == vpiType) return source->type;
        if (property == vpiLineNo) return static_cast<PLI_INT32>(source->line);
        if (property == vpiOffset && source->type == vpiContAssignBit)
            return static_cast<PLI_INT32>(object.constant);
    }
    const auto found = std::ranges::find(source->numbers, property, &VpiModelNumber::property);
    if (found == source->numbers.end()) return std::nullopt;
    return static_cast<PLI_INT32>(found->value);
}

std::optional<std::string> Vpi::Impl::modelText(const Object& object, PLI_INT32 property) {
    const auto* source = modelOf(object);
    if (!source) return std::nullopt;
    if (object.kind == Kind::Model) {
        if (property == vpiFile) return object.info.file;
        if (property == vpiName && !source->name.empty()) return source->name;
        if (property == vpiFullName && !source->declared.empty()) return fullName(source->declared);
        if (property == vpiFullName && source->type == vpiPort && !source->name.empty() &&
            source->scope < model.size() && !model[source->scope].declared.empty())
            return fullName(model[source->scope].declared + "." + source->name);
        // 37.58: a select has the full name of what it selects from, with the
        // indices that its own name has.
        if (property == vpiFullName && !source->name.empty() &&
            (source->type == vpiBitSelect || source->type == vpiVarSelect)) {
            const auto* whole = source;
            for (auto above = linked(*whole, vpiParent); above != UINT32_MAX;
                 above = linked(*whole, vpiParent))
                whole = &model[above];
            const std::string_view path = whole->declared;
            for (std::size_t at = 0; at < path.size(); ++at)
                if ((at == 0 || path[at - 1] == '.' || path[at - 1] == ':') &&
                    source->name.starts_with(path.substr(at)))
                    return fullName(std::string(path.substr(0, at)) + source->name);
        }
    }
    const auto found = std::ranges::find(source->texts, property, &VpiModelText::property);
    // 37.59: the name of an expression that is one. expressionText has that of
    // what is not only a row.
    if (found == source->texts.end() && property == vpiDecompile && object.kind == Kind::Model &&
        simple(object.info.kind) && !source->name.empty())
        return source->name;
    if (found == source->texts.end()) return std::nullopt;
    return property == vpiFullName ? fullName(found->value) : found->value;
}

bool Vpi::Impl::inExpression(int type) noexcept {
    return expressionType(type) || patternType(type) || type == vpiRange || type == vpiCaseItem ||
           type == vpiRefObj || type == vpiPropertySpec || type == vpiClockedProp ||
           type == vpiClockedSeq || type == vpiPropertyInst || type == vpiSequenceInst ||
           type == vpiCasePropertyItem || type == vpiSpecParam;
}

bool Vpi::Impl::simple(int kind) noexcept {
    // 37.16, 37.17: an array is one of the nets or of the variables.
    return kind == vpiNetArray || kind == vpiArrayVar ||
           (expressionType(kind) && kind != vpiOperation && kind != vpiConstant && !callType(kind));
}

bool Vpi::Impl::unlabelled(const Object& object) const {
    // 37.14, details 7 and 8: neither has a bit of a port or a null port.
    // 37.25, detail 1: nor a type without a typedef.
    return object.kind == Kind::Model &&
           (statementType(object.info.kind) || object.info.kind == vpiPortBit ||
            object.info.kind == vpiPropertyInst || object.info.kind == vpiSequenceInst ||
            typespecType(object.info.kind));
}
}  // namespace kirimasim::kernel
