// Part of the Carbon Language project, under the Apache License v2.0 with LLVM
// Exceptions. See /LICENSE for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Checking for parse nodes that are only formed for Go-style (`.gol`) files.
// See `toolchain/parse/golike.h`.

#include <optional>

#include "toolchain/check/context.h"
#include "toolchain/check/control_flow.h"
#include "toolchain/check/convert.h"
#include "toolchain/check/handle.h"
#include "toolchain/check/inst.h"
#include "toolchain/check/type.h"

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
    // `for {`: the exit is only reachable through `break`.
    loop_body_id = AddDominatedBlockAndBranch(context, node_id);
    loop_exit_id = context.inst_blocks().AddPlaceholder();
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

// `T{f: v}` is the struct literal `{.f = v}` converted to `T` with `as`.
auto HandleParseNode(Context& context, Parse::GoCompositeLiteralId node_id)
    -> bool {
  auto [type_node, type_id] = context.node_stack().PopExprWithNodeId();
  auto literal_id = context.node_stack().PopExpr();
  auto type = ExprAsType(context, type_node, type_id).type_id;
  context.node_stack().Push(
      node_id, ConvertForExplicitAs(context, node_id, literal_id, type,
                                    /*unsafe=*/false));
  return true;
}

}  // namespace Carbon::Check
