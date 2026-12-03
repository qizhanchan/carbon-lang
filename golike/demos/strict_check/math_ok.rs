// 对应 mathcalc/main.gol 的全部逻辑，结构和借用方式逐行照搬。
// 预期：编译通过，输出的数值与 go run mathcalc/main.go 一致。
#[derive(Default)]
struct Matrix {
    rows: usize,
    cols: usize,
    data: Vec<f64>,
}

fn new_matrix(rows: usize, cols: usize) -> Matrix {
    Matrix { rows, cols, data: vec![0.0; rows * cols] }
}

impl Matrix {
    fn at(&self, i: usize, j: usize) -> f64 {
        self.data[i * self.cols + j]
    }
    fn set(&mut self, i: usize, j: usize, v: f64) {
        self.data[i * self.cols + j] = v
    }
    fn row(&self, i: usize) -> &[f64] {
        &self.data[i * self.cols..(i + 1) * self.cols]
    }
}

fn dot(a: &[f64], b: &[f64]) -> f64 {
    let mut s = 0.0;
    for i in 0..a.len() {
        s += a[i] * b[i];
    }
    s
}

fn axpy(alpha: f64, x: &[f64], y: &mut [f64]) {
    for i in 0..x.len() {
        y[i] += alpha * x[i];
    }
}

fn mul(a: &Matrix, b: &Matrix) -> Result<Matrix, String> {
    if a.cols != b.rows {
        return Err(format!("mul {}x{} by {}x{}: shape mismatch", a.rows, a.cols, b.rows, b.cols));
    }
    let mut out = new_matrix(a.rows, b.cols);
    for i in 0..a.rows {
        let row = a.row(i);
        for j in 0..b.cols {
            let mut s = 0.0;
            for (k, v) in row.iter().enumerate() {
                s += v * b.at(k, j);
            }
            out.set(i, j, s);
        }
    }
    Ok(out)
}

fn solve(a: &mut Matrix, b: &mut [f64]) -> Result<Vec<f64>, String> {
    let n = a.rows;
    if a.cols != n || b.len() != n {
        return Err("shape mismatch".into());
    }
    for i in 0..n {
        let mut p = i;
        for k in i + 1..n {
            if a.at(k, i).abs() > a.at(p, i).abs() {
                p = k;
            }
        }
        if a.at(p, i).abs() < 1e-12 {
            return Err("matrix is singular".into());
        }
        // d := a.data[:]
        let d = &mut a.data[..];
        if p != i {
            for j in 0..n {
                d.swap(i * n + j, p * n + j);
            }
            b.swap(i, p);
        }
        for k in i + 1..n {
            // top, bottom := slices.SplitAt(d, k*n)
            let (top, bottom) = d.split_at_mut(k * n);
            let pivot = &top[i * n..(i + 1) * n];
            let row = &mut bottom[..n];
            let f = row[i] / pivot[i];
            axpy(-f, pivot, row);
            b[k] -= f * b[i];
        }
    }
    let mut x = vec![0.0; n];
    for i in (0..n).rev() {
        let row = a.row(i);
        // 右边对 x 的只读借用在 dot 返回时结束，之后才写 x[i]。
        x[i] = (b[i] - dot(&row[i + 1..], &x[i + 1..])) / row[i];
    }
    Ok(x)
}

fn main() {
    let n = 4;
    let mut a = new_matrix(n, n);
    for i in 0..n {
        for j in 0..n {
            a.set(i, j, 1.0 / (i + j + 1) as f64);
        }
        let v = a.at(i, i) + 1.0;
        a.set(i, i, v);
    }
    let want = [1.0, 2.0, 3.0, 4.0];
    let mut b = vec![0.0; n];
    for i in 0..n {
        b[i] = dot(a.row(i), &want[..]);
    }
    let mut a0 = new_matrix(n, n);
    a0.data[..].copy_from_slice(&a.data);

    let x = match solve(&mut a, &mut b[..]) {
        Ok(x) => x,
        Err(e) => {
            println!("solve: {e}");
            return;
        }
    };
    let mut max_err: f64 = 0.0;
    for i in 0..n {
        max_err = max_err.max((x[i] - want[i]).abs());
    }
    println!("x = {:.6?}, max error {:.1e}", x, max_err);

    let mut id = new_matrix(n, n);
    for i in 0..n {
        id.set(i, i, 1.0);
    }
    let prod = mul(&a0, &id).unwrap();
    println!("a*I == a: {}", prod.data == a0.data);
    println!("error: {}", mul(&a0, &new_matrix(3, 2)).err().unwrap());
    println!("sums: {} {}", [1, 2, 3].iter().sum::<i32>(), x.iter().sum::<f64>());
}
