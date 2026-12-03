// 对应 webserver/main.gol 的所有权和借用结构。
// 网络和任务库用空壳代替，只检查借用关系，不运行。
// 预期：编译通过。
#![allow(dead_code, unused_variables)]
use std::cell::{Cell, RefCell};
use std::collections::HashMap;

// ---- 空壳：单线程的 Scope，任务可以借用作用域外的变量 ----
pub struct Scope<'env> {
    tasks: RefCell<Vec<Box<dyn FnOnce() + 'env>>>,
}

impl<'env> Scope<'env> {
    pub fn go<F: FnOnce() + 'env>(&self, f: F) {
        self.tasks.borrow_mut().push(Box::new(f));
    }
    pub fn cancel(&self) {}
}

pub fn scope<'env, F: FnOnce(&Scope<'env>)>(body: F) {
    let s = Scope { tasks: RefCell::new(Vec::new()) };
    body(&s);
    loop {
        let t = s.tasks.borrow_mut().pop();
        match t {
            Some(t) => t(),
            None => break,
        }
    }
}

// ---- 空壳：网络 ----
pub struct Listener;
pub struct Conn;

impl Listener {
    pub fn accept(&mut self) -> Result<Conn, String> {
        Err("closed".into())
    }
    pub fn addr(&self) -> String {
        String::new()
    }
}

impl Conn {
    pub fn read(&mut self, buf: &mut [u8]) -> Result<usize, String> {
        Ok(0)
    }
}

pub trait Writer {
    fn write(&mut self, b: &[u8]) -> Result<usize, String>;
}

impl Writer for Conn {
    fn write(&mut self, b: &[u8]) -> Result<usize, String> {
        Ok(b.len())
    }
}

// ---- demo 本体 ----
pub struct Request<'b> {
    method: String,
    path: String,
    headers: HashMap<String, String>,
    body: &'b [u8],
}

pub struct Response {
    status: i32,
    body: String,
}

#[derive(Default)]
pub struct Stats {
    hits: Cell<i64>,
    errors: Cell<i64>,
}

pub struct Server<'a> {
    routes: HashMap<String, Box<dyn Fn(&Request) -> Response + 'a>>,
    stats: &'a Stats,
}

pub fn new_server(stats: &Stats) -> Server<'_> {
    Server { routes: HashMap::new(), stats }
}

fn parse_request(b: &[u8]) -> Result<Request<'_>, String> {
    let pos = b.windows(4).position(|w| w == b"\r\n\r\n").ok_or("bad request")?;
    let (head, body) = (&b[..pos], &b[pos + 4..]);
    let head = String::from_utf8_lossy(head).into_owned();
    let lines: Vec<&str> = head.split("\r\n").collect();
    let parts: Vec<&str> = lines[0].split_whitespace().collect();
    if parts.len() != 3 {
        return Err(format!("request line {:?}: bad request", lines[0]));
    }
    let mut req = Request {
        method: parts[0].to_string(),
        path: parts[1].to_string(),
        headers: HashMap::new(),
        body,
    };
    for line in &lines[1..] {
        let (k, v) = line.split_once(':').ok_or("bad request")?;
        req.headers.insert(k.to_lowercase(), v.trim().to_string());
    }
    Ok(req)
}

fn write_response(w: &mut dyn Writer, resp: Response) -> Result<(), String> {
    w.write(resp.body.as_bytes()).map(|_| ())
}

impl<'a> Server<'a> {
    pub fn handle<F: Fn(&Request) -> Response + 'a>(&mut self, path: &str, h: F) {
        self.routes.insert(path.to_string(), Box::new(h));
    }

    fn serve_conn(&self, mut conn: Conn) {
        let mut buf = vec![0u8; 4096];
        let n = match conn.read(&mut buf[..]) {
            Ok(n) => n,
            Err(_) => {
                self.stats.errors.set(self.stats.errors.get() + 1);
                return;
            }
        };
        let req = match parse_request(&buf[..n]) {
            Ok(r) => r,
            Err(e) => {
                self.stats.errors.set(self.stats.errors.get() + 1);
                let _ = write_response(&mut conn, Response { status: 400, body: e });
                return;
            }
        };
        self.stats.hits.set(self.stats.hits.get() + 1);
        let h = match self.routes.get(&req.path) {
            Some(h) => h,
            None => {
                let body = format!("not found: {}", req.path);
                let _ = write_response(&mut conn, Response { status: 404, body });
                return;
            }
        };
        let _ = write_response(&mut conn, h(&req));
    }

    pub fn serve(&self, ln: &mut Listener) -> String {
        let mut result = String::new();
        scope(|sc| loop {
            let conn = match ln.accept() {
                Ok(c) => c,
                Err(e) => {
                    result = e;
                    return;
                }
            };
            // conn 按值使用，被移进闭包；self 按只读借用捕获。没有写 move。
            sc.go(|| self.serve_conn(conn));
        });
        result
    }
}

fn fetch(addr: &str, raw: &str) -> String {
    format!("{addr}{raw}")
}

pub fn main_like() {
    let stats = Stats::default();
    let greeting = String::from("hello"); // 必须在 s 之前声明，见 web_order_reject.rs
    let mut s = new_server(&stats);
    s.handle("/hello", |req| {
        let name = req.headers.get("x-name").cloned().unwrap_or("world".into());
        Response { status: 200, body: format!("{greeting}, {name}") }
    });
    s.handle("/echo", |req| Response {
        status: 200,
        body: String::from_utf8_lossy(req.body).into_owned(),
    });
    s.handle("/stats", |req| Response {
        status: 200,
        body: format!("hits={}", stats.hits.get()),
    });

    let mut ln = Listener;
    let addr = ln.addr();
    scope(|sc| {
        sc.go(|| {
            s.serve(&mut ln);
        });
        for raw in ["GET /hello", "GET /stats"] {
            println!("{}", fetch(&addr, raw));
        }
        sc.cancel();
    });
    println!("hits: {} errors: {}", stats.hits.get(), stats.errors.get());
}
