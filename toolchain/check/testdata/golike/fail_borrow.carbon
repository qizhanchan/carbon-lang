// Part of the Carbon Language project, under the Apache License v2.0 with LLVM
// Exceptions. See /LICENSE for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
// INCLUDE-FILE: toolchain/testing/testdata/min_prelude/full.carbon
//
// AUTOUPDATE
// TIP: To test this file alone, run:
// TIP:   bazel test //toolchain/testing:file_test --test_arg=--file_tests=toolchain/check/testdata/golike/fail_borrow.carbon
// TIP: To dump output, run:
// TIP:   bazel run //toolchain/testing:file_test -- --dump_output --file_tests=toolchain/check/testdata/golike/fail_borrow.carbon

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

// --- fail_borrow.gol
package main

type Stack struct {
	items Vec[int]
}

// CHECK:STDERR:        ╭─┤ fail_borrow.gol:[[@LINE+12]]:7
// CHECK:STDERR: ->     │ func (s *Stack) Push(v int) {}
// CHECK:STDERR:        ·       ━┳━
// CHECK:STDERR:        ·        ┗━━┫ warning: binding `self` unused [UnusedBinding]
// CHECK:STDERR:        ╰────
// CHECK:STDERR:
// CHECK:STDERR:        ╭─┤ fail_borrow.gol:[[@LINE+6]]:22
// CHECK:STDERR: ->     │ func (s *Stack) Push(v int) {}
// CHECK:STDERR:        ·                      ━━┳━━
// CHECK:STDERR:        ·                        ┗━━┫ warning: binding `v` unused [UnusedBinding]
// CHECK:STDERR:        ╰────
// CHECK:STDERR:
func (s *Stack) Push(v int) {}

func (s *Stack) Top() []const int {
	return s.items
}

// CHECK:STDERR:        ╭─┤ fail_borrow.gol:[[@LINE+6]]:18
// CHECK:STDERR: ->     │ func consume(var v Vec[int]) {}
// CHECK:STDERR:        ·                  ━━━━━┳━━━━
// CHECK:STDERR:        ·                       ┗━━┫ warning: binding `v` unused [UnusedBinding]
// CHECK:STDERR:        ╰────
// CHECK:STDERR:
func consume(var v Vec[int]) {}

// CHECK:STDERR:        ╭─┤ fail_borrow.gol:[[@LINE+6]]:10
// CHECK:STDERR: ->     │ func use(n int) {}
// CHECK:STDERR:        ·          ━━┳━━
// CHECK:STDERR:        ·            ┗━━┫ warning: binding `n` unused [UnusedBinding]
// CHECK:STDERR:        ╰────
// CHECK:STDERR:
func use(n int) {}

func f(c bool) {
	s := Stack{}
	t := s.Top()
// CHECK:STDERR:        ╭─┤ fail_borrow.gol:[[@LINE+11]]:6
// CHECK:STDERR:        │         t := s.Top()
// CHECK:STDERR:        ·              ───┬───
// CHECK:STDERR:        ·                 ╰──┤ borrowed here, by `t` [GoLikeBorrowedHere]
// CHECK:STDERR:        ┆
// CHECK:STDERR: ->     │         use(s.items.len())
// CHECK:STDERR:        ·             ┳
// CHECK:STDERR:        ·             ┗━━┫ error: cannot use `s` while `t` borrows it mutably
// CHECK:STDERR:        ·                ┃        [GoLikeBorrowConflict]
// CHECK:STDERR:        ╰────
// CHECK:STDERR:
	use(s.items.len())
	use(t.len())

	xs := Vec[int]{}
	ys := xs
// CHECK:STDERR:        ╭─┤ fail_borrow.gol:[[@LINE+10]]:6
// CHECK:STDERR:        │         ys := xs
// CHECK:STDERR:        ·               ─┬
// CHECK:STDERR:        ·                ╰──┤ moved here [GoLikeMovedHere]
// CHECK:STDERR:        ┆
// CHECK:STDERR: ->     │         use(xs.len())
// CHECK:STDERR:        ·             ━┳
// CHECK:STDERR:        ·              ┗━━┫ error: `xs` is used after it was moved [GoLikeUseAfterMove]
// CHECK:STDERR:        ╰────
// CHECK:STDERR:
	use(xs.len())
	use(ys.len())

	n := 1
	p := &n
// CHECK:STDERR:        ╭─┤ fail_borrow.gol:[[@LINE+11]]:2
// CHECK:STDERR:        │         p := &n
// CHECK:STDERR:        ·              ─┬
// CHECK:STDERR:        ·               ╰──┤ borrowed here, by `p` [GoLikeBorrowedHere]
// CHECK:STDERR:        ┆
// CHECK:STDERR: ->     │         n = 2
// CHECK:STDERR:        ·         ━━┳━━
// CHECK:STDERR:        ·           ┗━━┫ error: cannot assign to `n` while `p` borrows it mutably
// CHECK:STDERR:        ·              ┃        [GoLikeBorrowConflict]
// CHECK:STDERR:        ╰────
// CHECK:STDERR:
	n = 2
	use(*p)

	vs := Vec[int]{}
	w := vs[:]
// CHECK:STDERR:        ╭─┤ fail_borrow.gol:[[@LINE+11]]:10
// CHECK:STDERR:        │         w := vs[:]
// CHECK:STDERR:        ·              ─┬─
// CHECK:STDERR:        ·               ╰──┤ borrowed here, by `w` [GoLikeBorrowedHere]
// CHECK:STDERR:        ┆
// CHECK:STDERR: ->     │         consume(vs)
// CHECK:STDERR:        ·                 ━┳
// CHECK:STDERR:        ·                  ┗━━┫ error: cannot use `vs` while `w` borrows it mutably
// CHECK:STDERR:        ·                     ┃        [GoLikeBorrowConflict]
// CHECK:STDERR:        ╰────
// CHECK:STDERR:
	consume(vs)
	use(w.len())

	zs := Vec[int]{}
	if c {
		consume(zs)
	}
// CHECK:STDERR:        ╭─┤ fail_borrow.gol:[[@LINE+10]]:6
// CHECK:STDERR:        │                 consume(zs)
// CHECK:STDERR:        ·                         ─┬
// CHECK:STDERR:        ·                          ╰──┤ moved here [GoLikeMovedHere]
// CHECK:STDERR:        ┆
// CHECK:STDERR: ->     │         use(zs.len())
// CHECK:STDERR:        ·             ━┳
// CHECK:STDERR:        ·              ┗━━┫ error: `zs` is used after it was moved [GoLikeUseAfterMove]
// CHECK:STDERR:        ╰────
// CHECK:STDERR:
	use(zs.len())
}
