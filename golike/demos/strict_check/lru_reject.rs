// 对应 lrucache/main.go 的 main：先拿到值的视图，再 Put，之后还用视图。
// 预期：编译失败。
pub struct Cache {
    vals: Vec<Vec<u8>>,
}

impl Cache {
    pub fn get(&mut self, i: usize) -> &[u8] {
        &self.vals[i]
    }
    pub fn put(&mut self, i: usize, val: Vec<u8>) {
        self.vals[i] = val;
    }
}

pub fn stale(c: &mut Cache) -> u8 {
    let held = c.get(0);
    c.put(0, vec![9]);
    held[0]
}
