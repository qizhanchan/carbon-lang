// Part of the Carbon Language project, under the Apache License v2.0 with LLVM
// Exceptions. See /LICENSE for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
// AUTOUPDATE
// TIP: To test this file alone, run:
// TIP:   bazel test //toolchain/testing:file_test --test_arg=--file_tests=toolchain/parse/testdata/golike/fail_unsupported.carbon
// TIP: To dump output, run:
// TIP:   bazel run //toolchain/testing:file_test -- --dump_output --file_tests=toolchain/parse/testdata/golike/fail_unsupported.carbon

// --- fail_unsupported.gol
package main

// CHECK:STDERR:        ╭─┤ fail_unsupported.gol:[[@LINE+8]]:12
// CHECK:STDERR: ->     │ type Shape interface{}
// CHECK:STDERR:        ·            ┳━━━━━━━━
// CHECK:STDERR:        ·            ┗━━┫ error: Go-style syntax not supported by this prototype:
// CHECK:STDERR:        ·               ┃        interfaces are not supported yet
// CHECK:STDERR:        ·               ┃        [GoLikeParseUnsupported]
// CHECK:STDERR:        ╰────
// CHECK:STDERR:
type Shape interface{}

func f(a int) (int, int) {
	for i := range a {
	}
// CHECK:STDERR:        ╭─┤ fail_unsupported.gol:[[@LINE+8]]:2
// CHECK:STDERR: ->     │         switch a {
// CHECK:STDERR:        ·         ┳━━━━━
// CHECK:STDERR:        ·         ┗━━┫ error: Go-style syntax not supported by this prototype: `switch` is
// CHECK:STDERR:        ·            ┃        not supported yet
// CHECK:STDERR:        ·            ┃        [GoLikeParseUnsupported]
// CHECK:STDERR:        ╰────
// CHECK:STDERR:
	switch a {
	}
	return a
}

// CHECK:STDOUT: - filename: fail_unsupported.gol
// CHECK:STDOUT:   ╭─FileStart ''
// CHECK:STDOUT:   │ ╭─ImportIntroducer 'import'
// CHECK:STDOUT:   │ ├─CppPackageName 'Cpp'
// CHECK:STDOUT:   │ │ ╭─LibraryName '"golike.h"'
// CHECK:STDOUT:   │ ├─LibrarySpecifier 'library'
// CHECK:STDOUT:   ├─ImportDecl ';'
// CHECK:STDOUT:   │ ╭─InvalidParseStart 'type' has_error
// CHECK:STDOUT:   ├─InvalidParseSubtree ';' has_error
// CHECK:STDOUT:   │   ╭─FunctionIntroducer 'fn'
// CHECK:STDOUT:   │   ├─IdentifierNameMaybeBeforeSignature 'f'
// CHECK:STDOUT:   │   │ ╭─ExplicitParamListStart '('
// CHECK:STDOUT:   │   │ │ ╭─IdentifierNameNotBeforeSignature 'a'
// CHECK:STDOUT:   │   │ │ ├─BindingPatternTypeStart 'a'
// CHECK:STDOUT:   │   │ │ ├─IntTypeLiteral 'i64'
// CHECK:STDOUT:   │   │ ├─LetBindingPattern 'a'
// CHECK:STDOUT:   │   ├─ExplicitParamList ')'
// CHECK:STDOUT:   │   │   ╭─TupleLiteralStart '('
// CHECK:STDOUT:   │   │   ├─IntTypeLiteral 'i64'
// CHECK:STDOUT:   │   │   ├─TupleLiteralComma ','
// CHECK:STDOUT:   │   │   ├─IntTypeLiteral 'i64'
// CHECK:STDOUT:   │   │ ╭─TupleLiteral ')'
// CHECK:STDOUT:   │   ├─ReturnType '('
// CHECK:STDOUT:   │ ╭─FunctionDefinitionStart '{'
// CHECK:STDOUT:   │ │ ╭─GoScopeStart 'for'
// CHECK:STDOUT:   │ │ │ ╭─VariableIntroducer 'golike_tmp0'
// CHECK:STDOUT:   │ │ │ │   ╭─IdentifierNameNotBeforeSignature 'golike_tmp0'
// CHECK:STDOUT:   │ │ │ │   ├─BindingPatternTypeStart 'golike_tmp0'
// CHECK:STDOUT:   │ │ │ │   │ ╭─TypeOfExprKeyword 'golike_tmp0'
// CHECK:STDOUT:   │ │ │ │   │ ├─TypeOfExprOpenParen 'golike_tmp0'
// CHECK:STDOUT:   │ │ │ │   │ ├─IntLiteral '0'
// CHECK:STDOUT:   │ │ │ │   ├─TypeOfExpr 'golike_tmp0'
// CHECK:STDOUT:   │ │ │ │ ╭─VarBindingPattern 'golike_tmp0'
// CHECK:STDOUT:   │ │ │ ├─VariablePattern 'golike_tmp0'
// CHECK:STDOUT:   │ │ │ ├─VariableInitializer 'golike_tmp0'
// CHECK:STDOUT:   │ │ │ ├─IntLiteral '0'
// CHECK:STDOUT:   │ │ ├─VariableDecl 'golike_tmp0'
// CHECK:STDOUT:   │ │ │ ╭─GoForStart 'for'
// CHECK:STDOUT:   │ │ │ │ ╭─GoForConditionStart 'range'
// CHECK:STDOUT:   │ │ │ │ │ ╭─IdentifierNameExpr 'golike_tmp0'
// CHECK:STDOUT:   │ │ │ │ │ │   ╭─IdentifierNameExpr 'len'
// CHECK:STDOUT:   │ │ │ │ │ │ ╭─CallExprStart '('
// CHECK:STDOUT:   │ │ │ │ │ │ ├─IdentifierNameExpr 'a'
// CHECK:STDOUT:   │ │ │ │ │ ├─CallExpr ')'
// CHECK:STDOUT:   │ │ │ │ ├─InfixOperatorLess '<'
// CHECK:STDOUT:   │ │ │ ├─GoForCondition 'range'
// CHECK:STDOUT:   │ │ │ │ ╭─CodeBlockStart '{'
// CHECK:STDOUT:   │ │ │ │ │ ╭─VariableIntroducer 'i'
// CHECK:STDOUT:   │ │ │ │ │ │   ╭─IdentifierNameNotBeforeSignature 'i'
// CHECK:STDOUT:   │ │ │ │ │ │   ├─BindingPatternTypeStart 'i'
// CHECK:STDOUT:   │ │ │ │ │ │   │ ╭─TypeOfExprKeyword 'i'
// CHECK:STDOUT:   │ │ │ │ │ │   │ ├─TypeOfExprOpenParen 'i'
// CHECK:STDOUT:   │ │ │ │ │ │   │ ├─IdentifierNameExpr 'golike_tmp0'
// CHECK:STDOUT:   │ │ │ │ │ │   ├─TypeOfExpr 'i'
// CHECK:STDOUT:   │ │ │ │ │ │ ╭─VarBindingPattern 'i'
// CHECK:STDOUT:   │ │ │ │ │ ├─VariablePattern 'i'
// CHECK:STDOUT:   │ │ │ │ │ ├─VariableInitializer 'i'
// CHECK:STDOUT:   │ │ │ │ │ ├─IdentifierNameExpr 'golike_tmp0'
// CHECK:STDOUT:   │ │ │ │ ├─VariableDecl 'i'
// CHECK:STDOUT:   │ │ │ ├─CodeBlock '}'
// CHECK:STDOUT:   │ │ │ ├─GoForPostStart '}'
// CHECK:STDOUT:   │ │ │ │   ╭─IdentifierNameExpr 'golike_tmp0'
// CHECK:STDOUT:   │ │ │ │ ╭─PrefixOperatorPlusPlus '++'
// CHECK:STDOUT:   │ │ │ ├─ExprStatement '}'
// CHECK:STDOUT:   │ │ ├─GoForStatement '}'
// CHECK:STDOUT:   │ ├─GoScope '}'
// CHECK:STDOUT:   │ ├─InvalidParse 'switch' has_error
// CHECK:STDOUT:   │ │ ╭─ReturnStatementStart 'return' has_error
// CHECK:STDOUT:   │ │ ├─IdentifierNameExpr 'a'
// CHECK:STDOUT:   │ ├─ReturnStatement ';' has_error
// CHECK:STDOUT:   ├─FunctionDefinition '}' has_error
// CHECK:STDOUT:   ├─FileEnd ''
// CHECK:STDOUT:   (root)
