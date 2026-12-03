// Part of the Carbon Language project, under the Apache License v2.0 with LLVM
// Exceptions. See /LICENSE for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "toolchain/parse/golike.h"

#include <optional>
#include <string>

#include "llvm/ADT/ArrayRef.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/STLFunctionalExtras.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/ADT/StringMap.h"
#include "llvm/ADT/StringSet.h"
#include "llvm/Support/FormatVariadic.h"
#include "toolchain/lex/token_kind.h"
#include "toolchain/parse/handle.h"

namespace Carbon::Parse {

namespace {

using Lex::TokenIndex;
using Lex::TokenKind;

// A half-open range of tokens.
struct TokenRange {
  TokenIndex begin = TokenIndex::None;
  TokenIndex end = TokenIndex::None;

  auto empty() const -> bool { return begin == end; }
};

// A field of a struct declared in the file.
struct Field {
  TokenIndex name;
  TokenRange type;
};

// A parameter of a function type or literal. A `*T` parameter stays a
// pointer: Carbon can't yet override a C++ virtual function that takes a C++
// class by reference.
struct FuncParam {
  TokenIndex name = TokenIndex::None;
  TokenRange type;
};

// A variable a function literal captures (DESIGN.md U3), stored in field
// `c<index>` of the literal's class: a pointer to the variable, or a copy for
// a variable that can't be borrowed (a value parameter, or a variable declared
// in a loop body, which Go makes per-iteration).
struct Capture {
  std::string name;
  bool by_value;
};

class GoLikeParser {
 public:
  explicit GoLikeParser(Context& context) : context_(context) {}

  auto File() -> void;

  // Expression hooks; see golike.h. Each parses at the current position.
  // `T{...}` at `type`; with `open`, the `{` of a literal whose type is
  // elided, as in `[]T{{1, 2}}`.
  auto CompositeLiteral(TokenIndex type = TokenIndex::None,
                        TokenIndex open = TokenIndex::None) -> void;
  auto TypePrimary() -> bool;
  auto SliceExpr() -> void;
  // Returns whether `name` is a variable captured by the function literal
  // whose body is being parsed.
  static auto IsCaptured(llvm::StringRef name) -> bool {
    return captures_.contains(name);
  }
  // Adds the expression for the captured variable `name`.
  auto CapturedName(llvm::StringRef name, TokenIndex anchor) -> void;

 private:
  // --- Tokens ---------------------------------------------------------------

  auto tokens() -> Lex::TokenizedBuffer& { return context_.tokens(); }
  auto Pos() -> TokenIndex { return *context_.position(); }
  auto Kind() -> TokenKind { return context_.PositionKind(); }
  auto KindAt(TokenIndex t) -> TokenKind { return tokens().GetKind(t); }
  auto Next(TokenIndex t) -> TokenIndex { return TokenIndex(t.index + 1); }
  auto Prev(TokenIndex t) -> TokenIndex { return TokenIndex(t.index - 1); }
  auto MoveTo(TokenIndex t) -> void {
    context_.position() = Lex::TokenIterator(t);
  }
  auto Consume() -> TokenIndex { return context_.Consume(); }
  auto Text(TokenIndex t) -> llvm::StringRef { return tokens().GetTokenText(t); }
  auto IsIdent(TokenIndex t, llvm::StringRef text) -> bool {
    return KindAt(t) == TokenKind::Identifier && Text(t) == text;
  }
  auto Match(TokenIndex open) -> TokenIndex {
    return tokens().GetMatchedClosingToken(open);
  }

  // Tokens the source doesn't spell out, for nodes that need one.
  auto Fresh(TokenKind kind, TokenIndex anchor) -> TokenIndex {
    return tokens().AddGoLikeFixedToken(kind, anchor);
  }
  auto FreshIdent(llvm::StringRef name, TokenIndex anchor) -> TokenIndex {
    return tokens().AddGoLikeIdentifier(name, anchor);
  }
  auto FreshTemp(TokenIndex anchor) -> TokenIndex {
    return FreshIdent(llvm::formatv("golike_tmp{0}", next_temp_++).str(),
                      anchor);
  }

  // Skips a bracketed group starting at `t`, or one token.
  auto Skip(TokenIndex t) -> TokenIndex {
    return KindAt(t).is_opening_symbol() ? Next(Match(t)) : Next(t);
  }
  // Finds the first token of kind `kind` at bracket depth zero in `range`, or
  // `range.end`.
  auto FindTopLevel(TokenRange range, TokenKind kind) -> TokenIndex;
  // Splits `range` at top-level commas.
  auto SplitCommas(TokenRange range) -> llvm::SmallVector<TokenRange>;
  // Finds the end of the statement starting at `t`: a `;` or `}` at depth
  // zero, or the end of the file.
  auto FindStatementEnd(TokenIndex t) -> TokenIndex;
  // Finds the `{` that starts the block of an `if` or `for` header.
  auto FindBlockStart(TokenIndex t) -> TokenIndex;

  // Consumes a `;` if present. Returns the token to use for a node that would
  // own the `;` in Carbon: the `;` if there is one, otherwise the previous
  // token.
  auto ConsumeSemi() -> TokenIndex;

  // --- Nodes ----------------------------------------------------------------

  // Adds a node. Once an error was diagnosed in the current declaration,
  // nodes are marked as having an error so that tree verification accepts
  // their malformed children.
  auto Add(NodeKind kind, TokenIndex token) -> void {
    context_.AddNode(kind, token, has_error_);
  }

  auto Diagnose(TokenIndex token, llvm::StringRef message) -> void;

  // Parses an expression at the current position by running the expression
  // state machine to completion.
  auto Expr(PrecedenceGroup precedence = PrecedenceGroup::ForTopLevelExpr())
      -> void;
  // Parses the expression in `range` and moves back to where it was.
  auto ExprAt(TokenRange range) -> void;
  // Parses a Go type at the current position. See `golike.h` for the forms.
  auto Type() -> void;
  // Parses the type in `range` and moves back to where it was.
  auto TypeAt(TokenRange range) -> void;
  // Runs a state to completion.
  auto RunState(StateKind kind) -> void;

  // Adds `name` as an expression.
  auto NameExpr(TokenIndex name) -> void {
    Add(NodeKind::IdentifierNameExpr, name);
  }
  // Adds `.name` after an expression.
  auto MemberAccess(llvm::StringRef name, TokenIndex anchor) -> void {
    Add(NodeKind::IdentifierNameNotBeforeSignature, FreshIdent(name, anchor));
    Add(NodeKind::MemberAccessExpr, Fresh(TokenKind::Period, anchor));
  }
  // Adds the call of the expression before it, with `args` parsed from source.
  auto CallWith(llvm::ArrayRef<TokenRange> args, TokenIndex anchor) -> void;
  // Adds element `index` of a multiple-value expression before it.
  auto TupleElement(int index, TokenIndex anchor) -> void {
    Add(NodeKind::GoTupleElement, tokens().AddGoLikeIntLiteral(index, anchor));
  }

  // --- Declarations ---------------------------------------------------------

  auto Decl() -> void;
  auto SkipInvalidDecl() -> void;
  // Records the structs declared in the file, for composite literals.
  auto FindStructs() -> void;

  struct Receiver {
    TokenIndex name = TokenIndex::None;
    // The `*` of a pointer receiver.
    TokenIndex star = TokenIndex::None;
    TokenIndex type = TokenIndex::None;
    TokenIndex close_paren = TokenIndex::None;
  };
  // Parses `func`. With `as_method_decl`, only the signature of a method is
  // parsed, as the declaration of the method inside its struct.
  auto Func(bool as_method_decl) -> void;
  auto GenericParams() -> void;
  auto Params(const Receiver& receiver) -> void;
  auto Result() -> void;
  auto TypeDecl() -> void;
  auto StructBody(TokenIndex type_name) -> void;
  // Adds `impl as Core.Copy` to a struct, copying field by field.
  auto StructCopy(TokenIndex type_name) -> void;
  // Adds `fn golike_new_T(a: A, ...) -> T { return {.a = a, ...}; }` after a
  // struct, which composite literals call.
  auto StructConstructor(TokenIndex type_name) -> void;
  // Declares a variable for each name in `names`.
  auto Vars(TokenIndex introducer, llvm::ArrayRef<TokenIndex> names,
            TokenRange type, TokenIndex equal, TokenRange init, bool is_field)
      -> void;
  // Declares one variable whose initializer is already parsed by `init`, with
  // the type `typeof(init)`.
  template <typename InitFn>
  auto VarFrom(TokenIndex name, InitFn init) -> void;
  auto VarDecl() -> void;
  // One `names [type] [= init]` of a `var`, ending at the end of the line or
  // at `group_end`.
  auto VarSpec(TokenIndex var, TokenIndex group_end) -> void;

  // --- Statements -----------------------------------------------------------

  auto Block() -> void;
  auto StatementList() -> void;
  auto Statement() -> void;
  // Parses a simple statement ending at `end`, which isn't consumed.
  auto SimpleStatement(TokenIndex end) -> void;
  // `a, b := ...` and `a, b = ...`.
  auto MultiAssign(llvm::ArrayRef<TokenRange> lhs, TokenIndex op,
                   TokenRange rhs, bool define) -> void;
  auto Return() -> void;
  auto Switch() -> void;
  // Parses the statements in `range` as a block.
  auto CaseBody(TokenRange range, TokenIndex anchor) -> void;
  auto If() -> void;
  auto For() -> void;
  auto RangeFor(TokenIndex for_token, TokenRange header, TokenIndex range,
                TokenIndex block) -> void;

  // --- Function types and literals ------------------------------------------

  // Returns the end of the type starting at `t`.
  auto SkipType(TokenIndex t) -> TokenIndex;
  // The parameters of a function type or literal in `range`.
  auto FuncParams(TokenRange range) -> llvm::SmallVector<FuncParam>;
  // Adds the runtime type of a function value: `Func(R, A...)`, `Proc(A...)`
  // or `Proc0`. Returns the name of its constructor.
  auto FuncBase(llvm::ArrayRef<FuncParam> params, TokenRange result,
                TokenIndex anchor) -> llvm::StringRef;
  // Parses a function type `func(A...) R` at the current position.
  auto FuncType() -> void;
  // Adds the classes of the function literals in `range` before the statement
  // they're in.
  auto HoistClosures(TokenRange range) -> void;
  // Adds the class of the function literal at `fn`:
  //
  //   class golike_closureN {
  //     extend base: Func(R, A...);
  //     var c0: typeof(x)*;  // or typeof(x) for a copy
  //     fn Make(c0: typeof(x)*) -> Self { return {.base = ..., .c0 = c0}; }
  //     override fn call(self, a: A) -> R { body }
  //   }
  //
  // The literal itself becomes `golike_closureN.Make(&x)`.
  auto Hoist(TokenIndex fn) -> void;
  // The variables the tokens in `[fn, body_close)` use from the enclosing
  // function.
  auto FindCaptures(TokenIndex fn, TokenIndex body_close)
      -> llvm::SmallVector<Capture>;
  // Adds a class for a function value, as `Hoist` describes, whose `call`
  // body `parse_body` parses. Returns the name of the class.
  auto ClosureClass(TokenIndex anchor, llvm::ArrayRef<FuncParam> params,
                    TokenRange result, llvm::ArrayRef<Capture> captures,
                    TokenIndex body, TokenIndex body_close,
                    llvm::function_ref<auto()->void> parse_body) -> TokenIndex;
  auto Defer() -> void;
  // Adds `typeof(x)` or `typeof(x)*` for a capture.
  auto CaptureType(const Capture& capture, TokenIndex anchor) -> void;

  // Go's block scopes, holding the names declared in each, for `a, b := ...`
  // where `a` is already declared in the same block (an assignment to it), and
  // for the variables a function literal captures.
  struct VarInfo {
    // Whether a function literal must copy it rather than borrow it.
    bool by_value;
  };
  auto PushScope() -> void { scopes_.emplace_back(); }
  auto PopScope() -> void { scopes_.pop_back(); }
  auto Declare(TokenIndex name, bool by_value = false) -> void {
    if (!scopes_.empty()) {
      scopes_.back()[Text(name)] = {.by_value = by_value || loop_depth_ > 0};
    }
  }
  auto IsDeclaredInBlock(TokenIndex name) -> bool {
    return !scopes_.empty() && scopes_.back().contains(Text(name));
  }
  auto LookupLocal(llvm::StringRef name) -> const VarInfo* {
    for (auto& scope : llvm::reverse(scopes_)) {
      auto it = scope.find(name);
      if (it != scope.end()) {
        return &it->second;
      }
    }
    return nullptr;
  }

  Context& context_;
  bool has_error_ = false;
  llvm::SmallVector<llvm::StringMap<VarInfo>> scopes_;
  // The number of loop bodies around the current position in this function.
  int loop_depth_ = 0;
  // The parameters `Params` saw, with whether each is a value binding.
  llvm::SmallVector<std::pair<TokenIndex, bool>> params_;
  // The receiver of the method being parsed, and whether it's a value.
  static inline thread_local std::string receiver_name_;
  static inline thread_local bool receiver_by_value_ = false;
  // The variables captured by the function literal being parsed, by name.
  struct CaptureField {
    std::string field;
    bool by_value;
  };
  static inline thread_local llvm::StringMap<CaptureField> captures_;
  // The function literals already hoisted, by the index of their `func`.
  struct ClosureInfo {
    TokenIndex name = TokenIndex::None;
    llvm::SmallVector<Capture> captures;
    TokenIndex body_close = TokenIndex::None;
  };
  static inline thread_local llvm::DenseMap<int32_t, ClosureInfo> closures_;
  static inline thread_local int next_closure_ = 0;
  // Shared by all parsers of a file, so that temporaries get distinct names.
  static inline thread_local int next_temp_ = 0;
  // The structs declared in the file, by name.
  static inline thread_local llvm::StringMap<llvm::SmallVector<Field>> structs_;
};

}  // namespace

auto GoLikeParser::FindTopLevel(TokenRange range, TokenKind kind)
    -> TokenIndex {
  for (TokenIndex t = range.begin; t < range.end; t = Skip(t)) {
    if (KindAt(t) == kind) {
      return t;
    }
  }
  return range.end;
}

auto GoLikeParser::SplitCommas(TokenRange range)
    -> llvm::SmallVector<TokenRange> {
  llvm::SmallVector<TokenRange> parts;
  if (range.empty()) {
    return parts;
  }
  TokenIndex b = range.begin;
  while (true) {
    TokenIndex comma = FindTopLevel({.begin = b, .end = range.end},
                                    TokenKind::Comma);
    parts.push_back({.begin = b, .end = comma});
    if (comma == range.end) {
      break;
    }
    b = Next(comma);
  }
  return parts;
}

auto GoLikeParser::FindStatementEnd(TokenIndex t) -> TokenIndex {
  while (!KindAt(t).IsOneOf({TokenKind::Semi, TokenKind::CloseCurlyBrace,
                             TokenKind::FileEnd})) {
    t = Skip(t);
  }
  return t;
}

auto GoLikeParser::FindBlockStart(TokenIndex t) -> TokenIndex {
  TokenIndex start = t;
  while (!KindAt(t).IsOneOf({TokenKind::OpenCurlyBrace,
                             TokenKind::CloseCurlyBrace, TokenKind::FileEnd})) {
    // A slice or map literal, `[]T{...}` or `map[K]V{...}`: its `{` isn't the
    // block. A `[` starts a type where an operand can start.
    bool starts_type =
        (KindAt(t) == TokenKind::OpenSquareBracket &&
         (t == start || IsIdent(Prev(t), "range") ||
          !KindAt(Prev(t)).IsOneOf(
              {TokenKind::Identifier, TokenKind::CloseParen,
               TokenKind::CloseSquareBracket, TokenKind::CloseCurlyBrace,
               TokenKind::StringLiteral}))) ||
        (IsIdent(t, "map") && KindAt(Next(t)) == TokenKind::OpenSquareBracket);
    if (starts_type) {
      TokenIndex after = SkipType(t);
      if (KindAt(after) == TokenKind::OpenCurlyBrace) {
        t = Skip(after);
        continue;
      }
    }
    if (KindAt(t) == TokenKind::OpenParen ||
        KindAt(t) == TokenKind::OpenSquareBracket) {
      t = Skip(t);
    } else {
      t = Next(t);
    }
  }
  return t;
}

auto GoLikeParser::ConsumeSemi() -> TokenIndex {
  if (Kind() == TokenKind::Semi) {
    return Consume();
  }
  return Prev(Pos());
}

auto GoLikeParser::Diagnose(TokenIndex token, llvm::StringRef message)
    -> void {
  CARBON_DIAGNOSTIC(GoLikeParseUnsupported, Error,
                    "Go-style syntax not supported by this prototype: {0}",
                    std::string);
  context_.emitter().Emit(token, GoLikeParseUnsupported, message.str());
  has_error_ = true;
}

auto GoLikeParser::RunState(StateKind kind) -> void {
  // The sentinel catches errors propagated by `ReturnErrorOnState`.
  context_.PushState(StateKind::GoLikeSentinel);
  auto depth = context_.state_stack().size();
  context_.PushState(kind);
  while (context_.state_stack().size() > depth) {
    DispatchState(context_);
  }
  if (context_.PopState().has_error) {
    has_error_ = true;
  }
}

auto GoLikeParser::Expr(PrecedenceGroup precedence) -> void {
  context_.PushState(StateKind::GoLikeSentinel);
  auto depth = context_.state_stack().size();
  context_.PushStateForExpr(precedence);
  while (context_.state_stack().size() > depth) {
    DispatchState(context_);
  }
  if (context_.PopState().has_error) {
    has_error_ = true;
  }
}

auto GoLikeParser::ExprAt(TokenRange range) -> void {
  TokenIndex saved = Pos();
  TokenIndex outer_stop = context_.golike_expr_stop();
  context_.golike_expr_stop() = range.end;
  MoveTo(range.begin);
  Expr();
  context_.golike_expr_stop() = outer_stop;
  if (Pos() != range.end && !has_error_) {
    Diagnose(Pos(), "unexpected tokens after expression");
  }
  MoveTo(saved);
}

auto GoLikeParser::TypeAt(TokenRange range) -> void {
  TokenIndex saved = Pos();
  MoveTo(range.begin);
  Type();
  if (Pos() != range.end && !has_error_) {
    Diagnose(Pos(), "unexpected tokens after type");
  }
  MoveTo(saved);
}

auto GoLikeParser::CallWith(llvm::ArrayRef<TokenRange> args, TokenIndex anchor)
    -> void {
  Add(NodeKind::CallExprStart, Fresh(TokenKind::OpenParen, anchor));
  bool first = true;
  for (auto arg : args) {
    if (!first) {
      Add(NodeKind::TupleLiteralComma, Fresh(TokenKind::Comma, anchor));
    }
    first = false;
    ExprAt(arg);
  }
  Add(NodeKind::CallExpr, Fresh(TokenKind::CloseParen, anchor));
}

// Types: `T`, `pkg.T`, `G[T]`, `[]T`, `[]const T`, `map[K]V`, `*T`,
// `(T, U)`, and the type literals.
auto GoLikeParser::Type() -> void {
  switch (Kind()) {
    case TokenKind::OpenSquareBracket: {
      TokenIndex open = Consume();
      if (Kind() != TokenKind::CloseSquareBracket) {
        Diagnose(open, "array types are not supported yet; use `Vec[T]`");
        MoveTo(Next(Match(open)));
        Type();
        return;
      }
      TokenIndex close = Consume();
      bool is_view = false;
      if (Kind() == TokenKind::Const) {
        Consume();
        is_view = true;
      }
      Type();
      Add(is_view ? NodeKind::GoViewType : NodeKind::GoSliceType, close);
      return;
    }
    case TokenKind::Star: {
      // `*T` is Carbon's `T*`, and `*const T` is `const T*`.
      TokenIndex star = Consume();
      if (Kind() == TokenKind::Const) {
        TokenIndex const_token = Consume();
        Type();
        Add(NodeKind::PrefixOperatorConst, const_token);
      } else {
        Type();
      }
      Add(NodeKind::PostfixOperatorStar, star);
      return;
    }
    case TokenKind::Fn:
      FuncType();
      return;
    case TokenKind::Const: {
      TokenIndex const_token = Consume();
      Type();
      Add(NodeKind::PrefixOperatorConst, const_token);
      return;
    }
    case TokenKind::OpenParen: {
      // A result list `(T, U)`.
      TokenIndex open = Consume();
      TokenIndex close = Match(open);
      Add(NodeKind::TupleLiteralStart, open);
      bool first = true;
      for (auto part : SplitCommas({.begin = Pos(), .end = close})) {
        if (!first) {
          Add(NodeKind::TupleLiteralComma, Prev(part.begin));
        }
        first = false;
        TypeAt(part);
      }
      MoveTo(close);
      Add(NodeKind::TupleLiteral, Consume());
      return;
    }
    case TokenKind::IntTypeLiteral:
      Add(NodeKind::IntTypeLiteral, Consume());
      return;
    case TokenKind::UnsignedIntTypeLiteral:
      Add(NodeKind::UnsignedIntTypeLiteral, Consume());
      return;
    case TokenKind::FloatTypeLiteral:
      Add(NodeKind::FloatTypeLiteral, Consume());
      return;
    case TokenKind::Bool:
      Add(NodeKind::BoolTypeLiteral, Consume());
      return;
    case TokenKind::Identifier: {
      if (IsIdent(Pos(), "map") &&
          context_.PositionIs(TokenKind::OpenSquareBracket,
                              Lookahead::NextToken)) {
        TokenIndex map = Consume();
        TokenIndex open = Consume();
        Type();
        MoveTo(Next(Match(open)));
        Type();
        Add(NodeKind::GoMapType, map);
        return;
      }
      NameExpr(Consume());
      while (Kind() == TokenKind::Period &&
             context_.PositionIs(TokenKind::Identifier, Lookahead::NextToken)) {
        TokenIndex period = Consume();
        Add(NodeKind::IdentifierNameNotBeforeSignature, Consume());
        Add(NodeKind::MemberAccessExpr, period);
      }
      if (Kind() == TokenKind::OpenSquareBracket) {
        // A generic type `G[T]`.
        TokenIndex open = Consume();
        TokenIndex close = Match(open);
        Add(NodeKind::IndexExprStart, open);
        auto args = SplitCommas({.begin = Pos(), .end = close});
        if (args.size() != 1) {
          Diagnose(open, "generic types take one type argument for now");
        }
        if (!args.empty()) {
          TypeAt(args.front());
        }
        MoveTo(close);
        Add(NodeKind::IndexExpr, Consume());
      }
      return;
    }
    default:
      Diagnose(Pos(), "expected a type");
      context_.AddInvalidParse(Pos());
      return;
  }
}

// ---------------------------------------------------------------------------
// Declarations
// ---------------------------------------------------------------------------

auto GoLikeParser::File() -> void {
  next_temp_ = 0;
  next_closure_ = 0;
  structs_.clear();
  closures_.clear();
  captures_.clear();
  receiver_name_.clear();
  FindStructs();
  while (Kind() != TokenKind::FileEnd) {
    has_error_ = false;
    Decl();
  }
}

auto GoLikeParser::FindStructs() -> void {
  for (TokenIndex t(0); t.index < tokens().size() &&
                        KindAt(t) != TokenKind::FileEnd;
       t = Next(t)) {
    if (KindAt(t) != TokenKind::Type ||
        KindAt(Next(t)) != TokenKind::Identifier ||
        !IsIdent(Next(Next(t)), "struct") ||
        KindAt(Next(Next(Next(t)))) != TokenKind::OpenCurlyBrace) {
      continue;
    }
    TokenIndex open = Next(Next(Next(t)));
    TokenIndex close = Match(open);
    auto& fields = structs_[Text(Next(t))];
    for (TokenIndex f = Next(open); f < close;) {
      if (KindAt(f) == TokenKind::Semi) {
        f = Next(f);
        continue;
      }
      TokenIndex end = f;
      while (end < close && KindAt(end) != TokenKind::Semi) {
        end = Skip(end);
      }
      llvm::SmallVector<TokenIndex> names;
      TokenIndex n = f;
      while (n < end && KindAt(n) == TokenKind::Identifier) {
        names.push_back(n);
        n = Next(n);
        if (n < end && KindAt(n) == TokenKind::Comma) {
          n = Next(n);
        } else {
          break;
        }
      }
      for (TokenIndex name : names) {
        fields.push_back({.name = name, .type = {.begin = n, .end = end}});
      }
      f = end;
    }
  }
}

auto GoLikeParser::Decl() -> void {
  switch (Kind()) {
    case TokenKind::Semi:
      context_.AddLeafNode(NodeKind::EmptyDecl, Consume());
      return;
    case TokenKind::Package:
    case TokenKind::Import:
      // The token rewrite has already turned these into Carbon syntax.
      RunState(StateKind::DeclAsRegular);
      return;
    case TokenKind::Fn:
      Func(/*as_method_decl=*/false);
      return;
    case TokenKind::Var:
    case TokenKind::Const:
      VarDecl();
      return;
    case TokenKind::Type:
      TypeDecl();
      return;
    default:
      Diagnose(Pos(),
               "only `package`, `import`, `func`, `var`, `const` and `type` "
               "declarations are supported at file scope");
      SkipInvalidDecl();
      return;
  }
}

auto GoLikeParser::SkipInvalidDecl() -> void {
  TokenIndex start = Pos();
  TokenIndex end = FindStatementEnd(start);
  if (KindAt(end) == TokenKind::CloseCurlyBrace) {
    // A stray `}` at file scope.
    end = Next(end);
  }
  context_.AddNode(NodeKind::InvalidParseStart, start, /*has_error=*/true);
  MoveTo(end);
  TokenIndex last = KindAt(end) == TokenKind::Semi ? Consume() : Prev(end);
  context_.AddNode(NodeKind::InvalidParseSubtree, last, /*has_error=*/true);
}

auto GoLikeParser::Func(bool as_method_decl) -> void {
  TokenIndex func = Consume();
  Add(NodeKind::FunctionIntroducer, func);

  Receiver receiver;
  if (Kind() == TokenKind::OpenParen) {
    // A method: `func (p *T) Name(...)`.
    TokenIndex open = Consume();
    receiver.close_paren = Match(open);
    if (Kind() == TokenKind::Identifier) {
      receiver.name = Consume();
    }
    if (Kind() == TokenKind::Star) {
      receiver.star = Consume();
    }
    if (Kind() == TokenKind::Identifier && Next(Pos()) == receiver.close_paren &&
        receiver.name.has_value()) {
      receiver.type = Consume();
    } else {
      Diagnose(open, "expected a receiver `(name T)` or `(name *T)`");
    }
    MoveTo(Next(receiver.close_paren));
    if (!as_method_decl && receiver.type.has_value()) {
      // Outside the struct, the method is defined as `T.Name`.
      Add(NodeKind::IdentifierNameNotBeforeSignature, receiver.type);
      Add(NodeKind::IdentifierNameQualifierWithoutParams, receiver.close_paren);
    }
  }

  if (Kind() != TokenKind::Identifier) {
    Diagnose(Pos(), "expected a function name");
    SkipInvalidDecl();
    return;
  }
  Add(NodeKind::IdentifierNameMaybeBeforeSignature, Consume());

  if (Kind() == TokenKind::OpenSquareBracket) {
    GenericParams();
  }
  if (Kind() != TokenKind::OpenParen) {
    Diagnose(Pos(), "expected `(`");
    SkipInvalidDecl();
    return;
  }
  Params(receiver);
  auto params = params_;

  // `with s from h` says what the result borrows (DESIGN.md U1). The borrow
  // checker that would use it doesn't exist yet.
  auto skip_with = [&] {
    if (IsIdent(Pos(), "with")) {
      MoveTo(FindBlockStart(Pos()));
    }
  };
  skip_with();
  if (!Kind().IsOneOf({TokenKind::OpenCurlyBrace, TokenKind::Semi,
                       TokenKind::FileEnd})) {
    Result();
  }
  skip_with();

  if (as_method_decl) {
    Add(NodeKind::FunctionDecl, Prev(Pos()));
    return;
  }

  if (Kind() != TokenKind::OpenCurlyBrace) {
    Add(NodeKind::FunctionDecl, ConsumeSemi());
    return;
  }

  context_.AddFunctionDefinitionStart(Consume(), has_error_);
  IdentifierId outer_receiver = context_.golike_receiver();
  context_.set_golike_receiver(receiver.name.has_value()
                                   ? tokens().GetIdentifier(receiver.name)
                                   : IdentifierId::None);
  std::string outer_receiver_name = receiver_name_;
  bool outer_receiver_by_value = receiver_by_value_;
  receiver_name_ =
      receiver.name.has_value() ? Text(receiver.name).str() : std::string();
  receiver_by_value_ = !receiver.star.has_value();
  PushScope();
  for (auto [name, by_value] : params) {
    Declare(name, by_value);
  }
  StatementList();
  PopScope();
  receiver_name_ = outer_receiver_name;
  receiver_by_value_ = outer_receiver_by_value;
  context_.set_golike_receiver(outer_receiver);
  context_.AddFunctionDefinition(Consume(), has_error_);
  ConsumeSemi();
}

auto GoLikeParser::GenericParams() -> void {
  // `[T C, U any]` is `[template T: type, template U: type]`. Constraints
  // aren't checked: the function is checked when it's instantiated, like a C++
  // template.
  TokenIndex open = Consume();
  TokenIndex close = Match(open);
  Add(NodeKind::ImplicitParamListStart, open);
  bool first = true;
  for (auto part : SplitCommas({.begin = Pos(), .end = close})) {
    if (KindAt(part.begin) != TokenKind::Identifier) {
      Diagnose(part.begin, "expected a type parameter name");
      continue;
    }
    if (!first) {
      Add(NodeKind::PatternListComma, Prev(part.begin));
    }
    first = false;
    TokenIndex name = part.begin;
    Add(NodeKind::IdentifierNameNotBeforeSignature, name);
    Add(NodeKind::TemplateBindingName, Fresh(TokenKind::Template, name));
    TokenIndex colon = Fresh(TokenKind::Colon, name);
    Add(NodeKind::CompileTimeBindingPatternTypeStart, colon);
    Add(NodeKind::TypeTypeLiteral, Fresh(TokenKind::Type, name));
    Add(NodeKind::CompileTimeBindingPattern, colon);
  }
  MoveTo(close);
  Add(NodeKind::ImplicitParamList, Consume());
}

auto GoLikeParser::Params(const Receiver& receiver) -> void {
  TokenIndex open = Consume();
  TokenIndex close = Match(open);
  Add(NodeKind::ExplicitParamListStart, open);

  params_.clear();
  bool need_comma = false;
  if (receiver.type.has_value()) {
    // The receiver becomes `self`, or `ref self` for a pointer receiver.
    // Uses of its name in the body are parsed as `self`.
    Add(NodeKind::SelfValueName, receiver.name);
    if (receiver.star.has_value()) {
      Add(NodeKind::RefBindingName, receiver.star);
    }
    Add(NodeKind::SelfBindingPattern, receiver.name);
    need_comma = true;
  }

  struct Entry {
    TokenRange range;
    // The `var` consumption marker (DESIGN.md D8).
    TokenIndex var = TokenIndex::None;
    TokenIndex name = TokenIndex::None;
    TokenRange type = {.begin = TokenIndex::None, .end = TokenIndex::None};
  };
  llvm::SmallVector<Entry> entries;
  for (auto part : SplitCommas({.begin = Next(open), .end = close})) {
    Entry entry = {.range = part};
    TokenIndex t = part.begin;
    if (KindAt(t) == TokenKind::Var) {
      entry.var = t;
      t = Next(t);
    }
    if (KindAt(t) == TokenKind::Identifier) {
      entry.name = t;
      if (Next(t) < part.end) {
        entry.type = {.begin = Next(t), .end = part.end};
      }
    } else {
      Diagnose(t, "parameters must be named");
    }
    entries.push_back(entry);
  }

  // In `a, b int`, `a` takes its type from the next entry that has one.
  TokenRange type = {.begin = TokenIndex::None, .end = TokenIndex::None};
  for (auto& entry : llvm::reverse(entries)) {
    if (entry.type.begin.has_value()) {
      type = entry.type;
    } else if (type.begin.has_value()) {
      entry.type = type;
    } else if (entry.name.has_value()) {
      Diagnose(entry.name, "parameter is missing a type");
    }
  }

  for (const auto& entry : entries) {
    if (!entry.name.has_value() || !entry.type.begin.has_value()) {
      continue;
    }
    if (need_comma) {
      Add(NodeKind::PatternListComma, Prev(entry.range.begin));
    }
    need_comma = true;
    Add(NodeKind::IdentifierNameNotBeforeSignature, entry.name);
    TokenRange param_type = entry.type;
    bool is_ref = KindAt(param_type.begin) == TokenKind::Star;
    if (is_ref) {
      // `p *T` borrows a `T` it may modify (DESIGN.md D5): Carbon's
      // `ref p: T`. The caller writes `&x`, which is parsed as `ref x`.
      Add(NodeKind::RefBindingName, param_type.begin);
      param_type.begin = Next(param_type.begin);
    }
    params_.push_back({entry.name, !is_ref && !entry.var.has_value()});
    Add(NodeKind::BindingPatternTypeStart, entry.name);
    TypeAt(param_type);
    if (entry.var.has_value() && !is_ref) {
      Add(NodeKind::VarBindingPattern, entry.name);
      Add(NodeKind::VariablePattern, entry.var);
    } else {
      Add(NodeKind::LetBindingPattern, entry.name);
    }
  }
  MoveTo(close);
  Add(NodeKind::ExplicitParamList, Consume());
}

auto GoLikeParser::Result() -> void {
  TokenIndex result = Pos();
  if (Kind() == TokenKind::OpenParen) {
    TokenIndex close = Match(result);
    auto parts = SplitCommas({.begin = Next(result), .end = close});
    if (parts.size() == 1) {
      // `(T)` is just `T`.
      TypeAt(parts.front());
      MoveTo(Next(close));
      Add(NodeKind::ReturnType, result);
      return;
    }
    for (auto part : parts) {
      if (Next(part.begin) < part.end &&
          KindAt(part.begin) == TokenKind::Identifier &&
          KindAt(Next(part.begin)) != TokenKind::Period &&
          KindAt(Next(part.begin)) != TokenKind::OpenSquareBracket) {
        Diagnose(part.begin, "named results are not supported yet");
      }
    }
  }
  Type();
  Add(NodeKind::ReturnType, result);
}

auto GoLikeParser::TypeDecl() -> void {
  TokenIndex type = Consume();
  if (Kind() == TokenKind::OpenParen) {
    Diagnose(Pos(), "grouped `type` declarations are not supported yet");
    MoveTo(type);
    SkipInvalidDecl();
    return;
  }
  if (Kind() != TokenKind::Identifier) {
    Diagnose(Pos(), "expected a type name");
    MoveTo(type);
    SkipInvalidDecl();
    return;
  }
  TokenIndex name = Pos();
  if (KindAt(Next(name)) == TokenKind::Equal) {
    // `type A = T` is `alias A = T`.
    Add(NodeKind::AliasIntroducer, Fresh(TokenKind::Alias, type));
    Add(NodeKind::IdentifierNameNotBeforeSignature, Consume());
    Add(NodeKind::AliasInitializer, Consume());
    Type();
    Add(NodeKind::Alias, ConsumeSemi());
    return;
  }
  if (KindAt(Next(name)) == TokenKind::Interface &&
      KindAt(Next(Next(name))) == TokenKind::OpenCurlyBrace) {
    // A constraint such as `interface { ~int | ~float64 }` is only used by
    // generic functions, which don't check constraints yet.
    TokenIndex open = Next(Next(name));
    TokenIndex close = Match(open);
    bool is_constraint = false;
    for (TokenIndex t = open; t < close; t = Next(t)) {
      is_constraint |= KindAt(t).IsOneOf({TokenKind::Pipe, TokenKind::Tilde});
    }
    if (is_constraint) {
      MoveTo(Next(close));
      context_.AddLeafNode(NodeKind::EmptyDecl, ConsumeSemi());
      return;
    }
    Diagnose(Next(name), "interfaces are not supported yet");
    MoveTo(type);
    SkipInvalidDecl();
    return;
  }
  if (!IsIdent(Next(name), "struct") ||
      KindAt(Next(Next(name))) != TokenKind::OpenCurlyBrace) {
    Diagnose(Next(name), "only `struct` types are supported yet");
    MoveTo(type);
    SkipInvalidDecl();
    return;
  }
  // `type T struct { ... }` is a Carbon class.
  Add(NodeKind::ClassIntroducer, type);
  Add(NodeKind::IdentifierNameNotBeforeSignature, Consume());
  Consume();  // `struct`
  Add(NodeKind::ClassDefinitionStart, Consume());
  StructBody(name);
  Add(NodeKind::ClassDefinition, Consume());
  StructConstructor(name);
  ConsumeSemi();
}

auto GoLikeParser::StructConstructor(TokenIndex type_name) -> void {
  // Carbon builds invalid SemIR when a struct literal is converted to a value
  // of a class that has a field of C++ class type, but initializing a return
  // value from it works. So composite literals call this function.
  TokenIndex a = type_name;
  const auto& fields = structs_[Text(type_name)];
  Add(NodeKind::FunctionIntroducer, Fresh(TokenKind::Fn, a));
  Add(NodeKind::IdentifierNameMaybeBeforeSignature,
      FreshIdent(("golike_new_" + Text(type_name)).str(), a));
  Add(NodeKind::ExplicitParamListStart, Fresh(TokenKind::OpenParen, a));
  bool first = true;
  for (const auto& field : fields) {
    if (!first) {
      Add(NodeKind::PatternListComma, Fresh(TokenKind::Comma, a));
    }
    first = false;
    Add(NodeKind::IdentifierNameNotBeforeSignature, field.name);
    Add(NodeKind::BindingPatternTypeStart, field.name);
    TypeAt(field.type);
    Add(NodeKind::LetBindingPattern, field.name);
  }
  Add(NodeKind::ExplicitParamList, Fresh(TokenKind::CloseParen, a));
  NameExpr(type_name);
  Add(NodeKind::ReturnType, Fresh(TokenKind::MinusGreater, a));
  context_.AddFunctionDefinitionStart(Fresh(TokenKind::OpenCurlyBrace, a),
                                      has_error_);
  Add(NodeKind::ReturnStatementStart, Fresh(TokenKind::Return, a));
  Add(NodeKind::StructLiteralStart, Fresh(TokenKind::OpenCurlyBrace, a));
  first = true;
  for (const auto& field : fields) {
    if (!first) {
      Add(NodeKind::StructLiteralComma, Fresh(TokenKind::Comma, a));
    }
    first = false;
    Add(NodeKind::IdentifierNameNotBeforeSignature, field.name);
    Add(NodeKind::StructFieldDesignator, field.name);
    NameExpr(field.name);
    Add(NodeKind::StructLiteralField, field.name);
  }
  Add(NodeKind::StructLiteral, Fresh(TokenKind::CloseCurlyBrace, a));
  Add(NodeKind::ReturnStatement, Fresh(TokenKind::Semi, a));
  context_.AddFunctionDefinition(Fresh(TokenKind::CloseCurlyBrace, a),
                                 has_error_);
}

auto GoLikeParser::StructBody(TokenIndex type_name) -> void {
  // Fields: `a, b T` per line.
  while (!Kind().IsOneOf({TokenKind::CloseCurlyBrace, TokenKind::FileEnd})) {
    if (Kind() == TokenKind::Semi) {
      Consume();
      continue;
    }
    TokenIndex end = FindStatementEnd(Pos());
    llvm::SmallVector<TokenIndex> names;
    while (Kind() == TokenKind::Identifier) {
      names.push_back(Consume());
      if (Kind() != TokenKind::Comma) {
        break;
      }
      Consume();
    }
    if (names.empty() || Pos() == end) {
      Diagnose(Pos(), "expected `name Type` in a struct");
      MoveTo(end);
      continue;
    }
    Vars(names.front(), names, {.begin = Pos(), .end = end},
         TokenIndex::None, {.begin = end, .end = end}, /*is_field=*/true);
    MoveTo(end);
  }

  TokenIndex saved = Pos();
  StructCopy(type_name);

  // Carbon declares methods inside the class. Go declares them anywhere at
  // file scope, so find them and parse each signature here as a declaration.
  // The definitions later in the file are out-of-line definitions.
  llvm::StringRef type_text = Text(type_name);
  for (TokenIndex t(0); t.index < tokens().size() &&
                        KindAt(t) != TokenKind::FileEnd;
       t = Next(t)) {
    if (KindAt(t) != TokenKind::Fn ||
        KindAt(Next(t)) != TokenKind::OpenParen) {
      continue;
    }
    TokenIndex close = Match(Next(t));
    // A method declaration starts a line, and its name follows the receiver;
    // anything else is a function type or literal.
    bool starts_decl = t.index == 0 || KindAt(Prev(t)) == TokenKind::Semi;
    if (!starts_decl || !IsIdent(Prev(close), type_text) ||
        KindAt(Next(close)) != TokenKind::Identifier) {
      continue;
    }
    MoveTo(t);
    bool outer_error = has_error_;
    Func(/*as_method_decl=*/true);
    has_error_ = outer_error;
  }
  MoveTo(saved);
}

auto GoLikeParser::StructCopy(TokenIndex type_name) -> void {
  // Go copies structs by value. Carbon classes aren't copyable unless they
  // implement `Core.Copy`, so add:
  //
  //   impl as Core.Copy { fn Op(self) -> Self { return {.a = self.a, ...}; } }
  //
  // A field of a C++ type such as `Vec` is copied by its copy constructor.
  // TODO: DESIGN.md wants structs with owning fields to be move-only.
  TokenIndex a = type_name;
  Add(NodeKind::ImplIntroducer, Fresh(TokenKind::Impl, a));
  Add(NodeKind::ImplDefaultSelfAs, Fresh(TokenKind::As, a));
  Add(NodeKind::CoreNameExpr, Fresh(TokenKind::Core, a));
  Add(NodeKind::IdentifierNameNotBeforeSignature, FreshIdent("Copy", a));
  Add(NodeKind::MemberAccessExpr, Fresh(TokenKind::Period, a));
  Add(NodeKind::ImplDefinitionStart, Fresh(TokenKind::OpenCurlyBrace, a));
  // The function body must be checked after the class is complete, as a
  // deferred definition. The parser decides that from the state stack, so put
  // the states of an `impl` body there; they're never dispatched.
  context_.PushState(StateKind::DeclDefinitionFinishAsImpl);
  context_.PushState(StateKind::DeclScopeLoopAsRegular);

  Add(NodeKind::FunctionIntroducer, Fresh(TokenKind::Fn, a));
  Add(NodeKind::IdentifierNameMaybeBeforeSignature, FreshIdent("Op", a));
  Add(NodeKind::ExplicitParamListStart, Fresh(TokenKind::OpenParen, a));
  TokenIndex self = Fresh(TokenKind::SelfValueIdentifier, a);
  Add(NodeKind::SelfValueName, self);
  Add(NodeKind::SelfBindingPattern, self);
  Add(NodeKind::ExplicitParamList, Fresh(TokenKind::CloseParen, a));
  Add(NodeKind::SelfTypeNameExpr, Fresh(TokenKind::SelfTypeIdentifier, a));
  Add(NodeKind::ReturnType, Fresh(TokenKind::MinusGreater, a));
  context_.AddFunctionDefinitionStart(Fresh(TokenKind::OpenCurlyBrace, a),
                                      has_error_);
  Add(NodeKind::ReturnStatementStart, Fresh(TokenKind::Return, a));
  Add(NodeKind::StructLiteralStart, Fresh(TokenKind::OpenCurlyBrace, a));
  bool first = true;
  for (const auto& field : structs_[Text(type_name)]) {
    if (!first) {
      Add(NodeKind::StructLiteralComma, Fresh(TokenKind::Comma, a));
    }
    first = false;
    Add(NodeKind::IdentifierNameNotBeforeSignature, field.name);
    Add(NodeKind::StructFieldDesignator, field.name);
    Add(NodeKind::SelfValueNameExpr, Fresh(TokenKind::SelfValueIdentifier, a));
    Add(NodeKind::IdentifierNameNotBeforeSignature, field.name);
    Add(NodeKind::MemberAccessExpr, Fresh(TokenKind::Period, a));
    Add(NodeKind::StructLiteralField, field.name);
  }
  Add(NodeKind::StructLiteral, Fresh(TokenKind::CloseCurlyBrace, a));
  Add(NodeKind::ReturnStatement, Fresh(TokenKind::Semi, a));
  context_.AddFunctionDefinition(Fresh(TokenKind::CloseCurlyBrace, a),
                                 has_error_);
  context_.PopAndDiscardState();
  context_.PopAndDiscardState();
  Add(NodeKind::ImplDefinition, Fresh(TokenKind::CloseCurlyBrace, a));
}

template <typename InitFn>
auto GoLikeParser::VarFrom(TokenIndex name, InitFn init) -> void {
  Declare(name);
  Add(NodeKind::VariableIntroducer, name);
  Add(NodeKind::IdentifierNameNotBeforeSignature, name);
  Add(NodeKind::BindingPatternTypeStart, name);
  Add(NodeKind::TypeOfExprKeyword, name);
  Add(NodeKind::TypeOfExprOpenParen, name);
  init();
  Add(NodeKind::TypeOfExpr, name);
  Add(NodeKind::VarBindingPattern, name);
  Add(NodeKind::VariablePattern, name);
  Add(NodeKind::VariableInitializer, name);
  init();
  Add(NodeKind::VariableDecl, name);
}

auto GoLikeParser::Vars(TokenIndex introducer, llvm::ArrayRef<TokenIndex> names,
                        TokenRange type, TokenIndex equal, TokenRange init,
                        bool is_field) -> void {
  if (equal.has_value() && names.size() > 1) {
    Diagnose(names[1], "initializing more than one variable is not supported "
                       "yet");
  }
  for (TokenIndex name : names) {
    if (!is_field) {
      Declare(name);
    }
    Add(NodeKind::VariableIntroducer, introducer);
    Add(NodeKind::IdentifierNameNotBeforeSignature, name);
    Add(NodeKind::BindingPatternTypeStart, name);
    if (!type.empty()) {
      TypeAt(type);
    } else {
      // `typeof(init)`, with Go's default types for constants applied by the
      // checker.
      Add(NodeKind::TypeOfExprKeyword, name);
      Add(NodeKind::TypeOfExprOpenParen, init.begin);
      ExprAt(init);
      Add(NodeKind::TypeOfExpr, Prev(init.end));
    }
    Add(NodeKind::VarBindingPattern, name);
    Add(NodeKind::VariablePattern, introducer);
    if (equal.has_value()) {
      Add(NodeKind::VariableInitializer, equal);
      ExprAt(init);
    }
    // A variable without an initializer gets Go's zero value from the
    // checker. Fields have no initializer.
    Add(NodeKind::VariableDecl,
        is_field || !init.end.has_value() ? Prev(type.end) : Prev(init.end));
  }
}

auto GoLikeParser::VarDecl() -> void {
  TokenIndex var = Consume();
  if (Kind() == TokenKind::OpenParen) {
    // `var ( a = 1; b int )`: one declaration per line.
    TokenIndex open = Consume();
    TokenIndex close = Match(open);
    while (Pos() < close) {
      if (Kind() == TokenKind::Semi) {
        Consume();
        continue;
      }
      VarSpec(var, close);
    }
    MoveTo(Next(close));
    ConsumeSemi();
    return;
  }
  VarSpec(var, TokenIndex::None);
  ConsumeSemi();
}

auto GoLikeParser::VarSpec(TokenIndex var, TokenIndex group_end) -> void {
  TokenIndex end = FindStatementEnd(Pos());
  if (group_end.has_value() && end > group_end) {
    end = group_end;
  }
  llvm::SmallVector<TokenIndex> names;
  while (Kind() == TokenKind::Identifier) {
    names.push_back(Consume());
    if (Kind() != TokenKind::Comma) {
      break;
    }
    Consume();
  }
  if (names.empty()) {
    Diagnose(Pos(), "expected a variable name");
    context_.AddInvalidParse(var);
    MoveTo(end);
    return;
  }
  TokenIndex equal = FindTopLevel({.begin = Pos(), .end = end}, TokenKind::Equal);
  TokenRange type = {.begin = Pos(), .end = equal};
  TokenRange init = {.begin = equal, .end = equal};
  if (equal != end) {
    init = {.begin = Next(equal), .end = end};
  } else {
    equal = TokenIndex::None;
  }
  if (type.empty() && !equal.has_value()) {
    Diagnose(var, "variable needs a type or an initializer");
  }
  // `const` is a variable too, for now.
  Vars(var, names, type, equal, init, /*is_field=*/false);
  MoveTo(end);
}

// ---------------------------------------------------------------------------
// Statements
// ---------------------------------------------------------------------------

auto GoLikeParser::Block() -> void {
  if (Kind() != TokenKind::OpenCurlyBrace) {
    Diagnose(Pos(), "expected `{`");
    return;
  }
  Add(NodeKind::CodeBlockStart, Consume());
  PushScope();
  StatementList();
  PopScope();
  Add(NodeKind::CodeBlock, Consume());
}

auto GoLikeParser::StatementList() -> void {
  while (!Kind().IsOneOf({TokenKind::CloseCurlyBrace, TokenKind::FileEnd})) {
    if (Kind() == TokenKind::Semi) {
      Consume();
      continue;
    }
    Statement();
  }
}

auto GoLikeParser::Statement() -> void {
  // Function literals in the statement become classes declared before it.
  {
    TokenIndex scan_end = TokenIndex::None;
    if (Kind().IsOneOf({TokenKind::If, TokenKind::For}) ||
        IsIdent(Pos(), "switch")) {
      scan_end = FindBlockStart(Pos());
    } else if (Kind() == TokenKind::OpenCurlyBrace) {
      scan_end = Pos();
    } else {
      scan_end = FindStatementEnd(Pos());
    }
    HoistClosures({.begin = Pos(), .end = scan_end});
  }
  if (IsIdent(Pos(), "switch")) {
    Switch();
    return;
  }
  if (IsIdent(Pos(), "defer")) {
    Defer();
    return;
  }
  switch (Kind()) {
    case TokenKind::Var:
    case TokenKind::Const:
      VarDecl();
      return;
    case TokenKind::If:
      If();
      return;
    case TokenKind::For:
      For();
      return;
    case TokenKind::Return:
      Return();
      return;
    case TokenKind::Break:
    case TokenKind::Continue: {
      bool is_break = Kind() == TokenKind::Break;
      Add(is_break ? NodeKind::BreakStatementStart
                   : NodeKind::ContinueStatementStart,
          Consume());
      if (!Kind().IsOneOf({TokenKind::Semi, TokenKind::CloseCurlyBrace})) {
        Diagnose(Pos(), "labels are not supported");
        MoveTo(FindStatementEnd(Pos()));
      }
      Add(is_break ? NodeKind::BreakStatement : NodeKind::ContinueStatement,
          ConsumeSemi());
      return;
    }
    case TokenKind::OpenCurlyBrace: {
      // A block statement: a new scope.
      Add(NodeKind::GoScopeStart, Consume());
      PushScope();
      StatementList();
      PopScope();
      Add(NodeKind::GoScope, Consume());
      ConsumeSemi();
      return;
    }
    case TokenKind::Fn:
    case TokenKind::Type: {
      Diagnose(Pos(), llvm::formatv("`{0}` statements are not supported yet",
                                    Text(Pos()))
                          .str());
      context_.AddInvalidParse(Pos());
      MoveTo(FindStatementEnd(Next(Pos())));
      ConsumeSemi();
      return;
    }
    default: {
      for (llvm::StringRef keyword :
           {"select", "goto", "fallthrough"}) {
        if (IsIdent(Pos(), keyword)) {
          Diagnose(Pos(),
                   llvm::formatv("`{0}` is not supported yet", keyword).str());
          context_.AddInvalidParse(Pos());
          TokenIndex end = FindStatementEnd(Next(Pos()));
          // Skip a block such as the body of a `switch`.
          for (TokenIndex t = Pos(); t < end; t = Skip(t)) {
            if (KindAt(t) == TokenKind::OpenCurlyBrace) {
              end = FindStatementEnd(Skip(t));
            }
          }
          MoveTo(end);
          ConsumeSemi();
          return;
        }
      }
      TokenIndex end = FindStatementEnd(Pos());
      SimpleStatement(end);
      MoveTo(end);
      ConsumeSemi();
      return;
    }
  }
}

auto GoLikeParser::SimpleStatement(TokenIndex end) -> void {
  TokenIndex start = Pos();
  TokenRange all = {.begin = start, .end = end};
  TokenIndex define = FindTopLevel(all, TokenKind::ColonEqual);
  TokenIndex assign = FindTopLevel(all, TokenKind::Equal);
  TokenIndex op = define != end ? define : assign;
  auto lhs = SplitCommas({.begin = start, .end = op});
  if (op != end && lhs.size() > 1) {
    MultiAssign(lhs, op, {.begin = Next(op), .end = end}, define != end);
    MoveTo(end);
    return;
  }
  if (define != end) {
    // `x := e` declares a variable with the type of `e`.
    if (KindAt(start) != TokenKind::Identifier || Next(start) != define) {
      Diagnose(start, "expected a name before `:=`");
    }
    Vars(start, {start}, {.begin = define, .end = define}, define,
         {.begin = Next(define), .end = end}, /*is_field=*/false);
    MoveTo(end);
    return;
  }
  Expr(PrecedenceGroup::ForExprStatement());
  if (Kind().IsOneOf({TokenKind::PlusPlus, TokenKind::MinusMinus})) {
    // Go's `x++` statement is Carbon's `++x`. The operand comes first in the
    // tree either way.
    bool is_inc = Kind() == TokenKind::PlusPlus;
    Add(is_inc ? NodeKind::PrefixOperatorPlusPlus
               : NodeKind::PrefixOperatorMinusMinus,
        Consume());
  }
  if (Pos() != end && !has_error_) {
    Diagnose(Pos(), "expected end of statement");
  }
  Add(NodeKind::ExprStatement, Prev(end));
}

auto GoLikeParser::MultiAssign(llvm::ArrayRef<TokenRange> lhs, TokenIndex op,
                               TokenRange rhs, bool define) -> void {
  auto is_blank = [&](TokenRange r) {
    return Next(r.begin) == r.end && KindAt(r.begin) == TokenKind::Underscore;
  };
  // Assigns or declares `lhs[i]` from the value `value` adds.
  auto bind = [&](TokenRange target, auto value) {
    if (is_blank(target)) {
      return;
    }
    bool redeclared = define && Next(target.begin) == target.end &&
                      IsDeclaredInBlock(target.begin);
    if (define && !redeclared) {
      if (Next(target.begin) != target.end ||
          KindAt(target.begin) != TokenKind::Identifier) {
        Diagnose(target.begin, "expected a name before `:=`");
        return;
      }
      VarFrom(target.begin, value);
    } else {
      // An assignment, including to a name `:=` redeclares in the same block.
      ExprAt(target);
      value();
      Add(NodeKind::InfixOperatorEqual,
          KindAt(op) == TokenKind::Equal ? op : Fresh(TokenKind::Equal, op));
      Add(NodeKind::ExprStatement, op);
    }
  };

  auto values = SplitCommas(rhs);
  if (values.size() == lhs.size()) {
    // `a, b = b, a`: evaluate every value before assigning any.
    if (define) {
      for (auto [target, value] : llvm::zip(lhs, values)) {
        bind(target, [&, value] { ExprAt(value); });
      }
      return;
    }
    llvm::SmallVector<TokenIndex> temps;
    for (auto value : values) {
      TokenIndex temp = FreshTemp(value.begin);
      temps.push_back(temp);
      VarFrom(temp, [&, value] { ExprAt(value); });
    }
    for (auto [target, temp] : llvm::zip(lhs, temps)) {
      bind(target, [&, temp] { NameExpr(temp); });
    }
    return;
  }
  if (values.size() != 1) {
    Diagnose(op, "assignment count mismatch");
    return;
  }

  // One value with several results: a call, or `m[k]` with `ok`.
  TokenRange value = values.front();
  TokenIndex temp = FreshTemp(value.begin);
  bool is_lookup = false;
  if (lhs.size() == 2 && KindAt(Prev(value.end)) == TokenKind::CloseSquareBracket) {
    TokenIndex open = tokens().GetMatchedOpeningToken(Prev(value.end));
    is_lookup = open > value.begin;
    if (is_lookup) {
      // `v, ok := m[k]` is `m.lookup(k)`.
      VarFrom(temp, [&, value, open] {
        ExprAt({.begin = value.begin, .end = open});
        MemberAccess("lookup", open);
        CallWith({{.begin = Next(open), .end = Prev(value.end)}}, open);
      });
    }
  }
  if (!is_lookup) {
    VarFrom(temp, [&, value] { ExprAt(value); });
  }
  for (auto [index, target] : llvm::enumerate(lhs)) {
    bind(target, [&, index] {
      NameExpr(temp);
      TupleElement(index, temp);
    });
  }
}

auto GoLikeParser::Return() -> void {
  TokenIndex ret = Consume();
  Add(NodeKind::ReturnStatementStart, ret);
  TokenIndex end = FindStatementEnd(Pos());
  auto values = SplitCommas({.begin = Pos(), .end = end});
  if (values.size() == 1) {
    Expr();
  } else if (values.size() > 1) {
    // `return a, b` returns the tuple `(a, b)`.
    Add(NodeKind::TupleLiteralStart, Fresh(TokenKind::OpenParen, ret));
    bool first = true;
    for (auto value : values) {
      if (!first) {
        Add(NodeKind::TupleLiteralComma, Prev(value.begin));
      }
      first = false;
      ExprAt(value);
    }
    Add(NodeKind::TupleLiteral, Fresh(TokenKind::CloseParen, ret));
    MoveTo(end);
  }
  Add(NodeKind::ReturnStatement, ConsumeSemi());
}

auto GoLikeParser::If() -> void {
  TokenIndex if_token = Consume();
  TokenIndex block = FindBlockStart(Pos());
  TokenIndex init_end =
      FindTopLevel({.begin = Pos(), .end = block}, TokenKind::Semi);
  bool has_init = init_end != block;
  if (has_init) {
    // `if init; cond { ... }` scopes `init` to the `if`.
    Add(NodeKind::GoScopeStart, if_token);
    PushScope();
    SimpleStatement(init_end);
    MoveTo(Next(init_end));
  }
  Add(NodeKind::IfConditionStart, if_token);
  ++context_.golike_no_composite_literal();
  Expr();
  --context_.golike_no_composite_literal();
  Add(NodeKind::IfCondition, Prev(Pos()));
  MoveTo(block);
  Block();
  if (Kind() == TokenKind::Else) {
    Add(NodeKind::IfStatementElse, Consume());
    if (Kind() == TokenKind::If) {
      If();
    } else {
      Block();
    }
  }
  Add(NodeKind::IfStatement, if_token);
  if (has_init) {
    PopScope();
    Add(NodeKind::GoScope, Prev(Pos()));
  }
  ConsumeSemi();
}

auto GoLikeParser::For() -> void {
  TokenIndex for_token = Consume();
  TokenIndex block = FindBlockStart(Pos());
  TokenRange header = {.begin = Pos(), .end = block};
  for (TokenIndex t = header.begin; t < header.end; t = Skip(t)) {
    if (IsIdent(t, "range")) {
      RangeFor(for_token, header, t, block);
      return;
    }
  }
  Add(NodeKind::GoForStart, for_token);
  PushScope();

  // `for init; cond; post {` or `for cond {` or `for {`.
  TokenRange cond = header;
  TokenRange post = {.begin = block, .end = block};
  TokenIndex semi1 = FindTopLevel(header, TokenKind::Semi);
  if (semi1 != block) {
    TokenIndex semi2 =
        FindTopLevel({.begin = Next(semi1), .end = block}, TokenKind::Semi);
    if (semi2 == block) {
      Diagnose(semi1, "expected `for init; cond; post`");
      semi2 = semi1;
    }
    if (header.begin != semi1) {
      SimpleStatement(semi1);
    }
    cond = {.begin = Next(semi1), .end = semi2};
    post = {.begin = Next(semi2), .end = block};
  }

  Add(NodeKind::GoForConditionStart, cond.begin);
  if (!cond.empty()) {
    MoveTo(cond.begin);
    ++context_.golike_no_composite_literal();
    Expr();
    --context_.golike_no_composite_literal();
  }
  Add(NodeKind::GoForCondition, Prev(cond.end));

  MoveTo(block);
  ++loop_depth_;
  Block();
  --loop_depth_;
  TokenIndex after = Pos();

  Add(NodeKind::GoForPostStart, post.begin);
  if (!post.empty()) {
    MoveTo(post.begin);
    SimpleStatement(post.end);
    MoveTo(after);
  }
  Add(NodeKind::GoForStatement, Prev(after));
  PopScope();
  ConsumeSemi();
}

auto GoLikeParser::RangeFor(TokenIndex for_token, TokenRange header,
                            TokenIndex range, TokenIndex block) -> void {
  // `for k, v := range x { body }` is
  //
  //   {
  //     var i := 0
  //     for ; i < len(x); ++i { k := i; v := x[i]; body }
  //   }
  //
  // with `i` a fresh name. `x` is evaluated on each iteration; Go evaluates it
  // once.
  TokenRange names = {.begin = header.begin, .end = range};
  if (names.begin < names.end) {
    TokenIndex op = Prev(range);
    if (!KindAt(op).IsOneOf({TokenKind::ColonEqual, TokenKind::Equal})) {
      Diagnose(op, "expected `:=` before `range`");
    } else if (KindAt(op) == TokenKind::Equal) {
      Diagnose(op, "`range` assigning to existing variables is not supported "
                   "yet");
    }
    names.end = op;
  }
  auto vars = SplitCommas(names);
  TokenRange seq = {.begin = Next(range), .end = block};
  if (seq.empty()) {
    Diagnose(range, "expected an expression after `range`");
  }
  auto named = [&](size_t i) -> std::optional<TokenIndex> {
    if (i >= vars.size() || KindAt(vars[i].begin) == TokenKind::Underscore) {
      return std::nullopt;
    }
    return vars[i].begin;
  };

  TokenIndex index = FreshTemp(for_token);
  Add(NodeKind::GoScopeStart, for_token);
  PushScope();
  VarFrom(index, [&] {
    Add(NodeKind::IntLiteral, tokens().AddGoLikeIntLiteral(0, for_token));
  });

  Add(NodeKind::GoForStart, for_token);
  Add(NodeKind::GoForConditionStart, range);
  // `x {` must not be read as a composite literal.
  ++context_.golike_no_composite_literal();
  NameExpr(index);
  NameExpr(FreshIdent("len", range));
  CallWith({seq}, range);
  Add(NodeKind::InfixOperatorLess, Fresh(TokenKind::Less, range));
  Add(NodeKind::GoForCondition, range);

  MoveTo(block);
  Add(NodeKind::CodeBlockStart, Consume());
  PushScope();
  ++loop_depth_;
  if (auto k = named(0)) {
    VarFrom(*k, [&] { NameExpr(index); });
  }
  if (auto v = named(1)) {
    // `at(x, i).v` rather than `x[i]`: inside a generic function, Carbon can't
    // yet resolve a C++ `operator[]` on a type that depends on a parameter.
    VarFrom(*v, [&] {
      NameExpr(FreshIdent("at", *v));
      Add(NodeKind::CallExprStart, Fresh(TokenKind::OpenParen, *v));
      ExprAt(seq);
      Add(NodeKind::TupleLiteralComma, Fresh(TokenKind::Comma, *v));
      NameExpr(index);
      Add(NodeKind::CallExpr, Fresh(TokenKind::CloseParen, *v));
      // `at` returns the element in a struct: Carbon miscompiles a C++ call
      // returning a scalar of a type that depends on a template parameter.
      MemberAccess("v", *v);
    });
  }
  --context_.golike_no_composite_literal();
  StatementList();
  --loop_depth_;
  PopScope();
  TokenIndex close = Consume();
  Add(NodeKind::CodeBlock, close);

  Add(NodeKind::GoForPostStart, close);
  NameExpr(index);
  Add(NodeKind::PrefixOperatorPlusPlus, Fresh(TokenKind::PlusPlus, close));
  Add(NodeKind::ExprStatement, close);
  Add(NodeKind::GoForStatement, close);
  PopScope();
  Add(NodeKind::GoScope, close);
  ConsumeSemi();
}

// ---------------------------------------------------------------------------
// Expressions
// ---------------------------------------------------------------------------

auto GoLikeParser::CompositeLiteral(TokenIndex type, TokenIndex open)
    -> void {
  // `T{f: v, ...}` or `T{v, ...}` is a struct literal converted to `T`. For a
  // struct declared in this file, the fields are put in declaration order and
  // missing ones get their zero value. The literal comes first in the tree.
  if (!type.has_value()) {
    type = Pos();
  }
  if (!open.has_value()) {
    open = Next(type);
    if (KindAt(open) == TokenKind::OpenSquareBracket) {
      // `G[T]{}`.
      open = Next(Match(open));
    }
  }
  TokenIndex close = Match(open);
  int outer_no_composite = context_.golike_no_composite_literal();
  context_.golike_no_composite_literal() = 0;

  auto elements = SplitCommas({.begin = Next(open), .end = close});
  if (!elements.empty() && elements.back().empty()) {
    // A trailing comma.
    elements.pop_back();
  }
  auto it = structs_.find(Text(type));
  if (elements.empty() && it == structs_.end()) {
    // `T{}` of a type that isn't a struct declared here: its zero value.
    MoveTo(type);
    Type();
    Add(NodeKind::GoZeroValue, open);
  } else {
    // The value for each field, by name.
    llvm::StringMap<TokenRange> values;
    llvm::SmallVector<std::pair<TokenIndex, TokenRange>> written;
    bool positional = !elements.empty() &&
                      !(KindAt(elements.front().begin) == TokenKind::Identifier &&
                        KindAt(Next(elements.front().begin)) == TokenKind::Colon);
    for (auto [i, element] : llvm::enumerate(elements)) {
      if (positional) {
        if (it == structs_.end() || i >= it->second.size()) {
          Diagnose(element.begin, "too many values in composite literal");
          break;
        }
        written.push_back({it->second[i].name, element});
      } else if (KindAt(element.begin) == TokenKind::Identifier &&
                 KindAt(Next(element.begin)) == TokenKind::Colon) {
        written.push_back(
            {element.begin, {.begin = Next(Next(element.begin)),
                             .end = element.end}});
      } else {
        Diagnose(element.begin, "mixed positional and named fields");
        break;
      }
    }
    for (auto [name, range] : written) {
      values[Text(name)] = range;
    }

    if (it != structs_.end()) {
      // A struct declared here: call its constructor (`StructConstructor`)
      // with every field, in order.
      NameExpr(FreshIdent(("golike_new_" + Text(type)).str(), type));
      Add(NodeKind::CallExprStart, Fresh(TokenKind::OpenParen, open));
      bool first_arg = true;
      for (const auto& f : it->second) {
        if (!first_arg) {
          Add(NodeKind::TupleLiteralComma, Fresh(TokenKind::Comma, f.name));
        }
        first_arg = false;
        auto v = values.find(Text(f.name));
        if (v != values.end()) {
          ExprAt(v->second);
        } else {
          TypeAt(f.type);
          Add(NodeKind::GoZeroValue, f.name);
        }
      }
      Add(NodeKind::CallExpr, Fresh(TokenKind::CloseParen, close));
      MoveTo(Next(close));
      context_.golike_no_composite_literal() = outer_no_composite;
      return;
    }
    Add(NodeKind::StructLiteralStart, open);
    bool first = true;
    auto field = [&](TokenIndex name, auto value) {
      if (!first) {
        Add(NodeKind::StructLiteralComma, Fresh(TokenKind::Comma, name));
      }
      first = false;
      Add(NodeKind::IdentifierNameNotBeforeSignature, name);
      Add(NodeKind::StructFieldDesignator, name);
      value();
      Add(NodeKind::StructLiteralField, name);
    };
    if (it != structs_.end()) {
      for (const auto& f : it->second) {
        auto v = values.find(Text(f.name));
        if (v != values.end()) {
          field(f.name, [&] { ExprAt(v->second); });
        } else {
          field(f.name, [&] {
            TypeAt(f.type);
            Add(NodeKind::GoZeroValue, f.name);
          });
        }
      }
    } else {
      for (auto [name, range] : written) {
        field(name, [&] { ExprAt(range); });
      }
    }
    Add(NodeKind::StructLiteral, close);
    MoveTo(type);
    Type();
    Add(NodeKind::GoCompositeLiteral, open);
  }
  MoveTo(Next(close));
  context_.golike_no_composite_literal() = outer_no_composite;
}

auto GoLikeParser::TypePrimary() -> bool {
  TokenIndex start = Pos();
  if (Kind() == TokenKind::Fn) {
    // A function literal, already hoisted: `golike_closureN.Make(&x, ...)`.
    auto it = closures_.find(start.index);
    if (it == closures_.end()) {
      return false;
    }
    const auto& info = it->second;
    NameExpr(info.name);
    MemberAccess("Make", start);
    Add(NodeKind::CallExprStart, Fresh(TokenKind::OpenParen, start));
    bool first = true;
    for (const auto& capture : info.captures) {
      if (!first) {
        Add(NodeKind::TupleLiteralComma, Fresh(TokenKind::Comma, start));
      }
      first = false;
      CapturedName(capture.name, start);
      if (!capture.by_value) {
        Add(NodeKind::PrefixOperatorAmp, Fresh(TokenKind::Amp, start));
      }
    }
    Add(NodeKind::CallExpr, Fresh(TokenKind::CloseParen, start));
    MoveTo(Next(info.body_close));
    return true;
  }
  if (IsIdent(start, "make") &&
      context_.PositionIs(TokenKind::OpenParen, Lookahead::NextToken)) {
    // `make(T, args...)` is `T(args...)`: a conversion, which the checker
    // turns into construction.
    TokenIndex open = Next(start);
    TokenIndex close = Match(open);
    auto args = SplitCommas({.begin = Next(open), .end = close});
    if (args.empty()) {
      return false;
    }
    TypeAt(args.front());
    CallWith(llvm::ArrayRef(args).drop_front(), open);
    MoveTo(Next(close));
    return true;
  }
  bool is_slice_type = Kind() == TokenKind::OpenSquareBracket;
  bool is_map_type = IsIdent(start, "map") &&
                     context_.PositionIs(TokenKind::OpenSquareBracket,
                                         Lookahead::NextToken);
  if (!is_slice_type && !is_map_type) {
    return false;
  }
  int outer_no_composite = context_.golike_no_composite_literal();

  if (is_slice_type &&
      context_.PositionIs(TokenKind::PeriodPeriodPeriod, Lookahead::NextToken)) {
    // `[...]T{a, b}`, Go's array literal.
    TokenIndex open = Consume();
    MoveTo(Next(Match(open)));
    Add(NodeKind::GoArrayLiteralStart, open);
    Type();
    if (Kind() != TokenKind::OpenCurlyBrace) {
      Diagnose(Pos(), "expected `{` after array type");
      return true;
    }
    TokenIndex brace = Consume();
    TokenIndex close = Match(brace);
    context_.golike_no_composite_literal() = 0;
    for (auto element : SplitCommas({.begin = Pos(), .end = close})) {
      if (!element.empty()) {
        ExprAt(element);
      }
    }
    context_.golike_no_composite_literal() = outer_no_composite;
    MoveTo(close);
    Add(NodeKind::GoArrayLiteral, Consume());
    return true;
  }

  // `[]T{a, b}` or `map[K]V{k: v}` with elements. Unlike `T{`, these are
  // literals even in an `if` or `for` header, as in Go.
  TokenIndex type_end = SkipType(start);
  if (KindAt(type_end) == TokenKind::OpenCurlyBrace &&
      KindAt(Next(type_end)) != TokenKind::CloseCurlyBrace) {
    TokenIndex brace = type_end;
    TokenIndex close = Match(brace);
    auto elements = SplitCommas({.begin = Next(brace), .end = close});
    if (!elements.empty() && elements.back().empty()) {
      elements.pop_back();
    }
    context_.golike_no_composite_literal() = 0;
    // An element `{...}` has the element type elided.
    auto element = [&](TokenRange range, TokenRange element_type) {
      if (KindAt(range.begin) == TokenKind::OpenCurlyBrace &&
          Next(element_type.begin) == element_type.end &&
          KindAt(element_type.begin) == TokenKind::Identifier) {
        TokenIndex saved = Pos();
        CompositeLiteral(element_type.begin, range.begin);
        MoveTo(saved);
      } else {
        ExprAt(range);
      }
    };
    if (is_slice_type) {
      // A slice literal owns its elements: it's a `Vec[T]`.
      TokenIndex open = start;
      TokenRange element_type = {.begin = Next(Match(open)), .end = type_end};
      Add(NodeKind::GoArrayLiteralStart, open);
      TypeAt(element_type);
      for (auto e : elements) {
        element(e, element_type);
      }
      Add(NodeKind::GoArrayLiteral, close);
    } else {
      TokenIndex open = Next(start);
      TokenRange key_type = {.begin = Next(open), .end = Match(open)};
      TokenRange value_type = {.begin = Next(Match(open)), .end = type_end};
      Add(NodeKind::GoMapLiteralStart, start);
      TypeAt(key_type);
      TypeAt(value_type);
      for (auto e : elements) {
        TokenIndex colon = FindTopLevel(e, TokenKind::Colon);
        if (colon == e.end) {
          Diagnose(e.begin, "expected `key: value` in a map literal");
          continue;
        }
        element({.begin = e.begin, .end = colon}, key_type);
        element({.begin = Next(colon), .end = e.end}, value_type);
      }
      Add(NodeKind::GoMapLiteral, close);
    }
    context_.golike_no_composite_literal() = outer_no_composite;
    MoveTo(Next(close));
    return true;
  }

  Type();
  if (Kind() == TokenKind::OpenCurlyBrace) {
    // `[]T{}` or `map[K]V{}`.
    TokenIndex brace = Consume();
    MoveTo(Next(Match(brace)));
    Add(NodeKind::GoZeroValue, brace);
  }
  return true;
}

auto GoLikeParser::SliceExpr() -> void {
  // `a[lo:hi]`, after `a`.
  TokenIndex open = Pos();
  TokenIndex close = Match(open);
  TokenIndex colon =
      FindTopLevel({.begin = Next(open), .end = close}, TokenKind::Colon);
  // The tree is `operand low high GoSliceExpr`, with a missing low bound as
  // `0` and a missing high bound as `GoSliceNoBound`.
  if (Next(open) != colon) {
    ExprAt({.begin = Next(open), .end = colon});
  } else {
    Add(NodeKind::IntLiteral, tokens().AddGoLikeIntLiteral(0, open));
  }
  if (Next(colon) != close) {
    ExprAt({.begin = Next(colon), .end = close});
  } else {
    Add(NodeKind::GoSliceNoBound, colon);
  }
  Add(NodeKind::GoSliceExpr, close);
  MoveTo(Next(close));
}

// ---------------------------------------------------------------------------
// Function types and literals
// ---------------------------------------------------------------------------

auto GoLikeParser::SkipType(TokenIndex t) -> TokenIndex {
  switch (KindAt(t)) {
    case TokenKind::OpenSquareBracket:
      return SkipType(Skip(t));
    case TokenKind::Star:
    case TokenKind::Const:
      return SkipType(Next(t));
    case TokenKind::OpenParen:
      return Skip(t);
    case TokenKind::Fn: {
      TokenIndex after = Skip(Next(t));
      if (KindAt(after).IsOneOf({TokenKind::Identifier, TokenKind::Star,
                                 TokenKind::OpenSquareBracket,
                                 TokenKind::OpenParen, TokenKind::Fn,
                                 TokenKind::Bool}) ||
          KindAt(after).is_sized_type_literal()) {
        return SkipType(after);
      }
      return after;
    }
    case TokenKind::Identifier: {
      if (IsIdent(t, "map") && KindAt(Next(t)) == TokenKind::OpenSquareBracket) {
        return SkipType(Skip(Next(t)));
      }
      t = Next(t);
      while (KindAt(t) == TokenKind::Period &&
             KindAt(Next(t)) == TokenKind::Identifier) {
        t = Next(Next(t));
      }
      if (KindAt(t) == TokenKind::OpenSquareBracket) {
        t = Skip(t);
      }
      return t;
    }
    default:
      return Next(t);
  }
}

auto GoLikeParser::FuncParams(TokenRange range)
    -> llvm::SmallVector<FuncParam> {
  llvm::SmallVector<FuncParam> params;
  auto parts = SplitCommas(range);
  // The parameters are named if any part is `name Type`.
  bool named = false;
  for (auto part : parts) {
    TokenIndex t = part.begin;
    if (KindAt(t) == TokenKind::Var) {
      t = Next(t);
    }
    named |= KindAt(t) == TokenKind::Identifier && Next(t) < part.end &&
             !KindAt(Next(t)).IsOneOf(
                 {TokenKind::Period, TokenKind::OpenSquareBracket});
  }
  for (auto part : parts) {
    FuncParam param = {.type = part};
    if (KindAt(param.type.begin) == TokenKind::Var) {
      param.type.begin = Next(param.type.begin);
    }
    if (named) {
      param.name = param.type.begin;
      param.type.begin = Next(param.type.begin);
    }
    params.push_back(param);
  }
  // In `a, b T`, `a` takes its type from the next parameter that has one.
  TokenRange type;
  for (auto& param : llvm::reverse(params)) {
    if (!param.type.empty()) {
      type = param.type;
    } else {
      param.type = type;
    }
  }
  return params;
}

auto GoLikeParser::FuncBase(llvm::ArrayRef<FuncParam> params, TokenRange result,
                            TokenIndex anchor) -> llvm::StringRef {
  // Qualified, since inside the class, `Func` names its base.
  auto runtime_name = [&](llvm::StringRef name) {
    Add(NodeKind::CppNameExpr, Fresh(TokenKind::Cpp, anchor));
    MemberAccess("golike", anchor);
    MemberAccess(name, anchor);
  };
  if (params.empty() && result.empty()) {
    runtime_name("Proc0");
    return "Proc";
  }
  llvm::StringRef name = result.empty() ? "Proc" : "Func";
  runtime_name(name);
  Add(NodeKind::CallExprStart, Fresh(TokenKind::OpenParen, anchor));
  bool first = true;
  if (!result.empty()) {
    TypeAt(result);
    first = false;
  }
  for (const auto& param : params) {
    if (!first) {
      Add(NodeKind::TupleLiteralComma, Fresh(TokenKind::Comma, anchor));
    }
    first = false;
    if (param.type.empty()) {
      Diagnose(anchor, "parameter is missing a type");
      continue;
    }
    TypeAt(param.type);
  }
  Add(NodeKind::CallExpr, Fresh(TokenKind::CloseParen, anchor));
  return name;
}

auto GoLikeParser::FuncType() -> void {
  TokenIndex fn = Consume();
  if (Kind() != TokenKind::OpenParen) {
    Diagnose(Pos(), "expected `(` after `func`");
    context_.AddInvalidParse(fn);
    return;
  }
  TokenIndex open = Pos();
  TokenIndex close = Match(open);
  TokenIndex end = SkipType(fn);
  TokenRange result = {.begin = Next(close), .end = end};
  FuncBase(FuncParams({.begin = Next(open), .end = close}), result, fn);
  MoveTo(end);
}

auto GoLikeParser::HoistClosures(TokenRange range) -> void {
  for (TokenIndex t = range.begin; t < range.end;) {
    if (KindAt(t) == TokenKind::Fn &&
        KindAt(Next(t)) == TokenKind::OpenParen) {
      TokenIndex close = Match(Next(t));
      TokenIndex body = FindBlockStart(Next(close));
      bool is_literal = KindAt(body) == TokenKind::OpenCurlyBrace;
      for (TokenIndex u = Next(close); is_literal && u < body; u = Skip(u)) {
        is_literal = !KindAt(u).IsOneOf({TokenKind::Equal, TokenKind::ColonEqual,
                                         TokenKind::Comma, TokenKind::Semi});
      }
      if (is_literal) {
        TokenIndex saved = Pos();
        Hoist(t);
        MoveTo(saved);
        t = Next(Match(body));
        continue;
      }
    }
    t = Next(t);
  }
}

auto GoLikeParser::FindCaptures(TokenIndex fn, TokenIndex body_close)
    -> llvm::SmallVector<Capture> {
  // The names declared inside the literal, including in nested literals.
  llvm::StringSet<> inner;
  for (TokenIndex t = fn; t < body_close; t = Next(t)) {
    if (KindAt(t) == TokenKind::Fn && KindAt(Next(t)) == TokenKind::OpenParen) {
      for (const auto& param :
           FuncParams({.begin = Next(Next(t)), .end = Match(Next(t))})) {
        if (param.name.has_value()) {
          inner.insert(Text(param.name));
        }
      }
    } else if (KindAt(t) == TokenKind::ColonEqual) {
      for (TokenIndex u = Prev(t); KindAt(u) == TokenKind::Identifier;) {
        inner.insert(Text(u));
        if (KindAt(Prev(u)) != TokenKind::Comma) {
          break;
        }
        u = Prev(Prev(u));
      }
    } else if (KindAt(t) == TokenKind::Var) {
      for (TokenIndex u = Next(t); KindAt(u) == TokenKind::Identifier;) {
        inner.insert(Text(u));
        if (KindAt(Next(u)) != TokenKind::Comma) {
          break;
        }
        u = Next(Next(u));
      }
    }
  }

  llvm::SmallVector<Capture> captures;
  llvm::StringSet<> seen;
  for (TokenIndex t = fn; t < body_close; t = Next(t)) {
    if (KindAt(t) != TokenKind::Identifier ||
        KindAt(Prev(t)) == TokenKind::Period) {
      continue;
    }
    if (KindAt(Next(t)) == TokenKind::Colon &&
        KindAt(Prev(t)).IsOneOf({TokenKind::OpenCurlyBrace, TokenKind::Comma})) {
      // A field name in a composite literal.
      continue;
    }
    llvm::StringRef name = Text(t);
    if (inner.contains(name) || seen.contains(name)) {
      continue;
    }
    std::optional<bool> by_value;
    if (auto it = captures_.find(name); it != captures_.end()) {
      by_value = it->second.by_value;
    } else if (!receiver_name_.empty() && name == receiver_name_) {
      by_value = receiver_by_value_;
    } else if (const auto* info = LookupLocal(name)) {
      by_value = info->by_value;
    }
    if (by_value) {
      seen.insert(name);
      captures.push_back({.name = name.str(), .by_value = *by_value});
    }
  }
  return captures;
}

auto GoLikeParser::CapturedName(llvm::StringRef name, TokenIndex anchor)
    -> void {
  if (auto it = captures_.find(name); it != captures_.end()) {
    Add(NodeKind::SelfValueNameExpr,
        Fresh(TokenKind::SelfValueIdentifier, anchor));
    Add(NodeKind::IdentifierNameNotBeforeSignature,
        FreshIdent(it->second.field, anchor));
    Add(NodeKind::MemberAccessExpr, Fresh(TokenKind::Period, anchor));
    if (!it->second.by_value) {
      Add(NodeKind::PrefixOperatorStar, Fresh(TokenKind::Star, anchor));
    }
    return;
  }
  if (!receiver_name_.empty() && name == receiver_name_ &&
      context_.golike_receiver().has_value()) {
    Add(NodeKind::SelfValueNameExpr,
        Fresh(TokenKind::SelfValueIdentifier, anchor));
    return;
  }
  NameExpr(FreshIdent(name, anchor));
}

auto GoLikeParser::CaptureType(const Capture& capture, TokenIndex anchor)
    -> void {
  Add(NodeKind::TypeOfExprKeyword, Fresh(TokenKind::TypeOf, anchor));
  Add(NodeKind::TypeOfExprOpenParen, Fresh(TokenKind::OpenParen, anchor));
  CapturedName(capture.name, anchor);
  Add(NodeKind::TypeOfExpr, Fresh(TokenKind::CloseParen, anchor));
  if (!capture.by_value) {
    Add(NodeKind::PostfixOperatorStar, Fresh(TokenKind::Star, anchor));
  }
}

auto GoLikeParser::Hoist(TokenIndex fn) -> void {
  TokenIndex open = Next(fn);
  TokenIndex close = Match(open);
  TokenIndex body = FindBlockStart(Next(close));
  TokenIndex body_close = Match(body);
  TokenRange result = {.begin = Next(close), .end = body};
  auto params = FuncParams({.begin = Next(open), .end = close});
  for (const auto& param : params) {
    if (!param.name.has_value() && !params.empty()) {
      Diagnose(fn, "function literal parameters must be named");
      return;
    }
  }
  auto captures = FindCaptures(fn, body_close);
  TokenIndex name = ClosureClass(fn, params, result, captures, body, body_close,
                                 [&] {
                                   MoveTo(Next(body));
                                   StatementList();
                                 });
  closures_[fn.index] = {
      .name = name, .captures = captures, .body_close = body_close};
}

auto GoLikeParser::ClosureClass(TokenIndex a, llvm::ArrayRef<FuncParam> params,
                                TokenRange result,
                                llvm::ArrayRef<Capture> captures,
                                TokenIndex body, TokenIndex body_close,
                                llvm::function_ref<auto()->void> parse_body)
    -> TokenIndex {
  TokenIndex name =
      FreshIdent(llvm::formatv("golike_closure{0}", next_closure_++).str(), a);
  auto field_name = [](size_t i) { return llvm::formatv("c{0}", i).str(); };

  Add(NodeKind::ClassIntroducer, Fresh(TokenKind::Class, a));
  Add(NodeKind::IdentifierNameNotBeforeSignature, name);
  Add(NodeKind::ClassDefinitionStart, Fresh(TokenKind::OpenCurlyBrace, a));
  // The method bodies are checked once the class is complete, as deferred
  // definitions. The parser decides that from the state stack.
  context_.PushState(StateKind::DeclDefinitionFinishAsClass);
  context_.PushState(StateKind::DeclScopeLoopAsClass);

  // `extend base: Func(R, A...);`
  Add(NodeKind::BaseIntroducer, Fresh(TokenKind::Base, a));
  Add(NodeKind::ExtendModifier, Fresh(TokenKind::Extend, a));
  Add(NodeKind::BaseColon, Fresh(TokenKind::Colon, a));
  llvm::StringRef ctor = FuncBase(params, result, a);
  Add(NodeKind::BaseDecl, Fresh(TokenKind::Semi, a));

  // The captures.
  for (auto [i, capture] : llvm::enumerate(captures)) {
    TokenIndex var = Fresh(TokenKind::Var, a);
    Add(NodeKind::VariableIntroducer, var);
    Add(NodeKind::IdentifierNameNotBeforeSignature,
        FreshIdent(field_name(i), a));
    Add(NodeKind::BindingPatternTypeStart, Fresh(TokenKind::Colon, a));
    CaptureType(capture, a);
    Add(NodeKind::VarBindingPattern, Fresh(TokenKind::Colon, a));
    Add(NodeKind::VariablePattern, var);
    Add(NodeKind::VariableDecl, Fresh(TokenKind::Semi, a));
  }

  // `fn Make(c0: ..., ...) -> Self { return {.base = ..., .c0 = c0}; }`, since
  // Carbon can't yet convert a struct literal to a class with a C++ base.
  Add(NodeKind::FunctionIntroducer, Fresh(TokenKind::Fn, a));
  Add(NodeKind::IdentifierNameMaybeBeforeSignature, FreshIdent("Make", a));
  Add(NodeKind::ExplicitParamListStart, Fresh(TokenKind::OpenParen, a));
  for (auto [i, capture] : llvm::enumerate(captures)) {
    if (i > 0) {
      Add(NodeKind::PatternListComma, Fresh(TokenKind::Comma, a));
    }
    Add(NodeKind::IdentifierNameNotBeforeSignature,
        FreshIdent(field_name(i), a));
    Add(NodeKind::BindingPatternTypeStart, Fresh(TokenKind::Colon, a));
    CaptureType(capture, a);
    Add(NodeKind::LetBindingPattern, Fresh(TokenKind::Colon, a));
  }
  Add(NodeKind::ExplicitParamList, Fresh(TokenKind::CloseParen, a));
  Add(NodeKind::SelfTypeNameExpr, Fresh(TokenKind::SelfTypeIdentifier, a));
  Add(NodeKind::ReturnType, Fresh(TokenKind::MinusGreater, a));
  context_.AddFunctionDefinitionStart(Fresh(TokenKind::OpenCurlyBrace, a),
                                      has_error_);
  Add(NodeKind::ReturnStatementStart, Fresh(TokenKind::Return, a));
  Add(NodeKind::StructLiteralStart, Fresh(TokenKind::OpenCurlyBrace, a));
  Add(NodeKind::BaseName, Fresh(TokenKind::Base, a));
  Add(NodeKind::StructFieldDesignator, Fresh(TokenKind::Period, a));
  FuncBase(params, result, a);
  MemberAccess(ctor, a);
  Add(NodeKind::CallExprStart, Fresh(TokenKind::OpenParen, a));
  Add(NodeKind::CallExpr, Fresh(TokenKind::CloseParen, a));
  Add(NodeKind::StructLiteralField, Fresh(TokenKind::Equal, a));
  for (auto [i, capture] : llvm::enumerate(captures)) {
    Add(NodeKind::StructLiteralComma, Fresh(TokenKind::Comma, a));
    Add(NodeKind::IdentifierNameNotBeforeSignature,
        FreshIdent(field_name(i), a));
    Add(NodeKind::StructFieldDesignator, Fresh(TokenKind::Period, a));
    NameExpr(FreshIdent(field_name(i), a));
    Add(NodeKind::StructLiteralField, Fresh(TokenKind::Equal, a));
  }
  Add(NodeKind::StructLiteral, Fresh(TokenKind::CloseCurlyBrace, a));
  Add(NodeKind::ReturnStatement, Fresh(TokenKind::Semi, a));
  context_.AddFunctionDefinition(Fresh(TokenKind::CloseCurlyBrace, a),
                                 has_error_);

  // `override fn call(self, a: A, ...) -> R { body }`.
  Add(NodeKind::FunctionIntroducer, Fresh(TokenKind::Fn, a));
  Add(NodeKind::OverrideModifier, Fresh(TokenKind::Override, a));
  Add(NodeKind::IdentifierNameMaybeBeforeSignature, FreshIdent("call", a));
  Add(NodeKind::ExplicitParamListStart, Fresh(TokenKind::OpenParen, a));
  TokenIndex self = Fresh(TokenKind::SelfValueIdentifier, a);
  Add(NodeKind::SelfValueName, self);
  Add(NodeKind::SelfBindingPattern, self);
  for (const auto& param : params) {
    Add(NodeKind::PatternListComma, Fresh(TokenKind::Comma, param.name));
    Add(NodeKind::IdentifierNameNotBeforeSignature, param.name);
    Add(NodeKind::BindingPatternTypeStart, param.name);
    TypeAt(param.type);
    Add(NodeKind::LetBindingPattern, param.name);
  }
  Add(NodeKind::ExplicitParamList, Fresh(TokenKind::CloseParen, a));
  if (!result.empty()) {
    TypeAt(result);
    Add(NodeKind::ReturnType, Fresh(TokenKind::MinusGreater, a));
  }
  context_.AddFunctionDefinitionStart(body, has_error_);

  // The body is a new function: its own scopes, with the captures in place of
  // the enclosing function's names.
  auto outer_scopes = std::move(scopes_);
  scopes_.clear();
  auto outer_captures = std::move(captures_);
  captures_.clear();
  for (auto [i, capture] : llvm::enumerate(captures)) {
    captures_[capture.name] = {.field = field_name(i),
                               .by_value = capture.by_value};
  }
  IdentifierId outer_receiver = context_.golike_receiver();
  context_.set_golike_receiver(IdentifierId::None);
  std::string outer_receiver_name = receiver_name_;
  receiver_name_.clear();
  int outer_loop_depth = loop_depth_;
  loop_depth_ = 0;

  PushScope();
  for (const auto& param : params) {
    // Parameters are values, which a nested literal must copy.
    Declare(param.name, /*by_value=*/true);
  }
  parse_body();
  PopScope();

  loop_depth_ = outer_loop_depth;
  receiver_name_ = outer_receiver_name;
  context_.set_golike_receiver(outer_receiver);
  captures_ = std::move(outer_captures);
  scopes_ = std::move(outer_scopes);

  context_.AddFunctionDefinition(body_close, has_error_);
  context_.PopAndDiscardState();
  context_.PopAndDiscardState();
  Add(NodeKind::ClassDefinition, Fresh(TokenKind::CloseCurlyBrace, a));
  return name;
}

auto GoLikeParser::Defer() -> void {
  // `defer f(a)` declares a `golike.Defer` variable holding a function value
  // that makes the call; its destructor makes it, at the end of the function,
  // in reverse order. Like Go, the arguments are evaluated at the `defer`:
  // they're copied into the function value. The callee itself, such as the
  // `c` of `c.Close()`, is borrowed. `defer func() { ... }()` uses the
  // literal, whose captures are borrowed.
  TokenIndex defer = Consume();
  TokenIndex end = FindStatementEnd(Pos());
  TokenRange call = {.begin = Pos(), .end = end};
  if (scopes_.size() != 1) {
    Diagnose(defer, "`defer` inside a block is not supported yet");
  }
  if (call.empty() || KindAt(Prev(end)) != TokenKind::CloseParen) {
    Diagnose(defer, "expected a call after `defer`");
    MoveTo(end);
    ConsumeSemi();
    return;
  }
  TokenIndex args_open = tokens().GetMatchedOpeningToken(Prev(end));

  auto add_runtime_name = [&] {
    Add(NodeKind::CppNameExpr, Fresh(TokenKind::Cpp, defer));
    MemberAccess("golike", defer);
    MemberAccess("Defer", defer);
  };
  TokenIndex var = Fresh(TokenKind::Var, defer);
  TokenIndex name =
      FreshIdent(llvm::formatv("golike_defer{0}", next_temp_++).str(), defer);

  bool is_literal_call = KindAt(call.begin) == TokenKind::Fn &&
                         closures_.contains(call.begin.index) &&
                         Next(closures_[call.begin.index].body_close) ==
                             args_open &&
                         Next(args_open) == Prev(end);
  TokenIndex closure = TokenIndex::None;
  llvm::SmallVector<Capture> captures;
  if (!is_literal_call) {
    // Copy what the arguments use; borrow what the callee uses.
    auto callee = FindCaptures(call.begin, args_open);
    captures = FindCaptures(args_open, end);
    for (auto& capture : captures) {
      capture.by_value = true;
    }
    for (const auto& capture : callee) {
      if (!llvm::any_of(captures, [&](const Capture& c) {
            return c.name == capture.name;
          })) {
        captures.push_back(capture);
      }
    }
    closure = ClosureClass(defer, {}, {.begin = defer, .end = defer}, captures,
                           Fresh(TokenKind::OpenCurlyBrace, defer),
                           Fresh(TokenKind::CloseCurlyBrace, defer), [&] {
                             MoveTo(call.begin);
                             SimpleStatement(end);
                           });
  }

  Add(NodeKind::VariableIntroducer, var);
  Add(NodeKind::IdentifierNameNotBeforeSignature, name);
  Add(NodeKind::BindingPatternTypeStart, Fresh(TokenKind::Colon, defer));
  add_runtime_name();
  Add(NodeKind::VarBindingPattern, Fresh(TokenKind::Colon, defer));
  Add(NodeKind::VariablePattern, var);
  Add(NodeKind::VariableInitializer, Fresh(TokenKind::Equal, defer));
  add_runtime_name();
  Add(NodeKind::CallExprStart, Fresh(TokenKind::OpenParen, defer));
  if (is_literal_call) {
    ExprAt({.begin = call.begin, .end = args_open});
  } else {
    NameExpr(closure);
    MemberAccess("Make", defer);
    Add(NodeKind::CallExprStart, Fresh(TokenKind::OpenParen, defer));
    for (auto [i, capture] : llvm::enumerate(captures)) {
      if (i > 0) {
        Add(NodeKind::TupleLiteralComma, Fresh(TokenKind::Comma, defer));
      }
      CapturedName(capture.name, defer);
      if (!capture.by_value) {
        Add(NodeKind::PrefixOperatorAmp, Fresh(TokenKind::Amp, defer));
      }
    }
    Add(NodeKind::CallExpr, Fresh(TokenKind::CloseParen, defer));
  }
  Add(NodeKind::CallExpr, Fresh(TokenKind::CloseParen, defer));
  Add(NodeKind::VariableDecl, Fresh(TokenKind::Semi, defer));
  MoveTo(end);
  ConsumeSemi();
}

// ---------------------------------------------------------------------------
// switch
// ---------------------------------------------------------------------------

auto GoLikeParser::CaseBody(TokenRange range, TokenIndex anchor) -> void {
  Add(NodeKind::CodeBlockStart, Fresh(TokenKind::OpenCurlyBrace, anchor));
  PushScope();
  MoveTo(range.begin);
  while (Pos() < range.end) {
    if (Kind() == TokenKind::Semi) {
      Consume();
      continue;
    }
    Statement();
  }
  PopScope();
  Add(NodeKind::CodeBlock, Fresh(TokenKind::CloseCurlyBrace, anchor));
}

auto GoLikeParser::Switch() -> void {
  // `switch tag { case a, b: ...; default: ... }` is an `if`/`else` chain on
  // `tag == a or tag == b`. `tag` is evaluated for each comparison.
  TokenIndex sw = Consume();
  TokenIndex block = FindBlockStart(Pos());
  TokenIndex init_end =
      FindTopLevel({.begin = Pos(), .end = block}, TokenKind::Semi);
  bool has_init = init_end != block;
  if (has_init) {
    Add(NodeKind::GoScopeStart, sw);
    PushScope();
    SimpleStatement(init_end);
    MoveTo(Next(init_end));
  }
  TokenRange tag = {.begin = Pos(), .end = block};
  TokenIndex close = Match(block);

  struct Clause {
    TokenIndex keyword;
    TokenIndex colon;
    llvm::SmallVector<TokenRange> values;
    TokenRange body;
  };
  llvm::SmallVector<Clause> cases;
  std::optional<Clause> default_clause;
  llvm::SmallVector<TokenIndex> keywords;
  for (TokenIndex t = Next(block); t < close; t = Skip(t)) {
    if (KindAt(t).IsOneOf({TokenKind::Case, TokenKind::Default})) {
      keywords.push_back(t);
    }
  }
  for (auto [i, keyword] : llvm::enumerate(keywords)) {
    TokenIndex end = i + 1 < keywords.size() ? keywords[i + 1] : close;
    TokenIndex colon =
        FindTopLevel({.begin = Next(keyword), .end = end}, TokenKind::Colon);
    if (colon == end) {
      Diagnose(keyword, "expected `:`");
      continue;
    }
    Clause clause = {.keyword = keyword,
                     .colon = colon,
                     .values = {},
                     .body = {.begin = Next(colon), .end = end}};
    if (KindAt(keyword) == TokenKind::Default) {
      default_clause = clause;
    } else {
      clause.values = SplitCommas({.begin = Next(keyword), .end = colon});
      cases.push_back(clause);
    }
  }

  auto condition = [&](const Clause& clause) {
    for (auto [i, value] : llvm::enumerate(clause.values)) {
      if (i > 0) {
        Add(NodeKind::ShortCircuitOperandOr, Fresh(TokenKind::Or, value.begin));
      }
      if (!tag.empty()) {
        // `tag {` must not be read as a composite literal.
        ++context_.golike_no_composite_literal();
        ExprAt(tag);
        --context_.golike_no_composite_literal();
        ExprAt(value);
        Add(NodeKind::InfixOperatorEqualEqual,
            Fresh(TokenKind::EqualEqual, value.begin));
      } else {
        ExprAt(value);
      }
      if (i > 0) {
        Add(NodeKind::ShortCircuitOperatorOr,
            Fresh(TokenKind::Or, value.begin));
      }
    }
  };
  auto emit = [&](auto& self, size_t i) -> void {
    const Clause& clause = cases[i];
    TokenIndex if_token = Fresh(TokenKind::If, clause.keyword);
    Add(NodeKind::IfConditionStart, if_token);
    condition(clause);
    Add(NodeKind::IfCondition, clause.colon);
    CaseBody(clause.body, clause.keyword);
    if (i + 1 < cases.size()) {
      Add(NodeKind::IfStatementElse, Fresh(TokenKind::Else, clause.keyword));
      self(self, i + 1);
    } else if (default_clause) {
      Add(NodeKind::IfStatementElse, Fresh(TokenKind::Else, clause.keyword));
      CaseBody(default_clause->body, default_clause->keyword);
    }
    Add(NodeKind::IfStatement, if_token);
  };
  if (!cases.empty()) {
    emit(emit, 0);
  } else if (default_clause) {
    Add(NodeKind::GoScopeStart, default_clause->keyword);
    PushScope();
    MoveTo(default_clause->body.begin);
    while (Pos() < default_clause->body.end) {
      if (Kind() == TokenKind::Semi) {
        Consume();
        continue;
      }
      Statement();
    }
    PopScope();
    Add(NodeKind::GoScope, close);
  }
  if (has_init) {
    PopScope();
    Add(NodeKind::GoScope, close);
  }
  MoveTo(Next(close));
  ConsumeSemi();
}

auto ParseGoLikeFile(Context& context) -> void { GoLikeParser(context).File(); }

auto TryHandleGoLikePrimary(Context& context, Context::State loop_state)
    -> bool {
  auto token = *context.position();
  if (GoLikeParser::IsCaptured(context.tokens().GetTokenText(token))) {
    context.Consume();
    GoLikeParser(context).CapturedName(context.tokens().GetTokenText(token),
                                       token);
    context.PushState(loop_state);
    return true;
  }
  if (context.golike_receiver().has_value() &&
      context.tokens().GetIdentifier(token) == context.golike_receiver()) {
    context.AddLeafNode(NodeKind::SelfValueNameExpr, context.Consume());
    context.PushState(loop_state);
    return true;
  }
  if (context.golike_no_composite_literal() != 0) {
    return false;
  }
  auto next = Lex::TokenIndex(token.index + 1);
  auto next_kind = context.tokens().GetKind(next);
  bool is_composite = next_kind == Lex::TokenKind::OpenCurlyBrace;
  if (next_kind == Lex::TokenKind::OpenSquareBracket) {
    // `G[T]{...}`.
    auto after = Lex::TokenIndex(
        context.tokens().GetMatchedClosingToken(next).index + 1);
    is_composite =
        context.tokens().GetKind(after) == Lex::TokenKind::OpenCurlyBrace;
  }
  if (!is_composite) {
    return false;
  }
  GoLikeParser(context).CompositeLiteral();
  context.PushState(loop_state);
  return true;
}

auto TryHandleGoLikeTypePrimary(Context& context, Context::State loop_state)
    -> bool {
  if (!GoLikeParser(context).TypePrimary()) {
    return false;
  }
  context.PushState(loop_state);
  return true;
}

auto TryHandleGoLikeSlice(Context& context, Context::State loop_state)
    -> bool {
  auto open = *context.position();
  auto close = context.tokens().GetMatchedClosingToken(open);
  bool has_colon = false;
  for (auto t = Lex::TokenIndex(open.index + 1); t < close;) {
    auto kind = context.tokens().GetKind(t);
    if (kind == Lex::TokenKind::Colon) {
      has_colon = true;
      break;
    }
    t = kind.is_opening_symbol()
            ? Lex::TokenIndex(
                  context.tokens().GetMatchedClosingToken(t).index + 1)
            : Lex::TokenIndex(t.index + 1);
  }
  if (!has_colon) {
    return false;
  }
  GoLikeParser(context).SliceExpr();
  context.PushState(loop_state);
  return true;
}

}  // namespace Carbon::Parse
