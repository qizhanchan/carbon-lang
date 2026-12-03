// Part of the Carbon Language project, under the Apache License v2.0 with LLVM
// Exceptions. See /LICENSE for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
// INCLUDE-FILE: toolchain/testing/testdata/min_prelude/full.carbon
//
// AUTOUPDATE
// TIP: To test this file alone, run:
// TIP:   bazel test //toolchain/testing:file_test --test_arg=--file_tests=toolchain/check/testdata/golike/basics.carbon
// TIP: To dump output, run:
// TIP:   bazel run //toolchain/testing:file_test -- --dump_output --file_tests=toolchain/check/testdata/golike/basics.carbon

// --- basics.gol
package main

// CHECK:STDERR:        ╭─┤ basics.gol:[[@LINE+6]]:10
// CHECK:STDERR: ->     │ #include "golike.h"
// CHECK:STDERR:        ·          ━━━━━┳━━━━
// CHECK:STDERR:        ·               ┗━━┫ error: 'golike.h' file not found [CppInteropParseError]
// CHECK:STDERR:        ╰────
// CHECK:STDERR:
type Counter struct {
	n, total int
}

func (c *Counter) Add(v int) {
	c.n++
	c.total += v
}

func (c Counter) Mean() int {
	if c.n == 0 {
		return 0
	}
	return c.total / c.n
}

func sum(n int) int {
	var total int
	for i := 0; i < n; i++ {
		if i%2 == 0 {
			continue
		}
		total += i
	}
	c := Counter{n: 0, total: 0}
	c.Add(total)
	return c.Mean() + int(int32(1))
}
