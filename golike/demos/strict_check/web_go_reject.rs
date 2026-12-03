// 对应 webserver/main.go 的 Serve：go s.serveConn(conn)。
// go(f) 要求闭包不借用局部变量（这里用 'static 表示），而闭包借用了 s。
// 预期：编译失败。
pub fn go<F: FnOnce() + 'static>(f: F) {
    f()
}

pub struct Conn;
pub struct Server;

impl Server {
    fn serve_conn(&self, _conn: Conn) {}

    pub fn serve(&self, conn: Conn) {
        go(|| self.serve_conn(conn));
    }
}
