// Part of the Carbon Language project, under the Apache License v2.0 with LLVM
// Exceptions. See /LICENSE for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "toolchain/lex/golike.h"

#include <optional>
#include <string>

#include "common/check.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/ADT/StringSwitch.h"
#include "llvm/Support/FormatVariadic.h"
#include "toolchain/base/shared_value_stores.h"
#include "toolchain/lex/token_info.h"
#include "toolchain/lex/token_kind.h"

namespace Carbon::Lex {

auto IsGoLikeFilename(llvm::StringRef filename) -> bool {
  return filename.ends_with(".gol");
}

// The token-level part of golike support. It normalizes the Go token stream so
// that the parser's golike mode (`toolchain/parse/golike.cpp`) can work on it:
//
// - Carbon-only keywords become identifiers, and `func` becomes `fn`.
// - Predeclared Go type names become Carbon type literals.
// - `&&`, `||` and `!` become `and`, `or` and `not`.
// - Semicolons are inserted at line ends, following Go's rule.
// - `package main` is dropped (Carbon's default package), `import "a/b"`
//   becomes `import b;`, and `func main` becomes `fn Run`.
//
// Everything structural is left to the parser.
//
// Synthesized tokens borrow the byte offset of a nearby source token, so that
// diagnostics on them point somewhere sensible. Their spelling can't be read
// back from the source, so it's recorded in the buffer's
// `synthesized_spellings_`.
class GoLikeRewriter {
 public:
  GoLikeRewriter(
      TokenizedBuffer& buffer,
      llvm::function_ref<auto(TokenIndex, llvm::StringRef)->void> diagnose)
      : buffer_(buffer), diagnose_(diagnose) {}

  auto Run() -> void;

 private:
  struct Tok {
    TokenInfo info;
    // The token in the original buffer, for diagnostics.
    TokenIndex orig;
    // The spelling of a token whose text can't be read from the source at its
    // byte offset. Empty otherwise.
    llvm::StringRef spelling;
  };

  auto Prepare() -> void;
  auto Install() -> void;

  auto Kind(int i) const -> TokenKind { return toks_[i].info.kind(); }
  auto Last() const -> int { return static_cast<int>(toks_.size()) - 1; }
  auto IdentText(int i) const -> llvm::StringRef;
  auto IsIdent(int i, llvm::StringRef text) const -> bool {
    return Kind(i) == TokenKind::Identifier && IdentText(i) == text;
  }
  auto Diagnose(int i, llvm::StringRef message) -> void {
    diagnose_(toks_[i].orig, message);
  }

  auto EmitCopy(int i) -> void;
  auto EmitIdent(llvm::StringRef name, int anchor, bool leading_space) -> void;

  // Rewrites an `import` declaration starting at `p`; returns the index after
  // it.
  auto Import(int p) -> int;
  // Emits `import Cpp library "golike.h";`, anchored at token `anchor`.
  auto ImportRuntime(int anchor) -> void;
  auto FindStmtEnd(int p) const -> int;

  TokenizedBuffer& buffer_;
  llvm::function_ref<auto(TokenIndex, llvm::StringRef)->void> diagnose_;

  llvm::SmallVector<Tok> toks_;
  // For each bracket token in `toks_`, the index of its partner; -1 otherwise.
  llvm::SmallVector<int> match_;

  llvm::SmallVector<TokenInfo> out_;
  llvm::SmallVector<std::pair<int32_t, llvm::StringRef>> out_spellings_;
};

// Go keywords that Carbon also spells the same way and that keep their Carbon
// token kind. Every other Carbon keyword is an ordinary identifier in Go.
static auto IsSharedKeyword(TokenKind kind) -> bool {
  return kind.IsOneOf(
      {TokenKind::Break, TokenKind::Case, TokenKind::Const, TokenKind::Continue,
       TokenKind::Default, TokenKind::Else, TokenKind::For, TokenKind::If,
       TokenKind::Import, TokenKind::Interface, TokenKind::Package,
       TokenKind::Return, TokenKind::Type, TokenKind::Var, TokenKind::True,
       TokenKind::False, TokenKind::Underscore, TokenKind::Bool});
}

// Tokens after which Go inserts a semicolon at the end of a line.
static auto EndsStatementAtNewline(TokenKind kind) -> bool {
  return kind.is_sized_type_literal() ||
         kind.IsOneOf({TokenKind::Identifier, TokenKind::IntLiteral,
                       TokenKind::RealLiteral, TokenKind::StringLiteral,
                       TokenKind::CharLiteral, TokenKind::Bool, TokenKind::Str,
                       TokenKind::True, TokenKind::False, TokenKind::Underscore,
                       TokenKind::Break, TokenKind::Continue, TokenKind::Return,
                       TokenKind::PlusPlus, TokenKind::MinusMinus,
                       TokenKind::CloseParen, TokenKind::CloseSquareBracket,
                       TokenKind::CloseCurlyBrace});
}

auto GoLikeRewriter::IdentText(int i) const -> llvm::StringRef {
  return buffer_.value_stores_->identifiers().Get(toks_[i].info.ident_id());
}

auto GoLikeRewriter::Prepare() -> void {
  auto& ids = buffer_.value_stores_->identifiers();
  auto& ints = buffer_.value_stores_->ints();

  int num = buffer_.token_infos_.size();
  for (int index = 0; index < num; ++index) {
    TokenIndex orig(index);
    TokenInfo info = buffer_.token_infos_.Get(orig);
    TokenKind kind = info.kind();
    bool space = info.has_leading_space();
    int32_t offset = info.byte_offset();
    llvm::StringRef spelling;

    if (kind.is_keyword() && !IsSharedKeyword(kind)) {
      // A Carbon-only keyword such as `fn`, `let`, `and` or `self` is just a
      // name in Go.
      info = TokenInfo(TokenKind::Identifier, space,
                       ids.Add(kind.fixed_spelling()).index, offset);
    } else if (kind == TokenKind::Identifier) {
      llvm::StringRef text = ids.Get(info.ident_id());
      struct TypeName {
        TokenKind kind;
        int width;
        llvm::StringLiteral spelling;
      };
      auto type =
          llvm::StringSwitch<std::optional<TypeName>>(text)
              .Case("int", TypeName{TokenKind::IntTypeLiteral, 64, "i64"})
              .Case("int64", TypeName{TokenKind::IntTypeLiteral, 64, "i64"})
              .Case("int32", TypeName{TokenKind::IntTypeLiteral, 32, "i32"})
              .Case("int16", TypeName{TokenKind::IntTypeLiteral, 16, "i16"})
              .Case("int8", TypeName{TokenKind::IntTypeLiteral, 8, "i8"})
              .Case("uint",
                    TypeName{TokenKind::UnsignedIntTypeLiteral, 64, "u64"})
              .Case("uint64",
                    TypeName{TokenKind::UnsignedIntTypeLiteral, 64, "u64"})
              .Case("uint32",
                    TypeName{TokenKind::UnsignedIntTypeLiteral, 32, "u32"})
              .Case("uint16",
                    TypeName{TokenKind::UnsignedIntTypeLiteral, 16, "u16"})
              .Case("uint8",
                    TypeName{TokenKind::UnsignedIntTypeLiteral, 8, "u8"})
              .Case("byte",
                    TypeName{TokenKind::UnsignedIntTypeLiteral, 8, "u8"})
              .Case("float64", TypeName{TokenKind::FloatTypeLiteral, 64, "f64"})
              .Case("float32", TypeName{TokenKind::FloatTypeLiteral, 32, "f32"})
              .Default(std::nullopt);
      if (type) {
        info = TokenInfo(type->kind, space,
                         ints.Add(type->width).AsTokenPayload(), offset);
        spelling = type->spelling;
      } else if (text == "func") {
        info = TokenInfo(TokenKind::Fn, space, offset);
      } else if (text == "bool") {
        info = TokenInfo(TokenKind::Bool, space, offset);
      }
    }

    if (!toks_.empty() && Kind(Last()) == TokenKind::Amp &&
        kind == TokenKind::Amp && !space) {
      // `&&` lexes as two `&` tokens in Carbon.
      toks_.back().info =
          TokenInfo(TokenKind::And, true, toks_.back().info.byte_offset());
      continue;
    }
    if (!toks_.empty() && Kind(Last()) == TokenKind::Pipe &&
        kind == TokenKind::Pipe && !space) {
      toks_.back().info =
          TokenInfo(TokenKind::Or, true, toks_.back().info.byte_offset());
      continue;
    }
    if (kind == TokenKind::Exclaim) {
      info = TokenInfo(TokenKind::Not, space, offset);
    }

    // Automatic semicolon insertion: a newline after one of the
    // statement-ending tokens ends the statement.
    if (!toks_.empty() && EndsStatementAtNewline(Kind(Last()))) {
      int32_t prev_offset = toks_.back().info.byte_offset();
      if (kind == TokenKind::FileEnd ||
          buffer_.FindLineIndex(offset) != buffer_.FindLineIndex(prev_offset)) {
        toks_.push_back({.info = TokenInfo(TokenKind::Semi, false, prev_offset),
                         .orig = toks_.back().orig,
                         .spelling = {}});
      }
    }

    toks_.push_back({.info = info, .orig = orig, .spelling = spelling});
    // A token following `&&`, `||` or `!` needs to be separated from the
    // word-shaped Carbon operator.
    if (toks_.size() >= 2 &&
        Kind(Last() - 1)
            .IsOneOf({TokenKind::And, TokenKind::Or, TokenKind::Not})) {
      toks_.back().info = toks_.back().info.WithLeadingSpace(true);
    }
  }

  match_.assign(toks_.size(), -1);
  llvm::SmallVector<int> open;
  for (int i = 0; i < static_cast<int>(toks_.size()); ++i) {
    if (Kind(i).is_opening_symbol()) {
      open.push_back(i);
    } else if (Kind(i).is_closing_symbol()) {
      CARBON_CHECK(!open.empty(), "Unbalanced brackets in golike rewrite");
      int o = open.pop_back_val();
      match_[o] = i;
      match_[i] = o;
    }
  }
}

auto GoLikeRewriter::EmitCopy(int i) -> void {
  if (!toks_[i].spelling.empty()) {
    out_spellings_.push_back(
        {static_cast<int32_t>(out_.size()), toks_[i].spelling});
  }
  out_.push_back(toks_[i].info);
}

auto GoLikeRewriter::EmitIdent(llvm::StringRef name, int anchor,
                               bool leading_space) -> void {
  // The identifier store keeps a reference to the text, so it must outlive
  // the buffer.
  char* storage = buffer_.allocator_.Allocate<char>(name.size());
  llvm::copy(name, storage);
  auto id = buffer_.value_stores_->identifiers().Add(
      llvm::StringRef(storage, name.size()));
  out_spellings_.push_back({static_cast<int32_t>(out_.size()),
                            buffer_.value_stores_->identifiers().Get(id)});
  out_.push_back(TokenInfo(TokenKind::Identifier, leading_space, id.index,
                           toks_[anchor].info.byte_offset()));
}

auto GoLikeRewriter::FindStmtEnd(int p) const -> int {
  while (Kind(p) != TokenKind::Semi && Kind(p) != TokenKind::FileEnd) {
    p = Kind(p).is_opening_symbol() ? match_[p] + 1 : p + 1;
  }
  return p;
}

auto GoLikeRewriter::Import(int p) -> int {
  int s = FindStmtEnd(p);
  auto emit_one = [&](int i) {
    if (Kind(i) != TokenKind::StringLiteral) {
      Diagnose(i, "expected an import path string");
      return;
    }
    // `import "a/b"` imports the Carbon package named by the last path
    // element.
    llvm::StringRef path = buffer_.value_stores_->string_literal_values().Get(
        toks_[i].info.string_literal_id());
    llvm::StringRef name = path.rsplit('/').second;
    if (name.empty()) {
      name = path;
    }
    // Standard library packages are part of the runtime (`golike.h`), found
    // by the checker's fallback lookup.
    if (llvm::is_contained({"fmt", "errors", "math", "slices", "strings",
                            "strconv", "bytes", "io", "net", "task"},
                           path)) {
      return;
    }
    out_.push_back(toks_[p].info.WithLeadingSpace(true));
    EmitIdent(name, i, true);
    out_.push_back(
        TokenInfo(TokenKind::Semi, false, toks_[i].info.byte_offset()));
  };
  if (Kind(p + 1) == TokenKind::OpenParen) {
    for (int i = p + 2; i < match_[p + 1]; ++i) {
      if (Kind(i) != TokenKind::Semi) {
        emit_one(i);
      }
    }
  } else if (s == p + 2) {
    emit_one(p + 1);
  } else {
    Diagnose(p, "named and dot imports are not supported");
  }
  return Kind(s) == TokenKind::Semi ? s + 1 : s;
}

auto GoLikeRewriter::ImportRuntime(int anchor) -> void {
  int32_t offset = toks_[anchor].info.byte_offset();
  out_.push_back(TokenInfo(TokenKind::Import, true, offset));
  out_.push_back(TokenInfo(TokenKind::Cpp, true, offset));
  out_.push_back(TokenInfo(TokenKind::Library, true, offset));
  out_spellings_.push_back(
      {static_cast<int32_t>(out_.size()), "\"golike.h\""});
  out_.push_back(TokenInfo(
      TokenKind::StringLiteral, true,
      buffer_.value_stores_->string_literal_values().Add("golike.h").index,
      offset));
  out_.push_back(TokenInfo(TokenKind::Semi, false, offset));
}

auto GoLikeRewriter::Run() -> void {
  Prepare();
  bool imported_runtime = false;
  for (int i = 0; i <= Last();) {
    // The runtime import goes after the package declaration, if any.
    if (!imported_runtime && Kind(i) != TokenKind::FileStart &&
        Kind(i) != TokenKind::Package) {
      ImportRuntime(i);
      imported_runtime = true;
    }
    if (Kind(i) == TokenKind::Package && IsIdent(i + 1, "main") &&
        Kind(i + 2) == TokenKind::Semi) {
      // `package main` is Carbon's default `Main` package, which has no
      // declaration.
      i += 3;
      continue;
    }
    if (Kind(i) == TokenKind::Package) {
      // `package p;` is kept.
      int s = FindStmtEnd(i);
      for (; i <= s && i <= Last(); ++i) {
        EmitCopy(i);
      }
      continue;
    }
    if (Kind(i) == TokenKind::Import) {
      i = Import(i);
      continue;
    }
    if (Kind(i) == TokenKind::Fn && IsIdent(i + 1, "main")) {
      // Carbon's entry point is `Run`.
      EmitCopy(i);
      EmitIdent("Run", i + 1, true);
      i += 2;
      continue;
    }
    EmitCopy(i);
    ++i;
  }
  Install();
}

auto GoLikeRewriter::Install() -> void {
  int num_tokens = out_.size();
  buffer_.token_infos_ = {};
  buffer_.expected_max_parse_tree_size_ = 0;
  buffer_.recovery_tokens_.clear();
  for (const auto& info : out_) {
    buffer_.AddToken(info);
  }
  // The golike parser forms nodes that have no token of their own (for
  // example the `:` of a binding) and parses some token ranges twice (a
  // grouped parameter type, a `:=` initializer used for its type), so allow
  // for more nodes than Carbon would form for these tokens.
  buffer_.expected_max_parse_tree_size_ =
      buffer_.expected_max_parse_tree_size_ * 4 + num_tokens * 4 + 64;
  buffer_.is_golike_ = true;
  buffer_.BuildTokenArrays();

  // Rebuild the bracket cross-references.
  llvm::SmallVector<TokenIndex> open;
  for (int i = 0; i < num_tokens; ++i) {
    TokenIndex token(i);
    auto& info = buffer_.token_infos_.Get(token);
    if (info.kind().is_opening_symbol()) {
      open.push_back(token);
    } else if (info.kind().is_closing_symbol()) {
      CARBON_CHECK(!open.empty(),
                   "golike rewrite produced unbalanced brackets");
      auto opening = open.pop_back_val();
      buffer_.token_infos_.Get(opening).set_closing_token_index(token);
      info.set_opening_token_index(opening);
    }
  }
  CARBON_CHECK(open.empty(), "golike rewrite produced unbalanced brackets");

  for (auto [index, spelling] : out_spellings_) {
    buffer_.synthesized_spellings_.insert({index, spelling});
  }
}

auto RewriteGoLikeTokens(
    TokenizedBuffer& buffer,
    llvm::function_ref<auto(TokenIndex, llvm::StringRef)->void> diagnose)
    -> void {
  GoLikeRewriter(buffer, diagnose).Run();
}

}  // namespace Carbon::Lex
