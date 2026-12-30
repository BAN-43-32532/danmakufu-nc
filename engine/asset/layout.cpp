module dnc.engine.asset.text;
import std;
import dnc.engine.core.callback;
import dnc.engine.core.math;
import dnc.engine.asset.unicode;

namespace engine::text {
auto clamp_pixel(std::int64_t pixel) noexcept -> int {
  return static_cast<int>(std::ranges::clamp(
    pixel,
    static_cast<std::int64_t>(std::numeric_limits<int>::min()),
    static_cast<std::int64_t>(std::numeric_limits<int>::max())
  ));
}

namespace {
using View = std::wstring_view;

constexpr auto space(wchar_t ch) noexcept -> bool { return ch == L' ' || ch == L'\t'; }

auto skip(View& s) -> bool {
  while (!s.empty()) {
    if (space(s.front())) s.remove_prefix(1);
    else if (s.starts_with(L"//")) s.remove_prefix(std::ranges::min(s.size(), s.find_first_of(L"\r\n")));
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

auto decode(View raw, bool remove_slashes, bool extended = false) -> std::wstring {
  std::wstring out;
  for (; !raw.empty();) {
    auto c = raw.front();
    if (extended && c == L'\\' && raw.size() > 1 && View{L"[]\\"}.contains(raw[1])) {
      raw.remove_prefix(1);
      c = raw.front();
    } else if (c == L'&') {
      if (raw.starts_with(L"&nbsp;")) c = L' ';
      else if (raw.starts_with(L"&quot;")) c = L'"';
      else if (raw.starts_with(L"&osb;")) c = L'[';
      else if (raw.starts_with(L"&csb;")) c = L']';
      if (c != L'&') raw.remove_prefix(c == L' ' || c == L'"' ? 5 : 4);
    }
    if (c != L'\r' && c != L'\n' && c != L'\t' && (extended || !remove_slashes || c != L'\\')) out.push_back(c);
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

auto color_value(View value) -> std::optional<std::uint32_t> {
  std::uint32_t rgb{};
  if (value.starts_with(L"0x") || value.starts_with(L"0X")) {
    value.remove_prefix(2);
    if (value.empty() || value.size() > 8) return {};
    for (auto c: value) {
      auto digit = View{L"0123456789abcdefABCDEF"}.find(c);
      if (digit == View::npos) return {};
      rgb = rgb * 16 + static_cast<std::uint32_t>(digit >= 16 ? digit - 6 : digit);
    }
  } else if (value.starts_with(L'(') && value.ends_with(L')')) {
    value.remove_prefix(1);
    value.remove_suffix(1);
    for (int i{}; i < 3; ++i) {
      auto end = value.find(L',');
      if ((end == View::npos) != (i == 2)) return {};
      auto channel = integer(value.substr(0, end));
      if (!channel) return {};
      rgb = rgb * 256 + static_cast<std::uint32_t>(std::ranges::clamp(*channel, 0, 255));
      if (end != View::npos) value.remove_prefix(end + 1);
    }
  } else {
    auto number = integer(value);
    if (!number) return {};
    rgb = static_cast<std::uint32_t>(*number);
  }
  return rgb & 0xffffffu;
}

struct Tag {
  std::wstring id, base, ruby, literal{L"["};
  FontStyle    font;
  int          offset_x{}, offset_y{}, pitch{}, size_offset{};
  bool         clear{}, invalid{};

  auto parse(std::vector<std::wstring> const& words, bool extended) -> void {
    if (words.empty()) return;
    id = words.front();
    if (extended && id == L"f") id = L"font";
    if (id != L"font" && id != L"ruby") return;
    if (id == L"ruby") font.weight = 700;
    for (std::size_t i = 1; i < words.size(); ++i) {
      View key = words[i];
      if (
        key == L"clear"
        || (extended && (key == L"r" || key == L"rs" || key == L"reset" || key == L"c" || key == L"clr"))
      ) {
        clear = true;
        continue;
      }
      bool const color = extended && key.size() == 2 && View{L"bto"}.contains(key[0]) && View{L"rgbc"}.contains(key[1]);
      if (
        key != L"rb"
        && key != L"rt"
        && key != L"size"
        && !color
        && !(extended && (key == L"sz" || key == L"wg" || key == L"it" || key == L"ox" || key == L"oy" || key == L"op"))
      )
        continue;
      if (i + 2 >= words.size() || words[i + 1] != L"=") {
        invalid = true;
        return;
      }
      i         += 2;
      View value = words[i];
      if (key == L"rb" || key == L"rt") {
        if (value.size() < 2 || value.front() != L'"' || value.back() != L'"') invalid = true;
        else (key == L"rb" ? base : ruby) = value.substr(1, value.size() - 2);
      } else if (color) {
        auto& dst = key[0] == L'b' ? font.bottom : key[0] == L't' ? font.top : font.edge;
        if (key[1] == L'c') {
          if (auto rgb = color_value(value)) dst = (dst & 0xff000000u) | *rgb;
          else invalid = true;
        } else if (auto n = integer(value)) {
          auto shift   = key[1] == L'r' ? 16u : key[1] == L'g' ? 8u : 0u;
          auto channel = static_cast<std::uint32_t>(std::ranges::clamp(*n, 0, 255));
          dst          = (dst & ~(255u << shift)) | (channel << shift);
        } else invalid = true;
      } else if (key == L"it") font.italic = value == L"1" || value == L"true";
      else if (auto n = integer(value)) {
        if (key == L"wg") font.weight = *n;
        else if (key == L"ox") offset_x = *n;
        else if (key == L"oy") offset_y = *n;
        else if (key == L"op") pitch = *n;
        else if (id == L"ruby") size_offset = extended ? *n : 0;
        else font.height = *n;
      } else invalid = true;
    }
  }

  auto read(View& s, bool extended) -> bool {
    std::vector<std::wstring> words;
    while (!s.empty()) {
      if (extended) {
        while (!s.empty() && space(s.front())) s.remove_prefix(1);
      } else if (!skip(s)) return false;
      if (s.empty()) break;
      if (s.front() == L']') {
        s.remove_prefix(1);
        literal += L']';
        parse(words, extended);
        return true;
      }
      auto& word = words.emplace_back();
      if (extended && s.front() == L'(') {
        auto end = s.find_first_of(L")]");
        if (end == View::npos || s[end] != L')') return false;
        for (auto c: s.substr(0, end + 1))
          if (!space(c)) word.push_back(c);
        s.remove_prefix(end + 1);
      } else if (s.front() == L'"') {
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
        auto n = s.find_first_of(extended ? L" \t=\"[]," : L" \t=\"[]/");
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

auto layout_text(View source, LayoutOptions const& options, Measure measure, engine::FunctionRef<int(View)> ruby_units)
  -> TextInfo {
  TextInfo info;
  Line     line;
  line.width = options.left;
  Mark current{.font = options.font, .ruby = {}};
  auto border = options.font.inset();
  auto finish = [&](bool advance) {
    info.width  = std::ranges::max(info.width, line.width);
    info.height = clamp_pixel(std::int64_t{info.height} + line.height + (advance ? options.leading : 0));
    info.lines.emplace_back(std::move(line));
    line = Line{};
    if (advance && (current.font != options.font || current.offset_x || current.offset_y)) {
      current.index = 0;
      line.marks.push_back(current);
    }
  };
  auto append = [&](View input) {
    while (!input.empty() && input.front() != 0) {
      auto before = input;
      auto code   = take_point(input);
      auto extent = measure(before.substr(0, before.size() - input.size()), current.font);
      int  extra{};
      if (!input.empty() && View{L"」、。"}.contains(input.front()))
        extra = options.fixed_width > 0 ? options.fixed_width : measure(input.substr(0, 1), current.font).width;
      auto const advance = options.fixed_width > 0 ? options.fixed_width : std::int64_t{extent.width} + border;
      auto const width   = advance + options.spacing;
      if (options.width > 0 && !line.codes.empty() && line.width + width + extra >= options.width) finish(true);
      if (options.height > 0 && std::int64_t{info.height} + extent.height > options.height) return false;
      line.width  = clamp_pixel(line.width + width);
      line.height = std::ranges::max(line.height, extent.height);
      line.codes.push_back(code);
    }
    return true;
  };
  source = source.substr(0, source.find(L'\0'));
  if (!options.markup) {
    auto text = decode(source, false);
    if (!text.empty() && append(text)) finish(false);
  } else {
    bool visible = true;
    while (visible && !source.empty()) {
      if (!options.extended && !skip(source)) {
        info.diagnostic = L"Unclosed text comment";
        break;
      }
      if (source.empty()) break;
      if (source.front() != L'[') {
        std::size_t n{};
        for (; n < source.size(); ++n) {
          if (!options.extended && n && source[n] == L'/') break;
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
        visible = append(decode(raw, true, options.extended));
        continue;
      }
      source.remove_prefix(1);
      Tag tag{};
      tag.font = options.extended ? current.font : options.font;
      if (!tag.read(source, options.extended)) {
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
        current = {
          .index    = line.codes.size(),
          .font     = tag.clear ? FontStyle{options.font} : std::move(tag.font),
          .offset_x = tag.clear ? 0 : tag.offset_x,
          .offset_y = tag.clear ? 0 : tag.offset_y,
          .ruby     = {}
        };
        line.marks.push_back(current);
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
          auto const half  = std::ranges::max(1, clamp_pixel(std::int64_t{options.font.height / 2} + tag.size_offset));
          auto const width = measure(tag.base, current.font).width;
          auto       pitch = std::ranges::max(0, clamp_pixel(std::int64_t{width} / units - half));
          if (options.extended) {
            auto const span = std::ranges::max(std::int64_t{}, std::int64_t{width} - half / 2);
            auto const gap  = span / units - half / 2;
            pitch = clamp_pixel(std::ranges::clamp(gap, std::int64_t{}, std::int64_t{half} * 6 / 5) + tag.pitch);
          }
          auto line_at = [&](std::size_t i) -> Line& { return i < info.lines.size() ? info.lines[i] : line; };
          if (start < info.lines.size() && index == line_at(start).codes.size()) {
            ++start;
            index = 0;
          }
          tag.font.height = half;
          line_at(start).marks.push_back(
            {.index    = index,
             .font     = std::move(tag.font),
             .offset_x = options.extended ? tag.offset_x : pitch / 2,
             .offset_y = tag.offset_y,
             .ruby     = std::move(tag.ruby),
             .pitch    = pitch}
          );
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
place_text(TextInfo const& info, LayoutOptions const& options, engine::FunctionRef<std::optional<int>(Placement)> draw)
  -> void {
  std::int64_t y = options.top;
  if (options.height > 0 && options.vertical == Align::center) y += std::int64_t{options.height / 2} - info.height / 2;
  if (options.height > 0 && options.vertical == Align::bottom) y += std::int64_t{options.height} - info.height;
  int height{};
  for (int i = std::ranges::max(1, info.first) - 1; i < info.last && std::cmp_less(i, info.lines.size()); ++i) {
    auto const&  line = info.lines[static_cast<std::size_t>(i)];
    std::int64_t x    = i ? 0 : options.left;
    if (options.horizontal == Align::left && i && info.indent) x = options.font.height;
    if (options.width > 0 && options.horizontal == Align::center) x += std::int64_t{options.width / 2} - line.width / 2;
    if (options.width > 0 && options.horizontal == Align::right) x += std::int64_t{options.width} - line.width;
    auto delta = std::int64_t{line.height} + options.leading;
    if (options.height > 0 && height + delta > options.height) break;
    height = clamp_pixel(height + delta);
    std::size_t mark{};
    auto const* font = &options.font;
    int         offset_x{}, offset_y{};
    for (std::size_t j = 0; j < line.codes.size(); ++j) {
      while (mark < line.marks.size() && line.marks[mark].index == j) {
        auto const& tag = line.marks[mark++];
        if (tag.ruby.empty()) {
          font     = &tag.font;
          offset_x = tag.offset_x;
          offset_y = tag.offset_y;
        } else if (!draw(
                     {.x       = clamp_pixel(x + tag.offset_x),
                      .y       = clamp_pixel(y - tag.font.height + tag.offset_y),
                      .size    = tag.font.height,
                      .ruby    = tag.ruby,
                      .pitch   = tag.pitch,
                      .leading = clamp_pixel(std::int64_t{options.leading} + options.font.height - tag.font.height),
                      .weight  = tag.font.weight}
                   ))
          return;
      }
      auto advance = draw(
        {.x      = clamp_pixel(x + offset_x),
         .y      = clamp_pixel(y + offset_y),
         .size   = font->height,
         .code   = line.codes[j],
         .weight = font->weight,
         .italic = font->italic,
         .top    = font->top,
         .bottom = font->bottom,
         .edge   = font->edge}
      );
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
  if (rest.size() >= 2 && rest.front() == L'\\' && View{L"[]\\"}.contains(rest[1])) {
    text_ += rest.substr(0, 2);
    next_ += 2;
  } else if (rest.front() == L'[') {
    bool        quoted{};
    std::size_t n{1};
    while (n < rest.size()) {
      auto const ch = rest[n++];
      if (ch == L'\\' && n < rest.size()) ++n;
      else if (ch == L'"') quoted = !quoted;
      else if (ch == L']' && !quoted) break;
    }
    text_ += rest.substr(0, n);
    next_ += n;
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
  style.weight        = f.weight;
  style.charset       = f.charset;
  style.underline     = f.underline != 0;
  style.italic        = f.italic != 0;
  style.font_size_px  = static_cast<float>(std::ranges::max(1, metrics.pixels));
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
