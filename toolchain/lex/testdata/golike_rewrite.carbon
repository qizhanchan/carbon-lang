// Part of the Carbon Language project, under the Apache License v2.0 with LLVM
// Exceptions. See /LICENSE for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
// AUTOUPDATE
// TIP: To test this file alone, run:
// TIP:   bazel test //toolchain/testing:file_test --test_arg=--file_tests=toolchain/lex/testdata/golike_rewrite.carbon
// TIP: To dump output, run:
// TIP:   bazel run //toolchain/testing:file_test -- --dump_output --file_tests=toolchain/lex/testdata/golike_rewrite.carbon

// --- basic.gol
// CHECK:STDOUT: - filename: basic.gol
// CHECK:STDOUT:   tokens:
// `.gol` files are rewritten from Go-style syntax into Carbon tokens.
package main

func add(a, b int) int {
// CHECK:STDOUT:   - { index:  1, kind:              "Fn", line: {{ *}}[[@LINE-1]], column:  1, indent: 1, spelling: "fn", has_leading_space: true }
// CHECK:STDOUT:   - { index:  2, kind:      "Identifier", line: {{ *}}[[@LINE-2]], column:  6, indent: 1, spelling: "add", identifier: 2, has_leading_space: true }
// CHECK:STDOUT:   - { index:  3, kind:       "OpenParen", line: {{ *}}[[@LINE-3]], column:  9, indent: 1, spelling: "(", closing_token: 11 }
// CHECK:STDOUT:   - { index:  4, kind:      "Identifier", line: {{ *}}[[@LINE-4]], column: 10, indent: 1, spelling: "a", identifier: 3 }
// CHECK:STDOUT:   - { index:  5, kind:           "Colon", line: {{ *}}[[@LINE-5]], column: 10, indent: 1, spelling: ":" }
// CHECK:STDOUT:   - { index:  6, kind:  "IntTypeLiteral", line: {{ *}}[[@LINE-6]], column: 15, indent: 1, spelling: "i64", has_leading_space: true }
// CHECK:STDOUT:   - { index:  7, kind:           "Comma", line: {{ *}}[[@LINE-7]], column: 13, indent: 1, spelling: "," }
// CHECK:STDOUT:   - { index:  8, kind:      "Identifier", line: {{ *}}[[@LINE-8]], column: 13, indent: 1, spelling: "b", identifier: 4, has_leading_space: true }
// CHECK:STDOUT:   - { index:  9, kind:           "Colon", line: {{ *}}[[@LINE-9]], column: 13, indent: 1, spelling: ":" }
// CHECK:STDOUT:   - { index: 10, kind:  "IntTypeLiteral", line: {{ *}}[[@LINE-10]], column: 15, indent: 1, spelling: "i64", has_leading_space: true }
// CHECK:STDOUT:   - { index: 11, kind:      "CloseParen", line: {{ *}}[[@LINE-11]], column: 18, indent: 1, spelling: ")", opening_token: 3 }
// CHECK:STDOUT:   - { index: 12, kind:    "MinusGreater", line: {{ *}}[[@LINE-12]], column: 20, indent: 1, spelling: "->", has_leading_space: true }
// CHECK:STDOUT:   - { index: 13, kind:  "IntTypeLiteral", line: {{ *}}[[@LINE-13]], column: 20, indent: 1, spelling: "i64", has_leading_space: true }
// CHECK:STDOUT:   - { index: 14, kind:  "OpenCurlyBrace", line: {{ *}}[[@LINE-14]], column: 24, indent: 1, spelling: "{", closing_token: 46, has_leading_space: true }
	s := a + b
// CHECK:STDOUT:   - { index: 15, kind:             "Var", line: {{ *}}[[@LINE-1]], column:  2, indent: 2, spelling: "var", has_leading_space: true }
// CHECK:STDOUT:   - { index: 16, kind:      "Identifier", line: {{ *}}[[@LINE-2]], column:  2, indent: 2, spelling: "s", identifier: 6, has_leading_space: true }
// CHECK:STDOUT:   - { index: 17, kind:           "Colon", line: {{ *}}[[@LINE-3]], column:  4, indent: 2, spelling: ":" }
// CHECK:STDOUT:   - { index: 18, kind:          "TypeOf", line: {{ *}}[[@LINE-4]], column:  7, indent: 2, spelling: "typeof", has_leading_space: true }
// CHECK:STDOUT:   - { index: 19, kind:       "OpenParen", line: {{ *}}[[@LINE-5]], column:  7, indent: 2, spelling: "(", closing_token: 23 }
// CHECK:STDOUT:   - { index: 20, kind:      "Identifier", line: {{ *}}[[@LINE-6]], column:  7, indent: 2, spelling: "a", identifier: 3 }
// CHECK:STDOUT:   - { index: 21, kind:            "Plus", line: {{ *}}[[@LINE-7]], column:  9, indent: 2, spelling: "+", has_leading_space: true }
// CHECK:STDOUT:   - { index: 22, kind:      "Identifier", line: {{ *}}[[@LINE-8]], column: 11, indent: 2, spelling: "b", identifier: 4, has_leading_space: true }
// CHECK:STDOUT:   - { index: 23, kind:      "CloseParen", line: {{ *}}[[@LINE-9]], column: 11, indent: 2, spelling: ")", opening_token: 19 }
// CHECK:STDOUT:   - { index: 24, kind:           "Equal", line: {{ *}}[[@LINE-10]], column:  4, indent: 2, spelling: "=", has_leading_space: true }
// CHECK:STDOUT:   - { index: 25, kind:      "Identifier", line: {{ *}}[[@LINE-11]], column:  7, indent: 2, spelling: "a", identifier: 3, has_leading_space: true }
// CHECK:STDOUT:   - { index: 26, kind:            "Plus", line: {{ *}}[[@LINE-12]], column:  9, indent: 2, spelling: "+", has_leading_space: true }
// CHECK:STDOUT:   - { index: 27, kind:      "Identifier", line: {{ *}}[[@LINE-13]], column: 11, indent: 2, spelling: "b", identifier: 4, has_leading_space: true }
// CHECK:STDOUT:   - { index: 28, kind:            "Semi", line: {{ *}}[[@LINE-14]], column: 11, indent: 2, spelling: ";" }
	if s > 0 && !false {
// CHECK:STDOUT:   - { index: 29, kind:              "If", line: {{ *}}[[@LINE-1]], column:  2, indent: 2, spelling: "if", has_leading_space: true }
// CHECK:STDOUT:   - { index: 30, kind:       "OpenParen", line: {{ *}}[[@LINE-2]], column:  5, indent: 2, spelling: "(", closing_token: 37, has_leading_space: true }
// CHECK:STDOUT:   - { index: 31, kind:      "Identifier", line: {{ *}}[[@LINE-3]], column:  5, indent: 2, spelling: "s", identifier: 6 }
// CHECK:STDOUT:   - { index: 32, kind:         "Greater", line: {{ *}}[[@LINE-4]], column:  7, indent: 2, spelling: ">", has_leading_space: true }
// CHECK:STDOUT:   - { index: 33, kind:      "IntLiteral", line: {{ *}}[[@LINE-5]], column:  9, indent: 2, spelling: "0", value: "0", has_leading_space: true }
// CHECK:STDOUT:   - { index: 34, kind:             "And", line: {{ *}}[[@LINE-6]], column: 11, indent: 2, spelling: "and", has_leading_space: true }
// CHECK:STDOUT:   - { index: 35, kind:             "Not", line: {{ *}}[[@LINE-7]], column: 14, indent: 2, spelling: "not", has_leading_space: true }
// CHECK:STDOUT:   - { index: 36, kind:           "False", line: {{ *}}[[@LINE-8]], column: 15, indent: 2, spelling: "false", has_leading_space: true }
// CHECK:STDOUT:   - { index: 37, kind:      "CloseParen", line: {{ *}}[[@LINE-9]], column: 15, indent: 2, spelling: ")", opening_token: 30 }
// CHECK:STDOUT:   - { index: 38, kind:  "OpenCurlyBrace", line: {{ *}}[[@LINE-10]], column: 21, indent: 2, spelling: "{", closing_token: 42, has_leading_space: true }
		s++
// CHECK:STDOUT:   - { index: 39, kind:        "PlusPlus", line: {{ *}}[[@LINE-1]], column:  4, indent: 3, spelling: "++", has_leading_space: true }
// CHECK:STDOUT:   - { index: 40, kind:      "Identifier", line: {{ *}}[[@LINE-2]], column:  3, indent: 3, spelling: "s", identifier: 6 }
// CHECK:STDOUT:   - { index: 41, kind:            "Semi", line: {{ *}}[[@LINE-3]], column:  4, indent: 3, spelling: ";" }
	}
// CHECK:STDOUT:   - { index: 42, kind: "CloseCurlyBrace", line: {{ *}}[[@LINE-1]], column:  2, indent: 2, spelling: "}", opening_token: 38, has_leading_space: true }
	return s
// CHECK:STDOUT:   - { index: 43, kind:          "Return", line: {{ *}}[[@LINE-1]], column:  2, indent: 2, spelling: "return", has_leading_space: true }
// CHECK:STDOUT:   - { index: 44, kind:      "Identifier", line: {{ *}}[[@LINE-2]], column:  9, indent: 2, spelling: "s", identifier: 6, has_leading_space: true }
// CHECK:STDOUT:   - { index: 45, kind:            "Semi", line: {{ *}}[[@LINE-3]], column:  9, indent: 2, spelling: ";" }
}
// CHECK:STDOUT:   - { index: 46, kind: "CloseCurlyBrace", line: {{ *}}[[@LINE-1]], column:  1, indent: 1, spelling: "}", opening_token: 14, has_leading_space: true }

// --- for_continue.gol
// CHECK:STDOUT: - filename: for_continue.gol
// CHECK:STDOUT:   tokens:
package main

func f(n int) int {
// CHECK:STDOUT:   - { index:  1, kind:              "Fn", line: {{ *}}[[@LINE-1]], column:  1, indent: 1, spelling: "fn", has_leading_space: true }
// CHECK:STDOUT:   - { index:  2, kind:      "Identifier", line: {{ *}}[[@LINE-2]], column:  6, indent: 1, spelling: "f", identifier: 2, has_leading_space: true }
// CHECK:STDOUT:   - { index:  3, kind:       "OpenParen", line: {{ *}}[[@LINE-3]], column:  7, indent: 1, spelling: "(", closing_token: 7 }
// CHECK:STDOUT:   - { index:  4, kind:      "Identifier", line: {{ *}}[[@LINE-4]], column:  8, indent: 1, spelling: "n", identifier: 3 }
// CHECK:STDOUT:   - { index:  5, kind:           "Colon", line: {{ *}}[[@LINE-5]], column:  8, indent: 1, spelling: ":" }
// CHECK:STDOUT:   - { index:  6, kind:  "IntTypeLiteral", line: {{ *}}[[@LINE-6]], column: 10, indent: 1, spelling: "i64", has_leading_space: true }
// CHECK:STDOUT:   - { index:  7, kind:      "CloseParen", line: {{ *}}[[@LINE-7]], column: 13, indent: 1, spelling: ")", opening_token: 3 }
// CHECK:STDOUT:   - { index:  8, kind:    "MinusGreater", line: {{ *}}[[@LINE-8]], column: 15, indent: 1, spelling: "->", has_leading_space: true }
// CHECK:STDOUT:   - { index:  9, kind:  "IntTypeLiteral", line: {{ *}}[[@LINE-9]], column: 15, indent: 1, spelling: "i64", has_leading_space: true }
// CHECK:STDOUT:   - { index: 10, kind:  "OpenCurlyBrace", line: {{ *}}[[@LINE-10]], column: 19, indent: 1, spelling: "{", closing_token: 90, has_leading_space: true }
	var s int
// CHECK:STDOUT:   - { index: 11, kind:             "Var", line: {{ *}}[[@LINE-1]], column:  2, indent: 2, spelling: "var", has_leading_space: true }
// CHECK:STDOUT:   - { index: 12, kind:      "Identifier", line: {{ *}}[[@LINE-2]], column:  6, indent: 2, spelling: "s", identifier: 5, has_leading_space: true }
// CHECK:STDOUT:   - { index: 13, kind:           "Colon", line: {{ *}}[[@LINE-3]], column:  6, indent: 2, spelling: ":" }
// CHECK:STDOUT:   - { index: 14, kind:  "IntTypeLiteral", line: {{ *}}[[@LINE-4]], column:  8, indent: 2, spelling: "i64", has_leading_space: true }
// CHECK:STDOUT:   - { index: 15, kind:           "Equal", line: {{ *}}[[@LINE-5]], column:  6, indent: 2, spelling: "=", has_leading_space: true }
// CHECK:STDOUT:   - { index: 16, kind:      "IntLiteral", line: {{ *}}[[@LINE-6]], column:  6, indent: 2, spelling: "0", value: "0", has_leading_space: true }
// CHECK:STDOUT:   - { index: 17, kind:            "Semi", line: {{ *}}[[@LINE-7]], column:  8, indent: 2, spelling: ";" }
	for i := 0; i < n; i++ {
// CHECK:STDOUT:   - { index: 18, kind:              "If", line: {{ *}}[[@LINE-1]], column:  2, indent: 2, spelling: "if", has_leading_space: true }
// CHECK:STDOUT:   - { index: 19, kind:       "OpenParen", line: {{ *}}[[@LINE-2]], column:  2, indent: 2, spelling: "(", closing_token: 21, has_leading_space: true }
// CHECK:STDOUT:   - { index: 20, kind:            "True", line: {{ *}}[[@LINE-3]], column:  2, indent: 2, spelling: "true" }
// CHECK:STDOUT:   - { index: 21, kind:      "CloseParen", line: {{ *}}[[@LINE-4]], column:  2, indent: 2, spelling: ")", opening_token: 19 }
// CHECK:STDOUT:   - { index: 22, kind:  "OpenCurlyBrace", line: {{ *}}[[@LINE-5]], column:  2, indent: 2, spelling: "{", closing_token: 86, has_leading_space: true }
// CHECK:STDOUT:   - { index: 23, kind:             "Var", line: {{ *}}[[@LINE-6]], column:  6, indent: 2, spelling: "var", has_leading_space: true }
// CHECK:STDOUT:   - { index: 24, kind:      "Identifier", line: {{ *}}[[@LINE-7]], column:  6, indent: 2, spelling: "i", identifier: 6, has_leading_space: true }
// CHECK:STDOUT:   - { index: 25, kind:           "Colon", line: {{ *}}[[@LINE-8]], column:  8, indent: 2, spelling: ":" }
// CHECK:STDOUT:   - { index: 26, kind:  "IntTypeLiteral", line: {{ *}}[[@LINE-9]], column: 11, indent: 2, spelling: "i64", has_leading_space: true }
// CHECK:STDOUT:   - { index: 27, kind:           "Equal", line: {{ *}}[[@LINE-10]], column:  8, indent: 2, spelling: "=", has_leading_space: true }
// CHECK:STDOUT:   - { index: 28, kind:      "IntLiteral", line: {{ *}}[[@LINE-11]], column: 11, indent: 2, spelling: "0", value: "0", has_leading_space: true }
// CHECK:STDOUT:   - { index: 29, kind:            "Semi", line: {{ *}}[[@LINE-12]], column: 11, indent: 2, spelling: ";" }
// CHECK:STDOUT:   - { index: 30, kind:             "Var", line: {{ *}}[[@LINE-13]], column:  2, indent: 2, spelling: "var", has_leading_space: true }
// CHECK:STDOUT:   - { index: 31, kind:      "Identifier", line: {{ *}}[[@LINE-14]], column:  2, indent: 2, spelling: "golike_for_first_0", identifier: 7, has_leading_space: true }
// CHECK:STDOUT:   - { index: 32, kind:           "Colon", line: {{ *}}[[@LINE-15]], column:  2, indent: 2, spelling: ":" }
// CHECK:STDOUT:   - { index: 33, kind:            "Bool", line: {{ *}}[[@LINE-16]], column:  2, indent: 2, spelling: "bool", has_leading_space: true }
// CHECK:STDOUT:   - { index: 34, kind:           "Equal", line: {{ *}}[[@LINE-17]], column:  2, indent: 2, spelling: "=", has_leading_space: true }
// CHECK:STDOUT:   - { index: 35, kind:            "True", line: {{ *}}[[@LINE-18]], column:  2, indent: 2, spelling: "true", has_leading_space: true }
// CHECK:STDOUT:   - { index: 36, kind:            "Semi", line: {{ *}}[[@LINE-19]], column:  2, indent: 2, spelling: ";" }
// CHECK:STDOUT:   - { index: 37, kind:           "While", line: {{ *}}[[@LINE-20]], column:  2, indent: 2, spelling: "while", has_leading_space: true }
// CHECK:STDOUT:   - { index: 38, kind:       "OpenParen", line: {{ *}}[[@LINE-21]], column:  2, indent: 2, spelling: "(", closing_token: 40, has_leading_space: true }
// CHECK:STDOUT:   - { index: 39, kind:            "True", line: {{ *}}[[@LINE-22]], column:  2, indent: 2, spelling: "true" }
// CHECK:STDOUT:   - { index: 40, kind:      "CloseParen", line: {{ *}}[[@LINE-23]], column:  2, indent: 2, spelling: ")", opening_token: 38 }
// CHECK:STDOUT:   - { index: 41, kind:  "OpenCurlyBrace", line: {{ *}}[[@LINE-24]], column: 25, indent: 2, spelling: "{", closing_token: 85, has_leading_space: true }
// CHECK:STDOUT:   - { index: 42, kind:              "If", line: {{ *}}[[@LINE-25]], column: 19, indent: 2, spelling: "if", has_leading_space: true }
// CHECK:STDOUT:   - { index: 43, kind:       "OpenParen", line: {{ *}}[[@LINE-26]], column: 19, indent: 2, spelling: "(", closing_token: 45, has_leading_space: true }
// CHECK:STDOUT:   - { index: 44, kind:      "Identifier", line: {{ *}}[[@LINE-27]], column: 19, indent: 2, spelling: "golike_for_first_0", identifier: 7 }
// CHECK:STDOUT:   - { index: 45, kind:      "CloseParen", line: {{ *}}[[@LINE-28]], column: 19, indent: 2, spelling: ")", opening_token: 43 }
// CHECK:STDOUT:   - { index: 46, kind:  "OpenCurlyBrace", line: {{ *}}[[@LINE-29]], column: 19, indent: 2, spelling: "{", closing_token: 51, has_leading_space: true }
// CHECK:STDOUT:   - { index: 47, kind:      "Identifier", line: {{ *}}[[@LINE-30]], column: 19, indent: 2, spelling: "golike_for_first_0", identifier: 7, has_leading_space: true }
// CHECK:STDOUT:   - { index: 48, kind:           "Equal", line: {{ *}}[[@LINE-31]], column: 19, indent: 2, spelling: "=", has_leading_space: true }
// CHECK:STDOUT:   - { index: 49, kind:           "False", line: {{ *}}[[@LINE-32]], column: 19, indent: 2, spelling: "false", has_leading_space: true }
// CHECK:STDOUT:   - { index: 50, kind:            "Semi", line: {{ *}}[[@LINE-33]], column: 19, indent: 2, spelling: ";" }
// CHECK:STDOUT:   - { index: 51, kind: "CloseCurlyBrace", line: {{ *}}[[@LINE-34]], column: 19, indent: 2, spelling: "}", opening_token: 46, has_leading_space: true }
// CHECK:STDOUT:   - { index: 52, kind:            "Else", line: {{ *}}[[@LINE-35]], column: 19, indent: 2, spelling: "else", has_leading_space: true }
// CHECK:STDOUT:   - { index: 53, kind:  "OpenCurlyBrace", line: {{ *}}[[@LINE-36]], column: 19, indent: 2, spelling: "{", closing_token: 57, has_leading_space: true }
// CHECK:STDOUT:   - { index: 54, kind:        "PlusPlus", line: {{ *}}[[@LINE-37]], column: 22, indent: 2, spelling: "++", has_leading_space: true }
// CHECK:STDOUT:   - { index: 55, kind:      "Identifier", line: {{ *}}[[@LINE-38]], column: 21, indent: 2, spelling: "i", identifier: 6 }
// CHECK:STDOUT:   - { index: 56, kind:            "Semi", line: {{ *}}[[@LINE-39]], column: 22, indent: 2, spelling: ";" }
// CHECK:STDOUT:   - { index: 57, kind: "CloseCurlyBrace", line: {{ *}}[[@LINE-40]], column: 19, indent: 2, spelling: "}", opening_token: 53, has_leading_space: true }
// CHECK:STDOUT:   - { index: 58, kind:              "If", line: {{ *}}[[@LINE-41]], column: 12, indent: 2, spelling: "if", has_leading_space: true }
// CHECK:STDOUT:   - { index: 59, kind:       "OpenParen", line: {{ *}}[[@LINE-42]], column: 12, indent: 2, spelling: "(", closing_token: 66, has_leading_space: true }
// CHECK:STDOUT:   - { index: 60, kind:             "Not", line: {{ *}}[[@LINE-43]], column: 12, indent: 2, spelling: "not" }
// CHECK:STDOUT:   - { index: 61, kind:       "OpenParen", line: {{ *}}[[@LINE-44]], column: 12, indent: 2, spelling: "(", closing_token: 65, has_leading_space: true }
// CHECK:STDOUT:   - { index: 62, kind:      "Identifier", line: {{ *}}[[@LINE-45]], column: 14, indent: 2, spelling: "i", identifier: 6 }
// CHECK:STDOUT:   - { index: 63, kind:            "Less", line: {{ *}}[[@LINE-46]], column: 16, indent: 2, spelling: "<", has_leading_space: true }
// CHECK:STDOUT:   - { index: 64, kind:      "Identifier", line: {{ *}}[[@LINE-47]], column: 18, indent: 2, spelling: "n", identifier: 3, has_leading_space: true }
// CHECK:STDOUT:   - { index: 65, kind:      "CloseParen", line: {{ *}}[[@LINE-48]], column: 19, indent: 2, spelling: ")", opening_token: 61 }
// CHECK:STDOUT:   - { index: 66, kind:      "CloseParen", line: {{ *}}[[@LINE-49]], column: 19, indent: 2, spelling: ")", opening_token: 59 }
// CHECK:STDOUT:   - { index: 67, kind:  "OpenCurlyBrace", line: {{ *}}[[@LINE-50]], column: 19, indent: 2, spelling: "{", closing_token: 70, has_leading_space: true }
// CHECK:STDOUT:   - { index: 68, kind:           "Break", line: {{ *}}[[@LINE-51]], column: 19, indent: 2, spelling: "break", has_leading_space: true }
// CHECK:STDOUT:   - { index: 69, kind:            "Semi", line: {{ *}}[[@LINE-52]], column: 19, indent: 2, spelling: ";" }
// CHECK:STDOUT:   - { index: 70, kind: "CloseCurlyBrace", line: {{ *}}[[@LINE-53]], column: 19, indent: 2, spelling: "}", opening_token: 67, has_leading_space: true }
		if i == 2 {
// CHECK:STDOUT:   - { index: 71, kind:              "If", line: {{ *}}[[@LINE-1]], column:  3, indent: 3, spelling: "if", has_leading_space: true }
// CHECK:STDOUT:   - { index: 72, kind:       "OpenParen", line: {{ *}}[[@LINE-2]], column:  6, indent: 3, spelling: "(", closing_token: 76, has_leading_space: true }
// CHECK:STDOUT:   - { index: 73, kind:      "Identifier", line: {{ *}}[[@LINE-3]], column:  6, indent: 3, spelling: "i", identifier: 6 }
// CHECK:STDOUT:   - { index: 74, kind:      "EqualEqual", line: {{ *}}[[@LINE-4]], column:  8, indent: 3, spelling: "==", has_leading_space: true }
// CHECK:STDOUT:   - { index: 75, kind:      "IntLiteral", line: {{ *}}[[@LINE-5]], column: 11, indent: 3, spelling: "2", value: "2", has_leading_space: true }
// CHECK:STDOUT:   - { index: 76, kind:      "CloseParen", line: {{ *}}[[@LINE-6]], column: 11, indent: 3, spelling: ")", opening_token: 72 }
// CHECK:STDOUT:   - { index: 77, kind:  "OpenCurlyBrace", line: {{ *}}[[@LINE-7]], column: 13, indent: 3, spelling: "{", closing_token: 80, has_leading_space: true }
			continue
// CHECK:STDOUT:   - { index: 78, kind:        "Continue", line: {{ *}}[[@LINE-1]], column:  4, indent: 4, spelling: "continue", has_leading_space: true }
// CHECK:STDOUT:   - { index: 79, kind:            "Semi", line: {{ *}}[[@LINE-2]], column:  4, indent: 4, spelling: ";" }
		}
// CHECK:STDOUT:   - { index: 80, kind: "CloseCurlyBrace", line: {{ *}}[[@LINE-1]], column:  3, indent: 3, spelling: "}", opening_token: 77, has_leading_space: true }
		s += i
// CHECK:STDOUT:   - { index: 81, kind:      "Identifier", line: {{ *}}[[@LINE-1]], column:  3, indent: 3, spelling: "s", identifier: 5, has_leading_space: true }
// CHECK:STDOUT:   - { index: 82, kind:       "PlusEqual", line: {{ *}}[[@LINE-2]], column:  5, indent: 3, spelling: "+=", has_leading_space: true }
// CHECK:STDOUT:   - { index: 83, kind:      "Identifier", line: {{ *}}[[@LINE-3]], column:  8, indent: 3, spelling: "i", identifier: 6, has_leading_space: true }
// CHECK:STDOUT:   - { index: 84, kind:            "Semi", line: {{ *}}[[@LINE-4]], column:  8, indent: 3, spelling: ";" }
	}
// CHECK:STDOUT:   - { index: 85, kind: "CloseCurlyBrace", line: {{ *}}[[@LINE-1]], column:  2, indent: 2, spelling: "}", opening_token: 41, has_leading_space: true }
// CHECK:STDOUT:   - { index: 86, kind: "CloseCurlyBrace", line: {{ *}}[[@LINE-2]], column:  2, indent: 2, spelling: "}", opening_token: 22, has_leading_space: true }
	return s
// CHECK:STDOUT:   - { index: 87, kind:          "Return", line: {{ *}}[[@LINE-1]], column:  2, indent: 2, spelling: "return", has_leading_space: true }
// CHECK:STDOUT:   - { index: 88, kind:      "Identifier", line: {{ *}}[[@LINE-2]], column:  9, indent: 2, spelling: "s", identifier: 5, has_leading_space: true }
// CHECK:STDOUT:   - { index: 89, kind:            "Semi", line: {{ *}}[[@LINE-3]], column:  9, indent: 2, spelling: ";" }
}
// CHECK:STDOUT:   - { index: 90, kind: "CloseCurlyBrace", line: {{ *}}[[@LINE-1]], column:  1, indent: 1, spelling: "}", opening_token: 10, has_leading_space: true }

// --- fail_unsupported.gol
// CHECK:STDOUT: - filename: fail_unsupported.gol
// CHECK:STDOUT:   tokens:
package main

// CHECK:STDERR:        ╭─┤ fail_unsupported.gol:[[@LINE+8]]:1
// CHECK:STDERR: ->     │ type T struct{}
// CHECK:STDERR:        · ┳━━━
// CHECK:STDERR:        · ┗━━┫ error: Go-style syntax not supported by this prototype: only `package`,
// CHECK:STDERR:        ·    ┃        `import`, `func` and `var` declarations are supported at file scope
// CHECK:STDERR:        ·    ┃        [GoLikeUnsupported]
// CHECK:STDERR:        ╰────
// CHECK:STDERR:
type T struct{}

func g() {
// CHECK:STDOUT:   - { index: 1, kind:              "Fn", line: {{ *}}[[@LINE-1]], column:   1, indent: 1, spelling: "fn", has_leading_space: true }
// CHECK:STDOUT:   - { index: 2, kind:      "Identifier", line: {{ *}}[[@LINE-2]], column:   6, indent: 1, spelling: "g", identifier: 4, has_leading_space: true }
// CHECK:STDOUT:   - { index: 3, kind:       "OpenParen", line: {{ *}}[[@LINE-3]], column:   7, indent: 1, spelling: "(", closing_token: 4 }
// CHECK:STDOUT:   - { index: 4, kind:      "CloseParen", line: {{ *}}[[@LINE-4]], column:   8, indent: 1, spelling: ")", opening_token: 3 }
// CHECK:STDOUT:   - { index: 5, kind:  "OpenCurlyBrace", line: {{ *}}[[@LINE-5]], column:  10, indent: 1, spelling: "{", closing_token: 6, has_leading_space: true }
// CHECK:STDERR:        ╭─┤ fail_unsupported.gol:[[@LINE+8]]:2
// CHECK:STDERR: ->     │         switch 1 {
// CHECK:STDERR:        ·         ┳━━━━━
// CHECK:STDERR:        ·         ┗━━┫ error: Go-style syntax not supported by this prototype: `switch` is
// CHECK:STDERR:        ·            ┃        not supported yet
// CHECK:STDERR:        ·            ┃        [GoLikeUnsupported]
// CHECK:STDERR:        ╰────
// CHECK:STDERR:
	switch 1 {
	}
}
// CHECK:STDOUT:   - { index: 6, kind: "CloseCurlyBrace", line: {{ *}}[[@LINE-1]], column:   1, indent: 1, spelling: "}", opening_token: 5, has_leading_space: true }
