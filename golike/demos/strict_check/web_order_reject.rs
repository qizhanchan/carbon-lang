// 对应 webserver/main.go 的 main：被处理函数捕获的变量声明在 server 之后。
// Go 里声明顺序无所谓。这里 greeting 先于 s 析构，而 s 里的闭包还借着它。
// 预期：编译失败。
use std::collections::HashMap;

pub struct Server<'a> {
    routes: HashMap<String, Box<dyn Fn() -> String + 'a>>,
}

impl<'a> Server<'a> {
    pub fn handle<F: Fn() -> String + 'a>(&mut self, path: &str, h: F) {
        self.routes.insert(path.to_string(), Box::new(h));
    }
}

pub fn main_like() {
    let mut s = Server { routes: HashMap::new() };
    let greeting = String::from("hello");
    s.handle("/hello", || format!("{greeting}, world"));
}
