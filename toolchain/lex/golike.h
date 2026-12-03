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

// Normalizes the tokens of a lexed `.gol` file for the parser's golike mode
// (see `toolchain/parse/golike.h`): Go's automatic semicolons, keyword and
// predeclared type name mapping, `&&`/`||`/`!`, and the `package main`,
// `import` and `func main` forms. Problems are diagnosed through `diagnose`.
//
// `buffer` must be fully lexed, with balanced brackets.
auto RewriteGoLikeTokens(
    TokenizedBuffer& buffer,
    llvm::function_ref<auto(TokenIndex, llvm::StringRef)->void> diagnose)
    -> void;

}  // namespace Carbon::Lex

#endif  // CARBON_TOOLCHAIN_LEX_GOLIKE_H_
