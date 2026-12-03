// The same program as main.gol, for comparing output with Go.
package main

import "fmt"

func fib(n int) int {
	if n < 2 {
		return n
	}
	return fib(n-1) + fib(n-2)
}

func gcd(a, b int) int {
	for b != 0 {
		t := a % b
		a = b
		b = t
	}
	return a
}

func sumOdd(n int) int {
	var s int
	for i := 0; i < n; i++ {
		if i%2 == 0 {
			continue
		}
		s += i
	}
	return s
}

func collatz(n int) int {
	steps := 0
	for n != 1 {
		if n%2 == 0 {
			n /= 2
		} else if n > 0 && n < 1000000000 {
			n = 3*n + 1
		} else {
			return -1
		}
		steps++
	}
	return steps
}

func main() {
	for i := 0; i < 10; i++ {
		fmt.Println(fib(i))
	}
	fmt.Println(gcd(1071, 462))
	fmt.Println(sumOdd(10))
	fmt.Println(collatz(27))
	total := 0
	for i := 1; i <= 100; i++ {
		total += i
	}
	fmt.Println(total)
	fmt.Println(fib(40) * 10000)
}
