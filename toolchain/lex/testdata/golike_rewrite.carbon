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
// `.gol` files get Go's automatic semicolons, keywords and type names.
package main

import "fmt"
// CHECK:STDOUT:   - { index:  1, kind:          "Import", line: {{ *}}[[@LINE-1]], column:   1, indent: 1, spelling: "import", has_leading_space: true }
// CHECK:STDOUT:   - { index:  2, kind:             "Cpp", line: {{ *}}[[@LINE-2]], column:   1, indent: 1, spelling: "Cpp", has_leading_space: true }
// CHECK:STDOUT:   - { index:  3, kind:         "Library", line: {{ *}}[[@LINE-3]], column:   1, indent: 1, spelling: "library", has_leading_space: true }
// CHECK:STDOUT:   - { index:  4, kind:   "StringLiteral", line: {{ *}}[[@LINE-4]], column:   1, indent: 1, spelling: "\"golike.h\"", value: "golike.h", has_leading_space: true }
// CHECK:STDOUT:   - { index:  5, kind:            "Semi", line: {{ *}}[[@LINE-5]], column:   1, indent: 1, spelling: ";" }

func main() {
// CHECK:STDOUT:   - { index:  6, kind:              "Fn", line: {{ *}}[[@LINE-1]], column:   1, indent: 1, spelling: "fn", has_leading_space: true }
// CHECK:STDOUT:   - { index:  7, kind:      "Identifier", line: {{ *}}[[@LINE-2]], column:   6, indent: 1, spelling: "Run", identifier: 7, has_leading_space: true }
// CHECK:STDOUT:   - { index:  8, kind:       "OpenParen", line: {{ *}}[[@LINE-3]], column:  10, indent: 1, spelling: "(", closing_token: 9 }
// CHECK:STDOUT:   - { index:  9, kind:      "CloseParen", line: {{ *}}[[@LINE-4]], column:  11, indent: 1, spelling: ")", opening_token: 8 }
// CHECK:STDOUT:   - { index: 10, kind:  "OpenCurlyBrace", line: {{ *}}[[@LINE-5]], column:  13, indent: 1, spelling: "{", closing_token: 30, has_leading_space: true }
	ok := true && !false || fn
// CHECK:STDOUT:   - { index: 11, kind:      "Identifier", line: {{ *}}[[@LINE-1]], column:   2, indent: 2, spelling: "ok", identifier: 2, has_leading_space: true }
// CHECK:STDOUT:   - { index: 12, kind:      "ColonEqual", line: {{ *}}[[@LINE-2]], column:   5, indent: 2, spelling: ":=", has_leading_space: true }
// CHECK:STDOUT:   - { index: 13, kind:            "True", line: {{ *}}[[@LINE-3]], column:   8, indent: 2, spelling: "true", has_leading_space: true }
// CHECK:STDOUT:   - { index: 14, kind:             "And", line: {{ *}}[[@LINE-4]], column:  13, indent: 2, spelling: "and", has_leading_space: true }
// CHECK:STDOUT:   - { index: 15, kind:             "Not", line: {{ *}}[[@LINE-5]], column:  16, indent: 2, spelling: "not", has_leading_space: true }
// CHECK:STDOUT:   - { index: 16, kind:           "False", line: {{ *}}[[@LINE-6]], column:  17, indent: 2, spelling: "false", has_leading_space: true }
// CHECK:STDOUT:   - { index: 17, kind:              "Or", line: {{ *}}[[@LINE-7]], column:  23, indent: 2, spelling: "or", has_leading_space: true }
// CHECK:STDOUT:   - { index: 18, kind:      "Identifier", line: {{ *}}[[@LINE-8]], column:  26, indent: 2, spelling: "fn", identifier: 6, has_leading_space: true }
// CHECK:STDOUT:   - { index: 19, kind:            "Semi", line: {{ *}}[[@LINE-9]], column:  26, indent: 2, spelling: ";" }
	fmt.Println(int(3))
// CHECK:STDOUT:   - { index: 20, kind:      "Identifier", line: {{ *}}[[@LINE-1]], column:   2, indent: 2, spelling: "fmt", identifier: 3, has_leading_space: true }
// CHECK:STDOUT:   - { index: 21, kind:          "Period", line: {{ *}}[[@LINE-2]], column:   5, indent: 2, spelling: "." }
// CHECK:STDOUT:   - { index: 22, kind:      "Identifier", line: {{ *}}[[@LINE-3]], column:   6, indent: 2, spelling: "Println", identifier: 4 }
// CHECK:STDOUT:   - { index: 23, kind:       "OpenParen", line: {{ *}}[[@LINE-4]], column:  13, indent: 2, spelling: "(", closing_token: 28 }
// CHECK:STDOUT:   - { index: 24, kind:  "IntTypeLiteral", line: {{ *}}[[@LINE-5]], column:  14, indent: 2, spelling: "i64" }
// CHECK:STDOUT:   - { index: 25, kind:       "OpenParen", line: {{ *}}[[@LINE-6]], column:  17, indent: 2, spelling: "(", closing_token: 27 }
// CHECK:STDOUT:   - { index: 26, kind:      "IntLiteral", line: {{ *}}[[@LINE-7]], column:  18, indent: 2, spelling: "3", value: "3" }
// CHECK:STDOUT:   - { index: 27, kind:      "CloseParen", line: {{ *}}[[@LINE-8]], column:  19, indent: 2, spelling: ")", opening_token: 25 }
// CHECK:STDOUT:   - { index: 28, kind:      "CloseParen", line: {{ *}}[[@LINE-9]], column:  20, indent: 2, spelling: ")", opening_token: 23 }
// CHECK:STDOUT:   - { index: 29, kind:            "Semi", line: {{ *}}[[@LINE-10]], column:  20, indent: 2, spelling: ";" }
}
// CHECK:STDOUT:   - { index: 30, kind: "CloseCurlyBrace", line: {{ *}}[[@LINE-1]], column:   1, indent: 1, spelling: "}", opening_token: 10, has_leading_space: true }
// CHECK:STDOUT:   - { index: 31, kind:            "Semi", line: {{ *}}[[@LINE-2]], column:   1, indent: 1, spelling: ";" }
