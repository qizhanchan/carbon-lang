// web server demo 的 Go 原版：裸 TCP 上的最小 HTTP/1.0 服务器，
// 每个连接一个协程，启动后自己发几个请求再退出。
// 运行：go run main.go
package main

import (
	"bytes"
	"errors"
	"fmt"
	"io"
	"net"
	"strconv"
	"strings"
	"sync/atomic"
)

type Request struct {
	Method, Path string
	Headers      map[string]string
	Body         []byte // 指向读缓冲区内部
}

type Response struct {
	Status int
	Body   string
}

type Handler func(req *Request) Response

// 多个协程同时更新，必须用原子类型。
type Stats struct {
	hits, errors atomic.Int64
}

type Server struct {
	routes map[string]Handler
	stats  *Stats
}

func NewServer(stats *Stats) *Server {
	return &Server{routes: map[string]Handler{}, stats: stats}
}

func (s *Server) Handle(path string, h Handler) { s.routes[path] = h }

var ErrBadRequest = errors.New("bad request")

func parseRequest(b []byte) (*Request, error) {
	head, body, ok := bytes.Cut(b, []byte("\r\n\r\n"))
	if !ok {
		return nil, ErrBadRequest
	}
	lines := strings.Split(string(head), "\r\n")
	parts := strings.Fields(lines[0])
	if len(parts) != 3 {
		return nil, fmt.Errorf("request line %q: %w", lines[0], ErrBadRequest)
	}
	req := &Request{Method: parts[0], Path: parts[1], Headers: map[string]string{}, Body: body}
	for _, line := range lines[1:] {
		k, v, ok := strings.Cut(line, ":")
		if !ok {
			return nil, fmt.Errorf("header %q: %w", line, ErrBadRequest)
		}
		req.Headers[strings.ToLower(k)] = strings.TrimSpace(v)
	}
	return req, nil
}

func statusText(code int) string {
	switch code {
	case 200:
		return "OK"
	case 400:
		return "Bad Request"
	case 404:
		return "Not Found"
	}
	return "Unknown"
}

func writeResponse(w io.Writer, resp Response) error {
	_, err := fmt.Fprintf(w, "HTTP/1.0 %d %s\r\nContent-Length: %d\r\n\r\n%s",
		resp.Status, statusText(resp.Status), len(resp.Body), resp.Body)
	return err
}

func (s *Server) serveConn(conn net.Conn) {
	defer conn.Close()
	buf := make([]byte, 4096)
	n, err := conn.Read(buf)
	if err != nil {
		s.stats.errors.Add(1)
		return
	}
	req, err := parseRequest(buf[:n])
	if err != nil {
		s.stats.errors.Add(1)
		writeResponse(conn, Response{400, err.Error()})
		return
	}
	s.stats.hits.Add(1)
	h, ok := s.routes[req.Path]
	if !ok {
		writeResponse(conn, Response{404, "not found: " + req.Path})
		return
	}
	writeResponse(conn, h(req))
}

func (s *Server) Serve(ln net.Listener) error {
	for {
		conn, err := ln.Accept()
		if err != nil {
			return err
		}
		go s.serveConn(conn)
	}
}

func fetch(addr, raw string) string {
	conn, err := net.Dial("tcp", addr)
	if err != nil {
		return err.Error()
	}
	defer conn.Close()
	conn.Write([]byte(raw))
	out, _ := io.ReadAll(conn)
	text := string(out)
	status, _, _ := strings.Cut(text, "\r\n")
	_, body, _ := strings.Cut(text, "\r\n\r\n")
	return status + " | " + body
}

func main() {
	stats := &Stats{}
	s := NewServer(stats)
	greeting := "hello"
	s.Handle("/hello", func(req *Request) Response {
		name := req.Headers["x-name"]
		if name == "" {
			name = "world"
		}
		return Response{200, greeting + ", " + name}
	})
	s.Handle("/echo", func(req *Request) Response {
		return Response{200, string(req.Body)}
	})
	s.Handle("/stats", func(req *Request) Response {
		return Response{200, "hits=" + strconv.FormatInt(stats.hits.Load(), 10)}
	})

	ln, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		fmt.Println("listen:", err)
		return
	}
	addr := ln.Addr().String()
	go s.Serve(ln) // 进程退出时这个协程被直接丢弃

	for _, raw := range []string{
		"GET /hello HTTP/1.0\r\nX-Name: gopher\r\n\r\n",
		"POST /echo HTTP/1.0\r\n\r\nping",
		"GET /missing HTTP/1.0\r\n\r\n",
		"garbage\r\n\r\n",
		"GET /stats HTTP/1.0\r\n\r\n",
	} {
		fmt.Println(fetch(addr, raw))
	}
	fmt.Println("hits:", stats.hits.Load(), "errors:", stats.errors.Load())
}
