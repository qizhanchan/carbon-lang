// Part of the Carbon Language project, under the Apache License v2.0 with LLVM
// Exceptions. See /LICENSE for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
// INCLUDE-FILE: toolchain/testing/testdata/min_prelude/full.carbon
//
// AUTOUPDATE
// TIP: To test this file alone, run:
// TIP:   bazel test //toolchain/testing:file_test --test_arg=--file_tests=toolchain/check/testdata/golike/borrow.carbon
// TIP: To dump output, run:
// TIP:   bazel run //toolchain/testing:file_test -- --dump_output --file_tests=toolchain/check/testdata/golike/borrow.carbon

// --- golike.h
// The parts of the golike runtime the borrow checker looks at: `Vec` is
// move-only, `View` and `Slice` borrow.
namespace golike {
template <class T> class Slice {
 public:
  long long len() const { return 0; }
};
template <class T> class Vec {
 public:
  Vec() {}
  Vec(const Vec&) {}
  ~Vec() {}
  long long len() const { return 0; }
  Slice<T> slice_from(long long) { return {}; }
};
template <class T> class View {
 public:
  View() {}
  View(const Vec<T>&) {}
  long long len() const { return 0; }
};
}

// --- ok.gol
package main

type Stack struct {
	items Vec[int]
}

// CHECK:STDERR:        ╭─┤ ok.gol:[[@LINE+12]]:7
// CHECK:STDERR: ->     │ func (s *Stack) Push(v int) {}
// CHECK:STDERR:        ·       ━┳━
// CHECK:STDERR:        ·        ┗━━┫ warning: binding `self` unused [UnusedBinding]
// CHECK:STDERR:        ╰────
// CHECK:STDERR:
// CHECK:STDERR:        ╭─┤ ok.gol:[[@LINE+6]]:22
// CHECK:STDERR: ->     │ func (s *Stack) Push(v int) {}
// CHECK:STDERR:        ·                      ━━┳━━
// CHECK:STDERR:        ·                        ┗━━┫ warning: binding `v` unused [UnusedBinding]
// CHECK:STDERR:        ╰────
// CHECK:STDERR:
func (s *Stack) Push(v int) {}

func (s Stack) Top() []const int {
	return s.items
}

// CHECK:STDERR:        ╭─┤ ok.gol:[[@LINE+6]]:18
// CHECK:STDERR: ->     │ func consume(var v Vec[int]) {}
// CHECK:STDERR:        ·                  ━━━━━┳━━━━
// CHECK:STDERR:        ·                       ┗━━┫ warning: binding `v` unused [UnusedBinding]
// CHECK:STDERR:        ╰────
// CHECK:STDERR:
func consume(var v Vec[int]) {}

// CHECK:STDERR:        ╭─┤ ok.gol:[[@LINE+6]]:10
// CHECK:STDERR: ->     │ func use(n int) {}
// CHECK:STDERR:        ·          ━━┳━━
// CHECK:STDERR:        ·            ┗━━┫ warning: binding `n` unused [UnusedBinding]
// CHECK:STDERR:        ╰────
// CHECK:STDERR:
func use(n int) {}

func f() {
	// The borrow ends before the change.
	s := Stack{}
	t := s.Top()
	use(t.len())
	s.Push(2)

	// Reads while a read-only borrow is live.
	xs := Vec[int]{}
	view := []const int(xs)
	use(xs.len())
	use(view.len())

	// Assigning a moved variable makes it usable again.
	ys := Vec[int]{}
	consume(ys)
	ys = Vec[int]{}
	use(ys.len())

	// Moved on a path that returns.
	zs := Vec[int]{}
	if zs.len() == 0 {
		consume(zs)
		return
	}
	use(zs.len())
}
