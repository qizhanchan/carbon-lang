// 与 go_move_ok.rs 相同，但没有移动标记。
// 默认按使用方式捕获，i 和 id 只是被读，所以是借用；go 的闭包不能借用局部变量。
// 预期：编译失败。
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
        go(|| run(id, i));
    }
}
