# golike

在 Carbon 的设计草稿基础上设计一门 Go 语法风格的语言：Go 的开发效率，
C/C++ 的生态，Rust 级的内存安全，没有垃圾回收。

设计文档、纸面 demo，加上第一个能跑的编译器原型。

- [proto/](proto/)：编译器原型。改过的 Carbon 工具链（词法、语法分析、语义检查）把 Go 语法的
  `.gol` 文件编译成可执行文件。三个 demo 都能编译运行，输出和 Go 原版一致。做法和限制见
  [proto/README.md](proto/README.md) 和 [PLAN.md](PLAN.md)。
- [rt/golike.h](rt/golike.h)：运行时，C++ 头文件。`string`、`error`、容器、函数值、
  `fmt`/`strings`/`net`/`task` 等包都在这里。

- [DESIGN.md](DESIGN.md)：设计决定、默认方案、未定项。
- [demos/FINDINGS.md](demos/FINDINGS.md)：demo 验证的结果和暴露的问题。
- [demos/](demos/)：三个 demo，每个有 Go 原版（`main.go`）和新语法版（`main.gol`）。
  - `mathcalc`：稠密矩阵、高斯消元、泛型求和，外加一次 C BLAS 调用。
  - `webserver`：裸 TCP 上的最小 HTTP 服务器，每个连接一个任务。
  - `lrucache`：map 加双向链表的 LRU 缓存。
- [demos/stdlib_assumed.gol](demos/stdlib_assumed.gol)：demo 假定存在的标准库签名。
- [demos/strict_check/](demos/strict_check/)：用 rustc 核对独占规则下的判断。

编译运行 demo（先 `bazelisk build //toolchain:carbon`），和 Go 原版对比：

```bash
for d in mathcalc lrucache webserver; do (cd golike/demos/$d && ../../../bazel-bin/toolchain/carbon build main.gol --output=/tmp/$d && diff <(/tmp/$d) <(go run main.go) && echo "$d OK"); done
```

运行检查：

```bash
cd demos && for d in mathcalc webserver lrucache; do (cd $d && go run main.go); done
```

```bash
sh demos/strict_check/run.sh
```
