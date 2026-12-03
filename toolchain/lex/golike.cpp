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

// The rewriter. It first normalizes the Go token stream (keyword spellings,
// predeclared type names, automatic semicolons), then walks it with a small
// recursive-descent pass over declarations and statements, emitting Carbon
// tokens. Expressions are copied token by token with local fixups.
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

  // Builds `toks_` from the lexed buffer, with Go keyword handling and
  // automatic semicolon insertion, and computes `match_`.
  auto Prepare() -> void;
  auto Install() -> void;

  auto Kind(int i) const -> TokenKind { return toks_[i].info.kind(); }
  auto Last() const -> int { return static_cast<int>(toks_.size()) - 1; }
  auto Offset(int i) const -> int32_t { return toks_[i].info.byte_offset(); }
  auto IdentText(int i) const -> llvm::StringRef;
  auto IsIdent(int i, llvm::StringRef text) const -> bool {
    return Kind(i) == TokenKind::Identifier && IdentText(i) == text;
  }
  auto Diagnose(int i, llvm::StringRef message) -> void {
    diagnose_(toks_[i].orig, message);
  }

  // Emission helpers.
  auto EmitCopy(int i, std::optional<bool> leading_space = std::nullopt)
      -> void;
  auto EmitSym(TokenKind kind, int anchor, bool leading_space) -> void;
  auto EmitIdent(llvm::StringRef name, int anchor, bool leading_space) -> void;
  auto EmitIntType(TokenKind kind, int width, int anchor) -> void;
  auto EmitZero(int anchor) -> void;

  // Scanning helpers. `end` is exclusive.
  auto FindStmtEnd(int p, int end) const -> int;
  auto FindTopLevel(int b, int e, TokenKind kind) const -> int;
  auto FindBlockStart(int p, int end) const -> int;
  auto SkipSemi(int p, int end) const -> int {
    return (p < end && Kind(p) == TokenKind::Semi) ? p + 1 : p;
  }

  // Declarations.
  auto TopDecl(int p, int end) -> int;
  auto Import(int p, int end) -> int;
  auto FuncDecl(int p, int end) -> int;
  auto Params(int lp, int rp) -> void;

  // Statements.
  auto Block(int lb, int post_b = -1, int post_e = -1) -> int;
  auto StmtList(int b, int e) -> void;
  auto Stmt(int p, int end) -> int;
  auto SimpleStmt(int b, int e) -> void;
  auto VarDecl(int p, int end) -> int;
  auto IfStmt(int p, int end) -> int;
  auto ForStmt(int p, int end) -> int;

  // Expressions and types.
  auto CopyExpr(int b, int e, std::optional<bool> first_space = std::nullopt)
      -> void;
  auto EmitInferredType(int b, int e) -> void;
  auto IsZeroableType(int b, int e) const -> bool;

  TokenizedBuffer& buffer_;
  llvm::function_ref<auto(TokenIndex, llvm::StringRef)->void> diagnose_;

  llvm::SmallVector<Tok> toks_;
  // For each bracket token in `toks_`, the index of its partner; -1 otherwise.
  llvm::SmallVector<int> match_;

  llvm::SmallVector<TokenInfo> out_;
  llvm::SmallVector<std::pair<int32_t, llvm::StringRef>> out_spellings_;

  int next_temp_ = 0;
};

// Go keywords that Carbon also spells the same way and that keep their Carbon
// token kind. Every other Carbon keyword is an ordinary identifier in Go.
static auto IsSharedKeyword(TokenKind kind) -> bool {
  return kind.IsOneOf({TokenKind::Break, TokenKind::Case, TokenKind::Const,
                       TokenKind::Continue, TokenKind::Default,
                       TokenKind::Else, TokenKind::For, TokenKind::If,
                       TokenKind::Import, TokenKind::Interface,
                       TokenKind::Package, TokenKind::Return, TokenKind::Type,
                       TokenKind::Var, TokenKind::True, TokenKind::False,
                       TokenKind::Underscore});
}

// Tokens after which Go inserts a semicolon at the end of a line.
static auto EndsStatementAtNewline(TokenKind kind) -> bool {
  return kind.is_sized_type_literal() ||
         kind.IsOneOf({TokenKind::Identifier, TokenKind::IntLiteral,
                       TokenKind::RealLiteral, TokenKind::StringLiteral,
                       TokenKind::CharLiteral, TokenKind::Bool, TokenKind::Str,
                       TokenKind::True, TokenKind::False, TokenKind::Underscore,
                       TokenKind::Break, TokenKind::Continue,
                       TokenKind::Return, TokenKind::PlusPlus,
                       TokenKind::MinusMinus, TokenKind::CloseParen,
                       TokenKind::CloseSquareBracket,
                       TokenKind::CloseCurlyBrace});
}

static auto IsTypeToken(TokenKind kind) -> bool {
  return kind.is_sized_type_literal() || kind == TokenKind::Bool ||
         kind == TokenKind::Str;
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
      auto type = llvm::StringSwitch<std::optional<TypeName>>(text)
                      .Case("int", TypeName{TokenKind::IntTypeLiteral, 64, "i64"})
                      .Case("int64",
                            TypeName{TokenKind::IntTypeLiteral, 64, "i64"})
                      .Case("int32",
                            TypeName{TokenKind::IntTypeLiteral, 32, "i32"})
                      .Case("int16",
                            TypeName{TokenKind::IntTypeLiteral, 16, "i16"})
                      .Case("int8", TypeName{TokenKind::IntTypeLiteral, 8, "i8"})
                      .Case("uint", TypeName{TokenKind::UnsignedIntTypeLiteral, 64,
                                             "u64"})
                      .Case("uint64", TypeName{TokenKind::UnsignedIntTypeLiteral,
                                               64, "u64"})
                      .Case("uint32", TypeName{TokenKind::UnsignedIntTypeLiteral,
                                               32, "u32"})
                      .Case("uint16", TypeName{TokenKind::UnsignedIntTypeLiteral,
                                               16, "u16"})
                      .Case("uint8", TypeName{TokenKind::UnsignedIntTypeLiteral, 8,
                                              "u8"})
                      .Case("byte", TypeName{TokenKind::UnsignedIntTypeLiteral, 8,
                                             "u8"})
                      .Case("float64",
                            TypeName{TokenKind::FloatTypeLiteral, 64, "f64"})
                      .Case("float32",
                            TypeName{TokenKind::FloatTypeLiteral, 32, "f32"})
                      .Default(std::nullopt);
      if (type) {
        info = TokenInfo(type->kind, space,
                         ints.Add(type->width).AsTokenPayload(), offset);
        spelling = type->spelling;
      } else if (text == "func") {
        info = TokenInfo(TokenKind::Fn, space, offset);
      } else if (text == "bool") {
        info = TokenInfo(TokenKind::Bool, space, offset);
      } else if (text == "string") {
        info = TokenInfo(TokenKind::Str, space, offset);
      }
    }

    if (!toks_.empty() && Kind(Last()) == TokenKind::Amp &&
        kind == TokenKind::Amp && !space) {
      // `&&` lexes as two `&` tokens in Carbon.
      toks_.back().info = TokenInfo(TokenKind::And, true,
                                    toks_.back().info.byte_offset());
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
        Kind(Last() - 1).IsOneOf(
            {TokenKind::And, TokenKind::Or, TokenKind::Not})) {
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

auto GoLikeRewriter::EmitCopy(int i, std::optional<bool> leading_space)
    -> void {
  TokenInfo info = toks_[i].info;
  if (leading_space) {
    info = info.WithLeadingSpace(*leading_space);
  }
  if (!toks_[i].spelling.empty()) {
    out_spellings_.push_back({static_cast<int32_t>(out_.size()),
                              toks_[i].spelling});
  }
  out_.push_back(info);
}

auto GoLikeRewriter::EmitSym(TokenKind kind, int anchor, bool leading_space)
    -> void {
  out_.push_back(TokenInfo(kind, leading_space, Offset(anchor)));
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
  out_.push_back(
      TokenInfo(TokenKind::Identifier, leading_space, id.index, Offset(anchor)));
}

auto GoLikeRewriter::EmitIntType(TokenKind kind, int width, int anchor)
    -> void {
  out_spellings_.push_back(
      {static_cast<int32_t>(out_.size()),
       kind == TokenKind::FloatTypeLiteral
           ? (width == 64 ? llvm::StringRef("f64") : llvm::StringRef("f32"))
           : llvm::StringRef("i64")});
  out_.push_back(TokenInfo(
      kind, true, buffer_.value_stores_->ints().Add(width).AsTokenPayload(),
      Offset(anchor)));
}

auto GoLikeRewriter::EmitZero(int anchor) -> void {
  out_spellings_.push_back({static_cast<int32_t>(out_.size()), "0"});
  out_.push_back(TokenInfo(TokenKind::IntLiteral, true,
                           buffer_.value_stores_->ints().Add(0).AsTokenPayload(),
                           Offset(anchor)));
}

auto GoLikeRewriter::FindStmtEnd(int p, int end) const -> int {
  while (p < end && Kind(p) != TokenKind::Semi) {
    p = Kind(p).is_opening_symbol() ? match_[p] + 1 : p + 1;
  }
  return p;
}

auto GoLikeRewriter::FindTopLevel(int b, int e, TokenKind kind) const -> int {
  for (int i = b; i < e;) {
    if (Kind(i) == kind) {
      return i;
    }
    i = Kind(i).is_opening_symbol() ? match_[i] + 1 : i + 1;
  }
  return -1;
}

auto GoLikeRewriter::FindBlockStart(int p, int end) const -> int {
  for (int i = p; i < end;) {
    if (Kind(i) == TokenKind::OpenCurlyBrace) {
      return i;
    }
    i = Kind(i).is_opening_symbol() ? match_[i] + 1 : i + 1;
  }
  return -1;
}

auto GoLikeRewriter::Run() -> void {
  Prepare();
  int end = Last();
  CARBON_CHECK(Kind(0) == TokenKind::FileStart && Kind(end) == TokenKind::FileEnd);
  EmitCopy(0);
  int p = 1;
  while (p < end) {
    p = TopDecl(p, end);
  }
  EmitCopy(end);
  Install();
}

auto GoLikeRewriter::Install() -> void {
  buffer_.token_infos_ = {};
  buffer_.expected_max_parse_tree_size_ = 0;
  buffer_.recovery_tokens_.clear();
  for (const auto& info : out_) {
    buffer_.AddToken(info);
  }
  buffer_.BuildTokenArrays();

  // Rebuild the bracket cross-references.
  llvm::SmallVector<TokenIndex> open;
  for (int i = 0; i < static_cast<int>(out_.size()); ++i) {
    TokenIndex token(i);
    auto& info = buffer_.token_infos_.Get(token);
    if (info.kind().is_opening_symbol()) {
      open.push_back(token);
    } else if (info.kind().is_closing_symbol()) {
      CARBON_CHECK(!open.empty(), "golike rewrite produced unbalanced brackets");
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

// ---------------------------------------------------------------------------
// Declarations
// ---------------------------------------------------------------------------

auto GoLikeRewriter::TopDecl(int p, int end) -> int {
  switch (Kind(p)) {
    case TokenKind::Semi:
      return p + 1;

    case TokenKind::Package: {
      int s = FindStmtEnd(p, end);
      // `package main` is Carbon's default `Main` package, which has no
      // declaration.
      if (!(s == p + 2 && IsIdent(p + 1, "main"))) {
        for (int i = p; i < s; ++i) {
          EmitCopy(i);
        }
        EmitSym(TokenKind::Semi, s - 1, false);
      }
      return SkipSemi(s, end);
    }

    case TokenKind::Import:
      return Import(p, end);

    case TokenKind::Fn:
      return FuncDecl(p, end);

    case TokenKind::Var:
      return VarDecl(p, end);

    default: {
      Diagnose(p, "only `package`, `import`, `func` and `var` declarations "
                  "are supported at file scope");
      return SkipSemi(FindStmtEnd(p, end), end);
    }
  }
}

auto GoLikeRewriter::Import(int p, int end) -> int {
  int s = FindStmtEnd(p, end);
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
    EmitCopy(p, /*leading_space=*/true);
    EmitIdent(name, i, true);
    EmitSym(TokenKind::Semi, i, false);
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
  return SkipSemi(s, end);
}

auto GoLikeRewriter::FuncDecl(int p, int end) -> int {
  EmitCopy(p);
  int name = p + 1;
  if (Kind(name) == TokenKind::OpenParen) {
    Diagnose(name, "methods are not supported yet");
    int lb = FindBlockStart(name, end);
    return lb < 0 ? end : SkipSemi(match_[lb] + 1, end);
  }
  if (Kind(name) != TokenKind::Identifier) {
    Diagnose(name, "expected a function name");
    return SkipSemi(FindStmtEnd(p, end), end);
  }
  if (IsIdent(name, "main")) {
    // Carbon's entry point is `Run`.
    EmitIdent("Run", name, true);
  } else {
    EmitCopy(name);
  }
  int lp = name + 1;
  if (Kind(lp) == TokenKind::OpenSquareBracket) {
    Diagnose(lp, "generic functions are not supported yet");
    int lb = FindBlockStart(lp, end);
    return lb < 0 ? end : SkipSemi(match_[lb] + 1, end);
  }
  if (Kind(lp) != TokenKind::OpenParen) {
    Diagnose(lp, "expected `(`");
    return SkipSemi(FindStmtEnd(p, end), end);
  }
  int rp = match_[lp];
  Params(lp, rp);

  // Result type: everything up to the body (or the end of a declaration).
  int r = rp + 1;
  int body = FindBlockStart(r, end);
  int s = FindStmtEnd(r, end);
  int result_end = (body >= 0 && body < s) ? body : s;
  if (r < result_end) {
    int tb = r;
    int te = result_end;
    if (Kind(r) == TokenKind::OpenParen && match_[r] == result_end - 1) {
      if (FindTopLevel(r + 1, match_[r], TokenKind::Comma) >= 0) {
        Diagnose(r, "multiple results are not supported yet");
      }
      tb = r + 1;
      te = match_[r];
    }
    EmitSym(TokenKind::MinusGreater, r, true);
    CopyExpr(tb, te, true);
  }

  if (body >= 0 && body < s) {
    return SkipSemi(Block(body), end);
  }
  // A declaration without a body.
  EmitSym(TokenKind::Semi, s - 1, false);
  return SkipSemi(s, end);
}

auto GoLikeRewriter::Params(int lp, int rp) -> void {
  struct Entry {
    int b;
    int e;
    // The name token, or -1 if this entry is a type only.
    int name = -1;
    // Whether the entry starts with the `var` consumption marker.
    bool is_var = false;
    // The type range, if written on this entry.
    int tb = -1;
    int te = -1;
  };
  llvm::SmallVector<Entry> entries;
  for (int b = lp + 1; b < rp;) {
    int c = FindTopLevel(b, rp, TokenKind::Comma);
    int e = c < 0 ? rp : c;
    entries.push_back({.b = b, .e = e});
    b = e + 1;
  }

  // Go allows either all parameters to be named or none of them.
  bool named = false;
  for (auto& entry : entries) {
    int b = entry.b;
    if (Kind(b) == TokenKind::Var) {
      entry.is_var = true;
      ++b;
    }
    if (entry.e - b >= 2 &&
        Kind(b).IsOneOf({TokenKind::Identifier, TokenKind::Underscore}) &&
        Kind(b + 1) != TokenKind::Period) {
      entry.name = b;
      entry.tb = b + 1;
      entry.te = entry.e;
      named = true;
    }
  }
  // Propagate types backwards: in `a, b int`, `a` has type `int`.
  int tb = -1;
  int te = -1;
  for (auto& entry : llvm::reverse(entries)) {
    if (!named) {
      entry.tb = entry.b;
      entry.te = entry.e;
      continue;
    }
    if (entry.tb >= 0) {
      tb = entry.tb;
      te = entry.te;
    } else {
      int b = entry.is_var ? entry.b + 1 : entry.b;
      entry.name = b;
      entry.tb = tb;
      entry.te = te;
      if (tb < 0 || entry.e != b + 1) {
        Diagnose(entry.b, "parameter is missing a type");
      }
    }
  }

  EmitCopy(lp);
  bool first = true;
  for (const auto& entry : entries) {
    if (!first) {
      EmitSym(TokenKind::Comma, entry.b, false);
    }
    if (entry.is_var) {
      EmitCopy(entry.b, !first);
    }
    if (entry.name >= 0) {
      EmitCopy(entry.name, !first || entry.is_var);
    } else {
      EmitSym(TokenKind::Underscore, entry.b, !first);
    }
    EmitSym(TokenKind::Colon, entry.b, false);
    if (entry.tb >= 0) {
      CopyExpr(entry.tb, entry.te, true);
    }
    first = false;
  }
  EmitCopy(rp);
}

// ---------------------------------------------------------------------------
// Statements
// ---------------------------------------------------------------------------

auto GoLikeRewriter::Block(int lb, int post_b, int post_e) -> int {
  int rb = match_[lb];
  EmitCopy(lb, true);
  StmtList(lb + 1, rb);
  if (post_b >= 0 && post_b < post_e) {
    SimpleStmt(post_b, post_e);
  }
  EmitCopy(rb);
  return rb + 1;
}

auto GoLikeRewriter::StmtList(int b, int e) -> void {
  int p = b;
  while (p < e) {
    if (Kind(p) == TokenKind::Semi) {
      ++p;
      continue;
    }
    p = Stmt(p, e);
  }
}

auto GoLikeRewriter::Stmt(int p, int end) -> int {
  switch (Kind(p)) {
    case TokenKind::Var:
      return VarDecl(p, end);
    case TokenKind::If:
      return IfStmt(p, end);
    case TokenKind::For:
      return ForStmt(p, end);
    case TokenKind::Return:
    case TokenKind::Break:
    case TokenKind::Continue: {
      int s = FindStmtEnd(p, end);
      if (Kind(p) != TokenKind::Return && s != p + 1) {
        Diagnose(p + 1, "labels are not supported");
      }
      if (Kind(p) == TokenKind::Return &&
          FindTopLevel(p + 1, s, TokenKind::Comma) >= 0) {
        Diagnose(p, "multiple results are not supported yet");
      }
      EmitCopy(p);
      CopyExpr(p + 1, s, true);
      EmitSym(TokenKind::Semi, s - 1, false);
      return SkipSemi(s, end);
    }
    case TokenKind::OpenCurlyBrace: {
      // Carbon has no bare block statement, so `{ ... }` becomes
      // `if (true) { ... }` to get the same scope.
      EmitSym(TokenKind::If, p, true);
      EmitSym(TokenKind::OpenParen, p, true);
      EmitSym(TokenKind::True, p, false);
      EmitSym(TokenKind::CloseParen, p, false);
      return SkipSemi(Block(p), end);
    }
    default: {
      int s = FindStmtEnd(p, end);
      if (Kind(p) == TokenKind::Identifier) {
        llvm::StringRef text = IdentText(p);
        if (text == "switch" || text == "select" || text == "defer" ||
            text == "goto" || text == "fallthrough") {
          Diagnose(p, llvm::formatv("`{0}` is not supported yet", text).str());
          return SkipSemi(s, end);
        }
      }
      SimpleStmt(p, s);
      return SkipSemi(s, end);
    }
  }
}

auto GoLikeRewriter::SimpleStmt(int b, int e) -> void {
  if (b >= e) {
    return;
  }
  int define = FindTopLevel(b, e, TokenKind::ColonEqual);
  if (define >= 0) {
    // `x := e` declares a variable with the type of `e`.
    if (define != b + 1 || Kind(b) != TokenKind::Identifier) {
      Diagnose(b, "`:=` with more than one name is not supported yet");
    }
    EmitSym(TokenKind::Var, b, true);
    EmitCopy(b, true);
    EmitSym(TokenKind::Colon, define, false);
    EmitInferredType(define + 1, e);
    EmitSym(TokenKind::Equal, define, true);
    CopyExpr(define + 1, e, true);
    EmitSym(TokenKind::Semi, e - 1, false);
    return;
  }
  if (FindTopLevel(b, e, TokenKind::Comma) >= 0) {
    Diagnose(b, "assignment to more than one variable is not supported yet");
  }
  if (Kind(e - 1).IsOneOf({TokenKind::PlusPlus, TokenKind::MinusMinus})) {
    // Go's `x++` statement is Carbon's `++x`.
    EmitCopy(e - 1, true);
    CopyExpr(b, e - 1, false);
    EmitSym(TokenKind::Semi, e - 1, false);
    return;
  }
  CopyExpr(b, e, true);
  EmitSym(TokenKind::Semi, e - 1, false);
}

auto GoLikeRewriter::VarDecl(int p, int end) -> int {
  int s = FindStmtEnd(p, end);
  if (Kind(p + 1) == TokenKind::OpenParen) {
    Diagnose(p + 1, "grouped `var` declarations are not supported yet");
    return SkipSemi(s, end);
  }
  // Names: `a, b, c`.
  llvm::SmallVector<int> names;
  int i = p + 1;
  while (i < s && Kind(i) == TokenKind::Identifier) {
    names.push_back(i);
    ++i;
    if (i < s && Kind(i) == TokenKind::Comma) {
      ++i;
    } else {
      break;
    }
  }
  if (names.empty()) {
    Diagnose(p, "expected a variable name");
    return SkipSemi(s, end);
  }
  int eq = FindTopLevel(i, s, TokenKind::Equal);
  int tb = i;
  int te = eq >= 0 ? eq : s;
  if (tb == te && eq < 0) {
    Diagnose(p, "variable needs a type or an initializer");
    return SkipSemi(s, end);
  }
  if (eq >= 0 && names.size() > 1) {
    Diagnose(p, "initializing more than one variable is not supported yet");
  }
  for (int name : names) {
    EmitCopy(p, true);
    EmitCopy(name, true);
    EmitSym(TokenKind::Colon, name, false);
    if (tb < te) {
      CopyExpr(tb, te, true);
    } else {
      EmitInferredType(eq + 1, s);
    }
    if (eq >= 0) {
      EmitCopy(eq, true);
      CopyExpr(eq + 1, s, true);
    } else if (IsZeroableType(tb, te)) {
      // Go's zero value. Carbon would otherwise leave the variable unformed.
      EmitSym(TokenKind::Equal, name, true);
      if (Kind(tb) == TokenKind::Bool) {
        EmitSym(TokenKind::False, name, true);
      } else {
        EmitZero(name);
      }
    }
    EmitSym(TokenKind::Semi, s - 1, false);
  }
  return SkipSemi(s, end);
}

auto GoLikeRewriter::IfStmt(int p, int end) -> int {
  int lb = FindBlockStart(p + 1, end);
  if (lb < 0) {
    Diagnose(p, "expected `{` after `if` condition");
    return SkipSemi(FindStmtEnd(p, end), end);
  }
  int init_end = FindTopLevel(p + 1, lb, TokenKind::Semi);
  int cond_b = p + 1;
  if (init_end >= 0) {
    // `if init; cond { ... }` scopes `init` to the `if`.
    EmitSym(TokenKind::If, p, true);
    EmitSym(TokenKind::OpenParen, p, true);
    EmitSym(TokenKind::True, p, false);
    EmitSym(TokenKind::CloseParen, p, false);
    EmitSym(TokenKind::OpenCurlyBrace, p, true);
    SimpleStmt(p + 1, init_end);
    cond_b = init_end + 1;
  }
  EmitCopy(p, true);
  EmitSym(TokenKind::OpenParen, cond_b, true);
  CopyExpr(cond_b, lb, false);
  EmitSym(TokenKind::CloseParen, lb - 1, false);
  int next = Block(lb);
  if (next < end && Kind(next) == TokenKind::Else) {
    EmitCopy(next, true);
    if (Kind(next + 1) == TokenKind::If) {
      // The nested `if` consumes any trailing semicolon itself.
      next = IfStmt(next + 1, end);
    } else if (Kind(next + 1) == TokenKind::OpenCurlyBrace) {
      next = Block(next + 1);
    } else {
      Diagnose(next + 1, "expected `if` or `{` after `else`");
      next = FindStmtEnd(next, end);
    }
  }
  if (init_end >= 0) {
    EmitSym(TokenKind::CloseCurlyBrace, next - 1, false);
  }
  return SkipSemi(next, end);
}

auto GoLikeRewriter::ForStmt(int p, int end) -> int {
  int lb = FindBlockStart(p + 1, end);
  if (lb < 0) {
    Diagnose(p, "expected `{` after `for` clause");
    return SkipSemi(FindStmtEnd(p, end), end);
  }
  int rb = match_[lb];
  for (int i = p + 1; i < lb; ++i) {
    if (IsIdent(i, "range")) {
      Diagnose(i, "`range` loops are not supported yet");
      return SkipSemi(rb + 1, end);
    }
  }

  int s1 = FindTopLevel(p + 1, lb, TokenKind::Semi);
  if (s1 < 0) {
    // `for {` or `for cond {`.
    EmitSym(TokenKind::While, p, true);
    EmitSym(TokenKind::OpenParen, p, true);
    if (p + 1 == lb) {
      EmitSym(TokenKind::True, p, false);
    } else {
      CopyExpr(p + 1, lb, false);
    }
    EmitSym(TokenKind::CloseParen, lb - 1, false);
    return SkipSemi(Block(lb), end);
  }

  int s2 = FindTopLevel(s1 + 1, lb, TokenKind::Semi);
  if (s2 < 0) {
    Diagnose(s1, "expected `for init; cond; post`");
    return SkipSemi(rb + 1, end);
  }

  // `for init; cond; post { body }` becomes
  //
  //   if (true) {
  //     init;
  //     while (cond) { body post; }
  //   }
  //
  // When the body contains `continue`, `post` must still run, so it moves to
  // the top of the loop, guarded by a first-iteration flag:
  //
  //   if (true) {
  //     init;
  //     var first: bool = true;
  //     while (true) {
  //       if (first) { first = false; } else { post; }
  //       if (not (cond)) { break; }
  //       body
  //     }
  //   }
  bool has_continue = false;
  for (int i = lb + 1; i < rb; ++i) {
    has_continue |= Kind(i) == TokenKind::Continue;
  }

  EmitSym(TokenKind::If, p, true);
  EmitSym(TokenKind::OpenParen, p, true);
  EmitSym(TokenKind::True, p, false);
  EmitSym(TokenKind::CloseParen, p, false);
  EmitSym(TokenKind::OpenCurlyBrace, p, true);
  SimpleStmt(p + 1, s1);

  if (!has_continue) {
    EmitSym(TokenKind::While, p, true);
    EmitSym(TokenKind::OpenParen, s1, true);
    if (s1 + 1 == s2) {
      EmitSym(TokenKind::True, s1, false);
    } else {
      CopyExpr(s1 + 1, s2, false);
    }
    EmitSym(TokenKind::CloseParen, s2, false);
    Block(lb, s2 + 1, lb);
  } else {
    std::string flag =
        llvm::formatv("golike_for_first_{0}", next_temp_++).str();
    EmitSym(TokenKind::Var, p, true);
    EmitIdent(flag, p, true);
    EmitSym(TokenKind::Colon, p, false);
    EmitSym(TokenKind::Bool, p, true);
    EmitSym(TokenKind::Equal, p, true);
    EmitSym(TokenKind::True, p, true);
    EmitSym(TokenKind::Semi, p, false);

    EmitSym(TokenKind::While, p, true);
    EmitSym(TokenKind::OpenParen, p, true);
    EmitSym(TokenKind::True, p, false);
    EmitSym(TokenKind::CloseParen, p, false);
    EmitSym(TokenKind::OpenCurlyBrace, lb, true);

    EmitSym(TokenKind::If, s2, true);
    EmitSym(TokenKind::OpenParen, s2, true);
    EmitIdent(flag, s2, false);
    EmitSym(TokenKind::CloseParen, s2, false);
    EmitSym(TokenKind::OpenCurlyBrace, s2, true);
    EmitIdent(flag, s2, true);
    EmitSym(TokenKind::Equal, s2, true);
    EmitSym(TokenKind::False, s2, true);
    EmitSym(TokenKind::Semi, s2, false);
    EmitSym(TokenKind::CloseCurlyBrace, s2, true);
    EmitSym(TokenKind::Else, s2, true);
    EmitSym(TokenKind::OpenCurlyBrace, s2, true);
    SimpleStmt(s2 + 1, lb);
    EmitSym(TokenKind::CloseCurlyBrace, s2, true);

    if (s1 + 1 < s2) {
      EmitSym(TokenKind::If, s1, true);
      EmitSym(TokenKind::OpenParen, s1, true);
      EmitSym(TokenKind::Not, s1, false);
      EmitSym(TokenKind::OpenParen, s1, true);
      CopyExpr(s1 + 1, s2, false);
      EmitSym(TokenKind::CloseParen, s2, false);
      EmitSym(TokenKind::CloseParen, s2, false);
      EmitSym(TokenKind::OpenCurlyBrace, s2, true);
      EmitSym(TokenKind::Break, s2, true);
      EmitSym(TokenKind::Semi, s2, false);
      EmitSym(TokenKind::CloseCurlyBrace, s2, true);
    }

    StmtList(lb + 1, rb);
    EmitCopy(rb, true);
  }
  EmitSym(TokenKind::CloseCurlyBrace, rb, true);
  return SkipSemi(rb + 1, end);
}

// ---------------------------------------------------------------------------
// Expressions
// ---------------------------------------------------------------------------

auto GoLikeRewriter::CopyExpr(int b, int e, std::optional<bool> first_space)
    -> void {
  for (int i = b; i < e;) {
    std::optional<bool> space = i == b ? first_space : std::nullopt;
    if (IsTypeToken(Kind(i)) && i + 1 < e &&
        Kind(i + 1) == TokenKind::OpenParen) {
      // Go's conversion `T(x)` is Carbon's `((x) as T)`.
      int rp = match_[i + 1];
      EmitSym(TokenKind::OpenParen, i, space.value_or(
                                           toks_[i].info.has_leading_space()));
      EmitCopy(i + 1, false);
      CopyExpr(i + 2, rp, false);
      EmitCopy(rp, false);
      EmitSym(TokenKind::As, rp, true);
      EmitCopy(i, true);
      EmitSym(TokenKind::CloseParen, rp, false);
      i = rp + 1;
      continue;
    }
    if (Kind(i) == TokenKind::Fn) {
      Diagnose(i, "function literals are not supported yet");
    }
    EmitCopy(i, space);
    ++i;
  }
}

auto GoLikeRewriter::EmitInferredType(int b, int e) -> void {
  // Go's untyped constants default to `int` and `float64`; Carbon's literals
  // have compile-time-only types, so a constant initializer gets an explicit
  // type. Everything else uses the type of the initializer.
  bool has_int = false;
  bool has_real = false;
  bool constant = true;
  for (int i = b; i < e; ++i) {
    TokenKind kind = Kind(i);
    if (kind == TokenKind::IntLiteral) {
      has_int = true;
    } else if (kind == TokenKind::RealLiteral) {
      has_real = true;
    } else if (!kind.IsOneOf({TokenKind::Plus, TokenKind::Minus,
                              TokenKind::Star, TokenKind::Slash,
                              TokenKind::Percent, TokenKind::OpenParen,
                              TokenKind::CloseParen})) {
      constant = false;
    }
  }
  if (constant && has_real) {
    EmitIntType(TokenKind::FloatTypeLiteral, 64, b);
  } else if (constant && has_int) {
    EmitIntType(TokenKind::IntTypeLiteral, 64, b);
  } else if (e == b + 1 && Kind(b) == TokenKind::StringLiteral) {
    EmitSym(TokenKind::Str, b, true);
  } else if (e == b + 1 && Kind(b).IsOneOf({TokenKind::True, TokenKind::False})) {
    EmitSym(TokenKind::Bool, b, true);
  } else if (IsTypeToken(Kind(b)) && b + 1 < e &&
             Kind(b + 1) == TokenKind::OpenParen && match_[b + 1] == e - 1) {
    EmitCopy(b, true);
  } else {
    // Carbon's checker doesn't implement `auto` yet. `typeof` doesn't evaluate
    // its operand, so repeating the initializer there is free.
    EmitSym(TokenKind::TypeOf, b, true);
    EmitSym(TokenKind::OpenParen, b, false);
    CopyExpr(b, e, false);
    EmitSym(TokenKind::CloseParen, e - 1, false);
  }
}

auto GoLikeRewriter::IsZeroableType(int b, int e) const -> bool {
  return e == b + 1 &&
         (Kind(b).is_sized_type_literal() || Kind(b) == TokenKind::Bool);
}

auto RewriteGoLikeTokens(
    TokenizedBuffer& buffer,
    llvm::function_ref<auto(TokenIndex, llvm::StringRef)->void> diagnose)
    -> void {
  GoLikeRewriter(buffer, diagnose).Run();
}

}  // namespace Carbon::Lex
