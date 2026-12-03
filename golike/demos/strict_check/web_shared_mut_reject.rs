// 对应 webserver/main.go 的统计计数：多个任务直接改同一个普通整数。
// 两个闭包都要可写地借用 hits。这就是 Stats 的字段必须用 Cell 的原因。
// 预期：编译失败。
pub fn two_tasks() -> i64 {
    let mut hits = 0i64;
    let mut a = || hits += 1;
    let mut b = || hits += 1;
    a();
    b();
    hits
}
