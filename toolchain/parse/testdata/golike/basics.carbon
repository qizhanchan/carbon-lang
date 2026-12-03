// Part of the Carbon Language project, under the Apache License v2.0 with LLVM
// Exceptions. See /LICENSE for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
// AUTOUPDATE
// TIP: To test this file alone, run:
// TIP:   bazel test //toolchain/testing:file_test --test_arg=--file_tests=toolchain/parse/testdata/golike/basics.carbon
// TIP: To dump output, run:
// TIP:   bazel run //toolchain/testing:file_test -- --dump_output --file_tests=toolchain/parse/testdata/golike/basics.carbon

// --- func.gol
package main

func add(a, b int, var c int) int {
	s := a + b
	var t int
	t = s + c
	return t
}

// --- for.gol
package main

func f(n int) {
	for i := 0; i < n; i++ {
		continue
	}
	for n > 0 {
		break
	}
	for {
	}
}

// --- struct.gol
package main

type Point struct {
	x, y int
}

func (p *Point) Move(dx int) {
	p.x += dx
}

func make() Point {
	return Point{x: 1, y: 2}
}

// CHECK:STDOUT: - filename: func.gol
// CHECK:STDOUT:   ╭─FileStart ''
// CHECK:STDOUT:   │ ╭─ImportIntroducer 'import'
// CHECK:STDOUT:   │ ├─CppPackageName 'Cpp'
// CHECK:STDOUT:   │ │ ╭─LibraryName '"golike.h"'
// CHECK:STDOUT:   │ ├─LibrarySpecifier 'library'
// CHECK:STDOUT:   ├─ImportDecl ';'
// CHECK:STDOUT:   │   ╭─FunctionIntroducer 'fn'
// CHECK:STDOUT:   │   ├─IdentifierNameMaybeBeforeSignature 'add'
// CHECK:STDOUT:   │   │ ╭─ExplicitParamListStart '('
// CHECK:STDOUT:   │   │ │ ╭─IdentifierNameNotBeforeSignature 'a'
// CHECK:STDOUT:   │   │ │ ├─BindingPatternTypeStart 'a'
// CHECK:STDOUT:   │   │ │ ├─IntTypeLiteral 'i64'
// CHECK:STDOUT:   │   │ ├─LetBindingPattern 'a'
// CHECK:STDOUT:   │   │ ├─PatternListComma ','
// CHECK:STDOUT:   │   │ │ ╭─IdentifierNameNotBeforeSignature 'b'
// CHECK:STDOUT:   │   │ │ ├─BindingPatternTypeStart 'b'
// CHECK:STDOUT:   │   │ │ ├─IntTypeLiteral 'i64'
// CHECK:STDOUT:   │   │ ├─LetBindingPattern 'b'
// CHECK:STDOUT:   │   │ ├─PatternListComma ','
// CHECK:STDOUT:   │   │ │   ╭─IdentifierNameNotBeforeSignature 'c'
// CHECK:STDOUT:   │   │ │   ├─BindingPatternTypeStart 'c'
// CHECK:STDOUT:   │   │ │   ├─IntTypeLiteral 'i64'
// CHECK:STDOUT:   │   │ │ ╭─VarBindingPattern 'c'
// CHECK:STDOUT:   │   │ ├─VariablePattern 'var'
// CHECK:STDOUT:   │   ├─ExplicitParamList ')'
// CHECK:STDOUT:   │   │ ╭─IntTypeLiteral 'i64'
// CHECK:STDOUT:   │   ├─ReturnType 'i64'
// CHECK:STDOUT:   │ ╭─FunctionDefinitionStart '{'
// CHECK:STDOUT:   │ │ ╭─VariableIntroducer 's'
// CHECK:STDOUT:   │ │ │   ╭─IdentifierNameNotBeforeSignature 's'
// CHECK:STDOUT:   │ │ │   ├─BindingPatternTypeStart 's'
// CHECK:STDOUT:   │ │ │   │ ╭─TypeOfExprKeyword 's'
// CHECK:STDOUT:   │ │ │   │ ├─TypeOfExprOpenParen 'a'
// CHECK:STDOUT:   │ │ │   │ │ ╭─IdentifierNameExpr 'a'
// CHECK:STDOUT:   │ │ │   │ │ ├─IdentifierNameExpr 'b'
// CHECK:STDOUT:   │ │ │   │ ├─InfixOperatorPlus '+'
// CHECK:STDOUT:   │ │ │   ├─TypeOfExpr 'b'
// CHECK:STDOUT:   │ │ │ ╭─VarBindingPattern 's'
// CHECK:STDOUT:   │ │ ├─VariablePattern 's'
// CHECK:STDOUT:   │ │ ├─VariableInitializer ':='
// CHECK:STDOUT:   │ │ │ ╭─IdentifierNameExpr 'a'
// CHECK:STDOUT:   │ │ │ ├─IdentifierNameExpr 'b'
// CHECK:STDOUT:   │ │ ├─InfixOperatorPlus '+'
// CHECK:STDOUT:   │ ├─VariableDecl 'b'
// CHECK:STDOUT:   │ │ ╭─VariableIntroducer 'var'
// CHECK:STDOUT:   │ │ │   ╭─IdentifierNameNotBeforeSignature 't'
// CHECK:STDOUT:   │ │ │   ├─BindingPatternTypeStart 't'
// CHECK:STDOUT:   │ │ │   ├─IntTypeLiteral 'i64'
// CHECK:STDOUT:   │ │ │ ╭─VarBindingPattern 't'
// CHECK:STDOUT:   │ │ ├─VariablePattern 'var'
// CHECK:STDOUT:   │ ├─VariableDecl 'i64'
// CHECK:STDOUT:   │ │   ╭─IdentifierNameExpr 't'
// CHECK:STDOUT:   │ │   │ ╭─IdentifierNameExpr 's'
// CHECK:STDOUT:   │ │   │ ├─IdentifierNameExpr 'c'
// CHECK:STDOUT:   │ │   ├─InfixOperatorPlus '+'
// CHECK:STDOUT:   │ │ ╭─InfixOperatorEqual '='
// CHECK:STDOUT:   │ ├─ExprStatement 'c'
// CHECK:STDOUT:   │ │ ╭─ReturnStatementStart 'return'
// CHECK:STDOUT:   │ │ ├─IdentifierNameExpr 't'
// CHECK:STDOUT:   │ ├─ReturnStatement ';'
// CHECK:STDOUT:   ├─FunctionDefinition '}'
// CHECK:STDOUT:   ├─FileEnd ''
// CHECK:STDOUT:   (root)
// CHECK:STDOUT: - filename: for.gol
// CHECK:STDOUT:   ╭─FileStart ''
// CHECK:STDOUT:   │ ╭─ImportIntroducer 'import'
// CHECK:STDOUT:   │ ├─CppPackageName 'Cpp'
// CHECK:STDOUT:   │ │ ╭─LibraryName '"golike.h"'
// CHECK:STDOUT:   │ ├─LibrarySpecifier 'library'
// CHECK:STDOUT:   ├─ImportDecl ';'
// CHECK:STDOUT:   │   ╭─FunctionIntroducer 'fn'
// CHECK:STDOUT:   │   ├─IdentifierNameMaybeBeforeSignature 'f'
// CHECK:STDOUT:   │   │ ╭─ExplicitParamListStart '('
// CHECK:STDOUT:   │   │ │ ╭─IdentifierNameNotBeforeSignature 'n'
// CHECK:STDOUT:   │   │ │ ├─BindingPatternTypeStart 'n'
// CHECK:STDOUT:   │   │ │ ├─IntTypeLiteral 'i64'
// CHECK:STDOUT:   │   │ ├─LetBindingPattern 'n'
// CHECK:STDOUT:   │   ├─ExplicitParamList ')'
// CHECK:STDOUT:   │ ╭─FunctionDefinitionStart '{'
// CHECK:STDOUT:   │ │ ╭─GoForStart 'for'
// CHECK:STDOUT:   │ │ │ ╭─VariableIntroducer 'i'
// CHECK:STDOUT:   │ │ │ │   ╭─IdentifierNameNotBeforeSignature 'i'
// CHECK:STDOUT:   │ │ │ │   ├─BindingPatternTypeStart 'i'
// CHECK:STDOUT:   │ │ │ │   │ ╭─TypeOfExprKeyword 'i'
// CHECK:STDOUT:   │ │ │ │   │ ├─TypeOfExprOpenParen '0'
// CHECK:STDOUT:   │ │ │ │   │ ├─IntLiteral '0'
// CHECK:STDOUT:   │ │ │ │   ├─TypeOfExpr '0'
// CHECK:STDOUT:   │ │ │ │ ╭─VarBindingPattern 'i'
// CHECK:STDOUT:   │ │ │ ├─VariablePattern 'i'
// CHECK:STDOUT:   │ │ │ ├─VariableInitializer ':='
// CHECK:STDOUT:   │ │ │ ├─IntLiteral '0'
// CHECK:STDOUT:   │ │ ├─VariableDecl '0'
// CHECK:STDOUT:   │ │ │ ╭─GoForConditionStart 'i'
// CHECK:STDOUT:   │ │ │ │ ╭─IdentifierNameExpr 'i'
// CHECK:STDOUT:   │ │ │ │ ├─IdentifierNameExpr 'n'
// CHECK:STDOUT:   │ │ │ ├─InfixOperatorLess '<'
// CHECK:STDOUT:   │ │ ├─GoForCondition 'n'
// CHECK:STDOUT:   │ │ │ ╭─CodeBlockStart '{'
// CHECK:STDOUT:   │ │ │ │ ╭─ContinueStatementStart 'continue'
// CHECK:STDOUT:   │ │ │ ├─ContinueStatement ';'
// CHECK:STDOUT:   │ │ ├─CodeBlock '}'
// CHECK:STDOUT:   │ │ ├─GoForPostStart 'i'
// CHECK:STDOUT:   │ │ │   ╭─IdentifierNameExpr 'i'
// CHECK:STDOUT:   │ │ │ ╭─PrefixOperatorPlusPlus '++'
// CHECK:STDOUT:   │ │ ├─ExprStatement '++'
// CHECK:STDOUT:   │ ├─GoForStatement '}'
// CHECK:STDOUT:   │ │ ╭─GoForStart 'for'
// CHECK:STDOUT:   │ │ │ ╭─GoForConditionStart 'n'
// CHECK:STDOUT:   │ │ │ │ ╭─IdentifierNameExpr 'n'
// CHECK:STDOUT:   │ │ │ │ ├─IntLiteral '0'
// CHECK:STDOUT:   │ │ │ ├─InfixOperatorGreater '>'
// CHECK:STDOUT:   │ │ ├─GoForCondition '0'
// CHECK:STDOUT:   │ │ │ ╭─CodeBlockStart '{'
// CHECK:STDOUT:   │ │ │ │ ╭─BreakStatementStart 'break'
// CHECK:STDOUT:   │ │ │ ├─BreakStatement ';'
// CHECK:STDOUT:   │ │ ├─CodeBlock '}'
// CHECK:STDOUT:   │ │ ├─GoForPostStart '{'
// CHECK:STDOUT:   │ ├─GoForStatement '}'
// CHECK:STDOUT:   │ │ ╭─GoForStart 'for'
// CHECK:STDOUT:   │ │ │ ╭─GoForConditionStart '{'
// CHECK:STDOUT:   │ │ ├─GoForCondition 'for'
// CHECK:STDOUT:   │ │ │ ╭─CodeBlockStart '{'
// CHECK:STDOUT:   │ │ ├─CodeBlock '}'
// CHECK:STDOUT:   │ │ ├─GoForPostStart '{'
// CHECK:STDOUT:   │ ├─GoForStatement '}'
// CHECK:STDOUT:   ├─FunctionDefinition '}'
// CHECK:STDOUT:   ├─FileEnd ''
// CHECK:STDOUT:   (root)
// CHECK:STDOUT: - filename: struct.gol
// CHECK:STDOUT:   ╭─FileStart ''
// CHECK:STDOUT:   │ ╭─ImportIntroducer 'import'
// CHECK:STDOUT:   │ ├─CppPackageName 'Cpp'
// CHECK:STDOUT:   │ │ ╭─LibraryName '"golike.h"'
// CHECK:STDOUT:   │ ├─LibrarySpecifier 'library'
// CHECK:STDOUT:   ├─ImportDecl ';'
// CHECK:STDOUT:   │   ╭─ClassIntroducer 'type'
// CHECK:STDOUT:   │   ├─IdentifierNameNotBeforeSignature 'Point'
// CHECK:STDOUT:   │ ╭─ClassDefinitionStart '{'
// CHECK:STDOUT:   │ │ ╭─VariableIntroducer 'x'
// CHECK:STDOUT:   │ │ │   ╭─IdentifierNameNotBeforeSignature 'x'
// CHECK:STDOUT:   │ │ │   ├─BindingPatternTypeStart 'x'
// CHECK:STDOUT:   │ │ │   ├─IntTypeLiteral 'i64'
// CHECK:STDOUT:   │ │ │ ╭─VarBindingPattern 'x'
// CHECK:STDOUT:   │ │ ├─VariablePattern 'x'
// CHECK:STDOUT:   │ ├─VariableDecl 'i64'
// CHECK:STDOUT:   │ │ ╭─VariableIntroducer 'x'
// CHECK:STDOUT:   │ │ │   ╭─IdentifierNameNotBeforeSignature 'y'
// CHECK:STDOUT:   │ │ │   ├─BindingPatternTypeStart 'y'
// CHECK:STDOUT:   │ │ │   ├─IntTypeLiteral 'i64'
// CHECK:STDOUT:   │ │ │ ╭─VarBindingPattern 'y'
// CHECK:STDOUT:   │ │ ├─VariablePattern 'x'
// CHECK:STDOUT:   │ ├─VariableDecl 'i64'
// CHECK:STDOUT:   │ │ ╭─FunctionIntroducer 'fn'
// CHECK:STDOUT:   │ │ ├─IdentifierNameMaybeBeforeSignature 'Move'
// CHECK:STDOUT:   │ │ │ ╭─ExplicitParamListStart '('
// CHECK:STDOUT:   │ │ │ │   ╭─SelfValueName 'p'
// CHECK:STDOUT:   │ │ │ │ ╭─RefBindingName '*'
// CHECK:STDOUT:   │ │ │ ├─SelfBindingPattern 'p'
// CHECK:STDOUT:   │ │ │ ├─PatternListComma 'dx'
// CHECK:STDOUT:   │ │ │ │ ╭─IdentifierNameNotBeforeSignature 'dx'
// CHECK:STDOUT:   │ │ │ │ ├─BindingPatternTypeStart 'dx'
// CHECK:STDOUT:   │ │ │ │ ├─IntTypeLiteral 'i64'
// CHECK:STDOUT:   │ │ │ ├─LetBindingPattern 'dx'
// CHECK:STDOUT:   │ │ ├─ExplicitParamList ')'
// CHECK:STDOUT:   │ ├─FunctionDecl ')'
// CHECK:STDOUT:   ├─ClassDefinition '}'
// CHECK:STDOUT:   │   ╭─FunctionIntroducer 'fn'
// CHECK:STDOUT:   │   │ ╭─IdentifierNameNotBeforeSignature 'Point'
// CHECK:STDOUT:   │   ├─IdentifierNameQualifierWithoutParams ')'
// CHECK:STDOUT:   │   ├─IdentifierNameMaybeBeforeSignature 'Move'
// CHECK:STDOUT:   │   │ ╭─ExplicitParamListStart '('
// CHECK:STDOUT:   │   │ │   ╭─SelfValueName 'p'
// CHECK:STDOUT:   │   │ │ ╭─RefBindingName '*'
// CHECK:STDOUT:   │   │ ├─SelfBindingPattern 'p'
// CHECK:STDOUT:   │   │ ├─PatternListComma 'dx'
// CHECK:STDOUT:   │   │ │ ╭─IdentifierNameNotBeforeSignature 'dx'
// CHECK:STDOUT:   │   │ │ ├─BindingPatternTypeStart 'dx'
// CHECK:STDOUT:   │   │ │ ├─IntTypeLiteral 'i64'
// CHECK:STDOUT:   │   │ ├─LetBindingPattern 'dx'
// CHECK:STDOUT:   │   ├─ExplicitParamList ')'
// CHECK:STDOUT:   │ ╭─FunctionDefinitionStart '{'
// CHECK:STDOUT:   │ │     ╭─SelfValueNameExpr 'p'
// CHECK:STDOUT:   │ │     ├─IdentifierNameNotBeforeSignature 'x'
// CHECK:STDOUT:   │ │   ╭─MemberAccessExpr '.'
// CHECK:STDOUT:   │ │   ├─IdentifierNameExpr 'dx'
// CHECK:STDOUT:   │ │ ╭─InfixOperatorPlusEqual '+='
// CHECK:STDOUT:   │ ├─ExprStatement 'dx'
// CHECK:STDOUT:   ├─FunctionDefinition '}'
// CHECK:STDOUT:   │   ╭─FunctionIntroducer 'fn'
// CHECK:STDOUT:   │   ├─IdentifierNameMaybeBeforeSignature 'make'
// CHECK:STDOUT:   │   │ ╭─ExplicitParamListStart '('
// CHECK:STDOUT:   │   ├─ExplicitParamList ')'
// CHECK:STDOUT:   │   │ ╭─IdentifierNameExpr 'Point'
// CHECK:STDOUT:   │   ├─ReturnType 'Point'
// CHECK:STDOUT:   │ ╭─FunctionDefinitionStart '{'
// CHECK:STDOUT:   │ │ ╭─ReturnStatementStart 'return'
// CHECK:STDOUT:   │ │ │   ╭─StructLiteralStart '{'
// CHECK:STDOUT:   │ │ │   │   ╭─IdentifierNameNotBeforeSignature 'x'
// CHECK:STDOUT:   │ │ │   │ ╭─StructFieldDesignator 'x'
// CHECK:STDOUT:   │ │ │   │ ├─IntLiteral '1'
// CHECK:STDOUT:   │ │ │   ├─StructLiteralField ':'
// CHECK:STDOUT:   │ │ │   ├─StructLiteralComma ','
// CHECK:STDOUT:   │ │ │   │   ╭─IdentifierNameNotBeforeSignature 'y'
// CHECK:STDOUT:   │ │ │   │ ╭─StructFieldDesignator 'y'
// CHECK:STDOUT:   │ │ │   │ ├─IntLiteral '2'
// CHECK:STDOUT:   │ │ │   ├─StructLiteralField ':'
// CHECK:STDOUT:   │ │ │ ╭─StructLiteral '}'
// CHECK:STDOUT:   │ │ │ ├─IdentifierNameExpr 'Point'
// CHECK:STDOUT:   │ │ ├─GoCompositeLiteral '{'
// CHECK:STDOUT:   │ ├─ReturnStatement ';'
// CHECK:STDOUT:   ├─FunctionDefinition '}'
// CHECK:STDOUT:   ├─FileEnd ''
// CHECK:STDOUT:   (root)
