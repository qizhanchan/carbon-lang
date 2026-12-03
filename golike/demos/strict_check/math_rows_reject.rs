// 对应 mathcalc/main.go 的 Solve：同时拿同一个矩阵两行的可写切片。
// 预期：编译失败。
pub struct Matrix {
    pub cols: usize,
    pub data: Vec<f64>,
}

impl Matrix {
    pub fn row_mut(&mut self, i: usize) -> &mut [f64] {
        let c = self.cols;
        &mut self.data[i * c..(i + 1) * c]
    }
}

pub fn swap_rows(a: &mut Matrix, i: usize, p: usize) {
    let ri = a.row_mut(i);
    let rp = a.row_mut(p);
    for j in 0..ri.len() {
        std::mem::swap(&mut ri[j], &mut rp[j]);
    }
}
