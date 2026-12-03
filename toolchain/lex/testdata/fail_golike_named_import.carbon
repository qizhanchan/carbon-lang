// Part of the Carbon Language project, under the Apache License v2.0 with LLVM
// Exceptions. See /LICENSE for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
// AUTOUPDATE
// TIP: To test this file alone, run:
// TIP:   bazel test //toolchain/testing:file_test --test_arg=--file_tests=toolchain/lex/testdata/fail_golike_named_import.carbon
// TIP: To dump output, run:
// TIP:   bazel run //toolchain/testing:file_test -- --dump_output --file_tests=toolchain/lex/testdata/fail_golike_named_import.carbon

// --- fail_named_import.gol
// CHECK:STDOUT: - filename: fail_named_import.gol
// CHECK:STDOUT:   tokens:
package main

// CHECK:STDERR:        ╭─┤ fail_named_import.gol:[[@LINE+8]]:1
// CHECK:STDERR: ->     │ import m "math"
// CHECK:STDERR:        · ┳━━━━━
// CHECK:STDERR:        · ┗━━┫ error: Go-style syntax not supported by this prototype: named and dot
// CHECK:STDERR:        ·    ┃        imports are not supported
// CHECK:STDERR:        ·    ┃        [GoLikeUnsupported]
// CHECK:STDERR:        ╰────
// CHECK:STDERR:
import m "math"
// CHECK:STDOUT:   - { index: 1, kind:        "Import", line: {{ *}}[[@LINE-1]], column:   1, indent: 1, spelling: "import", has_leading_space: true }
// CHECK:STDOUT:   - { index: 2, kind:           "Cpp", line: {{ *}}[[@LINE-2]], column:   1, indent: 1, spelling: "Cpp", has_leading_space: true }
// CHECK:STDOUT:   - { index: 3, kind:       "Library", line: {{ *}}[[@LINE-3]], column:   1, indent: 1, spelling: "library", has_leading_space: true }
// CHECK:STDOUT:   - { index: 4, kind: "StringLiteral", line: {{ *}}[[@LINE-4]], column:   1, indent: 1, spelling: "\"golike.h\"", value: "golike.h", has_leading_space: true }
// CHECK:STDOUT:   - { index: 5, kind:          "Semi", line: {{ *}}[[@LINE-5]], column:   1, indent: 1, spelling: ";" }
