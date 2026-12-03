# 让三个 demo 跑起来的实施计划

2026-12-03 制定。目标：`demos/mathcalc`、`demos/lrucache`、`demos/webserver` 的 `main.gol`
用改过的 Carbon 工具链编译运行，输出与 `main.go` 一致。顺序：mathcalc → lrucache → webserver。

## 探测结论（Carbon 工具链现状）

能用的：

- C++ 互操作很完整：`import Cpp library "x.h"` 后可以实例化类模板（`Cpp.std.vector(i64)`），
  调用构造函数（`Cpp.g.Vec(i64).Vec(3)`）、成员函数、`operator[]`（返回引用可赋值）、
  `operator+`/`==`/`!=`、隐式转换构造函数（`var e: error = nil`）、变参函数模板、
  函数模板推导（`Cpp.g.sum(view)`）。Carbon 类可以当 C++ 模板实参（`vector(P)`），
  元素字段可以通过引用赋值。`str` 可以隐式转成 `std::string_view`。
- `carbon build x.carbon -- -I<dir> -std=c++20` 传 Clang 参数。
- `i64 as f64`、`f64` 之间的算术和比较、`typeof`、模板泛型 `fn F[template T: type](x: T)`。
- C++ 引用参数要在调用处写 `ref x`；成员函数调用不用。

缺口和对策：

| 缺口 | 对策 |
|---|---|
| Carbon 类不可拷贝 | 语法分析器给每个 golike 结构体生成 `impl as Core.Copy`，逐字段拷贝 |
| 模板泛型不能透过 C++ 类模板推导 `T` | 待定（见 mathcalc 的 `Sum`） |
| 没有元组赋值 | 语法分析器生成临时变量，名字用分析器新建的 token |
| `f64` 和字面量混合运算 | 语义检查：golike 里字面量操作数先转成另一侧的浮点类型 |
| `f64` 转整数 | 语义检查：`int(x)` 遇到浮点调 C++ 运行时 |
| `auto` 未实现（闭包要用） | webserver 阶段再处理 |
| 不能对 C++ 容器 range-for | `range` 降级为下标循环 |
| 常量 tuple 里放类会让降级阶段崩溃 | 避开 |

## 架构

- **运行时**：`golike/rt/golike.h`，C++ 头文件，命名空间 `golike`。提供
  `string`（不可变、引用计数）、`error`/`nil`、`Vec<T>`、`View<T>`（`[]const T`）、
  `Slice<T>`（`[]T`）、`Map<K,V>`，以及 `fmt`、`errors`、`math`、`slices`、`strings`
  等包（子命名空间）和 `len`/`append`/`copy`/`delete`/`make`。
- **词法**：golike 文件开头注入 `import Cpp library "golike.h";`；标准库包的 `import` 删掉。
- **语义检查**：golike 文件里非限定名字查找失败时，再到 `Cpp.golike` 里找（Go 的 universe 作用域）。
  所以 `fmt.Println`、`string`、`error`、`nil`、`len` 都解析到运行时。
- **语法分析**：类型语法 `[]T`、`[]const T`、`map[K]V`、`*T`；切片表达式 `a[i:j]`；多返回值；
  `range`；元组赋值。需要临时变量时，分析器用 `AddPostLexingRecoveryToken` 新建标识符 token。
- `*T` 参数先映射成 Carbon 的 `ref` 参数，调用处的 `&x` 映射成 `ref x`。

## 进度

- [x] 运行时骨架，`fmt.Println` 变参
- [x] universe 回退查找、注入 import、driver 加 include 路径
- [x] 结构体拷贝
- [x] 类型语法、切片表达式
- [x] 多返回值、元组赋值、`range`
- [x] 浮点字面量（浮点转整数的运行时函数在，还没接上）
- [x] 泛型函数
- [x] mathcalc 跑通
- [x] lrucache 跑通
- [x] webserver 跑通（闭包、`switch`、`type A = T`、`task.Scope`、`net`）

三个 demo 的输出和 `go run main.go` 逐字一致。

之后又加了（`proto/features.gol`）：

- `[]T{a, b}` 和 `map[K]V{k: v}` 字面量，元素可以省略类型（`[]Point{{1, 2}}`）。
  切片字面量拥有元素，是 `Vec[T]`。
- `defer f(args)`：生成一个 `golike.Defer` 局部变量，析构时调用。和 Go 一样，参数在
  `defer` 处求值（复制进函数值），被调用的接收者借用；`defer func() {...}()` 的捕获借用。
  函数里的局部变量按声明的逆序析构，所以多个 `defer` 是后进先出。暂时只能写在函数最外层。
- `int(f)` 截断浮点数；`x := 7.9` 的类型是 `float64`。

## 闭包怎么做的

每个函数字面量在所在语句之前变成一个局部类：

```carbon
class golike_closureN {
  extend base: Cpp.golike.Func(R, A...);  // 无返回值是 Proc(A...)
  var c0: typeof(x)*;                     // 捕获的变量
  fn Make(c0: typeof(x)*) -> Self { ... }
  override fn call(self, a: A) -> R { body }  // body 里 x 读作 *self.c0
}
```

字面量本身变成 `golike_closureN.Make(&x)`。C++ 运行时通过虚函数 `call` 调用它，
`Box[F]`、`task.Scope.Go` 都靠这个。捕获规则：默认取地址；值参数、值接收者、循环体里声明的
变量（Go 每次迭代一个新变量）复制一份。对闭包值的调用 `f(x)` 在语义检查里变成 `f.call(x)`。

## 改 Carbon 时发现的问题

都是上游的问题，原型里绕开或者只在 golike 文件里修：

| 问题 | 处理 |
|---|---|
| C++ 类的析构函数从来不调用（`BuildCppTrivialDestroyWitness` 把所有 C++ 类当成可平凡析构） | golike 文件里只对真正可平凡析构的类这样做 |
| 导出到 C++ 的 Carbon 类，C++ 析构函数先调 Carbon 的析构 thunk 销毁字段，C++ 又销毁一遍 | golike 文件里 thunk 不再销毁字段 |
| 有 C++ 虚析构函数的基类，Carbon 用自己的相对 vtable 布局去调，跳到数据区 | 运行时的 `Func`/`Proc`/`io.Writer` 不用虚析构函数 |
| 函数内的类导出到 C++ 时崩溃（没有父作用域） | 当作包作用域导出 |
| 覆盖参数是 C++ 类引用的虚函数，C++ thunk 生成两次 | 降级时同一个 thunk 只定义一次；`*T` 参数保留为指针 |
| Clang 对导出类经由基类引用的虚调用错误地去虚化 | 运行时用不知道派生类型的辅助函数调用 |
| 函数内的类名查找会先找到基类的注入类名 | 生成的代码写全名 `Cpp.golike.Func` |
| 常量元组里放 C++ 全局变量（`return nil, false`）降级崩溃 | `nil` 每次生成一个新的 `nil_t` 值 |
| 不能调用 C++ 的 `operator()` | 函数值调用改成调 `call` |

## 借用检查

`toolchain/check/golike_borrow.cpp`。语义检查时，钩子记下表达式对局部变量和参数做了什么：

- 移动：只能移动类型的值从变量里拷贝出来（`PerformCopy`）。
- 可写借用：作为 `ref` 实参或指针接收者（`Convert` 的 `RefParam`）。
- 借用来源：`&x`、切片、到借用类型的转换、返回借用类型的调用（F7），以及拷贝（拷贝借用它源头借的东西）。

函数检查完后在它的 SemIR 控制流图上做数据流分析：前向算出生效的借用和可能已移动的变量，
后向算出变量的活跃范围。借用在持有它的变量活着时生效。之后逐个检查每次使用。

`proto/borrow_errors.gol` 是一组故意写错的例子。

## 还没做的

- 借用检查的缺口：借用活得比变量久、从借用里移出、字段级移动、`with` 子句、闭包按使用方式捕获（F9）
- 任务现在跑在线程上，`Cell` 用原子变量；DESIGN.md 要求任务固定在一个线程
- `net.Conn` 的拷贝共享连接，DESIGN.md 要求只能移动
- 接口（`interface`）、`select`、块里的 `defer`、`recover`
