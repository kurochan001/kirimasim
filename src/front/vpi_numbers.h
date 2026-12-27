// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once
#include <cstdint>
/// The numbers of IEEE 1800-2023 Annexes K and M that the rows of the object
/// model use (VPI_SPEC.md, "The object model"). front does not depend on
/// kernel: vpi_numbers_test.cpp compares them with the public headers.
namespace kirimasim::front::vpi {
using N = std::int32_t;
// Objects.
inline constexpr N Always = 1, AssignStmt = 2, Assignment = 3, Begin = 4, Case = 5, CaseItem = 6,
                   Constant = 7, ContAssign = 8, Deassign = 9, DelayControl = 11, Disable = 12,
                   EventControl = 13, EventStmt = 14, For = 15, Force = 16, Forever = 17, Fork = 18,
                   FuncCall = 19, Function = 20, Gate = 21, If = 22, IfElse = 23, Initial = 24,
                   Module = 32, NamedBegin = 33, NamedEvent = 34, NamedFork = 35, Net = 36,
                   NullStmt = 38, Operation = 39, Parameter = 41, PartSelect = 42, PrimTerm = 46,
                   Reg = 48, Release = 50, Repeat = 51, RepeatControl = 52, Switch = 55,
                   SysFuncCall = 56, SysTaskCall = 57, Task = 59, TaskCall = 60, Udp = 65,
                   UdpDefn = 66, TableEntry = 58, VarSelect = 68, Wait = 69, While = 70,
                   BitSelect = 106, GateArray = 111, ModuleArray = 112, Range = 115,
                   SwitchArray = 117, UdpArray = 118, ContAssignBit = 128, IndexedPartSelect = 130,
                   GenScope = 134, GenVar = 135;
inline constexpr N Package = 600, Interface = 601, Program = 602, InterfaceArray = 603,
                   ProgramArray = 604, EnumConst = 634, MethodFuncCall = 648, MethodTaskCall = 649,
                   DoWhile = 670, OrderedWait = 671, WaitFork = 672, DisableFork = 673,
                   ForeachStmt = 675, Final = 676, Break = 684, Continue = 685,
                   ImmediateAssert = 665, ReturnStmt = 691, ImmediateAssume = 694,
                   ImmediateCover = 695, AnyPattern = 667, TaggedPattern = 668, StructPattern = 669;
inline constexpr N IntegerVar = 25, RealVar = 47, TimeVar = 63, RegArray = 116,
                   NamedEventArray = 129, LongIntVar = 610, ShortIntVar = 611, IntVar = 612,
                   ShortRealVar = 613, ByteVar = 614, ClassVar = 615, StringVar = 616,
                   EnumVar = 617, StructVar = 618, UnionVar = 619, BitVar = 620, ChandleVar = 622,
                   PackedArrayVar = 623, VirtualInterfaceVar = 728;
inline constexpr N TypeParameter = 609, ParamAssign = 40, DefParam = 10, Fsm = 758, FsmHandle = 759;
inline constexpr N Port = 44, PortBit = 45, IODecl = 28, Modport = 606, InterfaceTfDecl = 607,
                   RefObj = 608, RegBit = 49, ClockingBlock = 650, ClockingIODecl = 651,
                   PropertyDecl = 655, SequenceDecl = 661, LetDecl = 903, AliasStmt = 646,
                   GenScopeArray = 133, SpecParam = 54, ModPath = 31, PathTerm = 43, Tchk = 61,
                   TchkTerm = 62;
inline constexpr N ClassDefn = 652, NettypeDecl = 523, Constraint = 653, ConstraintOrdering = 654,
                   DistItem = 645, Extends = 677, Distribution = 678, Implication = 749,
                   ConstrIf = 738, ConstrIfElse = 739, ConstrForEach = 736, SoftDisable = 733;
inline constexpr N Assert = 686, Assume = 687, Cover = 688, Restrict = 901, ExpectStmt = 674,
                   PropertySpec = 656, MulticlockSequenceExpr = 658, ClockedSeq = 659,
                   PropertyInst = 660, CaseProperty = 662, SequenceInst = 664, SeqFormalDecl = 679,
                   PropFormalDecl = 699, ClockedProp = 902, LetExpr = 904, CasePropertyItem = 905;
inline constexpr N LongIntTypespec = 625, ShortRealTypespec = 626, ByteTypespec = 627,
                   ShortIntTypespec = 628, IntTypespec = 629, ClassTypespec = 630,
                   StringTypespec = 631, ChandleTypespec = 632, EnumTypespec = 633,
                   IntegerTypespec = 635, TimeTypespec = 636, RealTypespec = 637,
                   StructTypespec = 638, UnionTypespec = 639, BitTypespec = 640,
                   LogicTypespec = 641, ArrayTypespec = 642, VoidTypespec = 643,
                   TypespecMember = 644, PackedArrayTypespec = 692, SequenceTypespec = 696,
                   PropertyTypespec = 697, EventTypespec = 698, InterfaceTypespec = 906;
// Relations.
inline constexpr N ConditionR = 71, DelayR = 72, ElseStmt = 73, ForIncStmt = 74, ForInitStmt = 75,
                   IndexR = 78, LeftRange = 79, Lhs = 77, Parent = 81, RightRange = 83, Rhs = 82,
                   Argument = 89, Operand = 97, Bit = 90, BaseExpr = 131, WidthExpr = 132,
                   LoopVars = 737, Prefix = 714, With = 715, Messages = 735, PatternR = 721,
                   Expr = 102, HighConn = 76, LowConn = 80, Actual = 700, Typespec = 605,
                   Typedef = 725, TypedefAlias = 701, NetTypedefAlias = 705, IndexTypespec = 702,
                   BaseTypespec = 703, ElemTypespec = 704, Return = 666, InputSkew = 706,
                   OutputSkew = 707, GlobalClocking = 708, DefaultClocking = 709,
                   DefaultDisableIff = 710, ClockingEvent = 690, Methods = 730, InternalScope = 92,
                   DerivedClasses = 727, ConstraintItem = 746, ConstraintExpr = 747,
                   ElseConst = 748, ValueRange = 720, Weight = 722, SolveBefore = 731,
                   SolveAfter = 732, PropertyR = 718, PropertyExpr = 657, DisableCondition = 689,
                   MatchItem = 741, TchkDataTerm = 86, TchkRefTerm = 88, ModDataPathIn = 94,
                   ModPathIn = 95, ModPathOut = 96, FsmStates = 775, FsmStateExpression = 776;
// Properties.
inline constexpr N Size = 4, DefName = 9, Direction = 20, TermIndex = 30, Strength0 = 31,
                   Strength1 = 32, PrimType = 33, OpType = 39, ConstType = 40, Blocking = 41,
                   CaseType = 42, NetDeclAssign = 43, ConstantSelect = 53, Decompile = 54,
                   IndexedPartSelectType = 72, LocalVarDecls = 609, AlwaysType = 624,
                   IsDeferred = 657, Qualifier = 650, IsFinal = 670, JoinType = 603, DefFile = 15,
                   DefLineNo = 16, DefAttribute = 55, Attribute = 105, Array = 28,
                   ArrayMember = 607, FullName = 3, LineNo = 6, Scalar = 17, Vector = 18,
                   Signed = 65, PortIndex = 29, PortType = 611, ConnByName = 21, ExplicitName = 19,
                   Generic = 653, NetType = 22, ExplicitScalared = 23, ExplicitVectored = 24,
                   ImplicitDecl = 26, ChargeStrength = 27, Packed = 630, Offset = 60, Tagged = 632,
                   Soft = 639, ArrayType = 606, RandType = 610, IsModPort = 669, LocalParam = 70,
                   FuncType = 44, InputEdge = 651, OutputEdge = 652, UserDefn = 45, Import = 726,
                   Virtual = 635, Automatic = 50, Visibility = 620, AccessType = 604,
                   AllocScheme = 658, AutomaticScheme = 1, ConstantVariable = 612, Method = 645,
                   ClassKind = 640, DistType = 625, IsClockInferred = 649, IsCoverSequence = 659,
                   OpStrong = 656, StartLine = 661, Column = 662, EndLine = 663, EndColumn = 664,
                   DPIPure = 665, DPIContext = 666, DPICStr = 667, DPICIdentifier = 668,
                   DefNetType = 13, UnconnDrive = 14, DefDelayMode = 47, Protected = 10, Cell = 51,
                   Config = 52, Library = 58;
// Values of properties.
inline constexpr N Input = 1, Output = 2, Inout = 3, PosIndexed = 1, NegIndexed = 2, CaseExact = 1,
                   CaseX = 2, CaseZ = 3, AlwaysComb = 2, AlwaysFF = 3, AlwaysLatch = 4,
                   NoQualifier = 0, UniqueQualifier = 1, PriorityQualifier = 2,
                   InsideQualifier = 16, TaggedQualifier = 4, Join = 0, JoinNone = 1, JoinAny = 2;
inline constexpr N DecConst = 1, RealConst = 2, BinaryConst = 3, OctConst = 4, HexConst = 5,
                   StringConst = 6, TimeConst = 8, OneStepConst = 9, UnboundedConst = 10,
                   NullConst = 11;
inline constexpr N SupplyDrive = 0x80, StrongDrive = 0x40, PullDrive = 0x20, WeakDrive = 0x08,
                   HiZ = 0x01;
inline constexpr N Undefined = -1, Ref = 6, InterfacePort = 1, ModportPort = 2, LargeCharge = 0x10,
                   MediumCharge = 0x04, SmallCharge = 0x02, StaticArray = 1, DynamicArray = 2,
                   AssocArray = 3, QueueArray = 4, NotRand = 1, Rand = 2, RandC = 3, IntFunc = 1,
                   RealFunc = 2, TimeFunc = 3, SizedFunc = 4, SizedSignedFunc = 5, OtherFunc = 6,
                   NoEdge = 0, Posedge = 13, Negedge = 50, AnyEdge = 63, PublicVis = 1,
                   ProtectedVis = 2, LocalVis = 3, ForkJoinAcc = 1, ExternAcc = 2, DPIExportAcc = 3,
                   DPIImportAcc = 4, DPI = 1, DPIC = 2, OtherScheme = 3, MailboxClass = 1,
                   SemaphoreClass = 2, UserDefinedClass = 3, ProcessClass = 4, EqualDist = 1,
                   DivDist = 2, NoDirection = 5, HighZ = 1, Pull1 = 2, Pull0 = 3, DelayModeNone = 1;
// Kinds of nets.
inline constexpr N Wire = 1, Wand = 2, Wor = 3, Tri = 4, Tri0 = 5, Tri1 = 6, TriReg = 7, TriAnd = 8,
                   TriOr = 9, Supply1 = 10, Supply0 = 11, Uwire = 13, NettypeNet = 14,
                   Interconnect = 16, None = 12;
// Kinds of primitives.
inline constexpr N AndPrim = 1, NandPrim = 2, NorPrim = 3, OrPrim = 4, XorPrim = 5, XnorPrim = 6,
                   BufPrim = 7, NotPrim = 8, Bufif0Prim = 9, Bufif1Prim = 10, Notif0Prim = 11,
                   Notif1Prim = 12, NmosPrim = 13, PmosPrim = 14, CmosPrim = 15, RnmosPrim = 16,
                   RpmosPrim = 17, RcmosPrim = 18, RtranPrim = 19, Rtranif0Prim = 20,
                   Rtranif1Prim = 21, TranPrim = 22, Tranif0Prim = 23, Tranif1Prim = 24,
                   PullupPrim = 25, PulldownPrim = 26, SeqPrim = 27, CombPrim = 28;
// Operators.
inline constexpr N MinusOp = 1, PlusOp = 2, NotOp = 3, BitNegOp = 4, UnaryAndOp = 5,
                   UnaryNandOp = 6, UnaryOrOp = 7, UnaryNorOp = 8, UnaryXorOp = 9, UnaryXNorOp = 10,
                   SubOp = 11, DivOp = 12, ModOp = 13, EqOp = 14, NeqOp = 15, CaseEqOp = 16,
                   CaseNeqOp = 17, GtOp = 18, GeOp = 19, LtOp = 20, LeOp = 21, LShiftOp = 22,
                   RShiftOp = 23, AddOp = 24, MultOp = 25, LogAndOp = 26, LogOrOp = 27,
                   BitAndOp = 28, BitOrOp = 29, BitXorOp = 30, BitXNorOp = 31, ConditionOp = 32,
                   ConcatOp = 33, MultiConcatOp = 34, EventOrOp = 35, NullOp = 36, ListOp = 37,
                   MinTypMaxOp = 38, PosedgeOp = 39, NegedgeOp = 40, ArithLShiftOp = 41,
                   ArithRShiftOp = 42, PowerOp = 43, PostIncOp = 62, PreIncOp = 63, PostDecOp = 64,
                   PreDecOp = 65, CastOp = 67, IffOp = 68, WildEqOp = 69, WildNeqOp = 70,
                   StreamLROp = 71, StreamRLOp = 72, AssignmentPatternOp = 75,
                   MultiAssignmentPatternOp = 76, AssignmentOp = 82, ImplyOp = 50, InsideOp = 95;
// Operators of properties and sequences.
inline constexpr N NonOverlapImplyOp = 51, OverlapImplyOp = 52, UnaryCycleDelayOp = 53,
                   CycleDelayOp = 54, IntersectOp = 55, FirstMatchOp = 56, ThroughoutOp = 57,
                   WithinOp = 58, RepeatOp = 59, ConsecutiveRepeatOp = 60, GotoRepeatOp = 61,
                   IfOp = 77, IfElseOp = 78, CompAndOp = 79, CompOrOp = 80, AcceptOnOp = 83,
                   RejectOnOp = 84, SyncAcceptOnOp = 85, SyncRejectOnOp = 86,
                   OverlapFollowedByOp = 87, NonOverlapFollowedByOp = 88, NexttimeOp = 89,
                   AlwaysOp = 90, EventuallyOp = 91, UntilOp = 92, UntilWithOp = 93, ImpliesOp = 94;
}  // namespace kirimasim::front::vpi
