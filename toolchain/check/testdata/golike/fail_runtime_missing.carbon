// Part of the Carbon Language project, under the Apache License v2.0 with LLVM
// Exceptions. See /LICENSE for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
// INCLUDE-FILE: toolchain/testing/testdata/min_prelude/full.carbon
//
// AUTOUPDATE
// TIP: To test this file alone, run:
// TIP:   bazel test //toolchain/testing:file_test --test_arg=--file_tests=toolchain/check/testdata/golike/fail_runtime_missing.carbon
// TIP: To dump output, run:
// TIP:   bazel run //toolchain/testing:file_test -- --dump_output --file_tests=toolchain/check/testdata/golike/fail_runtime_missing.carbon

// --- golike.h
// A runtime without `Slice`.
namespace golike {}

// --- fail_runtime_missing.gol
package main

// CHECK:STDERR:        ╭─┤ fail_runtime_missing.gol:[[@LINE+13]]:16
// CHECK:STDERR: ->     │ func first(xs []int) {
// CHECK:STDERR:        ·                ━━┳━
// CHECK:STDERR:        ·                  ┗━━┫ error: `Slice` not found in the golike runtime `golike.h`
// CHECK:STDERR:        ·                     ┃        [GoLikeRuntimeNameNotFound]
// CHECK:STDERR:        ╰────
// CHECK:STDERR:
// CHECK:STDERR:        ╭─┤ fail_runtime_missing.gol:[[@LINE+6]]:12
// CHECK:STDERR: ->     │ func first(xs []int) {
// CHECK:STDERR:        ·            ━━━━┳━━━
// CHECK:STDERR:        ·                ┗━━┫ warning: binding `xs` unused [UnusedBinding]
// CHECK:STDERR:        ╰────
// CHECK:STDERR:
func first(xs []int) {
}
