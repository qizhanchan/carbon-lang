// Part of the Carbon Language project, under the Apache License v2.0 with LLVM
// Exceptions. See /LICENSE for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "toolchain/check/golike.h"

#include "toolchain/check/call.h"
#include "toolchain/check/convert.h"
#include "toolchain/check/core_identifier.h"
#include "toolchain/check/member_access.h"
#include "toolchain/check/inst.h"
#include "toolchain/check/literal.h"
#include "toolchain/check/name_lookup.h"
#include "toolchain/check/type.h"

namespace Carbon::Check {

auto GoLikeRuntimeName(Context& context, Parse::NodeId node_id,
                       llvm::StringRef name) -> SemIR::InstId {
  auto name_id = SemIR::NameId::ForIdentifier(context.identifiers().Add(name));
  auto result = LookupGoLikeRuntimeName(context, node_id, name_id);
  if (!result.scope_result.is_found()) {
    CARBON_DIAGNOSTIC(GoLikeRuntimeNameNotFound, Error,
                      "`{0}` not found in the golike runtime `golike.h`",
                      std::string);
    context.emitter().Emit(node_id, GoLikeRuntimeNameNotFound, name.str());
    return SemIR::ErrorInst::InstId;
  }
  return BuildNameRef(context, node_id, name_id,
                      result.scope_result.target_inst_id(), result.specific_id);
}

auto CallGoLikeRuntime(Context& context, Parse::NodeId node_id,
                       llvm::StringRef name, llvm::ArrayRef<SemIR::InstId> args)
    -> SemIR::InstId {
  auto callee_id = GoLikeRuntimeName(context, node_id, name);
  if (callee_id == SemIR::ErrorInst::InstId) {
    return callee_id;
  }
  return PerformCall(context, node_id, callee_id, args);
}

auto MakeGoLikeZeroValue(Context& context, Parse::NodeId node_id,
                         SemIR::TypeId type_id) -> SemIR::InstId {
  if (context.types().GetConstantId(type_id).is_symbolic()) {
    // A type parameter of a generic function, which is a template (see
    // `GenericParams` in the parser): `0 as T`, checked per instantiation. The
    // demos only instantiate these with numbers.
    auto zero_id = MakeIntLiteral(context, node_id, context.ints().Add(0));
    return ConvertForExplicitAs(context, node_id, zero_id, type_id,
                                /*unsafe=*/false);
  }
  if (context.types().TryGetIntTypeInfo(type_id)) {
    auto zero_id = MakeIntLiteral(context, node_id, context.ints().Add(0));
    return ConvertToValueOfType(context, node_id, zero_id, type_id);
  }
  if (type_id == GetSingletonType(context, SemIR::BoolType::TypeInstId)) {
    return MakeBoolLiteral(context, node_id, SemIR::BoolValue::False);
  }
  if (context.types().Is<SemIR::FloatType>(
          context.types().GetTransitiveAdaptedType(type_id))) {
    auto zero_id = CallGoLikeRuntime(context, node_id, "float_zero", {});
    return ConvertToValueOfType(context, node_id, zero_id, type_id);
  }
  return SemIR::InstId::None;
}

static auto IsLiteralType(Context& context, SemIR::TypeId type_id) -> bool {
  return type_id ==
             GetSingletonType(context, SemIR::IntLiteralType::TypeInstId) ||
         type_id ==
             GetSingletonType(context, SemIR::FloatLiteralType::TypeInstId);
}

static auto IsNumericType(Context& context, SemIR::TypeId type_id) -> bool {
  return context.types().TryGetIntTypeInfo(type_id) ||
         context.types().Is<SemIR::FloatType>(
             context.types().GetTransitiveAdaptedType(type_id));
}

auto GoLikeUnqualified(Context& context, Parse::NodeId node_id,
                       SemIR::InstId expr_id) -> SemIR::InstId {
  auto type_id = context.insts().Get(expr_id).type_id();
  auto unqualified_id = context.types().GetUnqualifiedType(type_id);
  if (unqualified_id == type_id) {
    return expr_id;
  }
  return ConvertToValueOfType(context, node_id, expr_id, unqualified_id);
}

auto PrepareGoLikeOperands(Context& context, Parse::NodeId node_id,
                           SemIR::InstId& lhs_id, SemIR::InstId& rhs_id,
                           bool lhs_is_target) -> void {
  if (!lhs_is_target) {
    lhs_id = GoLikeUnqualified(context, node_id, lhs_id);
  }
  rhs_id = GoLikeUnqualified(context, node_id, rhs_id);
  auto lhs_type_id = context.types().GetUnqualifiedType(
      context.insts().Get(lhs_id).type_id());
  auto rhs_type_id = context.insts().Get(rhs_id).type_id();
  if (IsLiteralType(context, rhs_type_id) && IsNumericType(context, lhs_type_id)) {
    rhs_id = ConvertForExplicitAs(context, node_id, rhs_id, lhs_type_id,
                                  /*unsafe=*/false);
  } else if (!lhs_is_target && IsLiteralType(context, lhs_type_id) &&
             IsNumericType(context, rhs_type_id)) {
    lhs_id = ConvertForExplicitAs(context, node_id, lhs_id, rhs_type_id,
                                  /*unsafe=*/false);
  }
}

auto MakeDefaultOrUnformedValue(Context& context, Parse::NodeId node_id,
                                SemIR::TypeId type_id) -> SemIR::InstId {
  auto type_inst_id = context.types().GetTypeInstId(type_id);
  auto interface_id =
      LookupNameInCore(context, node_id, CoreIdentifier::DefaultOrUnformed);
  auto interface_type = ExprAsType(context, node_id, interface_id);
  auto facet_id = ConvertToValueOfType(context, node_id, type_inst_id,
                                       interface_type.type_id);
  auto op_name_id = context.core_identifiers().AddNameId(CoreIdentifier::Op);
  auto op_id = PerformMemberAccess(context, node_id, facet_id, op_name_id);
  return PerformCall(context, node_id, op_id, {});
}

}  // namespace Carbon::Check
