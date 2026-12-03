// Part of the Carbon Language project, under the Apache License v2.0 with LLVM
// Exceptions. See /LICENSE for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Checking for parse nodes that are only formed for Go-style (`.gol`) files.
// See `toolchain/parse/golike.h`.

#include <optional>

#include "toolchain/check/context.h"
#include "toolchain/check/control_flow.h"
#include "toolchain/check/convert.h"
#include "toolchain/check/golike.h"
#include "toolchain/check/golike_borrow.h"
#include "toolchain/check/handle.h"
#include "toolchain/check/inst.h"
#include "toolchain/check/literal.h"
#include "toolchain/check/member_access.h"
#include "toolchain/check/call.h"
#include "toolchain/check/type.h"
#include "toolchain/check/type_completion.h"

namespace Carbon::Check {

// `for init; cond; post { body }` is checked as:
//
//   init
//   header: if (cond) goto body else goto exit
//   body:   body; goto post       (`continue` goes to post)
//   post:   post; goto header
//   exit:                         (`break` goes to exit)

auto HandleParseNode(Context& context, Parse::GoForStartId /*node_id*/)
    -> bool {
  // A scope for the variables declared by the init statement.
  context.scope_stack().PushForSameRegion(ScopeStack::CleanupScopeKind::Owned);
  return true;
}

auto HandleParseNode(Context& context, Parse::GoForConditionStartId node_id)
    -> bool {
  // A scope for temporaries in the condition, as for `while`.
  context.scope_stack().PushForSameRegion(ScopeStack::CleanupScopeKind::Owned);

  auto loop_header_id = AddDominatedBlockAndBranch(context, node_id);
  context.inst_block_stack().Pop();
  context.inst_block_stack().Push(loop_header_id);
  context.region_stack().AddToRegion(loop_header_id, node_id);
  context.node_stack().Push(node_id, loop_header_id);
  return true;
}

auto HandleParseNode(Context& context, Parse::GoForConditionId node_id)
    -> bool {
  std::optional<SemIR::InstId> cond_id;
  if (!context.node_stack().PeekIs(Parse::NodeKind::GoForConditionStart)) {
    cond_id = context.node_stack().PopExpr();
  }
  auto loop_header_id =
      context.node_stack().Pop<Parse::NodeKind::GoForConditionStart>();

  SemIR::InstBlockId loop_body_id = SemIR::InstBlockId::None;
  SemIR::InstBlockId loop_exit_id = SemIR::InstBlockId::None;
  if (cond_id) {
    auto cond_value_id = ConvertToBoolValue(context, node_id, *cond_id);
    AddAndDiscardTemporaryCleanups(context);
    loop_body_id =
        AddDominatedBlockAndBranchIf(context, node_id, cond_value_id);
    loop_exit_id = AddDominatedBlockAndBranch(context, node_id);
  } else {
    // `for {` is `for true {`, so that the exit block is reachable in the
    // control flow graph even without a `break`.
    auto true_id = MakeBoolLiteral(context, node_id, SemIR::BoolValue::True);
    loop_body_id = AddDominatedBlockAndBranchIf(context, node_id, true_id);
    loop_exit_id = AddDominatedBlockAndBranch(context, node_id);
  }
  context.inst_block_stack().Pop();

  // The post statement's block. It's filled in at `GoForPostStart`, after the
  // body.
  auto post_id = context.inst_blocks().AddPlaceholder();

  context.inst_block_stack().Push(loop_body_id);
  context.region_stack().AddToRegion(loop_body_id, node_id);

  context.break_continue_stack().push_back(
      {.break_target = loop_exit_id,
       .break_depth = context.scope_stack().cleanup_scope_depth(),
       .continue_target = post_id,
       .continue_depth = context.scope_stack().cleanup_scope_depth(),
       .return_scope_decl_id =
           context.scope_stack().IsInFunctionScope()
               ? context.scope_stack().GetReturnScopeDeclId()
               : SemIR::InstId::None});

  context.node_stack().Push(node_id, loop_header_id);
  return true;
}

auto HandleParseNode(Context& context, Parse::GoForPostStartId node_id)
    -> bool {
  const auto& blocks = context.break_continue_stack().back();
  AddBranchWithCleanups(context, node_id, blocks.continue_target,
                        blocks.continue_depth);
  context.inst_block_stack().Pop();
  context.inst_block_stack().Push(blocks.continue_target);
  context.region_stack().AddToRegion(blocks.continue_target, node_id);
  return true;
}

auto HandleParseNode(Context& context, Parse::GoForStatementId node_id)
    -> bool {
  auto loop_header_id =
      context.node_stack().Pop<Parse::NodeKind::GoForCondition>();
  auto blocks = context.break_continue_stack().pop_back_val();

  // The back-edge from the post statement.
  AddBranchWithCleanups(context, node_id, loop_header_id,
                        blocks.continue_depth);
  context.inst_block_stack().Pop();

  // Continue in the exit block.
  context.scope_stack().DiscardCleanupsSince(blocks.break_depth);
  context.inst_block_stack().Push(blocks.break_target);
  context.region_stack().AddToRegion(blocks.break_target, node_id);

  // Pop the condition scope and the init scope.
  AddAndDiscardScopeCleanups(context);
  context.scope_stack().Pop(/*check_unused=*/true);
  AddAndDiscardScopeCleanups(context);
  context.scope_stack().Pop(/*check_unused=*/true);
  return true;
}

// `T{f: v}` is the struct literal `{.f = v}` converted to `T`.
auto HandleParseNode(Context& context, Parse::GoCompositeLiteralId node_id)
    -> bool {
  auto [type_node, type_id] = context.node_stack().PopExprWithNodeId();
  auto literal_id = context.node_stack().PopExpr();
  auto type = ExprAsType(context, type_node, type_id).type_id;
  // An implicit conversion: an explicit `as` from a struct literal builds
  // invalid SemIR when the class has a field of C++ class type.
  context.node_stack().Push(
      node_id, ConvertToValueOfType(context, node_id, literal_id, type));
  return true;
}

// Types: `[]T` is `Cpp.golike.Slice(T)`, `[]const T` is `Cpp.golike.View(T)`,
// `map[K]V` is `Cpp.golike.Map(K, V)`.

static auto HandleRuntimeTypeCall(Context& context, Parse::NodeId node_id,
                                  llvm::StringRef name,
                                  llvm::ArrayRef<SemIR::InstId> args) -> bool {
  context.node_stack().Push(node_id,
                            CallGoLikeRuntime(context, node_id, name, args));
  return true;
}

auto HandleParseNode(Context& context, Parse::GoSliceTypeId node_id) -> bool {
  auto element_id = context.node_stack().PopExpr();
  return HandleRuntimeTypeCall(context, node_id, "Slice", {element_id});
}

auto HandleParseNode(Context& context, Parse::GoViewTypeId node_id) -> bool {
  auto element_id = context.node_stack().PopExpr();
  return HandleRuntimeTypeCall(context, node_id, "View", {element_id});
}

auto HandleParseNode(Context& context, Parse::GoMapTypeId node_id) -> bool {
  auto value_id = context.node_stack().PopExpr();
  auto key_id = context.node_stack().PopExpr();
  return HandleRuntimeTypeCall(context, node_id, "Map", {key_id, value_id});
}

// `[...]T{a, b}` is `Cpp.golike.array_of(a as T, b as T)`.

auto HandleParseNode(Context& context, Parse::GoArrayLiteralStartId node_id)
    -> bool {
  context.node_stack().Push(node_id);
  return true;
}

auto HandleParseNode(Context& context, Parse::GoArrayLiteralId node_id)
    -> bool {
  llvm::SmallVector<SemIR::InstId> elements;
  while (!context.node_stack().PeekIs(Parse::NodeKind::GoArrayLiteralStart)) {
    elements.push_back(context.node_stack().PopExpr());
  }
  context.node_stack()
      .PopAndDiscardSoloNodeId<Parse::NodeKind::GoArrayLiteralStart>();
  std::reverse(elements.begin(), elements.end());
  if (elements.empty()) {
    context.node_stack().Push(node_id, SemIR::ErrorInst::InstId);
    return true;
  }
  auto type_id = ExprAsType(context, node_id, elements.front()).type_id;
  elements.erase(elements.begin());
  for (auto& element : elements) {
    element = ConvertToValueOfType(context, node_id, element, type_id);
  }
  return HandleRuntimeTypeCall(context, node_id, "array_of", elements);
}

// `map[K]V{k: v}` is `Cpp.golike.map_of(Map(K, V) zero value, k as K, v as V)`.

auto HandleParseNode(Context& context, Parse::GoMapLiteralStartId node_id)
    -> bool {
  context.node_stack().Push(node_id);
  return true;
}

auto HandleParseNode(Context& context, Parse::GoMapLiteralId node_id) -> bool {
  llvm::SmallVector<SemIR::InstId> elements;
  while (!context.node_stack().PeekIs(Parse::NodeKind::GoMapLiteralStart)) {
    elements.push_back(context.node_stack().PopExpr());
  }
  context.node_stack()
      .PopAndDiscardSoloNodeId<Parse::NodeKind::GoMapLiteralStart>();
  std::reverse(elements.begin(), elements.end());
  if (elements.size() < 2 || elements.size() % 2 != 0) {
    context.node_stack().Push(node_id, SemIR::ErrorInst::InstId);
    return true;
  }
  auto key_type_id = ExprAsType(context, node_id, elements[0]).type_id;
  auto value_type_id = ExprAsType(context, node_id, elements[1]).type_id;
  auto map_type_inst_id = CallGoLikeRuntime(context, node_id, "Map",
                                            {elements[0], elements[1]});
  auto map_type_id = ExprAsType(context, node_id, map_type_inst_id).type_id;
  // Instantiates the C++ class template before its constructor is used.
  TryToCompleteType(context, map_type_id, node_id);
  llvm::SmallVector<SemIR::InstId> args = {
      MakeDefaultOrUnformedValue(context, node_id, map_type_id)};
  for (size_t i = 2; i < elements.size(); i += 2) {
    args.push_back(
        ConvertToValueOfType(context, node_id, elements[i], key_type_id));
    args.push_back(ConvertToValueOfType(context, node_id, elements[i + 1],
                                        value_type_id));
  }
  return HandleRuntimeTypeCall(context, node_id, "map_of", args);
}

auto HandleParseNode(Context& context, Parse::GoZeroValueId node_id) -> bool {
  auto [type_node, type_inst_id] = context.node_stack().PopExprWithNodeId();
  auto type_id = ExprAsType(context, type_node, type_inst_id).type_id;
  auto zero_id = MakeGoLikeZeroValue(context, node_id, type_id);
  if (!zero_id.has_value()) {
    // Anything else, such as a C++ class, uses Carbon's default
    // initialization, which runs a C++ default constructor.
    zero_id = MakeDefaultOrUnformedValue(context, node_id, type_id);
  }
  context.node_stack().Push(node_id, zero_id);
  return true;
}

// Element N of a multiple-value expression: a Carbon tuple from a golike
// function, or a `Tuple2` with fields `v0`, `v1` from the runtime.
auto HandleParseNode(Context& context, Parse::GoTupleElementId node_id)
    -> bool {
  auto operand_id = context.node_stack().PopExpr();
  auto int_id =
      context.tokens().GetIntLiteral(context.parse_tree().node_token(node_id));
  auto index = context.ints().Get(int_id).getSExtValue();
  auto operand_type_id = context.insts().Get(operand_id).type_id();
  if (context.types().Is<SemIR::TupleType>(operand_type_id)) {
    auto index_id = MakeIntLiteral(context, node_id, int_id);
    context.node_stack().Push(
        node_id, PerformTupleAccess(context, node_id, operand_id, index_id));
    return true;
  }
  auto name_id = SemIR::NameId::ForIdentifier(
      context.identifiers().Add("v" + std::to_string(index)));
  context.node_stack().Push(
      node_id, PerformMemberAccess(context, node_id, operand_id, name_id));
  return true;
}

// `a[lo:hi]` is `a.slice(lo, hi)`; `a[lo:]` is `a.slice_from(lo)`.

auto HandleParseNode(Context& context, Parse::GoSliceNoBoundId node_id)
    -> bool {
  // A placeholder value; `GoSliceExpr` checks for this node.
  context.node_stack().Push(
      node_id, MakeIntLiteral(context, node_id, context.ints().Add(0)));
  return true;
}

auto HandleParseNode(Context& context, Parse::GoSliceExprId node_id) -> bool {
  std::optional<SemIR::InstId> high_id;
  auto [high_node, high_inst_id] = context.node_stack().PopExprWithNodeId();
  if (context.parse_tree().node_kind(high_node) !=
      Parse::NodeKind::GoSliceNoBound) {
    high_id = high_inst_id;
  }
  auto low_id = context.node_stack().PopExpr();
  auto operand_id = context.node_stack().PopExpr();

  llvm::SmallVector<SemIR::InstId> args = {low_id};
  if (high_id) {
    args.push_back(*high_id);
  }
  auto name_id = SemIR::NameId::ForIdentifier(
      context.identifiers().Add(high_id ? "slice" : "slice_from"));
  auto method_id = PerformMemberAccess(context, node_id, operand_id, name_id);
  auto result_id = PerformCall(context, node_id, method_id, args);
  // The slice borrows the operand: mutably for a writable `[]T`.
  if (result_id != SemIR::ErrorInst::InstId) {
    bool is_mutable = false;
    auto result_type_id = context.insts().Get(result_id).type_id();
    if (auto class_type =
            context.types().TryGetAs<SemIR::ClassType>(result_type_id)) {
      is_mutable = context.names().GetFormatted(
                       context.classes().Get(class_type->class_id).name_id) ==
                   "Slice";
    }
    GoLikeRecordBorrow(context, result_id, operand_id, is_mutable);
    GoLikeRecordBorrowsFrom(context, result_id, operand_id);
  }
  context.node_stack().Push(node_id, result_id);
  return true;
}

// A block statement.

auto HandleParseNode(Context& context, Parse::GoScopeStartId node_id) -> bool {
  context.node_stack().Push(node_id);
  context.scope_stack().PushForSameRegion(ScopeStack::CleanupScopeKind::Owned);
  return true;
}

auto HandleParseNode(Context& context, Parse::GoScopeId /*node_id*/) -> bool {
  AddAndDiscardScopeCleanups(context);
  context.scope_stack().Pop(/*check_unused=*/true);
  context.node_stack().PopAndDiscardSoloNodeId<Parse::NodeKind::GoScopeStart>();
  return true;
}

}  // namespace Carbon::Check
