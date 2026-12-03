// LRU 缓存 demo 的 Go 原版：map 加手写的双向链表。
// 选它是因为双向链表是借用检查最难处理的结构，在数据库代码里又很常见。
// 运行：go run main.go
package main

import "fmt"

type entry struct {
	key        string
	val        []byte
	prev, next *entry
}

type Cache struct {
	cap        int
	items      map[string]*entry
	head, tail *entry // head 是最近使用的
}

func NewCache(cap int) *Cache {
	return &Cache{cap: cap, items: map[string]*entry{}}
}

func (c *Cache) unlink(e *entry) {
	if e.prev != nil {
		e.prev.next = e.next
	} else {
		c.head = e.next
	}
	if e.next != nil {
		e.next.prev = e.prev
	} else {
		c.tail = e.prev
	}
	e.prev, e.next = nil, nil
}

func (c *Cache) pushFront(e *entry) {
	e.next = c.head
	if c.head != nil {
		c.head.prev = e
	}
	c.head = e
	if c.tail == nil {
		c.tail = e
	}
}

func (c *Cache) Get(key string) ([]byte, bool) {
	e, ok := c.items[key]
	if !ok {
		return nil, false
	}
	c.unlink(e)
	c.pushFront(e)
	return e.val, true
}

func (c *Cache) Put(key string, val []byte) {
	if e, ok := c.items[key]; ok {
		e.val = val
		c.unlink(e)
		c.pushFront(e)
		return
	}
	if len(c.items) == c.cap {
		old := c.tail
		c.unlink(old)
		delete(c.items, old.key)
	}
	e := &entry{key: key, val: val}
	c.items[key] = e
	c.pushFront(e)
}

func (c *Cache) Keys() []string {
	var keys []string
	for e := c.head; e != nil; e = e.next {
		keys = append(keys, e.key)
	}
	return keys
}

func main() {
	c := NewCache(2)
	c.Put("a", []byte("1"))
	c.Put("b", []byte("2"))
	v, _ := c.Get("a")
	c.Put("c", []byte("3")) // 淘汰 b
	fmt.Println("a =", string(v), "keys:", c.Keys())
	_, ok := c.Get("b")
	fmt.Println("b present:", ok)

	// 先拿到 a 的值，再覆盖 a。Go 里旧的字节切片被 GC 保活，held 仍是旧值。
	held, _ := c.Get("a")
	c.Put("a", []byte("9"))
	now, _ := c.Get("a")
	fmt.Println("held:", string(held), "now:", string(now))
}
