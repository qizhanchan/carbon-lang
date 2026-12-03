// 数学计算 demo 的 Go 原版：稠密矩阵、点积、高斯消元解线性方程组、泛型求和。
// 运行：go run main.go
package main

import (
	"errors"
	"fmt"
	"math"
)

type Number interface {
	~int | ~int64 | ~float32 | ~float64
}

func Sum[T Number](xs []T) T {
	var s T
	for _, x := range xs {
		s += x
	}
	return s
}

type Matrix struct {
	rows, cols int
	data       []float64
}

func NewMatrix(rows, cols int) *Matrix {
	return &Matrix{rows: rows, cols: cols, data: make([]float64, rows*cols)}
}

func (m *Matrix) At(i, j int) float64     { return m.data[i*m.cols+j] }
func (m *Matrix) Set(i, j int, v float64) { m.data[i*m.cols+j] = v }
func (m *Matrix) Row(i int) []float64     { return m.data[i*m.cols : (i+1)*m.cols] }

func Dot(a, b []float64) float64 {
	var s float64
	for i := range a {
		s += a[i] * b[i]
	}
	return s
}

// Axpy 计算 y += alpha * x。
func Axpy(alpha float64, x, y []float64) {
	for i := range x {
		y[i] += alpha * x[i]
	}
}

var (
	ErrShape    = errors.New("shape mismatch")
	ErrSingular = errors.New("matrix is singular")
)

func Mul(a, b *Matrix) (*Matrix, error) {
	if a.cols != b.rows {
		return nil, fmt.Errorf("mul %dx%d by %dx%d: %w", a.rows, a.cols, b.rows, b.cols, ErrShape)
	}
	out := NewMatrix(a.rows, b.cols)
	for i := 0; i < a.rows; i++ {
		row := a.Row(i)
		for j := 0; j < b.cols; j++ {
			var s float64
			for k, v := range row {
				s += v * b.At(k, j)
			}
			out.Set(i, j, s)
		}
	}
	return out, nil
}

// Solve 用带部分主元的高斯消元解 a·x = b。a 和 b 会被改写。
func Solve(a *Matrix, b []float64) ([]float64, error) {
	n := a.rows
	if a.cols != n || len(b) != n {
		return nil, ErrShape
	}
	for i := 0; i < n; i++ {
		p := i
		for k := i + 1; k < n; k++ {
			if math.Abs(a.At(k, i)) > math.Abs(a.At(p, i)) {
				p = k
			}
		}
		if math.Abs(a.At(p, i)) < 1e-12 {
			return nil, ErrSingular
		}
		if p != i {
			ri, rp := a.Row(i), a.Row(p)
			for j := range ri {
				ri[j], rp[j] = rp[j], ri[j]
			}
			b[i], b[p] = b[p], b[i]
		}
		pivot := a.Row(i)
		for k := i + 1; k < n; k++ {
			row := a.Row(k)
			f := row[i] / pivot[i]
			Axpy(-f, pivot, row)
			b[k] -= f * b[i]
		}
	}
	x := make([]float64, n)
	for i := n - 1; i >= 0; i-- {
		row := a.Row(i)
		x[i] = (b[i] - Dot(row[i+1:], x[i+1:])) / row[i]
	}
	return x, nil
}

func main() {
	const n = 4
	a := NewMatrix(n, n)
	for i := 0; i < n; i++ {
		for j := 0; j < n; j++ {
			a.Set(i, j, 1/float64(i+j+1))
		}
		a.Set(i, i, a.At(i, i)+1)
	}
	want := []float64{1, 2, 3, 4}
	b := make([]float64, n)
	for i := range b {
		b[i] = Dot(a.Row(i), want)
	}
	a0 := NewMatrix(n, n)
	copy(a0.data, a.data)

	x, err := Solve(a, b)
	if err != nil {
		fmt.Println("solve:", err)
		return
	}
	var maxErr float64
	for i := range x {
		maxErr = math.Max(maxErr, math.Abs(x[i]-want[i]))
	}
	fmt.Printf("x = %.6f, max error %.1e\n", x, maxErr)

	id := NewMatrix(n, n)
	for i := 0; i < n; i++ {
		id.Set(i, i, 1)
	}
	prod, err := Mul(a0, id)
	if err != nil {
		fmt.Println("mul:", err)
		return
	}
	fmt.Println("a*I == a:", fmt.Sprint(prod.data) == fmt.Sprint(a0.data))

	_, err = Mul(a0, NewMatrix(3, 2))
	fmt.Println("error:", err, "| is ErrShape:", errors.Is(err, ErrShape))

	fmt.Println("sums:", Sum([]int{1, 2, 3}), Sum(x))
}
