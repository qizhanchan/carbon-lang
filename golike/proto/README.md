# golike 原型：Go 语法跑在 Carbon 工具链上

`.gol` 文件用 Go 语法写成，由改过的 Carbon 工具链编译成本机可执行文件。
每个 demo 都有同名的 `.go` 文件，是同一个程序的 Go 版本，用来对照输出。

| demo | 内容 |
|---|---|
| `main.gol` | 函数、递归、`if`、三种 `for`、`continue`、`var`/`:=`、64 位整数 |
| `structs.gol` | 结构体、值接收者和指针接收者方法、复合字面量、结构体参数、`for {}` 加 `break`、类型转换 |
| `features.gol` | 切片和 map 字面量（含省略元素类型）、闭包、带多个值的 `switch`、浮点转整数、`defer` |

| `borrow_errors.gol` | 借用检查拒绝的写法：借用期间修改、移动后使用、可能已移动、闭包借用。这个文件故意编译不过 |

更大的程序见 `../demos/` 的三个 demo。

看借用检查的报错：

```bash
./bazel-bin/toolchain/carbon compile --phase=check golike/proto/borrow_errors.gol
```

## 怎么跑

```bash
# 在 carbon-lang 仓库根目录。第一次构建会从源码编译 LLVM，很慢。
export PATH="/opt/homebrew/opt/llvm@22/bin:$PATH"
bazelisk build //toolchain:carbon

./bazel-bin/toolchain/carbon build golike/proto/structs.gol golike/proto/fmt.carbon \
  --output=/tmp/golike_structs
/tmp/golike_structs

# 对照
go run golike/proto/structs.go
```

三个程序的输出都与 Go 版本逐行一致。

看语法树（Go 语法生成的 Carbon 语法树节点）：

```bash
./bazel-bin/toolchain/carbon compile --phase=parse --dump-parse-tree golike/proto/structs.gol
```

## 做法

三个阶段各改一部分，降级到 LLVM 基本没动。

**词法**（`toolchain/lex/golike.cpp`）：只做 token 层面的事。

- 按 Go 规范在行尾插入分号。
- Carbon 独有的关键字（`fn`、`let`、`and`、`class`、`self` 等）当普通标识符，`func` 当 `fn`。
- `int` `float64` `bool` `string` 等预声明类型名换成 Carbon 的 `i64` `f64` `bool` `str`。
- `&&` `||` `!` 换成 `and` `or` `not`。
- `package main` 去掉，`import "fmt"` 换成 `import fmt;`，`func main` 换成 Carbon 的入口 `Run`。

**语法分析**（`toolchain/parse/golike.cpp`）：`.gol` 文件的声明和语句由一个递归下降分析器处理，
生成的语法树节点和等价的 Carbon 代码完全相同，所以语义检查大部分直接复用。表达式仍由
Carbon 的状态机分析，只加了两个钩子：方法体里的接收者名当 `self`，`T{...}` 当复合字面量。

Go 和 Carbon 语法树顺序不一致的地方（`a, b int` 里 `a` 的类型、`for` 的后置语句、
`x := e` 需要的类型），分析器把位置移到需要的 token 上分析完再移回来，同一段 token 可以生成多次节点。

| Go | 对应的 Carbon 语法树 |
|---|---|
| `func f(a, b int) int` | `fn f(a: i64, b: i64) -> i64` |
| `func f(var n int)` | `fn f(var n: i64)`（DESIGN.md D8：要修改的参数显式标 `var`） |
| `x := e` | `var x: typeof(e) = e`（Carbon 的语义检查还不支持 `auto`） |
| `var a int` | `var a: i64`，语义检查按 Go 给零值 |
| `if c {` | `if (c) {` |
| `for init; cond; post {` / `for c {` / `for {` | 新节点 `GoFor*`，语义检查里 `continue` 跳到后置语句 |
| `x++` | `++x` |
| `type T struct { a, b int }` | `class T { var a: i64; var b: i64; }` |
| `func (p *T) M(...)` | 类里声明 `fn M(ref self, ...)`，类外定义 `fn T.M(ref self, ...)`，方法体里的 `p` 当 `self` |
| `func (p T) M()` | 同上，`self` 不带 `ref`（只读借用，DESIGN.md D8） |
| `T{a: 1, b: 2}` | 新节点 `GoCompositeLiteral`：`{.a = 1, .b = 2} as T` |
| `int(x)` | 语义检查把"调用一个类型"当 `x as i64` |

Go 的方法可以写在文件任何位置，Carbon 要求方法在类里声明。分析器处理 `type T struct` 时
扫描整个文件，找出接收者是 `T` 的方法，把签名在类里分析一遍作为声明。

**语义检查**（只在 `.gol` 文件里生效）：

- `check/handle_golike.cpp`：`GoFor*` 和 `GoCompositeLiteral` 节点。
- `check/handle_typeof.cpp`：`typeof` 的操作数是整数常量时取 `i64`，对应 Go 无类型常量默认是 `int`。
- `check/handle_let_and_var.cpp`：没有初始值的整数和布尔变量初始化为零值。
- `check/handle_call_expr.cpp`：调用一个类型就是类型转换。

**其他**：`lower/handle_call.cpp` 让 `print.int` 打印超过 32 位的整数时不截断；
`check/check.cpp` 接受 `.gol` 扩展名；部分语法树节点不再限定所在 token 的种类，
因为 Go 语法里没有对应的 `->`、`:`、`self` 等 token。

测试：`toolchain/lex/testdata/golike_rewrite.carbon`、`toolchain/parse/testdata/golike/`、
`toolchain/check/testdata/golike/basics.carbon`。

`fmt.carbon` 是用 Carbon 写的 `fmt` 包，目前只有 `Println(x: i64)`。

## 不支持的部分

遇到下面这些写法，编译器会报 "Go-style syntax not supported by this prototype"：

- 接口、泛型、结构体以外的 `type` 声明、嵌入字段
- 多返回值、多变量 `:=`、元组赋值、`if init; cond`
- `switch`、`select`、`defer`、`goto`、`range`、函数字面量、标签
- 切片、map、指针类型、`Vec`
- 按位置写的复合字面量 `T{1, 2}`

已知的不严谨之处：

- 借用检查一条都没实现，DESIGN.md 里的所有权规则只体现在接收者和参数的 Carbon 映射上。
- 结构体变量没有零值：`var p Point` 在 Carbon 里是未初始化状态。
- 结构体不能拷贝（Carbon 的类默认不可拷贝），`q := p` 报错。按 DESIGN.md 只含整数的结构体应该可以按位拷贝。
- 方法签名里用到的其他结构体，要在接收者的结构体之前声明（Carbon 要求先声明后使用）。
- `int` 等类型名是按名字替换的，用户不能再用它们当变量名。
- `&&` 和 `||` 混用时 Carbon 要求加括号。
- 浮点数基本不能用：Carbon 还没实现 `f64` 与字面量的混合运算，也没有 `f64` 到整数的转换。
- 同一段 token 分析两次时，里面的错误会报两次。
