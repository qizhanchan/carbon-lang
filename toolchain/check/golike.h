// Part of the Carbon Language project, under the Apache License v2.0 with LLVM
// Exceptions. See /LICENSE for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#ifndef CARBON_TOOLCHAIN_CHECK_GOLIKE_H_
#define CARBON_TOOLCHAIN_CHECK_GOLIKE_H_

#include "llvm/ADT/ArrayRef.h"
#include "llvm/ADT/StringRef.h"
#include "toolchain/check/context.h"
#include "toolchain/sem_ir/ids.h"

// Checking support for Go-style (`.gol`) files. See `toolchain/parse/golike.h`.
namespace Carbon::Check {

// Returns a reference to `name` in the golike runtime (`Cpp.golike.name`), or
// an error after diagnosing.
auto GoLikeRuntimeName(Context& context, Parse::NodeId node_id,
                       llvm::StringRef name) -> SemIR::InstId;

// Calls the golike runtime function `name`.
auto CallGoLikeRuntime(Context& context, Parse::NodeId node_id,
                       llvm::StringRef name, llvm::ArrayRef<SemIR::InstId> args)
    -> SemIR::InstId;

// Returns Go's zero value of `type_id`, or `None` if this function doesn't know
// it, in which case the caller uses Carbon's default initialization.
auto MakeGoLikeZeroValue(Context& context, Parse::NodeId node_id,
                         SemIR::TypeId type_id) -> SemIR::InstId;

// Prepares the operands of a binary operator in a golike file:
//
// - A `const T` operand, such as an element read through a C++ view, becomes
//   a `T` value.
// - An untyped constant (Carbon literal) operand takes the type of the other
//   operand, as Go's untyped constants do.
//
// `lhs_is_target` is true for compound assignment, whose left operand is left
// alone.
auto PrepareGoLikeOperands(Context& context, Parse::NodeId node_id,
                           SemIR::InstId& lhs_id, SemIR::InstId& rhs_id,
                           bool lhs_is_target) -> void;

// Returns `type_id` without `const`.
auto GoLikeUnqualified(Context& context, Parse::NodeId node_id,
                       SemIR::InstId expr_id) -> SemIR::InstId;

// Returns Carbon's default value of `type_id`: `(T as
// Core.DefaultOrUnformed).Op()`. For a C++ class, this is its default
// constructor.
auto MakeDefaultOrUnformedValue(Context& context, Parse::NodeId node_id,
                                SemIR::TypeId type_id) -> SemIR::InstId;

}  // namespace Carbon::Check

#endif  // CARBON_TOOLCHAIN_CHECK_GOLIKE_H_
