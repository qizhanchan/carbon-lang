// 对应 lrucache/main.gol 的全部逻辑：节点放在 Vec 里，用下标互相引用。
// 预期：编译通过，输出与 go run lrucache/main.go 一致。
use std::collections::HashMap;

const NONE: usize = usize::MAX;

struct Entry {
    key: String,
    val: Vec<u8>,
    prev: usize,
    next: usize,
}

struct Cache {
    cap: usize,
    items: HashMap<String, usize>,
    entries: Vec<Entry>,
    head: usize,
    tail: usize,
}

fn new_cache(cap: usize) -> Cache {
    Cache { cap, items: HashMap::new(), entries: Vec::new(), head: NONE, tail: NONE }
}

impl Cache {
    fn unlink(&mut self, i: usize) {
        let (prev, next) = (self.entries[i].prev, self.entries[i].next);
        if prev != NONE {
            self.entries[prev].next = next;
        } else {
            self.head = next;
        }
        if next != NONE {
            self.entries[next].prev = prev;
        } else {
            self.tail = prev;
        }
        self.entries[i].prev = NONE;
        self.entries[i].next = NONE;
    }

    fn push_front(&mut self, i: usize) {
        self.entries[i].prev = NONE;
        self.entries[i].next = self.head;
        if self.head != NONE {
            self.entries[self.head].prev = i;
        }
        self.head = i;
        if self.tail == NONE {
            self.tail = i;
        }
    }

    fn get(&mut self, key: &str) -> Option<&[u8]> {
        let i = *self.items.get(key)?;
        self.unlink(i);
        self.push_front(i);
        Some(&self.entries[i].val)
    }

    fn put(&mut self, key: &str, val: Vec<u8>) {
        if let Some(&i) = self.items.get(key) {
            self.entries[i].val = val;
            self.unlink(i);
            self.push_front(i);
            return;
        }
        let i;
        let e = Entry { key: key.to_string(), val, prev: NONE, next: NONE };
        if self.items.len() == self.cap {
            i = self.tail;
            self.unlink(i);
            self.items.remove(&self.entries[i].key);
            self.entries[i] = e;
        } else {
            i = self.entries.len();
            self.entries.push(e);
        }
        self.items.insert(key.to_string(), i);
        self.push_front(i);
    }

    fn keys(&self) -> Vec<String> {
        let mut keys = Vec::new();
        let mut i = self.head;
        while i != NONE {
            keys.push(self.entries[i].key.clone());
            i = self.entries[i].next;
        }
        keys
    }
}

fn main() {
    let mut c = new_cache(2);
    c.put("a", b"1".to_vec());
    c.put("b", b"2".to_vec());

    let v = c.get("a").unwrap();
    let a = String::from_utf8_lossy(v).into_owned(); // 提前拷贝
    c.put("c", b"3".to_vec());
    println!("a = {} keys: {:?}", a, c.keys());
    println!("b present: {}", c.get("b").is_some());

    let held = c.get("a").unwrap();
    let old = String::from_utf8_lossy(held).into_owned(); // 提前拷贝
    c.put("a", b"9".to_vec());
    let now = c.get("a").unwrap();
    println!("held: {} now: {}", old, String::from_utf8_lossy(now));
}
