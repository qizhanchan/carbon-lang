// 设计讨论里的例子：拿着容器内部元素的可写指针，同时调用整个对象的方法。
// 预期：编译失败。
pub struct Conn {
    pub hits: u64,
}

pub struct Server {
    pub conns: Vec<Conn>,
    pub touched: u64,
}

impl Server {
    pub fn touch(&mut self) {
        self.touched += 1;
    }
}

pub fn f(s: &mut Server, id: usize) {
    let c = &mut s.conns[id];
    s.touch();
    c.hits += 1;
}
