# golike 原型 0：Go 语法跑在 Carbon 工具链上

这是第一个能编译运行的原型。`main.gol` 用 Go 语法写成，由改过的 Carbon 工具链
编译成本机可执行文件；`main.go` 是同一个程序的 Go 版本，用来对照输出。

## 怎么跑

```bash
# 在 carbon-lang 仓库根目录。第一次构建会从源码编译 LLVM，很慢。
export PATH="/opt/homebrew/opt/llvm@22/bin:$PATH"
bazelisk build //toolchain:carbon

./bazel-bin/toolchain/carbon build golike/proto/main.gol golike/proto/fmt.carbon \
  --output=/tmp/golike_main
/tmp/golike_main

# 对照
go run golike/proto/main.go
```

两者输出一致：`0 1 1 2 3 5 8 13 21 34 21 25 111 5050 1023341550000`（每行一个）。

测试：`toolchain/lex/testdata/golike_rewrite.carbon`（改写结果和报错）、
`toolchain/check/testdata/golike/basics.carbon`（改写结果能通过语义检查）。

看改写后的 Carbon token：

```bash
./bazel-bin/toolchain/carbon compile --phase=lex --dump-tokens golike/proto/main.gol
```

## 做法

改动集中在词法阶段之后。`.gol` 文件照常词法分析，然后由
`toolchain/lex/golike.cpp` 把 Go 的 token 序列改写成等价的 Carbon token 序列。
Carbon 的语法分析、语义检查、降级到 LLVM 都没有改。

改写做的事情：

| Go | 改写成的 Carbon |
|---|---|
| 行尾自动分号 | 显式 `;`（Go 规范的插入规则） |
| `func f(a, b int) int {` | `fn f(a: i64, b: i64) -> i64 {` |
| `func main()` | `fn Run()`（Carbon 的入口） |
| `var a int` | `var a: i64 = 0;`（零值） |
| `x := 0` / `x := f()` | `var x: i64 = 0;` / `var x: typeof(f()) = f();`（Carbon 的语义检查还不支持 `auto`；`typeof` 不求值操作数） |
| `if c {` / `if init; c {` | `if (c) {` / 用 `if (true) { init; ... }` 圈出作用域 |
| `for {` / `for c {` | `while (true) {` / `while (c) {` |
| `for i := 0; i < n; i++ {` | `if (true) { var i ...; while (...) { body; ++i; } }`；体内有 `continue` 时把后置语句移到循环头，保证 `continue` 后仍执行 |
| `x++` | `++x;` |
| `&&` `\|\|` `!` | `and` `or` `not` |
| `int(x)` | `((x) as i64)` |
| `int` `float64` `bool` `string` 等 | `i64` `f64` `bool` `str` |
| `import "fmt"` | `import fmt;` |
| `func f(var n int)` | `fn f(var n: i64)`（DESIGN.md D8：要修改的参数显式标 `var`） |

Carbon 独有的关键字（`fn`、`let`、`and`、`class`、`self` 等）在 `.gol` 里是普通标识符。

工具链里的其他改动：

- `check/check.cpp`：`.gol` 文件按 API 文件接受，不报扩展名错误。
- `lex/tokenized_buffer.*`：改写合成的 token 记录自己的拼写，诊断和 token 打印用得上。
- `lower/handle_call.cpp`：`print.int` 遇到超过 32 位的整数用 `%lld` 打印，不再截断。

`fmt.carbon` 是用 Carbon 写的 `fmt` 包，目前只有 `Println(x: i64)`。

## 不支持的部分

遇到下面这些写法，编译器会报 "Go-style syntax not supported by this prototype"：

- 方法、结构体、接口、泛型、`type` 声明
- 多返回值、多变量 `:=`、元组赋值
- `switch`、`select`、`defer`、`goto`、`range`、函数字面量
- 切片、map、指针、`Vec`、借用检查（DESIGN.md 里的所有权规则一条都还没实现）

已知的不严谨之处：

- `int` 等类型名是按名字直接替换的，用户不能再用它们当变量名。
- `&&` 和 `||` 混用时 Carbon 要求加括号，改写不会自动加。
- `fmt.Println` 只接受一个整数。
- 浮点数基本不能用：Carbon 还没实现 `f64` 与字面量的混合运算，也没有 `f64` 到整数的 `as` 转换。
- 合成的 token 借用附近源码 token 的位置，报错位置有时会偏一点。

## 这条路的局限

token 改写只适合把语法差异小的部分接上。方法、接口、切片、所有权检查都需要改语法分析器
和语义检查，不是 token 层面能做的。下一步应该把 Go 语法直接做进 Carbon 的语法分析状态机，
改写层随之缩小到只做分号插入和关键字映射。
