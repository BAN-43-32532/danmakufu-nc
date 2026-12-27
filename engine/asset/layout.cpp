module dnc.engine.asset.text;
import std;
import dnc.engine.core.math;
import dnc.engine.asset.unicode;

namespace engine::text {
auto clamp_pixel(std::int64_t pixel) noexcept -> int {
  return static_cast<int>(
    std::clamp<std::int64_t>(pixel, std::numeric_limits<int>::min(), std::numeric_limits<int>::max())
  );
}

namespace {
using View = std::wstring_view;

constexpr auto space(wchar_t ch) noexcept -> bool { return ch == L' ' || ch == L'\t'; }

auto skip(View& s) -> bool {
  while (!s.empty()) {
    if (space(s.front())) s.remove_prefix(1);
    else if (s.starts_with(L"//")) s.remove_prefix(std::min(s.size(), s.find_first_of(L"\r\n")));
    else if (s.starts_with(L"/*")) {
      auto n = s.find(L"*/", 2);
      if (n == s.npos) {
        s = {};
        return false;
      }
      s.remove_prefix(n + 2);
    } else break;
  }
  return true;
}

auto decode(View raw, bool remove_slashes) -> std::wstring {
  std::wstring out;
  for (; !raw.empty();) {
    auto c = raw.front();
    if (c == L'&') {
      if (raw.starts_with(L"&nbsp;")) c = L' ';
      else if (raw.starts_with(L"&quot;")) c = L'"';
      else if (raw.starts_with(L"&osb;")) c = L'[';
      else if (raw.starts_with(L"&csb;")) c = L']';
      if (c != L'&') raw.remove_prefix(c == L' ' || c == L'"' ? 5 : 4);
    }
    if (c != L'\r' && c != L'\n' && c != L'\t' && (!remove_slashes || c != L'\\')) out.push_back(c);
    raw.remove_prefix(1);
  }
  return out;
}

auto integer(View s) -> std::optional<int> {
  if (s.starts_with(L'+')) s.remove_prefix(1);
  if (s.empty() || s.size() > 11) return {};
  std::string ascii;
  for (auto c: s) {
    if (c > 127) return {};
    ascii.push_back(static_cast<char>(c));
  }
  int value{};
  auto [end, ec] = std::from_chars(ascii.data(), ascii.data() + ascii.size(), value);
  if (ec != std::errc{} || end != ascii.data() + ascii.size()) return {};
  return value;
}

struct Tag {
  std::wstring       id, base, ruby, literal{L"["};
  std::optional<int> size;
  bool               clear{}, invalid{};

  auto read(View& s) -> bool {
    std::vector<std::wstring> words;
    while (!s.empty()) {
      if (!skip(s) || s.empty()) break;
      if (s.front() == L']') {
        s.remove_prefix(1);
        literal += L']';
        if (words.empty()) return true;
        id = words.front();
        for (std::size_t i = 1; i < words.size(); ++i) {
          auto const& key = words[i];
          if (key == L"clear") {
            clear = true;
            continue;
          }
          if (key != L"size" && key != L"rb" && key != L"rt") continue;
          if (i + 2 >= words.size() || words[i + 1] != L"=") {
            invalid = true;
            break;
          }
          auto const& value = words[i + 2];
          i                += 2;
          if (key == L"size") {
            size = integer(value);
            if (!size) invalid = true;
          } else if (value.size() >= 2 && value.front() == L'"' && value.back() == L'"')
            (key == L"rb" ? base : ruby) = value.substr(1, value.size() - 2);
          else invalid = true;
        }
        return true;
      }
      auto& word = words.emplace_back();
      if (s.front() == L'"') {
        word += L'"';
        s.remove_prefix(1);
        bool closed{};
        while (!s.empty()) {
          auto c = s.front();
          s.remove_prefix(1);
          if (c == L'\\' && s.starts_with(L'"')) {
            word += L'"';
            s.remove_prefix(1);
            continue;
          }
          word += c;
          if (c == L'"') {
            closed = true;
            break;
          }
        }
        if (!closed) return false;
      } else {
        auto n = s.find_first_of(L" \t=\"[]/");
        if (!n) n = 1;
        word = s.substr(0, n);
        s.remove_prefix(word.size());
      }
      literal += word;
    }
    return false;
  }
};
}  // namespace

auto layout_text(View source, LayoutOptions const& options, Measure measure, std::function_ref<int(View)> ruby_units)
  -> TextInfo {
  TextInfo info;
  Line     line;
  line.width  = options.left;
  int  size   = options.font.height;
  auto border = options.font.inset();
  auto finish = [&](bool advance) {
    info.width  = std::max(info.width, line.width);
    info.height = clamp_pixel(std::int64_t{info.height} + line.height + (advance ? options.leading : 0));
    info.lines.emplace_back(std::move(line));
    line = Line{};
  };
  auto append = [&](View input) {
    while (!input.empty() && input.front() != 0) {
      auto before = input;
      auto code   = take_point(input);
      auto extent = measure(before.substr(0, before.size() - input.size()), size);
      int  extra{};
      if (!input.empty() && View(L"」、。").contains(input.front())) extra = measure(input.substr(0, 1), size).width;
      auto width = std::int64_t{extent.width} + border + options.spacing;
      if (!line.codes.empty() && line.width + width + extra >= options.width) finish(true);
      if (std::int64_t{info.height} + extent.height > options.height) return false;
      line.width  = clamp_pixel(line.width + width);
      line.height = std::max(line.height, extent.height);
      line.codes.push_back(code);
    }
    return true;
  };
  source = source.substr(0, source.find(L'\0'));
  if (!options.markup) {
    // Plain mode counts wrapped lines in the total but only retains the last line for drawing.
    auto text = decode(source, false);
    if (!text.empty() && append(text)) info.lines.emplace_back(std::move(line));
  } else {
    bool visible = true;
    while (visible && !source.empty()) {
      if (!skip(source)) {
        info.diagnostic = L"Unclosed text comment";
        break;
      }
      if (source.empty()) break;
      if (source.front() != L'[') {
        std::size_t n = 1;
        for (; n < source.size(); ++n) {
          if (source[n] == L'/') break;
          if (source[n] != L'[' && source[n] != L']') continue;
          auto start = n;
          while (start && source[start - 1] == L'\\') --start;
          if ((n - start) % 2 == 0) break;
        }
        if (n < source.size() && source[n] == L']') {
          info.diagnostic = L"Unexpected closing tag in text.";
          break;
        }
        auto raw = source.substr(0, n);
        source.remove_prefix(raw.size());
        visible = append(decode(raw, true));
        continue;
      }
      source.remove_prefix(1);
      Tag tag;
      if (!tag.read(source)) {
        info.diagnostic = L"Next(Text): End-of-file already reached.";
        break;
      }
      if (tag.id == L"r") {
        if (!line.height && !append(L" ")) {
          line = Line{};
          continue;
        }
        finish(true);
      } else if (tag.id == L"font") {
        if (tag.invalid) {
          info.diagnostic = L"DxTextToken::GetInterger: Incorrect token type";
          continue;
        }
        size = tag.clear ? options.font.height : tag.size.value_or(options.font.height);
        line.marks.push_back({line.codes.size(), size, {}, 0});
      } else if (tag.id == L"ruby") {
        if (tag.invalid) {
          info.diagnostic = L"DxTextToken::GetString: Incorrect token type";
          continue;
        }
        auto start = info.lines.size();
        auto index = line.codes.size();
        visible    = append(tag.base);
        auto units = ruby_units(tag.ruby);
        if (visible && units > 0 && !tag.ruby.empty()) {
          auto  half  = options.font.height / 2;
          auto  pitch = std::max(0, clamp_pixel(std::int64_t{measure(tag.base, size).width} / units - half));
          auto& first = start < info.lines.size() ? info.lines[start] : line;
          if (index == first.codes.size()) line.marks.push_back({0, half, std::move(tag.ruby), pitch});
          else first.marks.push_back({index, half, std::move(tag.ruby), pitch});
        }
      } else visible = append(decode(tag.literal, false));
    }
    if (visible && !line.codes.empty()) finish(false);
  }
  info.width  = clamp_pixel(std::int64_t{info.width} + border);
  info.height = clamp_pixel(std::int64_t{info.height} + border);
  info.last   = std::cmp_greater(info.lines.size(), std::numeric_limits<int>::max())
                ? std::numeric_limits<int>::max()
                : static_cast<int>(info.lines.size());
  return info;
}

auto
place_text(TextInfo const& info, LayoutOptions const& options, std::function_ref<std::optional<int>(Placement)> draw)
  -> void {
  std::int64_t y = options.top;
  if (options.vertical == Align::center) y += std::int64_t{options.height / 2} - info.height / 2;
  if (options.vertical == Align::bottom) y += std::int64_t{options.height} - info.height;
  int height{}, size = options.font.height;
  for (int i = std::max(1, info.first) - 1; i < info.last && std::cmp_less(i, info.lines.size()); ++i) {
    auto const&  line = info.lines[i];
    std::int64_t x    = i ? 0 : options.left;
    if (options.horizontal == Align::left && i && info.indent) x = options.font.height;
    if (options.horizontal == Align::center) x += std::int64_t{options.width / 2} - line.width / 2;
    if (options.horizontal == Align::right) x += std::int64_t{options.width} - line.width;
    auto delta = std::int64_t{line.height} + options.leading;
    if (height + delta > options.height) break;
    height = clamp_pixel(height + delta);
    std::size_t mark{};
    for (std::size_t j = 0; j < line.codes.size(); ++j) {
      while (mark < line.marks.size() && line.marks[mark].index == j) {
        auto const& tag = line.marks[mark++];
        if (tag.ruby.empty()) size = tag.size;
        else if (!draw(
                   {clamp_pixel(x + tag.pitch / 2),
                    clamp_pixel(y - tag.size),
                    tag.size,
                    0,
                    tag.ruby,
                    tag.pitch,
                    clamp_pixel(std::int64_t{options.leading} + options.font.height - tag.size)}
                 ))
          return;
      }
      auto advance = draw({clamp_pixel(x), clamp_pixel(y), size, line.codes[j]});
      if (!advance) return;
      x = clamp_pixel(x + *advance);
    }
    y = clamp_pixel(y + delta);
  }
}

auto TextStepper::clear() -> void {
  next_ = 0;
  source_.clear();
  text_.clear();
}

auto TextStepper::source(std::wstring text) -> void {
  next_   = 0;
  source_ = std::move(text);
}

auto TextStepper::advance() -> void {
  if (!pending()) return;
  auto rest = std::wstring_view(source_).substr(next_);
  if (rest.front() == L'[') {
    auto close = rest.find(L']');
    auto n     = close == rest.npos ? rest.size() : close + 1;
    text_     += rest.substr(0, n);
    next_     += n;
  } else {
    append_point(text_, take_point(rest));
    next_ = source_.size() - rest.size();
  }
}

auto rasterize(GlyphAtlas& atlas, GlyphCacheKey const& key, RasterMetrics metrics) -> std::optional<TextQuads> {
  auto const& f      = key.font;
  auto        family = to_utf8(f.family);
  if (!family || !std::isfinite(metrics.scale) || metrics.scale <= 0) return {};
  TextStyle style;
  style.family        = std::move(*family);
  style.bold          = f.weight >= 700;
  style.italic        = f.italic != 0;
  style.font_size_px  = static_cast<float>(std::max(1, metrics.pixels));
  style.raster_scale  = metrics.scale;
  style.top_color     = math::Color::from_argb_u32(f.top);
  style.bottom_color  = math::Color::from_argb_u32(f.bottom);
  style.outline_color = style.shadow_color = math::Color::from_argb_u32(f.edge);
  if (f.border == Border::outline) style.outline_width_px = static_cast<float>(f.thickness);
  if (f.border == Border::shadow && f.thickness > 0) {
    style.outline_width_px = static_cast<float>(f.thickness);
    style.shadow_border    = true;
  }
  std::wstring glyph;
  append_point(glyph, key.code);
  auto bytes = to_utf8(glyph);
  if (!bytes) return {};
  auto epoch  = atlas.epoch();
  auto page   = atlas.page();
  auto result = atlas.layout(*bytes, style);
  if (!result) return {};
  if (epoch != atlas.epoch() || page != atlas.page()) {
    result = atlas.layout(*bytes, style);
    if (!result) return {};
  }
  return std::move(*result);
}
}  // namespace engine::text
