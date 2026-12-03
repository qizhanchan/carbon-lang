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
// CHECK:STDERR:        ·            ┗━━┫ error: Go-style syntax not supported by this prototype: only
// CHECK:STDERR:        ·               ┃        `struct` types are supported yet
// CHECK:STDERR:        ·               ┃        [GoLikeParseUnsupported]
// CHECK:STDERR:        ╰────
// CHECK:STDERR:
type Shape interface{}

// CHECK:STDERR:        ╭─┤ fail_unsupported.gol:[[@LINE+8]]:15
// CHECK:STDERR: ->     │ func f(a int) (int, int) {
// CHECK:STDERR:        ·               ┳
// CHECK:STDERR:        ·               ┗━━┫ error: Go-style syntax not supported by this prototype:
// CHECK:STDERR:        ·                  ┃        multiple results are not supported yet
// CHECK:STDERR:        ·                  ┃        [GoLikeParseUnsupported]
// CHECK:STDERR:        ╰────
// CHECK:STDERR:
func f(a int) (int, int) {
// CHECK:STDERR:        ╭─┤ fail_unsupported.gol:[[@LINE+8]]:11
// CHECK:STDERR: ->     │         for i := range a {
// CHECK:STDERR:        ·                  ┳━━━━
// CHECK:STDERR:        ·                  ┗━━┫ error: Go-style syntax not supported by this prototype:
// CHECK:STDERR:        ·                     ┃        `range` loops are not supported yet
// CHECK:STDERR:        ·                     ┃        [GoLikeParseUnsupported]
// CHECK:STDERR:        ╰────
// CHECK:STDERR:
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
// CHECK:STDOUT:   │   ├─ReturnType '(' has_error
// CHECK:STDOUT:   │ ╭─FunctionDefinitionStart '{' has_error
// CHECK:STDOUT:   │ ├─InvalidParse 'for' has_error
// CHECK:STDOUT:   │ ├─InvalidParse 'switch' has_error
// CHECK:STDOUT:   │ │ ╭─ReturnStatementStart 'return' has_error
// CHECK:STDOUT:   │ │ ├─IdentifierNameExpr 'a'
// CHECK:STDOUT:   │ ├─ReturnStatement ';' has_error
// CHECK:STDOUT:   ├─FunctionDefinition '}' has_error
// CHECK:STDOUT:   ├─FileEnd ''
// CHECK:STDOUT:   (root)
