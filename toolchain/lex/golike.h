// Part of the Carbon Language project, under the Apache License v2.0 with LLVM
// Exceptions. See /LICENSE for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#ifndef CARBON_TOOLCHAIN_LEX_GOLIKE_H_
#define CARBON_TOOLCHAIN_LEX_GOLIKE_H_

#include "llvm/ADT/STLFunctionalExtras.h"
#include "llvm/ADT/StringRef.h"
#include "toolchain/lex/token_index.h"
#include "toolchain/lex/tokenized_buffer.h"

namespace Carbon::Lex {

// Returns whether a source file should be lexed as Go-style ("golike") syntax.
// This is decided by the file extension `.gol`.
auto IsGoLikeFilename(llvm::StringRef filename) -> bool;

// Rewrites the token sequence of a lexed `.gol` file into the equivalent
// Carbon token sequence, so that the unmodified Carbon parser, checker, and
// lowering can process it.
//
// This is the prototype front end for the Go-style language described in
// `golike/DESIGN.md`. It works on tokens rather than a parse tree, which limits
// it to a small subset of the language; anything outside that subset is
// diagnosed through `diagnose`.
//
// `buffer` must be fully lexed, with balanced brackets.
auto RewriteGoLikeTokens(
    TokenizedBuffer& buffer,
    llvm::function_ref<auto(TokenIndex, llvm::StringRef)->void> diagnose)
    -> void;

}  // namespace Carbon::Lex

#endif  // CARBON_TOOLCHAIN_LEX_GOLIKE_H_
