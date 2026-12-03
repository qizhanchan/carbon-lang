// The same program as structs.gol, for comparing output with Go.
package main

import "fmt"

type Point struct {
	x, y int
}

// A value receiver is a read-only borrow (DESIGN.md D8): Carbon's `self`.
func (p Point) Dist2() int {
	return p.x*p.x + p.y*p.y
}

// A pointer receiver can modify the struct: Carbon's `ref self`.
func (p *Point) Move(dx, dy int) {
	p.x += dx
	p.y += dy
}

type Stats struct {
	n     int
	total int
	max   int
}

func (s *Stats) Add(v int) {
	s.n++
	s.total += v
	if v > s.max {
		s.max = v
	}
}

func (s Stats) Mean() int {
	if s.n == 0 {
		return 0
	}
	return s.total / s.n
}

// Struct parameters are read-only borrows, not copies.
func manhattan(a, b Point) int {
	dx := a.x - b.x
	if dx < 0 {
		dx = -dx
	}
	dy := a.y - b.y
	if dy < 0 {
		dy = -dy
	}
	return dx + dy
}

func main() {
	p := Point{x: 3, y: 4}
	fmt.Println(p.Dist2())
	p.Move(1, -1)
	fmt.Println(p.x)
	fmt.Println(p.y)
	fmt.Println(manhattan(p, Point{x: 0, y: 0}))

	s := Stats{n: 0, total: 0, max: 0}
	for i := 1; i <= 10; i++ {
		if i%3 == 0 {
			continue
		}
		s.Add(i * i)
	}
	fmt.Println(s.n)
	fmt.Println(s.Mean())
	fmt.Println(s.max)

	var steps int
	for {
		steps++
		if steps*steps > 50 {
			break
		}
	}
	fmt.Println(steps)
	fmt.Println(int64(int32(7)) * 3)
}
