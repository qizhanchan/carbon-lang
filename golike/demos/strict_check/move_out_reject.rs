// 对应 lrucache/main.gol 的 c.entries = append(c.entries, e)：
// 从指针后面的字段把 Vec 移出来，传给消耗它的函数，再写回去。
// Rust 不允许从借用的位置移出。本语言要保留这个写法就需要额外的规则（未定项 U15）。
// 预期：编译失败。
pub struct Cache {
    pub entries: Vec<u32>,
}

fn append(mut v: Vec<u32>, x: u32) -> Vec<u32> {
    v.push(x);
    v
}

pub fn grow(c: &mut Cache, x: u32) {
    c.entries = append(c.entries, x);
}
