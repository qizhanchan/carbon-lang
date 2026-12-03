// Part of the Carbon Language project, under the Apache License v2.0 with LLVM
// Exceptions. See /LICENSE for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#ifndef CARBON_TOOLCHAIN_CHECK_GOLIKE_BORROW_H_
#define CARBON_TOOLCHAIN_CHECK_GOLIKE_BORROW_H_

#include "llvm/ADT/ArrayRef.h"
#include "toolchain/check/context.h"
#include "toolchain/sem_ir/ids.h"

// The borrow checker for Go-style (`.gol`) files: the ownership and exclusivity
// rules of `golike/DESIGN.md` sections 4 to 6 (D5, D8, D9, F7).
//
// While a function is checked, hooks record what expressions do to local
// variables and parameters: move them, borrow them mutably, or produce a value
// that borrows them. When the function is finished, `CheckGoLikeBorrows` runs
// a dataflow analysis over its control flow graph:
//
// - Moves: a variable of a move-only type (`Vec`, `map`, `Box`, or a struct
//   containing one) that's copied out, for example into a `var` parameter or
//   another variable, can't be used again until it's assigned.
// - Borrows: a variable that holds a borrow (a pointer, a view, or a value
//   containing one) keeps it from where it's assigned until its last use, like
//   Rust's non-lexical lifetimes. Meanwhile, the borrowed variable can't be
//   used at all if the borrow is mutable, and can't be modified, mutably
//   borrowed or moved if it's read-only.
//
// Borrows come from `&x`, `x[lo:hi]`, and calls that return a borrowing type:
// following F7, a method's result borrows from its receiver, and a function's
// result borrows whatever its arguments borrow.
namespace Carbon::Check {

enum class GoLikeUse : uint8_t {
  // Reads the variable; recorded for every name reference.
  Read,
  // Borrows the variable mutably, for example as a `ref` argument or receiver.
  MutBorrow,
  // Copies a value of a move-only type out of the variable.
  Move,
};

// Records that `expr_id`, which may be a place in a local variable, is used
// as `use`.
auto GoLikeRecordUse(Context& context, SemIR::InstId expr_id, GoLikeUse use)
    -> void;

// Records that the value of `result_id` borrows the place `place_id`.
auto GoLikeRecordBorrow(Context& context, SemIR::InstId result_id,
                        SemIR::InstId place_id, bool is_mutable) -> void;

// Records that the value of `result_id` borrows whatever the value of
// `source_id` borrows.
auto GoLikeRecordBorrowsFrom(Context& context, SemIR::InstId result_id,
                             SemIR::InstId source_id) -> void;

// Records the borrows of the result of a call or conversion, following F7.
// `self_id` is the receiver of a method call, and `self_is_mutable` whether
// the method takes it by `ref`.
auto GoLikeRecordCallBorrows(Context& context, SemIR::InstId call_id,
                             SemIR::InstId self_id, bool self_is_mutable,
                             llvm::ArrayRef<SemIR::InstId> arg_ids) -> void;

// Returns whether values of the type can't be copied (DESIGN.md section 4).
auto GoLikeIsMoveOnlyType(Context& context, SemIR::TypeId type_id) -> bool;

// Returns whether values of the type borrow something.
auto GoLikeIsBorrowType(Context& context, SemIR::TypeId type_id) -> bool;

// Checks the body of a finished function.
auto CheckGoLikeBorrows(Context& context, SemIR::FunctionId function_id)
    -> void;

}  // namespace Carbon::Check

#endif  // CARBON_TOOLCHAIN_CHECK_GOLIKE_BORROW_H_
