// Part of the Carbon Language project, under the Apache License v2.0 with LLVM
// Exceptions. See /LICENSE for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "toolchain/parse/golike.h"

#include <optional>
#include <string>

#include "llvm/ADT/ArrayRef.h"
#include "llvm/ADT/STLExtras.h"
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

class GoLikeParser {
 public:
  explicit GoLikeParser(Context& context) : context_(context) {}

  auto File() -> void;

  // Expression hooks; see golike.h. Each parses at the current position.
  auto CompositeLiteral() -> void;
  auto TypePrimary() -> bool;
  auto SliceExpr() -> void;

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
  auto If() -> void;
  auto For() -> void;
  auto RangeFor(TokenIndex for_token, TokenRange header, TokenIndex range,
                TokenIndex block) -> void;

  // Go's block scopes, holding the names declared in each, for `a, b := ...`
  // where `a` is already declared in the same block (an assignment to it).
  auto PushScope() -> void { scopes_.emplace_back(); }
  auto PopScope() -> void { scopes_.pop_back(); }
  auto Declare(TokenIndex name) -> void {
    if (!scopes_.empty()) {
      scopes_.back().insert(Text(name));
    }
  }
  auto IsDeclaredInBlock(TokenIndex name) -> bool {
    return !scopes_.empty() && scopes_.back().contains(Text(name));
  }

  Context& context_;
  bool has_error_ = false;
  llvm::SmallVector<llvm::StringSet<>> scopes_;
  // Shared by all parsers of a file, so that temporaries get distinct names.
  static inline int next_temp_ = 0;
  // The structs declared in the file, by name.
  static inline llvm::StringMap<llvm::SmallVector<Field>> structs_;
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
  while (!KindAt(t).IsOneOf({TokenKind::OpenCurlyBrace,
                             TokenKind::CloseCurlyBrace, TokenKind::FileEnd})) {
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
      // `*T` is Carbon's `T*`.
      TokenIndex star = Consume();
      Type();
      Add(NodeKind::PostfixOperatorStar, star);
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
  structs_.clear();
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

  if (!Kind().IsOneOf({TokenKind::OpenCurlyBrace, TokenKind::Semi,
                       TokenKind::FileEnd})) {
    Result();
  }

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
  PushScope();
  StatementList();
  PopScope();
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
    if (!IsIdent(Prev(close), type_text)) {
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
           {"switch", "select", "defer", "goto", "fallthrough"}) {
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
  Block();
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

auto GoLikeParser::CompositeLiteral() -> void {
  // `T{f: v, ...}` or `T{v, ...}` is a struct literal converted to `T`. For a
  // struct declared in this file, the fields are put in declaration order and
  // missing ones get their zero value. The literal comes first in the tree.
  TokenIndex type = Pos();
  TokenIndex open = Next(type);
  if (KindAt(open) == TokenKind::OpenSquareBracket) {
    // `G[T]{}`.
    open = Next(Match(open));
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

  Type();
  if (Kind() == TokenKind::OpenCurlyBrace && outer_no_composite == 0) {
    // `[]T{}` or `map[K]V{}`.
    TokenIndex brace = Consume();
    if (Kind() != TokenKind::CloseCurlyBrace) {
      Diagnose(brace, "slice and map literals with elements are not supported "
                      "yet");
    }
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

auto ParseGoLikeFile(Context& context) -> void { GoLikeParser(context).File(); }

auto TryHandleGoLikePrimary(Context& context, Context::State loop_state)
    -> bool {
  auto token = *context.position();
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
