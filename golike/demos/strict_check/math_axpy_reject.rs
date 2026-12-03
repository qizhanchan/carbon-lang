// 对应 mathcalc/main.go 的 Solve：一行只读、另一行可写，传给 Axpy。
// 预期：编译失败。
pub struct Matrix {
    pub cols: usize,
    pub data: Vec<f64>,
}

impl Matrix {
    pub fn row(&self, i: usize) -> &[f64] {
        &self.data[i * self.cols..(i + 1) * self.cols]
    }
    pub fn row_mut(&mut self, i: usize) -> &mut [f64] {
        let c = self.cols;
        &mut self.data[i * c..(i + 1) * c]
    }
}

pub fn axpy(alpha: f64, x: &[f64], y: &mut [f64]) {
    for i in 0..x.len() {
        y[i] += alpha * x[i];
    }
}

pub fn eliminate(a: &mut Matrix, i: usize, k: usize) {
    let pivot = a.row(i);
    let row = a.row_mut(k);
    let f = row[i] / pivot[i];
    axpy(-f, pivot, row);
}
