// Part of the Carbon Language project, under the Apache License v2.0 with LLVM
// Exceptions. See /LICENSE for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "toolchain/check/call.h"
#include "toolchain/check/context.h"
#include "toolchain/check/convert.h"
#include "toolchain/check/handle.h"
#include "toolchain/check/golike.h"
#include "toolchain/check/golike_borrow.h"
#include "toolchain/sem_ir/function.h"
#include "toolchain/check/inst.h"
#include "toolchain/check/member_access.h"
#include "toolchain/check/type.h"
#include "toolchain/check/type_completion.h"
#include "toolchain/sem_ir/expr_info.h"
#include "toolchain/sem_ir/inst.h"

namespace Carbon::Check {

auto HandleParseNode(Context& context, Parse::CallExprStartId node_id) -> bool {
  auto name_id = context.node_stack().PopExpr();
  context.node_stack().Push(node_id, name_id);
  context.param_and_arg_refs_stack().Push();
  return true;
}

auto HandleParseNode(Context& context, Parse::CallExprId node_id) -> bool {
  // Process the final explicit call argument now, but leave the arguments
  // block on the stack until the end of this function.
  context.param_and_arg_refs_stack().EndNoPop(Parse::NodeKind::CallExprStart);
  auto callee_id = context.node_stack().Pop<Parse::NodeKind::CallExprStart>();

  // golike: Go's conversion `T(x)` is `x as T`.
  auto args = context.param_and_arg_refs_stack().PeekCurrentBlockContents();
  if (context.tokens().is_golike() && args.size() == 1 &&
      context.insts().Get(callee_id).type_id() == SemIR::TypeType::TypeId) {
    auto type_id = ExprAsType(context, node_id, callee_id).type_id;
    auto arg_id = args.front();
    // `int(f)` truncates a float, which Carbon's `as` doesn't do.
    auto arg_type_id = context.types().GetUnqualifiedType(
        context.insts().Get(arg_id).type_id());
    if (!context.types().GetConstantId(arg_type_id).is_symbolic() &&
        context.types().Is<SemIR::FloatType>(
            context.types().GetTransitiveAdaptedType(arg_type_id)) &&
        !context.types().GetConstantId(type_id).is_symbolic() &&
        TryToCompleteType(context, type_id, node_id) &&
        context.types().TryGetIntTypeInfo(type_id)) {
      arg_id = CallGoLikeRuntime(context, node_id, "float_to_int", {arg_id});
    }
    auto result_id = ConvertForExplicitAs(context, node_id, arg_id, type_id,
                                          /*unsafe=*/false);
    // A conversion to a view, such as `[]const byte(s)`, borrows its operand.
    if (GoLikeIsBorrowType(context, type_id)) {
      GoLikeRecordBorrow(context, result_id, args.front(), /*is_mutable=*/false);
      GoLikeRecordBorrowsFrom(context, result_id, args.front());
    }
    context.param_and_arg_refs_stack().PopAndDiscard();
    context.node_stack().Push(node_id, result_id);
    return true;
  }

  // golike: a function value is an object whose `call` method is the
  // function (`golike::Func`).
  if (context.tokens().is_golike()) {
    auto callee_type_id = context.types().GetUnqualifiedType(
        context.insts().Get(callee_id).type_id());
    if (context.types().Is<SemIR::ClassType>(callee_type_id)) {
      callee_id = PerformMemberAccess(
          context, node_id, callee_id,
          SemIR::NameId::ForIdentifier(context.identifiers().Add("call")));
    }
  }

  auto call_args = context.param_and_arg_refs_stack().PeekCurrentBlockContents();
  auto call_id = PerformCall(context, node_id, callee_id, call_args);

  // golike: what the result borrows (F7).
  if (context.tokens().is_golike()) {
    auto self_id = SemIR::InstId::None;
    bool self_is_mutable = false;
    if (auto bound = context.insts().TryGetAs<SemIR::BoundMethod>(callee_id)) {
      self_id = bound->object_id;
      if (auto function_type = context.types().TryGetAs<SemIR::FunctionType>(
              context.insts().Get(bound->function_decl_id).type_id())) {
        {
          auto self_param_id =
              context.functions().Get(function_type->function_id).self_param_id;
          // `ref self`, possibly inside a binding pattern.
          for (int depth = 0; depth < 4 && self_param_id.has_value();
               ++depth) {
            auto pattern = context.insts().Get(self_param_id);
            if (pattern.Is<SemIR::RefParamPattern>() ||
                pattern.Is<SemIR::RefBindingPattern>()) {
              self_is_mutable = true;
              break;
            }
            if (auto wrapper = pattern.TryAs<SemIR::WrapperBindingPattern>()) {
              self_param_id = wrapper->subpattern_id;
            } else if (auto binding =
                           pattern.TryAs<SemIR::AnyBindingPattern>()) {
              self_param_id = binding->subpattern_id;
            } else {
              break;
            }
          }
        }
      }
    }
    GoLikeRecordCallBorrows(context, call_id, self_id, self_is_mutable,
                            call_args);
  }

  context.param_and_arg_refs_stack().PopAndDiscard();
  context.node_stack().Push(node_id, call_id);
  return true;
}

}  // namespace Carbon::Check
