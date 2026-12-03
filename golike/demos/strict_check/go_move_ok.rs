// 对应 DESIGN.md 的闭包捕获一节：go(move func() { run(jobs[i].id, i) })。
// 加了移动标记，循环变量 i 和任务编号被拷贝进闭包，闭包不借用任何局部变量。
// 预期：编译通过。
pub fn go<F: FnOnce() + 'static>(f: F) {
    f()
}

pub struct Job {
    pub id: u32,
}

fn run(_id: u32, _i: usize) {}

pub fn start(jobs: &[Job]) {
    for i in 0..jobs.len() {
        let id = jobs[i].id;
        go(move || run(id, i));
    }
}
