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

- [ ] 运行时骨架，`fmt.Println` 变参
- [ ] universe 回退查找、注入 import、driver 加 include 路径
- [ ] 结构体拷贝
- [ ] 类型语法、切片表达式
- [ ] 多返回值、元组赋值、`range`
- [ ] 浮点字面量、浮点转整数
- [ ] 泛型函数
- [ ] mathcalc 跑通
- [ ] lrucache 跑通
- [ ] webserver 跑通
