// Prototype of the golike `fmt` package, written in Carbon.
//
// A `.gol` file's `import "fmt"` becomes `import fmt;`, which resolves to this
// file when it's passed to the same `carbon compile` invocation.
package fmt;

// Prints an integer followed by a newline. Prototype only: real `Println`
// takes any number of values of any printable type.
fn Println(x: i64) = "print.int";
