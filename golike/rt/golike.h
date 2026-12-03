// Part of the Carbon Language project, under the Apache License v2.0 with LLVM
// Exceptions. See /LICENSE for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The golike runtime: the predeclared types and functions of the Go-style
// language (`golike/DESIGN.md`) and the parts of its standard library the
// demos use, written in C++.
//
// Every `.gol` file imports this header as `Cpp`. Names that aren't found in a
// golike file's own scopes are looked up in the `golike` namespace, so
// `string`, `error`, `nil`, `len`, `append` and the packages `fmt`, `errors`,
// `math`, `slices` all resolve here.
//
// Conventions for calling from golike code:
//
// - A function that returns several values in Go returns a `Tuple`, whose
//   elements the compiler reads as `v0`, `v1`, ...
// - Functions take containers by const reference or by view; mutation goes
//   through member functions, which Carbon calls without a `ref` marker.

#ifndef CARBON_GOLIKE_RT_GOLIKE_H_
#define CARBON_GOLIKE_RT_GOLIKE_H_

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <string_view>
#include <unordered_map>
#include <type_traits>
#include <utility>
#include <vector>

namespace golike {

using int_t = int64_t;

// ---------------------------------------------------------------- panic

[[noreturn]] inline void panic(std::string_view message) {
  std::fprintf(stderr, "panic: %.*s\n", static_cast<int>(message.size()),
               message.data());
  std::abort();
}

inline void bounds_check(int_t i, int_t n) {
  if (i < 0 || i >= n) {
    char buf[96];
    std::snprintf(buf, sizeof(buf),
                  "runtime error: index out of range [%lld] with length %lld",
                  static_cast<long long>(i), static_cast<long long>(n));
    panic(buf);
  }
}

inline void slice_check(int_t lo, int_t hi, int_t cap) {
  if (lo < 0 || hi < lo || hi > cap) {
    char buf[96];
    std::snprintf(buf, sizeof(buf),
                  "runtime error: slice bounds out of range [%lld:%lld] with "
                  "capacity %lld",
                  static_cast<long long>(lo), static_cast<long long>(hi),
                  static_cast<long long>(cap));
    panic(buf);
  }
}

// ---------------------------------------------------------------- nil

struct nil_t {};
inline nil_t nil;

// ---------------------------------------------------------------- tuples

// Multiple results of a runtime function. golike code reads the elements as
// `v0`, `v1`, ...
template <class A, class B>
struct Tuple2 {
  A v0;
  B v1;
};
template <class A, class B, class C>
struct Tuple3 {
  A v0;
  B v1;
  C v2;
};

// ---------------------------------------------------------------- string

template <class T>
class View;

// `string`: immutable and reference counted (DESIGN.md D7). Literals are
// copied once on conversion; a real implementation would point at them.
class string {
 public:
  string() = default;
  string(std::string_view s)
      : p_(s.empty() ? nullptr : std::make_shared<const std::string>(s)) {}
  string(const char* s) : string(std::string_view(s)) {}
  // `string(b)` for a byte view `b`: copies the bytes.
  explicit string(View<uint8_t> b);
  explicit string(std::string&& s)
      : p_(s.empty() ? nullptr
                     : std::make_shared<const std::string>(std::move(s))) {}

  auto view() const -> std::string_view {
    return p_ ? std::string_view(*p_) : std::string_view();
  }
  auto len() const -> int_t { return static_cast<int_t>(view().size()); }
  auto operator[](int_t i) const -> uint8_t {
    bounds_check(i, len());
    return static_cast<uint8_t>(view()[i]);
  }

  friend auto operator+(const string& a, const string& b) -> string {
    std::string s(a.view());
    s += b.view();
    return string(std::move(s));
  }
  friend auto operator==(const string& a, const string& b) -> bool {
    return a.view() == b.view();
  }
  friend auto operator!=(const string& a, const string& b) -> bool {
    return a.view() != b.view();
  }
  friend auto operator<(const string& a, const string& b) -> bool {
    return a.view() < b.view();
  }

 private:
  std::shared_ptr<const std::string> p_;
};

struct string_hash {
  auto operator()(const string& s) const -> size_t {
    return std::hash<std::string_view>()(s.view());
  }
};

// ---------------------------------------------------------------- error

class error;

class error_obj {
 public:
  virtual ~error_obj() = default;
  virtual auto message() const -> std::string = 0;
  virtual auto unwrap() const -> const error* { return nullptr; }
};

// `error`: one word. `nil`, or a pointer to an error object (DESIGN.md F4).
class error {
 public:
  error() = default;
  error(nil_t) {}
  explicit error(std::shared_ptr<const error_obj> p) : p_(std::move(p)) {}

  auto Error() const -> string {
    return p_ ? string(p_->message()) : string("<nil>");
  }
  auto obj() const -> const error_obj* { return p_.get(); }

  friend auto operator==(const error& e, nil_t) -> bool { return !e.p_; }
  friend auto operator!=(const error& e, nil_t) -> bool {
    return static_cast<bool>(e.p_);
  }
  friend auto operator==(const error& a, const error& b) -> bool {
    return a.p_ == b.p_;
  }
  friend auto operator!=(const error& a, const error& b) -> bool {
    return a.p_ != b.p_;
  }

 private:
  std::shared_ptr<const error_obj> p_;
};

// ---------------------------------------------------------------- Vec, views

template <class T>
class View;
template <class T>
class Slice;

// `Vec[T]`: owning, growable (DESIGN.md F1).
template <class T>
class Vec {
 public:
  using elem = T;
  Vec() = default;
  explicit Vec(int_t n) : v_(static_cast<size_t>(n)) {}
  explicit Vec(std::vector<T> v) : v_(std::move(v)) {}
  // `Vec[byte]("...")`.
  explicit Vec(std::string_view s) : v_(s.begin(), s.end()) {}
  explicit Vec(const string& s) : Vec(s.view()) {}

  auto len() const -> int_t { return static_cast<int_t>(v_.size()); }
  auto operator[](int_t i) -> T& {
    bounds_check(i, len());
    return v_[i];
  }
  auto operator[](int_t i) const -> const T& {
    bounds_check(i, len());
    return v_[i];
  }
  auto push(T x) -> void { v_.push_back(std::move(x)); }

  // `v[lo:hi]`. A writable slice needs a writable borrow of the Vec.
  auto slice(int_t lo, int_t hi) -> Slice<T>;
  auto slice(int_t lo, int_t hi) const -> View<T>;
  auto slice_from(int_t lo) -> Slice<T> { return slice(lo, len()); }
  auto slice_from(int_t lo) const -> View<T> { return slice(lo, len()); }

  auto data() -> T* { return v_.data(); }
  auto data() const -> const T* { return v_.data(); }

 private:
  std::vector<T> v_;
};

// `[]const T`: a read-only view.
template <class T>
class View {
 public:
  using elem = T;
  View() = default;
  View(const T* p, int_t n) : p_(p), n_(n) {}
  // Implicit, as a read-only borrow of a Vec is (DESIGN.md U12).
  View(const Vec<T>& v) : p_(v.data()), n_(v.len()) {}
  View(Slice<T> s);
  View(nil_t) {}
  // `[]const byte("...")`: a view of the bytes of a string literal.
  template <class U = T,
            std::enable_if_t<std::is_same_v<U, uint8_t>, int> = 0>
  explicit View(std::string_view s)
      : p_(reinterpret_cast<const uint8_t*>(s.data())),
        n_(static_cast<int_t>(s.size())) {}

  // `[]const byte(s)`: a view of the bytes of a string, which must outlive
  // it.
  template <class U = T,
            std::enable_if_t<std::is_same_v<U, uint8_t>, int> = 0>
  explicit View(const string& s) : View(s.view()) {}

  auto len() const -> int_t { return n_; }
  auto operator[](int_t i) const -> const T& {
    bounds_check(i, n_);
    return p_[i];
  }
  auto slice(int_t lo, int_t hi) const -> View<T> {
    slice_check(lo, hi, n_);
    return View<T>(p_ + lo, hi - lo);
  }
  auto slice_from(int_t lo) const -> View<T> { return slice(lo, n_); }
  auto data() const -> const T* { return p_; }

 private:
  const T* p_ = nullptr;
  int_t n_ = 0;
};

// `[]T`: a writable view. The compiler must make sure it's the only access to
// the underlying elements while it's live (DESIGN.md D9).
template <class T>
class Slice {
 public:
  using elem = T;
  Slice() = default;
  Slice(T* p, int_t n) : p_(p), n_(n) {}
  Slice(nil_t) {}

  auto len() const -> int_t { return n_; }
  auto operator[](int_t i) const -> T& {
    bounds_check(i, n_);
    return p_[i];
  }
  auto slice(int_t lo, int_t hi) const -> Slice<T> {
    slice_check(lo, hi, n_);
    return Slice<T>(p_ + lo, hi - lo);
  }
  auto slice_from(int_t lo) const -> Slice<T> { return slice(lo, n_); }
  auto data() const -> T* { return p_; }

 private:
  T* p_ = nullptr;
  int_t n_ = 0;
};

template <class T>
View<T>::View(Slice<T> s) : p_(s.data()), n_(s.len()) {}

template <class T>
auto Vec<T>::slice(int_t lo, int_t hi) -> Slice<T> {
  slice_check(lo, hi, len());
  return Slice<T>(v_.data() + lo, hi - lo);
}
template <class T>
auto Vec<T>::slice(int_t lo, int_t hi) const -> View<T> {
  slice_check(lo, hi, len());
  return View<T>(v_.data() + lo, hi - lo);
}

// `[...]T{a, b}`: Go's array. Stored inline would be better; a Vec keeps the
// prototype small.
template <class T, class... A>
auto array_of(T first, A... rest) -> Vec<T> {
  return Vec<T>(std::vector<T>{first, static_cast<T>(rest)...});
}

// ---------------------------------------------------------------- map

// `map[K]V`: owning (DESIGN.md F2).
template <class K, class V>
class Map {
  using Hash = std::conditional_t<std::is_same_v<K, string>, string_hash,
                                  std::hash<K>>;

 public:
  auto len() const -> int_t { return static_cast<int_t>(m_.size()); }
  // `m[k] = v`.
  auto operator[](const K& k) -> V& { return m_[k]; }
  // `m[k]` of a map that's only borrowed: the zero value when missing.
  auto operator[](const K& k) const -> const V& {
    static const V zero{};
    auto it = m_.find(k);
    return it == m_.end() ? zero : it->second;
  }
  // `m[k]` as a value: the zero value when missing.
  auto get(const K& k) const -> V {
    auto it = m_.find(k);
    return it == m_.end() ? V() : it->second;
  }
  // `v, ok := m[k]`.
  auto lookup(const K& k) const -> Tuple2<V, bool> {
    auto it = m_.find(k);
    if (it == m_.end()) {
      return {V(), false};
    }
    return {it->second, true};
  }
  auto erase(const K& k) -> void { m_.erase(k); }

 private:
  std::unordered_map<K, V, Hash> m_;
};

namespace detail {
template <class K, class V>
auto map_insert(Map<K, V>& /*m*/) -> void {}
template <class K, class V, class A, class B, class... R>
auto map_insert(Map<K, V>& m, const A& k, const B& v, const R&... rest)
    -> void {
  m[K(k)] = V(v);
  map_insert(m, rest...);
}
}  // namespace detail

// `map[K]V{k: v, ...}`: the compiler passes an empty map and the pairs.
template <class K, class V, class... A>
auto map_of(Map<K, V> m, const A&... pairs) -> Map<K, V> {
  detail::map_insert(m, pairs...);
  return m;
}

// ---------------------------------------------------------------- builtins

template <class T>
auto len(const Vec<T>& v) -> int_t {
  return v.len();
}
template <class T>
auto len(View<T> v) -> int_t {
  return v.len();
}
template <class T>
auto len(Slice<T> v) -> int_t {
  return v.len();
}
inline auto len(const string& s) -> int_t { return s.len(); }
inline auto len(std::string_view s) -> int_t {
  return static_cast<int_t>(s.size());
}
template <class K, class V>
auto len(const Map<K, V>& m) -> int_t {
  return m.len();
}

// A copy of element `i` of a container, for `range` loops, which copy each
// element as Go does. A function rather than `operator[]` so that it also
// resolves inside generic functions, and the element is wrapped in a struct
// to work around a Carbon miscompile of a C++ call returning a dependent
// scalar type there.
template <class T>
struct Elem {
  T v;
};
template <class T>
auto at(View<T> c, int_t i) -> Elem<T> {
  return {c[i]};
}
template <class T>
auto at(Slice<T> c, int_t i) -> Elem<T> {
  return {c[i]};
}
template <class T>
auto at(const Vec<T>& c, int_t i) -> Elem<T> {
  return {c[i]};
}

// `v = append(v, x)`. The compiler passes `v` by value; the result replaces
// it.
template <class T>
auto append(Vec<T> v, T x) -> Vec<T> {
  v.push(std::move(x));
  return v;
}

template <class T, class S>
auto copy(Slice<T> dst, const S& src) -> int_t {
  int_t n = dst.len() < src.len() ? dst.len() : src.len();
  for (int_t i = 0; i < n; ++i) {
    dst[i] = src[i];
  }
  return n;
}

template <class K, class V>
auto delete_(Map<K, V>& m, const K& k) -> void {
  m.erase(k);
}

inline auto float_zero() -> double { return 0; }

// Conversions the compiler routes here: `int(f)` and `string(bytes)`.
inline auto float_to_int(double x) -> int_t { return static_cast<int_t>(x); }
inline string::string(View<uint8_t> b)
    : string(std::string_view(reinterpret_cast<const char*>(b.data()),
                              static_cast<size_t>(b.len()))) {}
inline auto bytes_to_string(View<uint8_t> b) -> string {
  return string(std::string_view(reinterpret_cast<const char*>(b.data()),
                                 static_cast<size_t>(b.len())));
}

// ---------------------------------------------------------------- formatting

namespace detail {

inline auto format_float_v(std::string& out, double x) -> void {
  // Go's %v: strconv.FormatFloat(x, 'g', -1, 64). The shortest representation
  // that round-trips, in %e form when the exponent is < -4 or >= 6.
  if (x == 0) {
    out += std::signbit(x) ? "-0" : "0";
    return;
  }
  if (std::isinf(x)) {
    out += x > 0 ? "+Inf" : "-Inf";
    return;
  }
  if (std::isnan(x)) {
    out += "NaN";
    return;
  }
  char buf[64];
  auto r = std::to_chars(buf, buf + sizeof(buf), x,
                         std::chars_format::scientific);
  std::string_view sci(buf, r.ptr - buf);
  auto e = sci.find('e');
  int exp = std::atoi(std::string(sci.substr(e + 1)).c_str());
  if (exp < -4 || exp >= 6) {
    out += sci;
    return;
  }
  r = std::to_chars(buf, buf + sizeof(buf), x, std::chars_format::fixed);
  out.append(buf, r.ptr - buf);
}

inline auto quote(std::string& out, std::string_view s) -> void {
  out += '"';
  for (unsigned char c : s) {
    switch (c) {
      case '"':
        out += "\\\"";
        break;
      case '\\':
        out += "\\\\";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\r':
        out += "\\r";
        break;
      case '\t':
        out += "\\t";
        break;
      default:
        if (c < 0x20 || c == 0x7f) {
          char buf[8];
          std::snprintf(buf, sizeof(buf), "\\x%02x", c);
          out += buf;
        } else {
          out += static_cast<char>(c);
        }
    }
  }
  out += '"';
}

// A formatting directive: `%v`, `%.6f`, ...
struct Spec {
  char verb = 'v';
  int precision = -1;
};

inline auto format_int(std::string& out, long long x, Spec spec) -> void {
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%lld", x);
  if (spec.verb == 'f' || spec.verb == 'e') {
    // Go prints %!f(int=3); keep it simple.
    out += "%!";
    out += spec.verb;
    out += "(int=";
    out += buf;
    out += ")";
    return;
  }
  out += buf;
}

inline auto format_value(std::string& out, double x, Spec spec) -> void {
  if (spec.verb == 'f' || spec.verb == 'e' || spec.verb == 'g') {
    char fmt[16];
    char buf[64];
    if (spec.precision >= 0) {
      std::snprintf(fmt, sizeof(fmt), "%%.%d%c", spec.precision, spec.verb);
    } else {
      std::snprintf(fmt, sizeof(fmt), "%%%c", spec.verb);
    }
    std::snprintf(buf, sizeof(buf), fmt, x);
    out += buf;
    return;
  }
  format_float_v(out, x);
}
inline auto format_value(std::string& out, float x, Spec spec) -> void {
  format_value(out, static_cast<double>(x), spec);
}
inline auto format_value(std::string& out, bool x, Spec /*spec*/) -> void {
  out += x ? "true" : "false";
}
inline auto format_value(std::string& out, int64_t x, Spec spec) -> void {
  format_int(out, x, spec);
}
inline auto format_value(std::string& out, int32_t x, Spec spec) -> void {
  format_int(out, x, spec);
}
inline auto format_value(std::string& out, uint8_t x, Spec spec) -> void {
  format_int(out, x, spec);
}
inline auto format_value(std::string& out, std::string_view s, Spec spec)
    -> void {
  if (spec.verb == 'q') {
    quote(out, s);
  } else {
    out += s;
  }
}
inline auto format_value(std::string& out, const string& s, Spec spec) -> void {
  format_value(out, s.view(), spec);
}
inline auto format_value(std::string& out, const error& e, Spec spec) -> void {
  format_value(out, e.Error(), spec);
}
inline auto format_value(std::string& out, nil_t /*n*/, Spec /*spec*/)
    -> void {
  out += "<nil>";
}
template <class T>
auto format_value(std::string& out, View<T> v, Spec spec) -> void {
  out += '[';
  for (int_t i = 0; i < v.len(); ++i) {
    if (i > 0) {
      out += ' ';
    }
    format_value(out, v[i], spec);
  }
  out += ']';
}
template <class T>
auto format_value(std::string& out, Slice<T> v, Spec spec) -> void {
  format_value(out, View<T>(v), spec);
}
template <class T>
auto format_value(std::string& out, const Vec<T>& v, Spec spec) -> void {
  format_value(out, View<T>(v), spec);
}

// Formats `args` by `format`, Go style. Returns the first `%w` operand, for
// `fmt.Errorf`.
template <class... A>
auto sprintf(std::string& out, std::string_view format, const A&... args)
    -> const error* {
  const error* wrapped = nullptr;
  // Type-erased formatters for the arguments.
  using Fn = void (*)(std::string&, const void*, Spec, const error**);
  struct Arg {
    const void* p;
    Fn fn;
  };
  Arg list[sizeof...(A) + 1] = {
      {static_cast<const void*>(&args),
       [](std::string& o, const void* p, Spec s, const error** w) {
         using T = std::remove_cv_t<std::remove_reference_t<decltype(args)>>;
         const T& v = *static_cast<const T*>(p);
         if constexpr (std::is_same_v<T, error>) {
           if (s.verb == 'w') {
             *w = &v;
             s.verb = 'v';
           }
         }
         format_value(o, v, s);
       }}...,
      {nullptr, nullptr}};
  size_t next = 0;
  for (size_t i = 0; i < format.size(); ++i) {
    char c = format[i];
    if (c != '%') {
      out += c;
      continue;
    }
    if (++i >= format.size()) {
      out += "%!(NOVERB)";
      break;
    }
    if (format[i] == '%') {
      out += '%';
      continue;
    }
    Spec spec;
    if (format[i] == '.') {
      int p = 0;
      while (++i < format.size() && format[i] >= '0' && format[i] <= '9') {
        p = p * 10 + (format[i] - '0');
      }
      spec.precision = p;
    }
    spec.verb = format[i];
    if (next >= sizeof...(A)) {
      out += "%!";
      out += spec.verb;
      out += "(MISSING)";
      continue;
    }
    list[next].fn(out, list[next].p, spec, &wrapped);
    ++next;
  }
  return wrapped;
}

template <class... A>
auto sprint_line(std::string& out, const A&... args) -> void {
  bool first = true;
  ((out += first ? "" : " ", first = false, format_value(out, args, Spec{})),
   ...);
}

inline auto write_stdout(const std::string& s) -> void {
  std::fwrite(s.data(), 1, s.size(), stdout);
}

}  // namespace detail

// ---------------------------------------------------------------- funcs

// The type of a function value `func(A...) R` (DESIGN.md U3). The compiler
// turns each function literal into a class that derives from this and
// overrides `call`; its fields are the captured variables. Parameters are
// passed by const reference, which Carbon sees as by-value parameters.
//
// The bases have no virtual destructor: Carbon would destroy them through its
// own vtable layout. `Box` destroys the derived object through `make_shared`.
template <class R, class... A>
struct Func {
  using func_type = Func;
  virtual auto call(const A&... /*args*/) const -> R {
    panic("call of a nil func value");
  }
};
// `func(A...)` without a result.
template <class... A>
struct Proc {
  using func_type = Proc;
  virtual auto call(const A&... /*args*/) const -> void {
    panic("call of a nil func value");
  }
};

using Proc0 = Proc<>;

// `Box[F]`: an owned function value of a type derived from `F`, allocated by
// `new(f)` (DESIGN.md U3). Shared rather than unique so that it can be copied
// in and out of containers.
template <class F>
class Box;
template <class F>
class BoxBase {
 public:
  BoxBase() = default;
  BoxBase(nil_t) {}
  explicit BoxBase(std::shared_ptr<const F> p) : p_(std::move(p)) {}
  // A function literal converts to a box implicitly, as the argument of
  // `task.Scope.Go`.
  template <class T,
            std::enable_if_t<std::is_base_of_v<F, T> && !std::is_same_v<F, T>,
                             int> = 0>
  BoxBase(const T& f) : p_(std::make_shared<T>(f)) {}

  friend auto operator==(const BoxBase& b, nil_t) -> bool { return !b.p_; }
  friend auto operator!=(const BoxBase& b, nil_t) -> bool {
    return static_cast<bool>(b.p_);
  }

 protected:
  auto get() const -> const F& {
    if (!p_) {
      panic("call of a nil func value");
    }
    return *p_;
  }

 private:
  std::shared_ptr<const F> p_;
};
template <class R, class... A>
class Box<Func<R, A...>> : public BoxBase<Func<R, A...>> {
 public:
  using BoxBase<Func<R, A...>>::BoxBase;
  auto call(const A&... args) const -> R { return this->get().call(args...); }
};
template <class... A>
class Box<Proc<A...>> : public BoxBase<Proc<A...>> {
 public:
  using BoxBase<Proc<A...>>::BoxBase;
  auto call(const A&... args) const -> void { this->get().call(args...); }
};

// `new(f)` for a function value `f`.
template <class T>
auto new_(const T& f) -> Box<typename T::func_type> {
  return Box<typename T::func_type>(
      std::shared_ptr<const typename T::func_type>(std::make_shared<T>(f)));
}

// `p == nil` for `p := &m[k]`, which is nil when `k` is missing (DESIGN.md
// U14): a borrowed map returns the zero value for a missing key.
template <class F>
auto operator==(const Box<F>* p, nil_t) -> bool {
  return !p || *p == nil;
}
template <class F>
auto operator!=(const Box<F>* p, nil_t) -> bool {
  return !(p == nil);
}

// A `defer`red call: the compiler declares one of these, holding a function
// value that makes the call, and its destructor makes it. Copying moves the
// call, so it's made once.
class Defer {
 public:
  template <class T,
            std::enable_if_t<std::is_base_of_v<Proc<>, T>, int> = 0>
  explicit Defer(const T& f) : f_(f) {}
  Defer(const Defer& other) : f_(other.f_) { other.f_ = nil; }
  auto operator=(const Defer&) -> Defer& = delete;
  ~Defer() {
    if (f_ != nil) {
      f_.call();
    }
  }

 private:
  mutable Box<Proc<>> f_;
};

// `Cell[T]`: a value that can be changed through a read-only borrow
// (DESIGN.md U5). Atomic, since this runtime runs tasks on threads.
template <class T>
class Cell {
 public:
  Cell() = default;
  Cell(const Cell& other) : v_(other.Get()) {}
  auto operator=(const Cell& other) -> Cell& {
    Set(other.Get());
    return *this;
  }
  auto Get() const -> T { return v_.load(); }
  auto Set(T v) const -> void { v_.store(v); }

 private:
  mutable std::atomic<T> v_{};
};

// ---------------------------------------------------------------- packages

namespace errors {

class basic_error : public error_obj {
 public:
  explicit basic_error(std::string m) : m_(std::move(m)) {}
  auto message() const -> std::string override { return m_; }

 private:
  std::string m_;
};

class wrap_error : public error_obj {
 public:
  wrap_error(std::string m, error inner) : m_(std::move(m)), inner_(inner) {}
  auto message() const -> std::string override { return m_; }
  auto unwrap() const -> const error* override { return &inner_; }

 private:
  std::string m_;
  error inner_;
};

inline auto New(const string& text) -> error {
  return error(std::make_shared<basic_error>(std::string(text.view())));
}

inline auto Is(const error& err, const error& target) -> bool {
  const error* e = &err;
  while (e && *e != nil) {
    if (*e == target) {
      return true;
    }
    e = e->obj()->unwrap();
  }
  return false;
}

}  // namespace errors

namespace io {

// Dynamic interfaces (DESIGN.md D6), borrowed as `*io.Reader`. Not abstract,
// so that Carbon can bind references to them.
// No virtual destructors, as for `Func`.
struct Reader {
  virtual auto Read(Slice<uint8_t> /*p*/) const -> Tuple2<int_t, error> {
    panic("io.Reader.Read not implemented");
  }
};
struct Writer {
  virtual auto Write(View<uint8_t> /*p*/) const -> Tuple2<int_t, error> {
    panic("io.Writer.Write not implemented");
  }
};

template <class R>
auto ReadAll(const R& r) -> Tuple2<Vec<uint8_t>, error> {
  std::vector<uint8_t> out;
  uint8_t buf[4096];
  while (true) {
    auto [n, err] = r.Read(Slice<uint8_t>(buf, sizeof(buf)));
    out.insert(out.end(), buf, buf + n);
    if (err != nil) {
      // io.EOF ends the data without an error.
      if (err.Error().view() == "EOF") {
        err = nil;
      }
      return {Vec<uint8_t>(std::move(out)), err};
    }
  }
}

}  // namespace io

namespace fmt {

template <class... A>
auto Fprintf(const io::Writer& w, const string& format, const A&... args)
    -> Tuple2<int_t, error> {
  std::string out;
  detail::sprintf(out, format.view(), args...);
  return w.Write(View<uint8_t>(std::string_view(out)));
}

template <class... A>
auto Println(const A&... args) -> void {
  std::string out;
  detail::sprint_line(out, args...);
  out += '\n';
  detail::write_stdout(out);
}

template <class... A>
auto Printf(const string& format, const A&... args) -> void {
  std::string out;
  detail::sprintf(out, format.view(), args...);
  detail::write_stdout(out);
}

template <class... A>
auto Sprintf(const string& format, const A&... args) -> string {
  std::string out;
  detail::sprintf(out, format.view(), args...);
  return string(std::move(out));
}

template <class... A>
auto Sprint(const A&... args) -> string {
  // Go's Sprint adds spaces only between operands that aren't strings; the
  // demos only pass single values.
  std::string out;
  detail::sprint_line(out, args...);
  return string(std::move(out));
}

template <class... A>
auto Errorf(const string& format, const A&... args) -> error {
  std::string out;
  const error* wrapped = detail::sprintf(out, format.view(), args...);
  if (wrapped) {
    return error(std::make_shared<errors::wrap_error>(std::move(out), *wrapped));
  }
  return error(std::make_shared<errors::basic_error>(std::move(out)));
}

}  // namespace fmt

namespace math {

inline auto Abs(double x) -> double { return std::fabs(x); }
inline auto Max(double a, double b) -> double { return a > b ? a : b; }
inline auto Sqrt(double x) -> double { return std::sqrt(x); }

}  // namespace math

namespace slices {

// Splits a writable view into two non-overlapping writable views.
template <class T>
auto SplitAt(Slice<T> s, int_t mid) -> Tuple2<Slice<T>, Slice<T>> {
  slice_check(0, mid, s.len());
  return {s.slice(0, mid), s.slice(mid, s.len())};
}

}  // namespace slices

namespace bytes {

inline auto Cut(View<uint8_t> s, View<uint8_t> sep)
    -> Tuple3<View<uint8_t>, View<uint8_t>, bool> {
  std::string_view sv(reinterpret_cast<const char*>(s.data()),
                      static_cast<size_t>(s.len()));
  std::string_view sepv(reinterpret_cast<const char*>(sep.data()),
                        static_cast<size_t>(sep.len()));
  auto i = sv.find(sepv);
  if (i == std::string_view::npos) {
    return {s, View<uint8_t>(), false};
  }
  auto n = static_cast<int_t>(i);
  return {s.slice(0, n), s.slice(n + sep.len(), s.len()), true};
}

}  // namespace bytes

namespace strings {

inline auto Cut(const string& s, const string& sep)
    -> Tuple3<string, string, bool> {
  auto sv = s.view();
  auto i = sv.find(sep.view());
  if (i == std::string_view::npos) {
    return {s, string(), false};
  }
  return {string(sv.substr(0, i)), string(sv.substr(i + sep.len())), true};
}

inline auto Split(const string& s, const string& sep) -> Vec<string> {
  std::vector<string> out;
  auto sv = s.view();
  auto sepv = sep.view();
  while (true) {
    auto i = sv.find(sepv);
    if (i == std::string_view::npos) {
      out.emplace_back(sv);
      return Vec<string>(std::move(out));
    }
    out.emplace_back(sv.substr(0, i));
    sv.remove_prefix(i + sepv.size());
  }
}

inline auto Fields(const string& s) -> Vec<string> {
  std::vector<string> out;
  auto sv = s.view();
  size_t i = 0;
  while (i < sv.size()) {
    while (i < sv.size() && std::isspace(static_cast<unsigned char>(sv[i]))) {
      ++i;
    }
    size_t j = i;
    while (j < sv.size() && !std::isspace(static_cast<unsigned char>(sv[j]))) {
      ++j;
    }
    if (j > i) {
      out.emplace_back(sv.substr(i, j - i));
    }
    i = j;
  }
  return Vec<string>(std::move(out));
}

inline auto ToLower(const string& s) -> string {
  std::string out(s.view());
  for (char& c : out) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return string(std::move(out));
}

inline auto TrimSpace(const string& s) -> string {
  auto sv = s.view();
  while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front()))) {
    sv.remove_prefix(1);
  }
  while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.back()))) {
    sv.remove_suffix(1);
  }
  return string(sv);
}

}  // namespace strings

namespace strconv {

inline auto Itoa(int_t i) -> string { return string(std::to_string(i)); }

}  // namespace strconv

namespace net {

namespace detail {

inline auto sys_error(const char* what) -> error {
  return errors::New(string(std::string(what) + ": " + std::strerror(errno)));
}

// Closes a socket when the last copy of its handle goes away.
struct Fd {
  int fd;
  explicit Fd(int f) : fd(f) {}
  Fd(const Fd&) = delete;
  ~Fd() { ::close(fd); }
};

// Set by `task.Scope.Cancel`; makes blocked `Accept`s return an error.
inline std::atomic<int> cancel_epoch{0};

}  // namespace detail

// A connection. Copies share the socket, which is closed with the last copy;
// DESIGN.md D8 wants it to be move-only. Only the `Writer` base: Carbon
// handles one base class.
class Conn : public io::Writer {
 public:
  Conn() = default;
  explicit Conn(int fd) : fd_(std::make_shared<detail::Fd>(fd)) {}

  auto Read(Slice<uint8_t> p) const -> Tuple2<int_t, error> {
    if (!fd_) {
      return {0, errors::New("use of closed connection")};
    }
    auto n = ::recv(fd_->fd, p.data(), static_cast<size_t>(p.len()), 0);
    if (n < 0) {
      return {0, detail::sys_error("read")};
    }
    if (n == 0) {
      return {0, errors::New("EOF")};
    }
    return {static_cast<int_t>(n), nil};
  }
  auto Write(View<uint8_t> p) const -> Tuple2<int_t, error> override {
    if (!fd_) {
      return {0, errors::New("use of closed connection")};
    }
    int_t done = 0;
    while (done < p.len()) {
      auto n = ::send(fd_->fd, p.data() + done,
                      static_cast<size_t>(p.len() - done), 0);
      if (n < 0) {
        return {done, detail::sys_error("write")};
      }
      done += n;
    }
    return {done, nil};
  }

 private:
  std::shared_ptr<detail::Fd> fd_;
};

class Listener {
 public:
  Listener() = default;
  explicit Listener(int fd) : fd_(std::make_shared<detail::Fd>(fd)) {}

  auto Accept() const -> Tuple2<Conn, error> {
    int epoch = detail::cancel_epoch.load();
    while (true) {
      if (detail::cancel_epoch.load() != epoch) {
        return {Conn(), errors::New("use of closed network connection")};
      }
      pollfd p = {.fd = fd_->fd, .events = POLLIN, .revents = 0};
      int r = ::poll(&p, 1, 20);
      if (r < 0) {
        return {Conn(), detail::sys_error("accept")};
      }
      if (r == 0) {
        continue;
      }
      int c = ::accept(fd_->fd, nullptr, nullptr);
      if (c < 0) {
        return {Conn(), detail::sys_error("accept")};
      }
      return {Conn(c), nil};
    }
  }
  auto Addr() const -> string {
    sockaddr_in a = {};
    socklen_t len = sizeof(a);
    ::getsockname(fd_->fd, reinterpret_cast<sockaddr*>(&a), &len);
    char ip[INET_ADDRSTRLEN];
    ::inet_ntop(AF_INET, &a.sin_addr, ip, sizeof(ip));
    return string(std::string(ip) + ":" + std::to_string(ntohs(a.sin_port)));
  }

 private:
  std::shared_ptr<detail::Fd> fd_;
};

namespace detail {

inline auto parse_addr(const string& addr, sockaddr_in& out) -> bool {
  auto sv = addr.view();
  auto colon = sv.rfind(':');
  if (colon == std::string_view::npos) {
    return false;
  }
  std::string host(sv.substr(0, colon));
  int port = std::atoi(std::string(sv.substr(colon + 1)).c_str());
  out = {};
  out.sin_family = AF_INET;
  out.sin_port = htons(static_cast<uint16_t>(port));
  return ::inet_pton(AF_INET, host.c_str(), &out.sin_addr) == 1;
}

}  // namespace detail

inline auto Listen(const string& addr) -> Tuple2<Listener, error> {
  sockaddr_in a;
  if (!detail::parse_addr(addr, a)) {
    return {Listener(), errors::New("listen: bad address")};
  }
  int fd = ::socket(AF_INET, SOCK_STREAM, 0);
  int one = 1;
  ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
  if (::bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a)) < 0 ||
      ::listen(fd, 16) < 0) {
    auto err = detail::sys_error("listen");
    ::close(fd);
    return {Listener(), err};
  }
  return {Listener(fd), nil};
}

inline auto Dial(const string& addr) -> Tuple2<Conn, error> {
  sockaddr_in a;
  if (!detail::parse_addr(addr, a)) {
    return {Conn(), errors::New("dial: bad address")};
  }
  int fd = ::socket(AF_INET, SOCK_STREAM, 0);
  if (::connect(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a)) < 0) {
    auto err = detail::sys_error("dial");
    ::close(fd);
    return {Conn(), err};
  }
  return {Conn(fd), nil};
}

}  // namespace net

namespace task {

// `task.Scope(func(sc *const task.Scope) { ... })` runs the function, then
// waits for every task it started with `sc.Go` (DESIGN.md D4). The compiler
// sees the call as a conversion to `Scope`, which is this constructor.
//
// TODO: Tasks run on threads here; DESIGN.md pins them to one thread.
class Scope {
 public:
  template <class T, std::enable_if_t<
                         std::is_base_of_v<Proc<const Scope*>, T>, int> = 0>
  explicit Scope(const T& body) {
    Run(body, this);
    Wait();
  }
  Scope(const Scope&) = delete;
  auto operator=(const Scope&) -> Scope& = delete;
  ~Scope() { Wait(); }

  auto Go(Box<Proc<>> f) const -> void {
    std::lock_guard<std::mutex> lock(mutex_);
    threads_.emplace_back([f] { f.call(); });
  }
  // Makes blocked network operations return an error, so that the tasks end.
  auto Cancel() const -> void { net::detail::cancel_epoch.fetch_add(1); }

 private:
  // Calls through the base class without knowing the derived type: Clang
  // otherwise devirtualizes the call to the base class's `call`, as it doesn't
  // see the overrides of exported Carbon classes.
  [[gnu::noinline]] static auto Run(const Proc<const Scope*>& body,
                                    const Scope* scope) -> void {
    body.call(scope);
  }

  auto Wait() const -> void {
    while (true) {
      std::thread t;
      {
        std::lock_guard<std::mutex> lock(mutex_);
        if (threads_.empty()) {
          return;
        }
        t = std::move(threads_.back());
        threads_.pop_back();
      }
      t.join();
    }
  }

  mutable std::mutex mutex_;
  mutable std::vector<std::thread> threads_;
};

}  // namespace task

}  // namespace golike

#endif  // CARBON_GOLIKE_RT_GOLIKE_H_
