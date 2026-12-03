// Part of the Carbon Language project, under the Apache License v2.0 with LLVM
// Exceptions. See /LICENSE for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "toolchain/parse/golike.h"

#include <optional>
#include <string>

#include "llvm/ADT/ArrayRef.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/Support/FormatVariadic.h"
#include "toolchain/lex/token_kind.h"
#include "toolchain/parse/handle.h"

namespace Carbon::Parse {

namespace {

using Lex::TokenIndex;
using Lex::TokenKind;

// A half-open range of tokens.
struct TokenRange {
  TokenIndex begin;
  TokenIndex end;

  auto empty() const -> bool { return begin == end; }
};

class GoLikeParser {
 public:
  explicit GoLikeParser(Context& context) : context_(context) {}

  auto File() -> void;
  auto CompositeLiteral() -> void;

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
  auto IsIdent(TokenIndex t, llvm::StringRef text) -> bool;

  // Skips a bracketed group starting at `t`, or one token.
  auto Skip(TokenIndex t) -> TokenIndex {
    return KindAt(t).is_opening_symbol()
               ? Next(tokens().GetMatchedClosingToken(t))
               : Next(t);
  }
  // Finds the first token of kind `kind` at bracket depth zero in `range`, or
  // `range.end`.
  auto FindTopLevel(TokenRange range, TokenKind kind) -> TokenIndex;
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
  // Parses a type at the current position. `T {` is never a composite literal
  // here.
  auto Type() -> void;
  // Parses the expression in `range` and moves back to where it was.
  auto ExprAt(TokenRange range) -> void;
  // Parses the type in `range` and moves back to where it was.
  auto TypeAt(TokenRange range) -> void;
  // Runs a state to completion.
  auto RunState(StateKind kind) -> void;

  // --- Declarations ---------------------------------------------------------

  auto Decl() -> void;
  auto SkipInvalidDecl() -> void;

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
  auto Params(const Receiver& receiver) -> void;
  auto TypeDecl() -> void;
  auto StructBody(TokenIndex type_name) -> void;
  // Declares a variable for each name in `names`.
  auto Vars(TokenIndex introducer, llvm::ArrayRef<TokenIndex> names,
            TokenRange type, TokenIndex equal, TokenRange init, bool is_field)
      -> void;
  auto VarDecl() -> void;
  // Parses `typeof(init)`, with Go's default types for constants applied by
  // the checker.
  auto TypeOfInit(TokenIndex anchor, TokenRange init) -> void;

  // --- Statements -----------------------------------------------------------

  auto Block() -> void;
  auto StatementList() -> void;
  auto Statement() -> void;
  // Parses a simple statement ending at `end`, which isn't consumed.
  auto SimpleStatement(TokenIndex end) -> void;
  auto If() -> void;
  auto For() -> void;

  Context& context_;
  bool has_error_ = false;
};

}  // namespace

auto GoLikeParser::IsIdent(TokenIndex t, llvm::StringRef text) -> bool {
  return KindAt(t) == TokenKind::Identifier &&
         context_.tokens().GetTokenText(t) == text;
}

auto GoLikeParser::FindTopLevel(TokenRange range, TokenKind kind)
    -> TokenIndex {
  for (TokenIndex t = range.begin; t < range.end; t = Skip(t)) {
    if (KindAt(t) == kind) {
      return t;
    }
  }
  return range.end;
}

auto GoLikeParser::FindStatementEnd(TokenIndex t) -> TokenIndex {
  while (!KindAt(t).IsOneOf(
      {TokenKind::Semi, TokenKind::CloseCurlyBrace, TokenKind::FileEnd})) {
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

auto GoLikeParser::Diagnose(TokenIndex token, llvm::StringRef message) -> void {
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

auto GoLikeParser::Type() -> void {
  ++context_.golike_no_composite_literal();
  Expr(PrecedenceGroup::ForType());
  --context_.golike_no_composite_literal();
}

auto GoLikeParser::ExprAt(TokenRange range) -> void {
  TokenIndex saved = Pos();
  MoveTo(range.begin);
  Expr();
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

// ---------------------------------------------------------------------------
// Declarations
// ---------------------------------------------------------------------------

auto GoLikeParser::File() -> void {
  while (Kind() != TokenKind::FileEnd) {
    has_error_ = false;
    Decl();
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
      VarDecl();
      return;
    case TokenKind::Type:
      TypeDecl();
      return;
    default:
      Diagnose(Pos(),
               "only `package`, `import`, `func`, `var` and `type` "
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
    receiver.close_paren = tokens().GetMatchedClosingToken(open);
    if (Kind() == TokenKind::Identifier) {
      receiver.name = Consume();
    }
    if (Kind() == TokenKind::Star) {
      receiver.star = Consume();
    }
    if (Kind() == TokenKind::Identifier &&
        Next(Pos()) == receiver.close_paren && receiver.name.has_value()) {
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
    Diagnose(Pos(), "generic functions are not supported yet");
  }
  if (Kind() != TokenKind::OpenParen) {
    Diagnose(Pos(), "expected `(`");
    SkipInvalidDecl();
    return;
  }
  Params(receiver);

  // The result type, if any, runs up to the body or the end of the
  // declaration.
  if (!Kind().IsOneOf(
          {TokenKind::OpenCurlyBrace, TokenKind::Semi, TokenKind::FileEnd})) {
    TokenIndex result = Pos();
    if (Kind() == TokenKind::OpenParen &&
        FindTopLevel({.begin = Next(result),
                      .end = tokens().GetMatchedClosingToken(result)},
                     TokenKind::Comma) !=
            tokens().GetMatchedClosingToken(result)) {
      Diagnose(result, "multiple results are not supported yet");
    }
    Type();
    Add(NodeKind::ReturnType, result);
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
  StatementList();
  context_.set_golike_receiver(outer_receiver);
  context_.AddFunctionDefinition(Consume(), has_error_);
  ConsumeSemi();
}

auto GoLikeParser::Params(const Receiver& receiver) -> void {
  TokenIndex open = Consume();
  TokenIndex close = tokens().GetMatchedClosingToken(open);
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
    // The comma after the entry, if any.
    TokenIndex comma = TokenIndex::None;
    // The `var` consumption marker (DESIGN.md D8).
    TokenIndex var = TokenIndex::None;
    TokenIndex name = TokenIndex::None;
    TokenRange type = {.begin = TokenIndex::None, .end = TokenIndex::None};
  };
  llvm::SmallVector<Entry> entries;
  for (TokenIndex b = Next(open); b < close;) {
    TokenIndex comma =
        FindTopLevel({.begin = b, .end = close}, TokenKind::Comma);
    Entry entry = {.range = {.begin = b, .end = comma}};
    if (comma != close) {
      entry.comma = comma;
    }
    TokenIndex t = b;
    if (KindAt(t) == TokenKind::Var) {
      entry.var = t;
      t = Next(t);
    }
    if (KindAt(t) == TokenKind::Identifier) {
      entry.name = t;
      if (Next(t) < comma) {
        entry.type = {.begin = Next(t), .end = comma};
      }
    } else {
      Diagnose(t, "parameters must be named");
    }
    entries.push_back(entry);
    b = comma == close ? close : Next(comma);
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
      // Separate from the receiver, which has no comma of its own.
      Add(NodeKind::PatternListComma, entry.range.begin);
    }
    Add(NodeKind::IdentifierNameNotBeforeSignature, entry.name);
    Add(NodeKind::BindingPatternTypeStart, entry.name);
    TypeAt(entry.type);
    if (entry.var.has_value()) {
      Add(NodeKind::VarBindingPattern, entry.name);
      Add(NodeKind::VariablePattern, entry.var);
    } else {
      Add(NodeKind::LetBindingPattern, entry.name);
    }
    need_comma = false;
    if (entry.comma.has_value()) {
      Add(NodeKind::PatternListComma, entry.comma);
    }
  }
  MoveTo(close);
  Add(NodeKind::ExplicitParamList, Consume());
}

auto GoLikeParser::TypeDecl() -> void {
  TokenIndex type = Consume();
  if (Kind() == TokenKind::OpenParen) {
    Diagnose(Pos(), "grouped `type` declarations are not supported yet");
    SkipInvalidDecl();
    return;
  }
  if (Kind() != TokenKind::Identifier) {
    Diagnose(Pos(), "expected a type name");
    SkipInvalidDecl();
    return;
  }
  TokenIndex name = Pos();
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
  ConsumeSemi();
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
    Vars(names.front(), names, {.begin = Pos(), .end = end}, TokenIndex::None,
         {.begin = end, .end = end}, /*is_field=*/true);
    MoveTo(end);
  }

  // Carbon declares methods inside the class. Go declares them anywhere at
  // file scope, so find them and parse each signature here as a declaration.
  // The definitions later in the file are out-of-line definitions.
  TokenIndex saved = Pos();
  llvm::StringRef type_text = tokens().GetTokenText(type_name);
  for (TokenIndex t(0); t.index < tokens().size(); t = Next(t)) {
    if (KindAt(t) != TokenKind::Fn || KindAt(Next(t)) != TokenKind::OpenParen) {
      continue;
    }
    TokenIndex close = tokens().GetMatchedClosingToken(Next(t));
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

auto GoLikeParser::TypeOfInit(TokenIndex anchor, TokenRange init) -> void {
  Add(NodeKind::TypeOfExprKeyword, anchor);
  Add(NodeKind::TypeOfExprOpenParen, init.begin);
  ExprAt(init);
  Add(NodeKind::TypeOfExpr, Prev(init.end));
}

auto GoLikeParser::Vars(TokenIndex introducer, llvm::ArrayRef<TokenIndex> names,
                        TokenRange type, TokenIndex equal, TokenRange init,
                        bool is_field) -> void {
  if (equal.has_value() && names.size() > 1) {
    Diagnose(names[1],
             "initializing more than one variable is not supported "
             "yet");
  }
  for (TokenIndex name : names) {
    Add(NodeKind::VariableIntroducer, introducer);
    Add(NodeKind::IdentifierNameNotBeforeSignature, name);
    Add(NodeKind::BindingPatternTypeStart, name);
    if (!type.empty()) {
      TypeAt(type);
    } else {
      TypeOfInit(name, init);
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
    Diagnose(Pos(), "grouped `var` declarations are not supported yet");
    MoveTo(var);
    SkipInvalidDecl();
    return;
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
  if (names.empty()) {
    Diagnose(Pos(), "expected a variable name");
    MoveTo(var);
    SkipInvalidDecl();
    return;
  }
  TokenIndex equal =
      FindTopLevel({.begin = Pos(), .end = end}, TokenKind::Equal);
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
  Vars(var, names, type, equal, init, /*is_field=*/false);
  MoveTo(end);
  ConsumeSemi();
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
  StatementList();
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
      VarDecl();
      return;
    case TokenKind::If:
      If();
      return;
    case TokenKind::For:
      For();
      return;
    case TokenKind::Return: {
      Add(NodeKind::ReturnStatementStart, Consume());
      TokenIndex end = FindStatementEnd(Pos());
      if (FindTopLevel({.begin = Pos(), .end = end}, TokenKind::Comma) != end) {
        Diagnose(Pos(), "multiple results are not supported yet");
      }
      if (Pos() != end) {
        Expr();
      }
      Add(NodeKind::ReturnStatement, ConsumeSemi());
      return;
    }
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
    case TokenKind::OpenCurlyBrace:
    case TokenKind::Fn:
    case TokenKind::Type:
    case TokenKind::Const: {
      Diagnose(Pos(), llvm::formatv("`{0}` statements are not supported yet",
                                    tokens().GetTokenText(Pos()))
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
  TokenIndex define =
      FindTopLevel({.begin = start, .end = end}, TokenKind::ColonEqual);
  if (define != end) {
    // `x := e` declares a variable with the type of `e`.
    if (KindAt(start) != TokenKind::Identifier || Next(start) != define) {
      Diagnose(start, "`:=` with more than one name is not supported yet");
    }
    Vars(start, {start}, {.begin = define, .end = define}, define,
         {.begin = Next(define), .end = end}, /*is_field=*/false);
    MoveTo(end);
    return;
  }
  if (FindTopLevel({.begin = start, .end = end}, TokenKind::Comma) != end) {
    Diagnose(start,
             "assignment to more than one variable is not supported "
             "yet");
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

auto GoLikeParser::If() -> void {
  TokenIndex if_token = Consume();
  TokenIndex block = FindBlockStart(Pos());
  if (FindTopLevel({.begin = Pos(), .end = block}, TokenKind::Semi) != block) {
    Diagnose(Pos(), "`if` with an init statement is not supported yet");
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
      Add(NodeKind::IfStatement, if_token);
      return;
    }
    Block();
  }
  Add(NodeKind::IfStatement, if_token);
  ConsumeSemi();
}

auto GoLikeParser::For() -> void {
  TokenIndex for_token = Consume();
  TokenIndex block = FindBlockStart(Pos());
  TokenRange header = {.begin = Pos(), .end = block};
  for (TokenIndex t = header.begin; t < header.end; t = Skip(t)) {
    if (IsIdent(t, "range")) {
      Diagnose(t, "`range` loops are not supported yet");
      context_.AddInvalidParse(for_token);
      MoveTo(KindAt(block) == TokenKind::OpenCurlyBrace ? Skip(block) : block);
      ConsumeSemi();
      return;
    }
  }
  Add(NodeKind::GoForStart, for_token);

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
  ConsumeSemi();
}

// ---------------------------------------------------------------------------
// Expressions
// ---------------------------------------------------------------------------

auto GoLikeParser::CompositeLiteral() -> void {
  // `T{f: v, ...}` is parsed as a struct literal converted to `T`. The literal
  // comes first in the tree.
  TokenIndex type = Pos();
  TokenIndex open = Next(type);
  TokenIndex close = tokens().GetMatchedClosingToken(open);
  int outer_no_composite = context_.golike_no_composite_literal();
  context_.golike_no_composite_literal() = 0;

  MoveTo(open);
  Add(NodeKind::StructLiteralStart, Consume());
  while (Pos() < close) {
    if (Kind() != TokenKind::Identifier ||
        context_.PositionKind(Lookahead::NextToken) != TokenKind::Colon) {
      Diagnose(Pos(), "composite literals need `field: value` elements");
      MoveTo(close);
      break;
    }
    TokenIndex field = Consume();
    Add(NodeKind::IdentifierNameNotBeforeSignature, field);
    Add(NodeKind::StructFieldDesignator, field);
    TokenIndex colon = Consume();
    Expr();
    Add(NodeKind::StructLiteralField, colon);
    if (Kind() == TokenKind::Comma) {
      Add(NodeKind::StructLiteralComma, Consume());
    } else if (Pos() != close) {
      Diagnose(Pos(), "expected `,` or `}`");
      MoveTo(close);
    }
  }
  Add(NodeKind::StructLiteral, Consume());

  context_.AddLeafNode(NodeKind::IdentifierNameExpr, type);
  Add(NodeKind::GoCompositeLiteral, open);
  context_.golike_no_composite_literal() = outer_no_composite;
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
  if (context.golike_no_composite_literal() == 0 &&
      context.PositionIs(Lex::TokenKind::OpenCurlyBrace,
                         Lookahead::NextToken)) {
    GoLikeParser parser(context);
    parser.CompositeLiteral();
    context.PushState(loop_state);
    return true;
  }
  return false;
}

}  // namespace Carbon::Parse
