// Language features the prototype compiles beyond the demos. `features.gol`
// is the same program in the new syntax.
package main

import "fmt"

type Point struct {
	X, Y int
}

type Stack struct {
	items []int
}

func (s *Stack) Push(v int) {
	s.items = append(s.items, v)
}

func describe(code int) string {
	switch code {
	case 200:
		return "OK"
	case 301, 302:
		return "Moved"
	default:
		return "Unknown"
	}
}

func work(s *Stack) int {
	defer fmt.Println("deferred: first registered, runs last")
	n := 1
	defer fmt.Println("deferred: n was", n)
	defer s.Push(99)
	defer func() {
		fmt.Println("deferred: literal sees n =", n)
	}()
	n = 2
	return n * 10
}

func main() {
	// Slice and map literals, with elided element types.
	primes := []int{2, 3, 5, 7}
	pts := []Point{{1, 2}, {X: 3, Y: 4}}
	ages := map[string]int{"ann": 30, "bob": 25}
	sum := 0
	for _, p := range primes {
		sum += p
	}
	fmt.Println("sum", sum, "pts[1].Y", pts[1].Y, "bob", ages["bob"], "len", len(ages))

	// Closures capture by reference.
	count := 0
	inc := func(by int) int {
		count += by
		return count
	}
	inc(2)
	inc(3)
	fmt.Println("count", count)

	// switch, with a list of values.
	for _, code := range []int{200, 302, 404} {
		fmt.Println(code, describe(code))
	}

	// Float conversions.
	x := 7.9
	fmt.Println("int(x)", int(x), "int32(-2.5*x)", int32(-2.5*x), "half", float64(int(x))/2.0)

	// defer: arguments are evaluated at the defer, calls run in reverse.
	s := Stack{}
	r := work(&s)
	fmt.Println("result", r, "stack", s.items)
}
