module;
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string_view>
#include <utility>
#include <vector>
module dnh.engine.script;
import dnh.engine.unicode;

namespace engine::script {
struct ArrayStorage {
  void*                 descriptor{};
  std::size_t           references{1};
  Kind                  mode{Kind::empty};
  std::vector<double>   numbers;
  std::vector<char32_t> points;
  std::vector<Value>    values;

  [[nodiscard]] auto size() const noexcept -> std::size_t {
    if (mode == Kind::real) return numbers.size();
    if (mode == Kind::character) return points.size();
    return values.size();
  }

  [[nodiscard]] auto at(std::size_t i) const noexcept -> Value {
    if (mode == Kind::real) return Value(numbers[i]);
    if (mode == Kind::character) return Value(points[i]);
    return values[i];
  }

  void prepare(Kind incoming) {
    if (mode == Kind::empty && (incoming == Kind::real || incoming == Kind::character)) mode = incoming;
    if (mode == Kind::array || (incoming == mode && mode != Kind::empty)) return;
    auto const count = size();
    values.reserve(count + 1);
    for (std::size_t i = 0; i < count; ++i) values.push_back(at(i));
    std::vector<double>().swap(numbers);
    std::vector<char32_t>().swap(points);
    mode = Kind::array;
  }

  void push(Value const& x) {
    prepare(x.kind());
    if (mode == Kind::real) numbers.push_back(x.real());
    else if (mode == Kind::character) points.push_back(static_cast<char32_t>(x.scalar()));
    else values.push_back(x);
  }
};

Value::Value(ArrayStorage* data) noexcept {
  auto const address = std::bit_cast<std::uintptr_t>(data);
  if (address > payload) std::abort();
  bits_ = array | address;
}

auto Value::sequence(void* descriptor) -> Value {
  return Value(new ArrayStorage{.descriptor = descriptor, .numbers = {}, .points = {}, .values = {}});
}

auto Value::string(void* descriptor, std::wstring_view text) -> Value {
  auto result = sequence(descriptor);
  if (text.empty()) return result;
  auto* p = result.storage();
  p->mode = Kind::character;
  // UTF-16 unit count is an upper bound, including malformed input.
  p->points.reserve(text.size());
  while (!text.empty()) p->points.push_back(engine::text::take_point(text));
  return result;
}

auto Value::descriptor() const noexcept -> void* { return storage()->descriptor; }

void Value::retain() const noexcept { ++storage()->references; }

void Value::release() const noexcept {
  auto* p = storage();
  if (--p->references == 0) delete p;
}

auto Value::size() const noexcept -> std::size_t { return storage()->size(); }

auto Value::element_kind() const noexcept -> Kind { return storage()->mode; }

auto Value::at(std::size_t i) const noexcept -> Value { return storage()->at(i); }

auto Value::points() const noexcept -> std::u32string_view {
  if (!is_array() || storage()->mode != Kind::character) return {};
  auto const& v = storage()->points;
  return {v.data(), v.size()};
}

void Value::detach() {
  if (!is_array() || storage()->references == 1) return;
  auto* p       = new ArrayStorage(*storage());
  p->references = 1;
  *this         = Value(p);
}

void Value::append(void* descriptor, Value const& x) {
  if (!is_array()) *this = sequence(descriptor);
  detach();
  storage()->descriptor = descriptor;
  storage()->push(x);
}

void Value::concat(Value const& other) {
  // Capture the source length once. at() returns an owning value even
  // for self-concatenation, so growth cannot invalidate a borrowed element.
  if (!other.size()) return;
  if (!size()) {
    *this = other;
    return;
  }

  detach();
  auto const n = other.size();
  for (std::size_t i = 0; i < n; ++i) storage()->push(other.at(i));
}

void Value::replace(std::size_t index, Value const& x) {
  detach();
  auto* p = storage();
  p->prepare(x.kind());
  if (p->mode == Kind::real) p->numbers[index] = x.real();
  else if (p->mode == Kind::character) p->points[index] = static_cast<char32_t>(x.scalar());
  else p->values[index] = x;
}
}  // namespace engine::script
