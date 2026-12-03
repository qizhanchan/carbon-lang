// Part of the Carbon Language project, under the Apache License v2.0 with LLVM
// Exceptions. See /LICENSE for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#ifndef CARBON_TOOLCHAIN_PARSE_GOLIKE_H_
#define CARBON_TOOLCHAIN_PARSE_GOLIKE_H_

#include "toolchain/parse/context.h"

// The parser's golike mode, for Go-style (`.gol`) files. See
// `golike/DESIGN.md` for the language.
//
// Declarations and statements are parsed by a recursive-descent parser that
// forms the same parse nodes Carbon would form for the equivalent Carbon code,
// so that checking and lowering are mostly shared. Expressions are parsed by
// Carbon's state machine, with two golike hooks (`TryHandleGoLikePrimary`).
//
// Some Go constructs put things in a different order than the equivalent
// Carbon tree needs, for example the post statement of a `for` loop, or the
// type of `a` in `a, b int`. For these, the parser moves its position to the
// tokens it needs, parses them, and moves back, so the same tokens can produce
// nodes more than once.
namespace Carbon::Parse {

// Parses the declarations of a golike file. The `FileStart` node must already
// have been added.
auto ParseGoLikeFile(Context& context) -> void;

// Called by the expression parser at an identifier in primary-expression
// position. Handles a method receiver name (parsed as `self`) and a composite
// literal `T{...}`. Returns false if neither applies, in which case the caller
// parses the identifier normally. `loop_state` is the expression state to
// resume after the primary expression.
auto TryHandleGoLikePrimary(Context& context, Context::State loop_state)
    -> bool;

// Called by the expression parser at the start of a primary expression. Handles
// Go's prefix type syntax (`[]T`, `[]const T`, `map[K]V`), array literals
// (`[...]T{...}`, `[]T{...}`), and `make(T, ...)`. Returns false if none of
// these apply.
auto TryHandleGoLikeTypePrimary(Context& context, Context::State loop_state)
    -> bool;

// Called by the expression parser at a postfix `[`. Handles a slice expression
// `a[lo:hi]`. Returns false for an index expression.
auto TryHandleGoLikeSlice(Context& context, Context::State loop_state) -> bool;

}  // namespace Carbon::Parse

#endif  // CARBON_TOOLCHAIN_PARSE_GOLIKE_H_
