import std;
import dnc.engine.core.directory;
import dnc.engine.session.dx;
import dnc.engine.core.job;
import dnc.engine.core.callback;
import dnc.engine.session.vfs_host;
import dnc.engine.script.client;
import dnc.engine.platform.order;
import dnc.engine.platform.desktop;
import dnc.engine.session.entity;
import dnc.engine.stg.system;
import dnc.engine.stg.game;
import dnc.engine.stg.metadata;
import dnc.engine.session.render_session;
import dnc.engine.core.type;
import dnc.engine.session.input;
import dnc.engine.audio.sound;
import dnc.engine.audio;
import dnc.engine.session.preload;
import dnc.engine.session.render_type;
import dnc.engine.sim.world;
import dnc.engine.script.vm;
import dnc.engine.script.file;
import dnc.engine.stg.controller;
import dnc.engine.sim.ecs;
import dnc.engine.core.record;
import dnc.engine.core.diag;
import dnc.engine.core.utility;
import dnc.engine.core.config;
import dnc.engine.asset.unicode;
import dnc.engine.core.vfs;
import dnc.engine.graphics;
import dnc.engine.script;
import dnc.engine.script.dialect;
import dnc.engine.script.host;
import dnc.engine.core.runtime;
import dnc.engine.core.math;
import dnc.engine.asset.text;
import dnc.engine.asset.elfreina;
import dnc.engine.graphics.shader;
import dnc.engine.graphics.shader_state;

namespace chrono = std::chrono;
namespace fs     = std::filesystem;
namespace ranges = std::ranges;
namespace views  = std::views;

namespace {
void check(bool ok, std::source_location at = std::source_location::current()) {
  if (!ok) {
    std::println("Component failure at {}", at.line());
    std::terminate();
  }
}

namespace fixture_dx {
using namespace engine;
using namespace engine::script;
using namespace engine::runtime;
using namespace engine::session;

struct ShaderProbe {
  int depth{};

  void begin_effect() { ++depth; }

  void end_effect() { --depth; }
};

using Effect = std::shared_ptr<ShaderProbe>;

struct Object: DxObjectState, DxRenderState {
  std::uint32_t color{};

  void set_x_value(double x) { position_.x = number<float>(x); }

  void set_y_value(double y) { position_.y = number<float>(y); }

  void set_z(double z) { position_.z = number<float>(z); }

  void set_rgb_components(int r, int g, int b) { color = replace_rgb(color, r, g, b); }

  void set_opacity(int a) { color = replace_alpha(color, a); }
};

using Ref = std::shared_ptr<Object>;

struct Table: DxObjectTable<Ref, TextureRef, Effect> {
  Table(): DxObjectTable(8) {}

  auto body_color(world::Slot slot) -> auto& { return draw_data(slot).color[slot.row]; }

  void body_alpha(world::Slot slot, int a) { body_color(slot) = set_color_a(body_color(slot), a); }

  bool is_body_slot(unsigned id) { return resolve_slot(id).body(); }

  unsigned row_index(unsigned id) { return resolve_slot(id).row; }

  auto& body_columns(unsigned id) { return draw_data(resolve_slot(id)); }

  void body_axis_ref(int, bool, double) { check(false); }

  Object* render_at(unsigned id) { return acquire(id).get(); }

  void apply_primitive(unsigned id, auto apply) {
    if (is_sprite_slot(id)) {
      auto row = sprite_row(id);
      apply(&row);
    }
  }
};

struct Label {
  int           size{}, layout_count{};
  std::uint32_t color{0xffffffffu};

  auto set_font_bold(bool value) -> void { bold = value; }

  auto set_syntactic_analysis(bool value) -> void { markup = value; }

  bool bold{}, markup{true};

  void set_font_size(int s) { size = s; }

  void set_vertex_tint(std::uint32_t c) { color = c; }

  auto get_vertex_color() { return color; }

  auto get_text_info() -> std::shared_ptr<int> {
    ++layout_count;
    return std::make_unique<int>(size);
  }

  auto create_render_object(std::shared_ptr<int> const& info) { return info; }
};

void objects() {
  Table table;
  auto  add = [&](double priority) {
    Ref obj = std::make_unique<Object>();
    obj->set_render_priority(priority);
    return table.insert_object(obj, true, [](auto const& ref, int id) { ref->id_object_ = id; });
  };
  int a = add(.25), b = add(.75);
  check(table.acquire(a)->priority_index(101) == 25 && table.acquire(b)->priority_index(101) == 75);
  Effect effect = std::make_unique<ShaderProbe>();
  table.buckets_.set_shader_range(effect, .25, .75);
  check(!table.prepare_render() && table.buckets_.bucket(25).size() == 1);
  auto del     = [&](unsigned id) { table.erase_object(id, [](auto, auto&) {}); };
  int  visited = 0;
  table.draw_passes([&](int priority) {
    table.draw_bucket(priority, [&](unsigned id, auto, Ref& keep) {
      check(id == static_cast<unsigned>(a) && effect->depth == 1);
      del(id);
      del(b);
      check(keep && keep->is_deleted() && !table.acquire(id));
      table.world_.compact([&](unsigned dead) {
        table.legacy_[dead].reset();
        table.world_.recycle(dead);
      });
      check(table.world_.assign(b));
      table.legacy_[b]             = std::make_unique<Object>();
      table.legacy_[b]->id_object_ = b;
      table.activate_object(b, true);
      ++visited;
    });
  });
  check(visited == 1 && effect->depth == 0);
  table.work_active(false, [&](unsigned id, auto, auto, Ref& obj) {
    ++visited;
    check(id == static_cast<unsigned>(b));
    del(id);
    check(obj->is_deleted());
  });
  check(visited == 2 && table.valid_ids().empty());
  Camera3D     camera;
  Camera2D     flat;
  dx::DxScript host(
    dx::Ports{
      .services = {.camera = &camera, .camera2d = &flat}
  }
  );
  host.object_table().set_max_object(32);
  host.Func_SetCameraFocusXYZ({1, 2, 3});
  host.Func_Set2DCameraRatio(2.5);
  check(host.Func_GetCameraFocusY() == 2 && host.Func_Get2DCameraRatioX() == 2.5 && flat.ratio_y_ == 2.5);
  auto& t  = host.object_table();
  int   id = t.insert_sprite(82);
  host.Func_ObjRender_SetPosition(id, 3.5, 4, 1);
  host.Func_ObjRender_SetColorHSV({id, 120, 255, 255});
  host.Func_ObjRender_SetAlpha({id, 73});
  check(t.sprites_.position[t.row_index(id)].x == 3.5f);
  auto row = t.sprite_row(id);
  check(row.vertices().front().diffuse_color == 0x4900ff00u);
  host.Func_ObjPrimitive_SetVertexCount({id, -3});
  check(row.get_vertex_count() == 4);
  host.Func_ObjPrimitive_SetVertexPosition({id, 0, 8, 9, 1});
  host.Func_ObjPrimitive_SetVertexPosition({id, -1, 100, 200, 0});
  host.Func_ObjPrimitive_SetVertexPosition({id, 4, 100, 200, 0});
  row.set_texture_data(std::make_unique<TextureEntry>());
  host.Func_ObjPrimitive_SetVertexUVT({id, 0, 16, 8});
  check(
    row.vertices()[0].position.x == 7.5f
    && row.get_vertex_position(0).y == 9
    && std::isfinite(row.vertices()[0].texcoord.x)
  );
  check(number<int>(std::numeric_limits<double>::infinity()) == 0);
  std::array<LitVertex, 3> vertices{};
  DxVertices<LitVertex>    editor{vertices};
  editor.position(1, {1, 2, 3});
  editor.tint({-1, 300, 0}, 1);
  editor.alpha(255, 1);
  editor.uv(3, {1, 1});
  check(editor.position(1).z == 3 && editor.position(-1).x == 0 && vertices[1].diffuse_color == 0xff00ff00u);
  SpriteList2DBuffer list;
  list.destination = {0, 0, 16, 16};
  list.source      = list.destination;
  list.add_vertex({64, 64});
  list.close_vertex();
  check(list.closed && list.vertex_count() == 6);
  DxTextState<Label, std::shared_ptr<int>, std::shared_ptr<int>> label;
  label.set_font_size(16);
  label.update_text(1, 1);
  label.update_text(1, 1);
  check(*label.obj_render_ == 16 && label.text_.layout_count == 1);
  label.set_font_size(32);
  label.tint({255, 0, 0});
  label.update_text(1, 1);
  check(*label.obj_render_ == 32 && label.text_.color == 0xffff0000u);
  label.update_text(2, 1);
  check(label.text_.layout_count == 3);
  label.set_font_bold(true);
  label.update_text(2, 1);
  check(label.text_.bold && label.text_.layout_count == 4);
  label.set_syntactic_analysis(false);
  label.update_text(2, 1);
  check(!label.text_.markup && label.text_.layout_count == 5);
  Table                 shader_table;
  DxShaderState<Effect> shader{effect};
  shader_table.buckets_.set_shader_range(shader.shader_, .5, .7);
  check(shader_table.buckets_.shader_at(50) == effect && !shader_table.buckets_.shader_at(49));
}

void files(fs::path const& root) {
  DxTextFileState text;
  auto            path = (root / "dx.txt").wstring();
  check(text.file_.open_write({.path = path, .allowed_root = root.wstring()}));
  text.append_text_line(L"AB");
  text.append_text_line(L"CD");
  check(text.file_.store());
  text.file_.close();
  check(
    text.file_.open_read(path) && text.get_line_count() == 2 && text.get_line(-1).empty() && text.get_line(2) == L"CD"
  );
  text.file_.close();
  DxBinaryFileState binary;
  check(binary.file.open_read(path) && !binary.is_readable_size(-1) && !binary.is_readable_size(7));
  check(binary.file.read_u16() == 0x4241);
  binary.file.seek(4);
  check(binary.file.read_u16() == 0x4443 && binary.file.read_u8() == 0);
  binary.file.close();
  check(fs::remove(path));
  text.clear_line();
  check(text.file_.open_write({.path = path, .allowed_root = root.wstring()}));
  text.append_text_line(L"簡体字");
  text.file_.set_line(1, L"简体字と音楽🌟");
  check(text.file_.store());
  text.file_.close();
  check(text.file_.open_read(path) && text.get_line(1) == L"简体字と音楽🌟");
  check(fs::remove(path));
  auto const previous = engine::text::script_codepage();
  engine::text::set_script_codepage("cp936");
  auto gbk = engine::text::to_codepage(L"简体中文[r]第二行", 936);
  check(text.file_.open_bytes(std::as_bytes(std::span(gbk))) && text.get_line(1) == L"简体中文[r]第二行");
  engine::text::set_script_codepage(
    previous == engine::text::CodepagePreference::cp932   ? "cp932"
    : previous == engine::text::CodepagePreference::cp936 ? "cp936"
                                                          : "auto"
  );
  {
    auto read_raw = [&](std::wstring const& file) {
      ScriptBinaryFile raw;
      check(raw.open_read(file));
      auto bytes = raw.read_bytes(raw.size());
      return std::string(reinterpret_cast<char const*>(bytes.data()), bytes.size());
    };
    auto utf16_bytes = [](std::wstring s, bool be) {
      if (be)
        for (auto& ch: s) ch = static_cast<wchar_t>(std::byteswap(static_cast<std::uint16_t>(ch)));
      return std::string(reinterpret_cast<char const*>(s.data()), s.size() * sizeof(wchar_t));
    };
    auto const u8_bom = std::string("\xef\xbb\xbf") + engine::text::to_utf8(L"一行\n二行").value();
    auto const u16le  = std::string("\xff\xfe") + utf16_bytes(L"一行\r\n二行", false);
    auto const u16be  = std::string("\xfe\xff") + utf16_bytes(L"一行\n二行", true);
    auto const cp932  = engine::text::to_codepage(L"音楽\nテスト", 932);
    for (auto const& sample: {u8_bom, u16le, u16be, cp932}) {
      check(text.file_.open_bytes(std::as_bytes(std::span(sample))));
      check(text.file_.open_write({.path = path, .allowed_root = root.wstring()}));
      check(text.file_.store());
      text.file_.close();
      check(read_raw(path) == sample);
    }
    // Adding an unencodable Unicode character to a CP932 file safely upgrades to UTF-8.
    check(text.file_.open_bytes(std::as_bytes(std::span(cp932))));
    text.file_.set_line(1, L"简体字🌟");
    check(text.file_.open_write({.path = path, .allowed_root = root.wstring()}));
    check(text.file_.store());
    text.file_.close();
    check(text.file_.open_read(path) && text.get_line(1) == L"简体字🌟" && text.get_line(2) == L"テスト");
    check(fs::remove(path));
  }
}

void catalogs() {
  TextureCatalog textures;
  auto           first = textures.request("dir/./sprite.png");
  auto           alias = textures.request("dir\\sprite.png");
  check(first.fresh && !alias.fresh && first.entry == alias.entry);
  auto key      = first.entry->name;
  auto canceled = textures.complete(first.entry, nullptr, [&](bool) -> ImageBytes {
    std::jthread clear([&] {
      check(textures.find(key) == first.entry);
      textures.clear();
    });
    return std::unexpected("Canceled");
  });
  check(!canceled && !textures.find(key) && first.entry->loaded());
  auto next = textures.reserve(key);
  check(next.fresh && next.entry != first.entry);
  textures.cancel(next.entry);
  next.entry.reset();
  check(!textures.find(key));
  auto target = textures.target("RT", {640, 480});
  check(target.fresh && target.entry->asset() && !textures.target("invalid", {0, 480}).entry);
  GraphicsHost graphics(RenderHooks{});
  check(!graphics.open(nullptr, {0, 1}, {1, 1}));
  graphics.width  = 640;
  graphics.height = 480;
  graphics.set_viewport({0, 0, 640, 480});
  graphics.set_viewport({2, 2, std::numeric_limits<int>::max(), 9});
  check(graphics.viewport.width == 640 && graphics.presentation_rect({1280, 720}).left == 160);
  check(graphics.push_target(target.entry->asset()));
  check(!graphics.push_target(std::make_unique<preload::GpuImage>()) && graphics.target == target.entry->asset());
  check(graphics.pop_target() && !graphics.target && !graphics.pop_target());
  audio::AudioSystem audio;
  Player             escaped;
  auto               wav = fs::path(__FILE__).parent_path() / "packed.wav";
  auto open = [&]() -> result<ByteSource> { return ByteSource::file(wav.c_str(), {0, fs::file_size(wav)}); };
  {
    SoundCatalog sounds(audio);
    InputHost    input;
    Camera3D     cam;
    Camera2D     flat;
    Services     services{&textures, &sounds, &graphics, &input, &cam, &flat};
    check(services.ready());
    auto player = sounds.acquire("sfx", false, open);
    auto reused = sounds.acquire("sfx", false, open);
    check(player && reused && *player == *reused);
    check(
      sounds.volume(audio::division::se, 60) && (*player)->set_sound_division(1) && !(*player)->set_sound_division(-1)
    );
    check(
      (*player)->set_volume_rate(70)
      && (*player)->set_pan_rate(-10)
      && (*player)->start_voice_playback()
      && (*player)->set_fade_state(10)
    );
    check((*player)->get_fade_volume_rate() == 10 && sounds.update(true) && (*player)->get_volume_rate() > 70);
    check((*player)->set_automatic_deletion() && (*player)->stop_voice_playback() && sounds.update(false));
    auto newer = sounds.acquire("sfx", false, open);
    check(newer && *newer != *player);
    escaped = *newer;
    check(sounds.clear());
  }
  check(!escaped->start_voice_playback());
  std::vector<audio::VoiceActivity> voices;
  audio.read_activity(voices);
  check(ranges::none_of(voices, [](auto const& v) { return v.generation != 0; }));
}
}  // namespace fixture_dx

void records(fs::path const& root) {
  using namespace engine::record;
  ByteBuffer          buffer;
  std::array<char, 4> storage{};
  buffer.attach_buffer(storage.data(), 4);
  check(buffer.write_integer(73) && buffer.get_size() == 4 && buffer.get_pointer() == storage.data());
  check(buffer.write_buffer_bytes(storage.data(), 4) == 4 && buffer.get_size() == 8);
  buffer.seek_position(0);
  check(buffer.read_integer() == 73 && buffer.read_integer() == 73 && buffer.read_integer() == 0);
  check(!buffer.set_size(-1) && !buffer.get_pointer(9) && !buffer.get_pointer(-1));
  RecordBuffer data, copy;
  check(
    data.set_record_as_integer("i", -19) && data.set_record_as_float("f", 2.5f) && data.set_record_as_double("d", .125)
  );
  check(
    data.set_record_as_boolean("b", true)
    && data.set_record_as_string("w", "白")
    && data.set_record_as_string_a("a", "abc")
  );
  check(data.set_record("raw", storage.data(), 4) && copy.set_record_as_record_buffer("nested", data));
  auto bytes = copy.encode();
  check(bytes.has_value());
  RecordBuffer unpacked, inner;
  check(
    unpacked.decode(*bytes) && unpacked.get_record_as_record_buffer("nested", inner) && inner.encode() == data.encode()
  );
  check(
    inner.get_record_as_integer("i") == -19
    && inner.get_record_as_boolean("b")
    && inner.get_record_as_float("f") == 2.5f
    && inner.get_record_as_double("d") == .125
  );
  check(
    inner.get_record_as_string_a("a") == "abc"
    && inner.get_record_as_string("w") == "白"
    && inner.get_record_as_string_a("w") == "\x94\x92"
    && inner.get_record_as_string("a") == "abc"
    && inner.get_entry_size("raw") == 4
  );
  check(inner.get_record_as_integer("raw") == 73 && inner.get_record_as_double("raw") == 0);
  auto const flag    = true;
  auto const real    = 1.5f;
  auto const precise = 0.25;
  check(inner.set_record("flag", &flag, sizeof(flag)) && inner.get_record_as_boolean("flag"));
  check(inner.set_record("real", &real, sizeof(real)) && inner.get_record_as_float("real") == real);
  check(inner.set_record("precise", &precise, sizeof(precise)) && inner.get_record_as_double("precise") == precise);
  engine::text::set_script_codepage("cp936");
  check(inner.get_record_as_string_a("w") == "\xb0\xd7");
  check(inner.set_record_as_string_a("gbk", "\xb0\xd7") && inner.get_record_as_string("gbk") == "白");
  engine::text::set_script_codepage("auto");
  for (std::size_t i = 0; i < bytes->size(); ++i) check(!unpacked.decode(std::span(*bytes).first(i)));
  auto damaged = *bytes;
  damaged[19]  = 127;  // Nested count crosses the entry boundary.
  check(!unpacked.decode(damaged));
  damaged     = *bytes;
  damaged[15] = static_cast<char>(static_cast<unsigned char>(damaged[15]) + 1);
  damaged.push_back('x');
  check(!unpacked.decode(damaged));
  bytes->push_back('x');
  check(!unpacked.decode(*bytes));
  // Independent byte fixture: one UTF-16 field stored in little endian order.
  std::vector<char> fixture{1, 0, 0, 0, 7, 1, 0, 0, 0, 'x', 2, 0, 0, 0, 'A', 0};
  check(unpacked.decode(fixture) && unpacked.get_record_as_string("x") == "A" && unpacked.encode() == fixture);
  auto duplicate = fixture;
  duplicate[0]   = 2;
  duplicate.append_range(fixture | views::drop(4));
  check(!unpacked.decode(duplicate));
  fixture[10] = 1;
  fixture.pop_back();
  check(!unpacked.decode(fixture));
  fixture[10] = static_cast<char>(-1);
  check(!unpacked.decode(fixture));
  auto name = (root / "record.dat").wstring();
  check(data.write_to_file(engine::io::utf8_path(name)));
  auto deny = [](RecordBuffer const& candidate) { return !candidate.is_exists("nested"); };
  check(!copy.write_to_file(engine::io::utf8_path(name), {}, true, RecordBuffer::Verify(deny)));
  check(inner.read_from_file(engine::io::utf8_path(name)) && inner.encode() == data.encode());
  check(ranges::distance(fs::directory_iterator(root)) == 1);
}

void utility_cases() {
  using namespace engine::utility;
  check(split(L" /a//b ", L" /") == std::vector<std::wstring>{L"a", L"b"});
  check(replace({"a/b/c", "/", "@", 1}) == "a@b/c" && replace({"abc", "", "x"}) == "abc");
  check(
    ascii_case("abc123語", true) == "ABC123語" && number<int>(" +72tail") == 72 && number<double>(L" -2.25s") == -2.25
  );
  check(PathProperty::get_unique("C:\\demo\\a\\..\\b.dnh") == "C:/demo/b.dnh");
  // Woo uses PathCanonicalizeW. A doubled separator leaves an empty component
  // for ".." to consume, unlike an explicit "." or a single separator.
  check(PathProperty::get_unique("C:/demo/a//../b.dnh") == "C:/demo/a/b.dnh");
  check(PathProperty::get_unique("C:/demo/a/./../b.dnh") == "C:/demo/b.dnh");
  check(PathProperty::get_relative_directory({.from = "C:\\demo", .to = "C:\\demo\\sub\\test.dnh"}) == ".\\sub\\");
  {
    std::string long_base{"C:\\"};
    for (int i = 0; i < 130; ++i) long_base += "中";
    long_base += "\\";
    for (int i = 0; i < 135; ++i) long_base += "文";
    std::string const long_file = long_base + "\\子目录\\脚本.dnh";
    check(PathProperty::get_relative_directory({.from = long_base, .to = long_file}) == ".\\子目录\\");
    std::string const mod      = PathProperty::module_directory();
    auto              mod_flip = mod;
    if (mod_flip.size() >= 2 && mod_flip[1] == ':') {
      mod_flip[0] = (mod_flip[0] >= 'a' && mod_flip[0] <= 'z') ? static_cast<char>(mod_flip[0] - 32)
                                                               : static_cast<char>(mod_flip[0] + 32);
      check(PathProperty::get_path_without_module_directory(mod_flip + "子目录\\test.dnh") == "子目录/test.dnh");
      check(PathProperty::get_directory_without_module_directory(mod_flip + "子目录\\test.dnh") == "子目录\\");
    }
  }
  check(PathProperty::get_file_name("音楽/标题.ogg") == "标题.ogg");
  check(PathProperty::get_directory_name("音楽/标题.ogg") == "音楽");
  PropertyFile prop;
  check(prop.parse(std::string_view("// comment\r\n  x.y =  47  \n/* comment */ window.title = Example \r\n")));
  check(
    prop.has_property("x.y")
    && prop.get_real("x.y") == 47
    && prop.get_integer("x.y") == 47
    && prop.get_string("window.title") == "Example"
    && prop.get_string("absent", "default") == "default"
  );
  check(prop.parse(std::string_view("before = 1\na = \"unclosed\nafter = 2")));
  check(prop.get_integer("before") == 1 && prop.get_string("a") == "\"unclosed" && prop.get_integer("after") == 2);
  engine::input::KeyReplayManager events, play;
  events.add(99);
  events.add(99);
  int  state = 1;
  auto get   = [&](int id) {
    check(id == 99);
    return state;
  };
  auto set = [&](int id, int value) {
    check(id == 99);
    state = value;
  };
  events.update(false, get, set);
  state = 3;
  events.update(false, get, set);
  engine::record::RecordBuffer record;
  check(events.write(record) && record.get_record_as_integer("count") == 2 && play.read(record));
  play.add(99);
  play.update(true, get, set);
  check(state == 1);
  play.update(true, get, set);
  check(state == 3);
  check(record.set_record_as_integer("count", 3) && !play.read(record));
  auto& raw = record.get_entry("data")->buffer;
  raw.seek_position(20);
  check(raw.write_integer(4) && record.set_record_as_integer("count", 2) && !play.read(record));

  {
    using namespace engine::record;
    constexpr std::string_view original{"\x09\0\0\0\x01\xff\xff\xff\xff\xff\xff\xff\xff", 13};
    using enum CommonEntryFormat;
    for (auto format: {ph3sx_plain, zlabel_sized}) {
      auto const bytes         = format == ph3sx_plain ? original.substr(4) : original;
      auto       decoded_value = decode_common_entry(bytes, format);
      check(decoded_value && *decoded_value && (**decoded_value).integer() == -1);
      auto standard = encode_common_entry(*decoded_value, format);
      check(standard && ranges::equal(*standard, bytes));
      auto empty_value = encode_common_entry(std::nullopt, format);
      check(empty_value && *empty_value == std::vector<char>(format == ph3sx_plain ? 0u : 4u, 0));
      check(!decode_common_entry(*empty_value, format)->has_value());
      check(!decode_common_entry(bytes, format == ph3sx_plain ? zlabel_sized : ph3sx_plain));
      check(!decode_common_entry(bytes.substr(0, bytes.size() - 1), format));
    }
    check(!decode_common_entry({}, zlabel_sized));
    check(!decode_common_entry(std::string_view{"\\xff\\xff\\xff\\xff", 4}, zlabel_sized));
  }
  auto encode_untyped = [](std::uint32_t count) {
    std::vector<char> bytes;
    auto append = [&](std::span<char const> value) { bytes.insert(bytes.end(), value.begin(), value.end()); };
    auto number = [&](auto value) {
      append(std::span<char const>(reinterpret_cast<char const*>(&value), sizeof(value)));
    };
    auto field = [&](std::string_view key, std::string_view value) {
      number(static_cast<std::uint32_t>(key.size()));
      append(std::span<char const>(key));
      number(static_cast<std::uint32_t>(value.size()));
      append(std::span<char const>(value));
    };
    constexpr std::string_view magic{"DNHCNFG\0", 8};
    append(std::span<char const>(magic));
    number(std::uint64_t{1});
    number(count);
    for (std::uint32_t i = 0; i < count; ++i) field("key", "value");
    return bytes;
  };
  constexpr std::string_view magic{"DNHCNFG\0", 8};
  check(!engine::record::encode_untyped_record({.version = 1, .entries = {}, .version_bytes = 4}, magic));
  auto encoded = encode_untyped(1);
  auto decoded = engine::record::decode_untyped_record(std::span<char const>(encoded), magic);
  check(
    decoded
    && decoded->version == 1
    && decoded->entries.size() == 1
    && decoded->entries[0].key == "key"
    && std::string_view(decoded->entries[0].data.data(), 5) == "value"
  );
  for (std::size_t size = 0; size < encoded.size(); ++size)
    check(!engine::record::decode_untyped_record(std::span(encoded).first(size), magic));
  constexpr std::string_view replay_magic{"DNHCDR\0\0", 8};
  auto                       replay = encoded;
  check(!engine::record::decode_untyped_record(replay, replay_magic));
  ranges::copy(replay_magic, replay.begin());
  check(!engine::record::decode_untyped_record(replay, replay_magic));
  check(!engine::record::decode_untyped_record(encoded, magic, engine::record::Compression::zlib));
  for (auto offset: {16, 20, 27}) {
    auto corrupt = encoded;
    ranges::fill_n(corrupt.begin() + offset, 4, static_cast<char>(-1));
    check(!engine::record::decode_untyped_record(corrupt, magic));
  }
  auto duplicate = encode_untyped(2);
  check(!engine::record::decode_untyped_record(std::span<char const>(duplicate), magic));
  encoded.push_back('x');
  check(!engine::record::decode_untyped_record(std::span<char const>(encoded), magic));
  check(!engine::record::decode_untyped_record(std::span<char const>(duplicate), "DNHCNFG"));
}

void configs(fs::path const& root) {
  using namespace engine;
  using config::Configuration;
  using record::RecordBuffer;
  std::string_view def = "screen.width = 5000\nscreen.height = -50\nstandard.fps = 72\nskip.rate = 999\n"
                         "unfocused.processing = 1\nwindow.size.list = 640x480,800x600 1280x960\n"
                         "package.script.main = script/game.dnh\nwindow.title = My Game\n";
  check(io::atomic_write((root / "th_dnh.def").wstring(), std::as_bytes(std::span(def))).has_value());
  auto dir = root.wstring(), primary = (root / "dnc_config.dat").wstring(), native = (root / "config.dat").wstring();
  Configuration original(engine::io::utf8_path(dir));
  check(
    original.get_screen_width() == 3840
    && original.get_screen_height() == 150
    && original.get_window_title() == "My Game"
    && original.get_package_script_path() == io::utf8_path(dir) + "/script/game.dnh"
    && original.get_standard_fps() == 72
    && original.get_skip_rate() == 50
    && original.unfocused_processing()
    && original.graphics.at("pause_on_blur") == "0"
    && original.has_ph3sx_def_keys()
    && original.detected_engine() == script::DetectedEngine::ph3sx
    && original.window_size_list().size() == 3
    && original.window_size_list()[2].width == 1280
    && original.window_size_list()[2].height == 960
  );
  check(original.key(0)->get_key_code() == 203 && original.key(11)->get_pad_button() == 10 && !original.key(12));
  original.apply_screen_mode(presentation::GameMode::zlabel);
  check(original.get_screen_height() == 64);
  original.apply_screen_mode(presentation::GameMode::ph3);
  check(
    original.get_screen_width() == 1920 && original.get_screen_height() == 480 && original.window_size_list().empty()
  );
  original.apply_screen_mode(presentation::GameMode::automatic);
  check(original.get_screen_height() == 150 && original.window_size_list().size() == 3);
  {
    auto const folder = root / "extent";
    fs::create_directories(folder);
    auto load = [&](std::string_view text) {
      check(io::atomic_write((folder / "th_dnh.def").wstring(), std::as_bytes(std::span{text})).has_value());
      return Configuration{io::utf8_path(folder.wstring())};
    };
    auto config = load("window.size.list = a0x1!12X30_234x567|9999999999999x9000\n");
    check(config.window_size_list().size() == 3);
    check(config.window_size_list()[0] == presentation::WindowExtent{150, 150});
    check(config.window_size_list()[1] == presentation::WindowExtent{234, 567});
    check(config.window_size_list()[2] == presentation::WindowExtent{3840, 2160});
    auto fallback = load("standard.fps = 60\nscreen.width = 1280\nscreen.height = 720\n");
    check(
      fallback.window_size_list().size() == 4
      && fallback.window_size_list().front() == presentation::WindowExtent{640, 480}
    );
    check(fs::remove_all(folder) == 2);
  }
  {
    auto folder = root / "detect";
    fs::create_directories(folder);
    auto write = [&](std::string_view name, std::string_view text) {
      check(io::atomic_write((folder / name).wstring(), std::as_bytes(std::span(text))).has_value());
    };
    write("th_dnh.def", "package.script.main = entry.txt\n");
    auto probe = [&](std::string_view text) {
      write("entry.txt", text);
      return Configuration{io::utf8_path(folder.wstring())}.detected_engine();
    };
    using enum script::DetectedEngine;
    check(
      probe(R"test(AddArchiveFile(F(0,1), 1); // GetCurrentUpdateFps()
      let name = "GetConfigWindowSizeList()"; /* GetCurrentRenderFps() */)test")
      == ph3
    );
    check(probe("function GetScriptStatus(x){} GetScriptStatus(3); GetCurrentUpdateFps();") == ph3);
    check(probe("AddArchiveFile(F(0,1)); GetCurrentUpdateFps();") == ph3);
    check(probe("AddArchiveFile(F(0,1), 1); /***/ GetCurrentUpdateFps();") == ph3sx);
    check(probe("AddArchiveFile(F(0,1), 1); GetCurrentUpdateFps(); let x = as_real(1);") == ph3sx_130);
    {
      std::array<std::byte, 20>  hdr{};
      constexpr std::string_view magic{"DNHARC\0\0", 8};
      ranges::copy(std::as_bytes(std::span{magic}), hdr.begin());
      auto [b, s] = vfs::v130_keys({});
      vfs::shift_block_sp(hdr, b, s);
      check(io::atomic_write((folder / "data.dat").wstring(), hdr).has_value());
      check(probe("AddArchiveFile(\"data.dat\");") == ph3sx_130);
    }
    check(fs::remove_all(folder) == 4);
  }
  original.set_window_size(3);
  original.set_pad_index(2);
  check(original.save_config_file());
  RecordBuffer old, complete;
  check(
    old.read_from_file(engine::io::utf8_path(native))
    && old.get_entry_count() == 10
    && old.get_entry_size("mapKey") == 196
  );
  check(
    complete.read_from_file(engine::io::utf8_path(primary))
    && complete.set_record_as_string_a("future", "retained")
    && complete.write_to_file(engine::io::utf8_path(primary))
  );
  Configuration edit(engine::io::utf8_path(dir));
  check(edit.get_window_size() == 3 && edit.key(3)->get_pad_index() == 2);
  edit.set_window_size(5);
  edit.key(3)->set_key_code(61);
  presentation::apply_visual_preset(edit.graphics, presentation::VisualPreset::pixel_art);
  check(edit.save_config_file(true));
  Configuration reload(engine::io::utf8_path(dir));
  check(
    reload.get_window_size() == 3
    && reload.key(3)->get_key_code() == 208
    && presentation::match_visual_preset(reload.graphics) == presentation::VisualPreset::pixel_art
  );
  RecordBuffer readback;
  check(
    readback.read_from_file(engine::io::utf8_path(native))
    && readback.encode() == old.encode()
    && readback.read_from_file(engine::io::utf8_path(primary))
    && readback.get_record_as_string_a("future") == "retained"
  );
  for (auto field: {"version", "modeScreen", "sizeWindow", "fpsType", "padIndex", "mapKey_size", "mapKey"}) {
    auto bad = complete;
    if (std::string_view(field) == "mapKey") {
      auto& raw = bad.get_entry(field)->buffer;
      raw.seek_position(4);
      check(raw.write_integer(1));
    } else check(bad.set_record_as_integer(field, 5000));
    check(bad.write_to_file(engine::io::utf8_path(primary)));
    Configuration rejected(engine::io::utf8_path(dir));
    check(
      !rejected.load_config_file()
      && rejected.get_window_size() == 0
      && rejected.get_pad_index() == 0
      && !rejected.save_config_file(true)
    );
  }

  auto migrate_native = [&](bool wide, bool zlabel) {
    auto folder = root / (wide ? "native64" : "native32");
    check(fs::create_directory(folder));
    constexpr std::string_view definition = "window.size.list = 640x480 800x600 1280x960\n";
    check(io::atomic_write((folder / "th_dnh.def").wstring(), std::as_bytes(std::span(definition))).has_value());
    std::vector<char> bytes;
    auto append = [&](std::span<char const> value) { bytes.insert(bytes.end(), value.begin(), value.end()); };
    auto scalar = [&](auto value) {
      append(std::span<char const>(reinterpret_cast<char const*>(&value), sizeof(value)));
    };
    auto field = [&](std::string_view key, std::span<char const> value) {
      scalar(static_cast<std::uint32_t>(key.size()));
      append(std::span<char const>(key));
      scalar(static_cast<std::uint32_t>(value.size()));
      append(value);
    };
    constexpr std::string_view magic{"DNHCNFG\0", 8};
    append(std::span<char const>(magic));
    scalar(std::uint64_t{1});
    scalar(std::uint32_t{11});
    auto              mode     = std::array<char, 1>{1};
    auto              fps      = std::int32_t{0};
    auto              window32 = std::uint32_t{2};
    auto              window64 = std::uint64_t{2};
    auto              size32   = std::uint32_t{100};
    auto              size64   = std::uint64_t{104};
    auto              pad      = std::int32_t{0};
    auto              yes      = std::array<char, 1>{1};
    auto              no       = std::array<char, 1>{0};
    std::vector<char> map;
    auto              map_scalar = [&](auto value) {
      map.insert(
        map.end(), reinterpret_cast<char const*>(&value), reinterpret_cast<char const*>(&value) + sizeof(value)
      );
    };
    if (wide) map_scalar(std::uint64_t{12});
    else map_scalar(std::uint32_t{12});
    for (std::int16_t i = 0; i < 12; ++i) {
      map_scalar(i);
      map_scalar(static_cast<std::int16_t>(i == 10 ? 0x1d : 203 + i));
      map_scalar(std::int16_t{0});
      map_scalar(static_cast<std::int16_t>(i));
    }
    auto launch = zlabel ? std::string_view{"C:\\games\\zlabel\\game.exe"} : std::string_view{};
    field("modeScreen", std::span<char const>(mode));
    field("fpsType", std::span<char const>(reinterpret_cast<char const*>(&fps), sizeof(fps)));
    if (wide) field("sizeWindow", std::span<char const>(reinterpret_cast<char const*>(&window64), sizeof(window64)));
    else field("sizeWindow", std::span<char const>(reinterpret_cast<char const*>(&window32), sizeof(window32)));
    if (wide) field("mapKey_size", std::span<char const>(reinterpret_cast<char const*>(&size64), sizeof(size64)));
    else field("mapKey_size", std::span<char const>(reinterpret_cast<char const*>(&size32), sizeof(size32)));
    auto const length_end = bytes.size();
    field("mapKey", std::span<char const>(map));
    auto const map_start = bytes.size() - map.size();
    field("padIndex", std::span<char const>(reinterpret_cast<char const*>(&pad), sizeof(pad)));
    field("bVSync", std::span<char const>(yes));
    field("bLogWindow", std::span<char const>(no));
    field("bMouseVisible", std::span<char const>(yes));
    field("bLogFile", std::span<char const>(no));
    field("pathLaunch", std::span<char const>(launch));
    auto native_file = folder / "config.dat";
    for (auto bad_offset: {length_end - (wide ? 8uz : 4uz), map_start, map_start + (wide ? 8uz : 4uz) + 8}) {
      auto corrupt        = bytes;
      corrupt[bad_offset] = 0;
      check(io::atomic_write(native_file.wstring(), std::as_bytes(std::span(corrupt))).has_value());
      Configuration rejected(io::utf8_path(folder.wstring()));
      check(!rejected.load_config_file() && !rejected.save_editor() && rejected.get_window_size() == 0);
    }
    check(io::atomic_write(native_file.wstring(), std::as_bytes(std::span(bytes))).has_value());
    auto          original_bytes = vfs::read_file_bytes(io::utf8_path(native_file.wstring()));
    auto          original_time  = fs::last_write_time(native_file);
    Configuration migrated(io::utf8_path(folder.wstring()));
    check(
      migrated.graphics.at("window_size") == "1280x960"
      && migrated.key(10)->get_key_code() == 0x1d
      && migrated.is_log_file()
      && migrated.detected_engine() == (zlabel ? script::DetectedEngine::zlabel : script::DetectedEngine::ph3sx)
    );
    check(migrated.get_window_size() == Configuration::window_size_1280x960 && migrated.graphics.at("vsync") == "1");
    migrated.graphics["window_size"]   = "640x480";
    migrated.graphics["cas_sharpness"] = "77";
    check(migrated.save_config_file(true));
    auto const bumped_time = fs::last_write_time(folder / "dnc_config.dat") + chrono::seconds(5);
    fs::last_write_time(native_file, bumped_time);
    Configuration synced(io::utf8_path(folder.wstring()));
    check(
      synced.graphics.at("window_size") == "1280x960"
      && synced.get_window_size() == Configuration::window_size_1280x960
      && synced.graphics.at("cas_sharpness") == "77"
    );
    fs::last_write_time(native_file, original_time);
    migrated.graphics["cas_sharpness"] = "35";
    migrated.graphics["game_mode"]     = "ph3";
    migrated.graphics["window_size"]   = "960x720";
    check(migrated.save_config_file(true));
    Configuration with_primary(io::utf8_path(folder.wstring()));
    check(
      with_primary.detected_engine() == migrated.detected_engine()
      && with_primary.graphics.at("game_mode") == "ph3"
      && with_primary.graphics.at("window_size") == "960x720"
      && with_primary.save_config_file()
    );
    check(fs::remove(folder / "th_dnh.def"));
    Configuration detected(io::utf8_path(folder.wstring()));
    check(detected.detected_engine() == migrated.detected_engine() && !detected.has_ph3sx_def_keys());
    auto after_bytes = vfs::read_file_bytes(io::utf8_path(native_file.wstring()));
    check(
      original_bytes
      && after_bytes
      && *original_bytes == *after_bytes
      && fs::last_write_time(native_file) == original_time
    );
    check(fs::remove_all(folder) > 0);
  };
  migrate_native(false, false);
  migrate_native(true, true);
  Configuration missing(io::utf8_path((root / "missing").native()));
  check(fs::create_directory(root / "missing") && missing.save_editor());
  check(fs::remove_all(root / "missing") == 2);
  auto const folder = root / "standard";
  check(fs::create_directory(folder));
  auto const                 path = io::utf8_path((folder / "config.dat").native());
  constexpr std::string_view magic{"DNHCNFG\0", 8};
  auto                       binary = [](auto const& value) {
    auto const* bytes = reinterpret_cast<char const*>(&value);
    return std::vector<char>(bytes, bytes + sizeof(value));
  };
  std::array<std::array<std::int16_t, 4>, 12> bindings{};
  for (std::int16_t i = 0; i < 12; ++i)
    bindings[static_cast<std::size_t>(i)] = {i, 45, 0, static_cast<std::int16_t>(4 + i)};
  bindings.back()[3] = 23;
  auto nested        = record::encode_untyped_entries({
    {"count",      binary(12u)},
    { "data", binary(bindings)}
  });
  check(nested.has_value());
  record::UntypedRecordFile file{
    .version = 1,
    .entries =
      {{"modeScreen", {1}},
                {"sizeWindow", binary(1u)},
                {"fpsType", binary(2)},
                {"mapKey", *nested},
                {"padIndex", binary(0)},
                {"future", {19}}},
    .version_bytes = 4
  };
  auto store = [&] {
    auto bytes = record::encode_untyped_record(file, magic);
    check(bytes && io::atomic_write(io::native_path(path), std::as_bytes(std::span{*bytes})).has_value());
  };
  store();
  Configuration sx(io::utf8_path(folder.native()));
  check(sx.load_config_file() && sx.window_size_list().size() == 4 && sx.graphics.at("window_size") == "800x600");
  check(sx.get_fps_type() == 2 && sx.key(0)->get_pad_button() == 0 && sx.key(3)->get_pad_button() == 3);
  check(sx.key(4)->get_pad_button() == 4 && sx.key(11)->get_pad_button() == 19);
  sx.key(4)->set_pad_button(18);
  sx.set_fps_type(1);
  check(sx.save_config_file() && fs::remove(folder / "dnc_config.dat"));
  auto saved = record::read_untyped_record(path, {.magic = magic});
  check(saved && saved->version_bytes == 4 && saved->entries.size() == 6 && saved->entries.back().data.front() == 19);
  auto keys      = record::decode_untyped_entries(saved->entries[3].data);
  bindings[4][3] = 22;
  check(keys && keys->back().data == binary(bindings));
  check(sx.load_config_file() && sx.key(4)->get_pad_button() == 18 && sx.get_fps_type() == 1);
  file.entries.push_back({"pathLaunch", binary(std::array{u'Z', u'L', u'a', u'b', u'e', u'l'})});
  store();
  check(sx.load_config_file() && sx.detected_engine() == script::DetectedEngine::zlabel);
  check(fs::remove_all(folder) == 2);

  // Directory-based zlabel fallback when config.dat is absent or omits "zlabel".
  auto const zl_dir =
    fs::current_path() / std::format("zlabel-detect-{}", chrono::steady_clock::now().time_since_epoch().count());
  check(fs::create_directories(zl_dir / "data"));
  auto write_bytes = [](fs::path const& target, std::string_view content) {
    check(io::atomic_write(target.native(), std::as_bytes(std::span{content})).has_value());
  };
  write_bytes(zl_dir / "th_dnh.def", "window.size.list = 640x480\n");
  {
    std::string common{"DNHCDR\0\0", 8};
    auto const  ver = record::zlabel_version;
    for (unsigned i{}; i < 8; ++i) common.push_back(static_cast<char>((ver >> (i * 8U)) & 0xffu));
    write_bytes(zl_dir / "data" / "data_package.dat", common);
    Configuration detected_common(io::utf8_path(zl_dir.native()));
    check(detected_common.detected_engine() == script::DetectedEngine::zlabel);
    check(fs::remove(zl_dir / "data" / "data_package.dat"));
  }
  auto make_pe = [](std::uint8_t linker_major, std::string_view payload) {
    std::string image(0x80, '\0');
    image[0]    = 'M';
    image[1]    = 'Z';
    image[0x3c] = 0x40;
    image[0x40] = 'P';
    image[0x41] = 'E';
    image[0x54] = 3;
    image[0x58] = 11;
    image[0x59] = 1;
    image[0x5a] = static_cast<char>(linker_major);
    image.append(payload);
    return image;
  };
  {
    auto fake_exe = make_pe(14, "ph3sx-zlabel");
    write_bytes(zl_dir / "th_game.exe", fake_exe);
    Configuration detected_exe(io::utf8_path(zl_dir.native()));
    check(detected_exe.detected_engine() == script::DetectedEngine::zlabel);
    std::string_view const self_tag{"dnc_config.dat"};
    fake_exe.append(self_tag);
    write_bytes(zl_dir / "th_game.exe", fake_exe);
    Configuration excluded_exe(io::utf8_path(zl_dir.native()));
    check(excluded_exe.detected_engine() == script::DetectedEngine::ph3sx);
  }
  check(fs::remove_all(zl_dir) >= 2);

  // Synthetic PE executable detection & universal ph3 fallback.
  auto const pe_root =
    fs::current_path() / std::format("pe-detect-{}", chrono::steady_clock::now().time_since_epoch().count());
  auto reset_dir = [&](std::string_view sub) {
    auto dir_path = pe_root / sub;
    fs::create_directories(dir_path);
    return dir_path;
  };
  {
    auto d = reset_dir("empty");
    check(Configuration{io::utf8_path(d.native())}.detected_engine() == script::DetectedEngine::ph3);
  }
  {
    auto d = reset_dir("linker7");
    write_bytes(d / "game.exe", make_pe(7, "th_dnh.def"));
    check(Configuration{io::utf8_path(d.native())}.detected_engine() == script::DetectedEngine::ph3);
  }
  {
    auto       d      = reset_dir("linker14");
    auto const detect = [&](std::string const& bytes) {
      write_bytes(d / "game.exe", bytes);
      return Configuration{io::utf8_path(d.native())}.detected_engine();
    };
    check(detect(make_pe(14, "th_dnh.def [.1 pre6a open]")) == script::DetectedEngine::ph3);
    check(detect(make_pe(14, "ph3sx v1.31")) == script::DetectedEngine::ph3sx_130);
    auto invalid  = make_pe(14, "ph3sx-zlabel");
    invalid[0x54] = 2;
    check(detect(invalid) == script::DetectedEngine::ph3);
    invalid[0x54] = 3;
    invalid[0x59] = 0;
    check(detect(invalid) == script::DetectedEngine::ph3);
  }
  {
    auto d = reset_dir("coexist");
    write_bytes(d / "th_ph3.exe", make_pe(7, "th_dnh.def"));
    write_bytes(d / "th_woo.exe", make_pe(14, "th_dnh.def open nf3"));
    check(Configuration{io::utf8_path(d.native())}.detected_engine() == script::DetectedEngine::woo);
  }
  {
    auto                       d = reset_dir("sx130_untyped");
    constexpr std::string_view u16_v130{
      "v\0"
      "1\0.\0"
      "3\0"
      "0\0b\0-\0s\0p\0",
      16
    };
    std::string payload{"ph3sx "};
    payload.append(u16_v130);
    write_bytes(d / "th_sp.exe", make_pe(14, payload));
    auto const cfg_bytes = record::encode_untyped_record(
      record::UntypedRecordFile{
        .version       = 1,
        .entries       = {{"modeScreen", {1}}, {"sizeWindow", binary(0u)}, {"fpsType", binary(0)}, {"mapKey", *nested}},
        .version_bytes = 4
    },
      magic
    );
    check(cfg_bytes && io::atomic_write((d / "config.dat").native(), std::as_bytes(std::span{*cfg_bytes})).has_value());
    check(Configuration{io::utf8_path(d.native())}.detected_engine() == script::DetectedEngine::ph3sx_130);
  }
  {
    auto                       d = reset_dir("sx133");
    constexpr std::string_view u16_v133{
      "v\0"
      "1\0.\0"
      "3\0"
      "3\0a\0-\0p\0r\0e\0"
      "2\0",
      20
    };
    std::string payload{"ph3sx "};
    payload.append(u16_v133);
    write_bytes(d / "game.exe", make_pe(14, payload));
    check(Configuration{io::utf8_path(d.native())}.detected_engine() == script::DetectedEngine::ph3sx);
  }
  {
    auto d = reset_dir("cfg7");
    write_bytes(d / "config.exe", make_pe(7, "th_dnh.def"));
    check(Configuration{io::utf8_path(d.native())}.detected_engine() == script::DetectedEngine::ph3);
  }
  {
    auto d = reset_dir("cfg14");
    write_bytes(d / "config.exe", make_pe(14, "th_dnh.def open nf3"));
    check(Configuration{io::utf8_path(d.native())}.detected_engine() == script::DetectedEngine::woo);
  }
  {
    auto d = reset_dir("main_over_cfg");
    write_bytes(d / "game.exe", make_pe(7, "th_dnh.def"));
    write_bytes(d / "config.exe", make_pe(14, "th_dnh.def open nf3"));
    check(Configuration{io::utf8_path(d.native())}.detected_engine() == script::DetectedEngine::ph3);
  }
  check(fs::remove_all(pe_root) > 0);
}

void dialect_cases() {
  using namespace engine::script;
  using engine::presentation::GameMode;
  auto const woo    = DialectProfile::ph3_woo_default();
  auto const sx     = DialectProfile::ph3sx_default();
  auto const zlabel = DialectProfile::zlabel_default();
  auto const sx_130 = DialectProfile::ph3sx_130_default();
  check(woo.syntax.bits() == 0x0e && woo.semantics.bits() == 0x27000000);
  check(
    sx.active == Dialect::ph3sx
    && matches(sx.enabled, Dialect::ph3sx)
    && sx.syntax.typed_declarations
    && sx.syntax.c_for_loop
    && sx.syntax.hex_bin_oct_literals
    && sx.syntax.wait_statement
    && sx.syntax.integer_decimal_literals
    && sx.semantics.typed_int64
    && sx.semantics.varargs_and_overload
    && !sx.semantics.early_ph3sx_delete_event
    && !sx.semantics.early_ph3sx_pattern_args
    && sx.semantics.direct_damage_rate
    && !sx.semantics.early_ph3sx_int_division
  );
  check(
    sx_130.active == Dialect::ph3sx
    && matches(sx_130.enabled, Dialect::ph3sx)
    && !sx_130.syntax.integer_decimal_literals
    && sx_130.semantics.early_ph3sx_delete_event
    && sx_130.semantics.early_ph3sx_pattern_args
    && !sx_130.semantics.direct_damage_rate
    && sx_130.semantics.early_ph3sx_int_division
  );
  check(
    zlabel.active == Dialect::zlabel
    && matches(zlabel.enabled, Dialect::ph3sx)
    && matches(zlabel.enabled, Dialect::zlabel)
    && zlabel.syntax.zlabel_keywords
    && !zlabel.semantics.early_ph3sx_pattern_args
    && zlabel.semantics.direct_damage_rate
    && !zlabel.semantics.early_ph3sx_int_division
  );
  check(
    woo.fingerprint() != sx.fingerprint()
    && sx.fingerprint() != zlabel.fingerprint()
    && woo.fingerprint() != zlabel.fingerprint()
    && sx_130.fingerprint() != sx.fingerprint()
  );
  check(sx.enabled == (Dialect::core | Dialect::ph3sx) && zlabel.enabled == (sx.enabled | Dialect::zlabel));
  constexpr std::array requested{
    GameMode::automatic, GameMode::woo, GameMode::ph3, GameMode::ph3sx_130, GameMode::ph3sx, GameMode::zlabel
  };
  constexpr std::array detected{
    DetectedEngine::ph3, DetectedEngine::woo, DetectedEngine::ph3sx_130, DetectedEngine::ph3sx, DetectedEngine::zlabel
  };
  for (auto mode: requested)
    for (auto engine: detected) {
      auto const resolved = resolve_dialect(mode, engine);
      if (mode == GameMode::ph3) check(resolved.semantics.rng == RngMode::ph3_mt_u32);
      if (mode == GameMode::woo) check(resolved.semantics.rng == RngMode::woo_std_uniform);
      if (mode == GameMode::ph3sx_130) {
        check(resolved.semantics.rng == RngMode::ph3sx_xoshiro256ss);
        check(
          !resolved.syntax.integer_decimal_literals
          && resolved.semantics.early_ph3sx_delete_event
          && resolved.semantics.early_ph3sx_pattern_args
          && !resolved.semantics.direct_damage_rate
          && resolved.semantics.early_ph3sx_int_division
        );
      }
      if (mode == GameMode::ph3sx) {
        check(resolved.semantics.rng == RngMode::ph3sx_xoshiro256ss);
        check(
          resolved.syntax.integer_decimal_literals
          && !resolved.semantics.early_ph3sx_delete_event
          && !resolved.semantics.early_ph3sx_pattern_args
          && resolved.semantics.direct_damage_rate
          && !resolved.semantics.early_ph3sx_int_division
        );
      }
      auto expected = mode == GameMode::zlabel                                               ? Dialect::zlabel
                    : mode == GameMode::ph3sx_130 || mode == GameMode::ph3sx                 ? Dialect::ph3sx
                    : mode == GameMode::woo || mode == GameMode::ph3                         ? Dialect::ph3_woo
                    : engine == DetectedEngine::zlabel                                       ? Dialect::zlabel
                    : engine == DetectedEngine::ph3sx_130 || engine == DetectedEngine::ph3sx ? Dialect::ph3sx
                                                                                             : Dialect::ph3_woo;
      check(resolved.active == expected);
      auto const on  = resolve_dialect(mode, engine, "on");
      auto const off = resolve_dialect(mode, engine, "off");
      check((on.semantics.bits() ^ off.semantics.bits()) == (1U << 29U));
      check(on.fingerprint() != off.fingerprint());
      check(resolved.fingerprint() == (expected == Dialect::ph3_woo ? on : off).fingerprint());
      auto const effective = effective_game_mode(mode, engine);
      check(
        effective
        == (mode != GameMode::automatic        ? mode
            : engine == DetectedEngine::zlabel ? GameMode::zlabel
            : engine == DetectedEngine::ph3sx_130
                                               ? GameMode::ph3sx_130
            : engine == DetectedEngine::ph3sx  ? GameMode::ph3sx
            : engine == DetectedEngine::woo    ? GameMode::woo
                                               : GameMode::ph3)
      );
    }
}

auto text_advances() -> void {
  using namespace engine::text;
  using namespace engine::runtime;
  GraphicsHost  graphics{engine::session::RenderHooks{}};
  TextHost      host;
  LayoutOptions options{
    .font = {.family = L"Segoe UI", .height = 24, .thickness = 5},
      .spacing = -1
  };
  auto measure = [](std::wstring_view, FontStyle const&) { return Extent{14, 24}; };
  auto glyph   = [](GlyphCacheKey const&) -> std::optional<GlyphMetrics> { return GlyphMetrics{24, 14}; };
  auto verify  = [&](int step, std::size_t lines) {
    auto const info = layout_text(L"HHH", options, measure, [](auto) { return 0; });
    check(info.lines.size() == lines && info.lines[0].width == (lines == 1 ? 3 : 2) * step);
    auto const batch  = host.build(graphics, info, options, glyph, [](auto, auto&) { check(false); });
    auto const layers = options.font.inset() > 0 ? 2uz : 1uz;
    check(batch.sprites.size() == 3 * layers);
    for (std::size_t layer{}; layer < layers; ++layer) {
      auto const  row    = std::span{batch.sprites}.subspan(3 * layer, 3);
      auto const& first  = row[0].destination;
      auto const& second = row[1].destination;
      auto const& third  = row[2].destination;
      check(second.left - first.left == step);
      if (lines == 1) check(third.left - second.left == step && third.top == first.top);
      else check(third.left == first.left && third.top - first.top == 24 + options.leading);
    }
    if (layers == 2)
      check(batch.sprites[0].destination.left + options.font.inset() == batch.sprites[3].destination.left);
  };
  verify(13, 1);
  options.fixed_width = 10;
  options.width       = 27;
  verify(9, 2);
  auto unwrapped        = options;
  unwrapped.width       = 28;
  auto const gap        = layout_text(L"H?H", unwrapped, measure, [](auto) { return 0; });
  auto const incomplete = host.build(graphics, gap, unwrapped, [&](GlyphCacheKey const& key) {
    return key.code == U'?' ? std::nullopt : glyph(key);
  }, [](auto, auto&) { check(false); });
  check(
    incomplete.sprites.size() == 2
    && incomplete.sprites[1].destination.left - incomplete.sprites[0].destination.left == 18
  );
  options.font.border = Border::outline;
  verify(9, 2);
  options.width = 28;
  verify(9, 1);
  auto const punctuation = layout_text(L"H字。", options, measure, [](auto) { return 0; });
  check(punctuation.lines.size() == 2 && punctuation.lines.front().codes.size() == 1);
  options.fixed_width = -1;
  options.width       = 100;
  verify(18, 1);
}

void text_cases() {
  text_advances();
  using namespace engine::text;
  TextStepper step;
  step.source(L"[r]🌟");
  step.advance();
  check(step.text() == L"[r]" && step.pending());
  step.advance();
  check(step.text() == L"[r]🌟" && !step.pending());
  step.clear();
  step.source(LR"([ruby rb="a]b\"c" rt="x"]\[\]Z)");
  step.advance();
  check(step.text() == LR"([ruby rb="a]b\"c" rt="x"])" && step.pending());
  step.advance();
  check(step.text() == LR"([ruby rb="a]b\"c" rt="x"]\[)");
  step.advance();
  check(step.text() == LR"([ruby rb="a]b\"c" rt="x"]\[\])");
  step.advance();
  check(step.text() == LR"([ruby rb="a]b\"c" rt="x"]\[\]Z)" && !step.pending());
  LayoutOptions o;
  o.font.height    = 20;
  o.font.thickness = 0;
  o.width          = 100;
  o.height         = 100;
  auto layout      = [&](std::wstring_view s) {
    return layout_text(s, o, [](std::wstring_view v, FontStyle const& font) {
      auto h = font.height;
      return Extent{static_cast<int>(v.size()) * h / 2, h};
    }, [](std::wstring_view r) { return static_cast<int>(r.size()); });
  };
  auto positions = [&](TextInfo const& info) {
    std::vector<Placement> result;
    place_text(info, o, [&](Placement p) -> std::optional<int> {
      result.push_back(p);
      return p.size / 2;
    });
    return result;
  };
  auto info = layout(L"AB[r][font size=12]C[font clear]D");
  check(info.lines.size() == 2 && info.width == 20 && info.height == 44);
  auto p = positions(info);
  check(p.size() == 4 && p[2].y == 24 && p[2].size == 12 && p[3].x == 6 && p[3].size == 20);
  o.horizontal = Align::center;
  o.vertical   = Align::center;
  p            = positions(info);
  check(p[0].x == 40 && p[0].y == 28);
  o.horizontal = Align::right;
  o.vertical   = Align::bottom;
  p            = positions(info);
  check(p[2].x == 84 && p[2].y == 80);
  o.horizontal = Align::left;
  o.vertical   = Align::top;
  o.width      = 30;
  info         = layout(L"abc");
  check(info.lines.size() == 2 && info.lines[1].codes.front() == U'c');
  info = layout(L"a字。");
  check(info.lines.front().codes.size() == 1);
  o.width = 200;
  info    = layout(LR"(a[ruby rb="abcd" rt="xy"])");
  p       = positions(info);
  check(p.size() == 6 && p[1].ruby == L"xy" && p[1].pitch == 10 && p[1].x == 15 && p[1].y == -10 && p[2].x == 10);
  info = layout(L" &osb;&csb;&quot;&nbsp;\\a\r\n\t/*hi*/[other]");
  check(ranges::equal(info.lines.at(0).codes, std::u32string_view(U"[]\" a[other]")));
  check(!layout(L"first[font size=12").diagnostic.empty());
  check(!layout(L"[font size=abc]rest").diagnostic.empty());
  check(!layout(L"[ruby rb=0]").diagnostic.empty());
  check(!layout(L"bad]").diagnostic.empty());
  check(!layout(LR"(a\\])").diagnostic.empty());
  info = layout(LR"(a\[r\]b[r]c)");
  check(info.diagnostic.empty() && info.lines.size() == 2);
  check(ranges::equal(info.lines.front().codes, std::u32string_view(U"a[r]b")));
  check(layout(L"[r][r]").lines.size() == 2);
  o.font.height = 0;
  o.height      = 0;
  o.width       = 0;
  check(layout(L"X").lines.size() == 1);
  o.font.height = 20;
  check(!layout(L"]").diagnostic.empty());
  check(layout(L"X//Y").lines.at(0).codes.size() == 1);
  check(layout(L"[f sz=14]X").lines.at(0).codes.size() > 1);
  o.extended = true;
  if (auto const archive = engine::platform::desktop::environment("DNC_TEST_TEXT_ARCHIVE"); !archive.empty()) {
    auto const member  = engine::platform::desktop::environment("DNC_TEST_TEXT_MEMBER");
    auto       entries = engine::vfs::index_archive(archive);
    check(!member.empty() && entries.has_value());
    auto it = ranges::find_if(*entries, [&](auto const& entry) { return entry.directory + entry.name == member; });
    check(it != entries->end());
    std::vector<std::byte> bytes(it->size);
    check(it->read(bytes).has_value());
    auto decoded = decode_script_text(bytes);
    check(decoded && !decoded->text.empty());
    auto sample = layout(decoded->text);
    check(sample.diagnostic.empty() && !sample.lines.empty());
    std::println("Text fixture: {} bytes, {} lines, no diagnostics", bytes.size(), sample.lines.size());
  }
  for (int bound: {0, -1}) {
    o.height = o.width = bound;
    info               = layout(LR"([f sz=14 bc=(255,255,0)] //a/b/*b*/\]\[\\\q)");
    check(info.lines.size() == 1 && info.diagnostic.empty());
    check(ranges::equal(info.lines[0].codes, std::u32string_view{UR"( //a/b/*b*/][\\q)"}));
    p = positions(info);
    check(p.size() == info.lines[0].codes.size() && p[0].size == 14 && p[0].bottom == 0xffffff00u);
  }
  check(!layout(L"]").diagnostic.empty() && !layout(LR"(a\\])").diagnostic.empty());
  info = layout(L"[font wg=500 it=true ox=-2 oy=3 tc=0x112233 oc=(1, 2, 3)]A[f bg=0 tr=255 ob=9]B[f rs]C");
  p    = positions(info);
  check(p.size() == 3 && p[0].x == -2 && p[0].y == 3 && p[0].italic && p[0].weight == 500);
  check(p[0].top == 0xff112233u && p[0].edge == 0x80010203u);
  check(p[1].top == 0xffff2233u && p[1].edge == 0x80010209u && p[1].bottom == 0xff2000ffu);
  check(!p[2].italic && p[2].weight == 400 && p[2].top == o.font.top);
  info = layout(LR"([ruby rb="abcd" rt="xy" sz=2 wg=500 ox=2 oy=-1 op=3])");
  p    = positions(info);
  check(p.size() == 5 && p[0].weight == 500 && p[0].size == 12 && p[0].pitch == 14 && p[0].x == 2 && p[0].y == -13);
  o.width = 17;
  for (auto reset: {L"r", L"rs", L"reset", L"c", L"clr", L"clear"}) {
    info = layout(std::format(L"[f wg=600][f {}]X", reset));
    p    = positions(info);
    check(p.size() == 1 && p.front().weight == o.font.weight);
  }
  info       = layout(L"A[f sz=14 wg=500]BC");
  info.first = 2;
  p          = positions(info);
  check(p.size() == 2 && p[0].weight == 500 && p[1].size == 14);
  o.markup = false;
  o.width = o.height = 0;
  info               = layout(L"ABC");
  check(info.lines.size() == 1 && info.width == 30 && info.height == 20 && positions(info).size() == 3);
  o.width       = 100;
  o.height      = 100;
  o.font.height = 10;
  check(layout(L"[r]").lines.at(0).codes.size() == 3);
  alignas(GlyphCacheKey) std::array<std::byte, sizeof(GlyphCacheKey)> first{}, second{};
  second.fill(std::byte{0xaa});
  auto* a = ::new (first.data()) GlyphCacheKey;
  auto* b = ::new (second.data()) GlyphCacheKey;
  a->code = b->code = U'漢';
  a->font.family = b->font.family = L"Face";
  check(*a == *b && !(*a < *b) && !(*b < *a));
  GlyphCache<int, 3> cache;
  cache.add(*a, 8);
  check(cache.find(*b) == 8);
  ++b->font.quality;
  check(*a != *b && cache.find(*b) == 0);
  cache.add(*b, 10);
  b->font.border = Border::shadow;
  cache.add(*b, 11);
  check(cache.size() == 0);
  std::destroy_at(a);
  std::destroy_at(b);
}

auto fixture() -> std::string {
  std::string src =
    "MeshContainer {\nBoneCount=5 MeshCount=1\nBoneNames { \"a\" \"b\" \"c\" \"d\" \"e\" }\nOffsetMatrices {\n";
  for (int i = 0; i < 5; ++i) src += "1:0:0:0:0:1:0:0:0:0:1:0:0:0:0:1\n";
  src += R"(}
Materials { MaterialCount=2 Material { Name="metal" } Material { Name="wood" Diffuse=1:1:0:0 TextureFilename="a.png" } }
Mesh { Name="triangle" VertexCount=3 FaceCount=1
 Positions { 0:0:0 1:0:0 0:1:0 }
 Normals { 0:0:1 0:0:1 0:0:0 }
 TextureUV { 0:0 1:0 0:1 }
 VertexIndices { 3,0:1:2 } Attributes { 1 }
 BlendList {
)";
  for (int i = 0; i < 5; ++i) {
    src += "BlendPart { BoneName=\"";
    src += static_cast<char>('a' + i);
    src += "\" TransformIndex=" + std::to_string(i) + " VertexBlend { 0," + std::to_string(i + 1);
    if (i == 0) src += " 1,0.25 2,1";
    if (i == 1) src += " 1,0.75";
    src += " } }\n";
  }
  return src + R"(} } }
HierarchyList { Node { NodeName="a" Node { NodeName="b" InitPostureMatrix=1:0:0:0:0:1:0:0:0:0:1:0:0:2:0:1 } } }
AnimationList { AnimationCount=1 AnimationData {
 AnimationName="walk" AnimationTime=1000 FrameParSecond=10 Loop=True
 BoneAnimation { AnimationPart { NodeName="a" TimeKeys { 0 1 }
 TransKeys { 0:0:0 10:0:0 } ScaleKeys { 1:1:1 3:3:3 } RotateKeys { 0:0:0:1 0:0:0:-1 }
 } } } })";
}

void native_hosts(fs::path const& root) {
  using namespace engine;
  using namespace engine::runtime;

  struct Reader {
    int         size{};
    std::size_t length{}, calls{};

    int get_file_size() const { return size; }

    std::size_t read_into(char* target, std::size_t n) {
      ++calls;
      ranges::fill_n(target, n, 'x');
      return length;
    }
  } reader{-1};

  std::string script_text;
  check(!stg::game::read_player_source(reader, script_text) && reader.calls == 0);
  reader.size = 0;
  check(stg::game::read_player_source(reader, script_text) && reader.calls == 0);
  reader.size   = 2;
  reader.length = 1;
  check(!stg::game::read_player_source(reader, script_text));
  reader.length = 2;
  check(stg::game::read_player_source(reader, script_text) && script_text == "xx");

  VfsHost files(io::utf8_path(root.wstring()) + "/");
  auto    path = (root / "include.dnh").wstring();
  auto    save = [](auto const& file, std::string_view content) {
    check(io::atomic_write(file, std::as_bytes(std::span(content))).has_value());
  };
  save(path, "one");
  IncludeBatch batch;
  auto         digest = files.include(io::utf8_path(path), ReadMode::digest, batch);
  check(
    digest
    && digest->size == 3
    && files.cached(io::utf8_path(path), 3, batch) == digest->hash
    && !files.cached(io::utf8_path(path), 4, batch)
  );
  save(path, "two");
  check(!files.cached(io::utf8_path(path), 3, batch));
  auto current = files.include(io::utf8_path(path), ReadMode::normalized, batch);
  check(current && current->hash != digest->hash && !current->bytes.empty());
  ScriptHost host(&files);
  auto       input = host(path, 3);
  check(input && input->digest == current->hash && !host(path, 1));
  auto pack  = (root / "pack.dat").wstring();
  auto word  = [](unsigned value) { return std::string(reinterpret_cast<char const*>(&value), sizeof(value)); };
  auto table = word(25) + word(0) + word(1) + "A" + word(0) + word(3) + word(0) + word(49);
  save(pack, "ArchiveFile" + word(1) + std::string(1, '\0') + word(0) + table + "abc");
  std::string conflict;
  auto        before  = files.epoch();
  auto        mounted = files.mount(io::utf8_path(pack), conflict);
  check(mounted && *mounted && files.epoch() != before && !files.cached(io::utf8_path(path), 3, batch));
  auto member = (root / "A").wstring();
  auto first  = files.resolve(io::utf8_path(member));
  check(first && first->archived() && first->open() && first->size() == 3);
  files.unmount(io::utf8_path(pack));
  check(!files.catalog().valid(first->ticket()) && !files.resolve(io::utf8_path(member)));
  save(member, "longer");
  auto next = files.resolve(io::utf8_path(member));
  check(next && !next->archived() && next->size() == 6 && next->ticket() != first->ticket());
  first->close();
  int key{}, calls{};
  files.subscribe(&key);
  check(files.post(&key, Callback<void()>([&] {
    ++calls;
    files.unsubscribe(&key);
  })));
  files.wait();
  check(calls == 1 && !files.post(&key, Callback<void()>([&] { ++calls; })));
  jobs::JobSystem external;
  check(external.start({1}).has_value());
  vfs::FileSystem  mounted_files;
  content::Catalog catalog;
  files.bind(external, mounted_files, &catalog);
  check(&files.catalog() == &catalog && files.idle());
  files.subscribe(&key);
  check(files.post(&key, Callback<void()>([&] { ++calls; })));
  files.wait();
  check(calls == 2);
  std::atomic<bool> entered{}, leave{};
  check(files.post(&key, Callback<void()>([&] {
    entered.store(true);
    entered.notify_all();
    leave.wait(false);
  })));
  entered.wait(false);
  check(files.post(&key, Callback<void()>([&] { ++calls; })));
  std::jthread closing([&] { files.shutdown(); });
  while (!files.closed()) std::this_thread::yield();
  leave.store(true);
  leave.notify_all();
  closing.join();
  check(calls == 2);
  check(!files.post(&key, Callback<void()>([&] { ++calls; })));
  external.stop();
  {
    VfsHost refused;
    refused.bind(external, mounted_files, &catalog);
    refused.subscribe(&key);
    bool cancelled{};
    auto cleanup = [&](int*) { cancelled = !refused.closed(); };
    auto guard   = std::unique_ptr<int, decltype(cleanup)>(&key, cleanup);
    check(!refused.post(&key, Callback<void()>([owner = std::move(guard)] { check(false); })));
    check(cancelled);
  }
  auto const ticket = catalog.ticket();
  check(catalog.publish(ticket, "cache", {}));
  catalog.change([&] {
    check(catalog.lookup("cache", [](auto const&) { return true; }));
    return true;
  });
  check(!catalog.valid(ticket) && !catalog.lookup("cache", [](auto const&) { return true; }));
  catalog.change([&] {
    catalog.close();
    return true;
  });
  check(catalog.ticket() == 0);
  check(fs::remove(path) && fs::remove(pack) && fs::remove(member));

  script::TypeRegistry types;
  CommonFields         values;
  values["value"] = script::ScriptValue(types.get_real_type(), 4.25);
  record::RecordBuffer records;
  check(write_common(records, values));
  auto restored = read_common(records, types, true);
  check(restored && restored->at("value").as_real() == 4.25);
  values["value_size"] = values.at("value");
  check(!write_common(records, values));
  check(records.get_entry_count() == 2 && read_common(records, types, true).has_value());
  values.erase("value_size");
  check(records.set_record_as_integer("value_size", -1) && !read_common(records, types, true));
  record::RecordBuffer typed;
  values["integer"] = script::ScriptValue::integer(9007199254740993LL);
  check(write_common(typed, values, true));
  auto decoded = read_common(typed, types, false, true);
  check(decoded && decoded->at("integer").is_integer() && decoded->at("integer").as_int() == 9007199254740993LL);
  check(decoded->at("value").as_real() == 4.25);
  record::RecordBuffer bad;
  check(bad.set_record_as_integer("missing_size", 1) && !read_common(bad, types, true));

  GraphicsHost graphics(session::RenderHooks{});
  auto         display = engine::math::identity();
  display.m[3][0]      = 7.f;
  display.m[3][1]      = -3.f;
  auto quad            = session::RenderSession::display_quad(display, {640.f, 480.f});
  check(quad[0].x == 7 && quad[0].y == -3 && quad[3].x == 647 && quad[3].y == 477 && quad[3].v == 1);
  RenderHost host_draw{graphics};
  ShaderHost shader;
  check(!shader.bind(graphics, {}, -1));
  std::shared_ptr<preload::GpuEffect> effect = std::make_unique<preload::GpuEffect>();
  effect->program.techniques.emplace_back().passes.emplace_back();
  graphics.binding.pass = 17;
  check(!shader.bind(graphics, effect, 0) && graphics.binding.pass == 17);
  TextureRef page = std::make_unique<TextureEntry>();
  shader.texture("g", page);
  check(shader.texture_at("g") == page);
  shader.set("g", 1.f);
  check(!shader.texture_at("g"));
  shader.texture("other", page);
  check(shader.texture_at("other") == page);
  session::SpriteList2DBuffer sprites;
  check(host_draw.expand(sprites, {}, {}).count == 0);
  sprites.source      = {0, 0, 8, 8};
  sprites.destination = {0, 0, 8, 8};
  sprites.add_vertex({16, 16});
  auto stream = host_draw.expand(sprites, {}, {session::Primitive::triangles, true, true});
  check(stream.count == 2 && stream.sprite);
  TextBatch text_batch;
  text_batch.sprites.emplace_back();
  text_batch.sprites.push_back({
    {1, 2, 9, 10},
    {0, 0, 8,  8},
    page, 0xff112233u, 0xffffffffu, 16
  });
  int count{};
  text_batch.draw(host_draw, {3, 4}, [&](session::VertexStream v, TextureEntry const* texture) {
    check(v.count == 2 && texture == page.get());
    auto const* a = static_cast<session::TransformedVertex const*>(v.vertices);
    check(a->position.x == 3.5f && a->position.y == 5.5f && a->diffuse_color == 0xff112233u);
    ++count;
  });
  check(count == 1);
  auto const previous       = graphics.present;
  auto const previous_scale = graphics.scale;
  graphics.present.filter   = engine::graphics::present_filter::sharp_bilinear;
  graphics.scale            = 2;
  for (bool subpixel: {false, true}) {
    graphics.present.subpixel = subpixel;
    check(graphics.subpixel_rendering() == subpixel);
    for (float value:
         {std::numeric_limits<float>::quiet_NaN(),
          std::numeric_limits<float>::infinity(),
          -std::numeric_limits<float>::infinity(),
          0x1p63f,
          std::numeric_limits<float>::max(),
          std::numeric_limits<float>::lowest()}) {
      bool submitted{};
      text_batch.draw(host_draw, {value, value}, [&](session::VertexStream v, TextureEntry const*) {
        auto const* a = static_cast<session::TransformedVertex const*>(v.vertices);
        check(a->position.x == .5f && a->position.y == 1.5f);
        submitted = true;
      });
      check(submitted);
    }
  }
  graphics.present = previous;
  graphics.scale   = previous_scale;
  MeshInstance mesh;
  mesh.draw({host_draw, {}}, [](auto, auto) { check(false); });
  auto missing = [](std::string const&) -> TextureRef { return {}; };
  check(!parse_mesh({}, missing));
  auto        source = fixture();
  MeshCatalog models;
  auto        loaded = models.acquire("model", [&] {
    return parse_mesh({std::as_bytes(std::span(source)), "", MeshKind::skinned}, missing);
  });
  check(loaded && *loaded && (*loaded)->parts.size() == 1);
  mesh.asset  = *loaded;
  auto reused = models.acquire("model", []() -> MeshResult {
    check(false);
    return {};
  });
  check(reused && *reused == mesh.asset);
  mesh.draw(
    {
      host_draw, {L"walk", 15},
       &shader
  },
    [&](session::VertexStream v, TextureEntry const* texture) {
    check(v.count == 1 && v.format == 3 && !texture);
    ++count;
  }
  );
  check(count == 2);
}

auto elfreina_compatibility() -> void {
  auto       src   = fixture();
  auto const first = src.find("1:0:0:0");
  src.replace(first, src.find('\n', first) - first, "1,0,0,0 0 1 0 0 0:0:1:0 0,0,0,1,");
  src.replace(src.find("1,0.75"), 6, "1,0.25");
  src.replace(src.find(" 2,1 "), 5, " 2,0 ");
  src.insert(src.rfind(" } } } }") + 2, R"( AnimationPart { NodeName="a" } )");
  src.replace(src.find("a.png"), 5, "é.png");
  for (auto pos = src.find(R"("a")"); pos != std::string::npos; pos = src.find(R"("a")", pos + 1))
    src.replace(pos, 3, R"("日本")");
  auto const previous = engine::text::script_codepage();
  for (auto page: {"cp932", "cp936"}) {
    engine::text::set_script_codepage(page);
    auto const mesh = engine::mesh::parse_elfreina(src);
    check(mesh && mesh->bones[0].name == L"日本" && mesh->materials[1].texture == L"é.png");
    auto const& vertices = mesh->parts[0].vertices;
    check(vertices[1].weights[0].weight == .25f && vertices[1].weights[1].weight == .25f);
    check(ranges::all_of(vertices[2].weights, [](auto w) { return w.weight == 0; }));
    check(mesh->animations.at(L"walk").tracks[0].times.empty());
    auto const pose = mesh->matrices({L"walk", 5});
    check(pose && pose->front() == engine::math::identity());
  }
  engine::text::set_script_codepage(
    previous == engine::text::CodepagePreference::cp936   ? "cp936"
    : previous == engine::text::CodepagePreference::cp932 ? "cp932"
                                                          : "auto"
  );
}

void mesh_cases() {
  elfreina_compatibility();
  using namespace engine::mesh;
  auto raw    = fixture();
  auto parsed = parse_elfreina(raw);
  check(parse_elfreina(std::as_bytes(std::span(raw))).has_value());
  if (!parsed) std::println("parse failed at {}", parsed.error().line);
  check(parsed.has_value());
  auto& m = *parsed;
  check(m.materials.size() == 2 && m.materials[1].texture == L"a.png" && m.parts[0].material == 1);
  auto& v = m.parts[0].vertices;
  auto& w = v[0].weights;
  check(w[0].bone == 4 && w[3].bone == 1 && std::abs(w[0].weight - 5.f / 14) < 1e-6f);
  check(v[1].weights[0].weight == 0.25f && v[1].weights[1].weight == 0.75f && m.parts[0].depth_bone == 0);
  auto& a = m.animations.at(L"walk");
  check(a.time(15) == 500 && a.time(-2) == 0);
  auto pose = m.matrices({L"walk", 15});
  check(pose && pose->size() == 5);
  check((*pose)[0].m[0][0] == 2 && (*pose)[0].m[3][0] == 5 && (*pose)[1].m[3][1] == 4);
  auto bone = m.bone_matrix(
    {
      L"walk", 15
  },
    L"b",
    {.position = {1, 0, 0}}
  );
  check(bone && bone->m[3][0] == 6 && bone->m[3][1] == 4);
  a.loop = false;
  check(a.time(15) == 1000 && a.time(std::numeric_limits<double>::infinity()) == 0);
  a.fps = 0;
  check(!a.time(15));
  a.fps = -1;
  check(!a.time(15));
  a.fps      = 10;
  a.duration = 0;
  check(!a.time(15));
  a.duration              = 1000;
  a.tracks[0].rotation[0] = {};
  check(m.matrices({L"walk", 0})->front() == engine::math::identity());
  m.bones[0].parent = 1;
  check(!m.matrices({L"walk", 1}));
  m.bones[0].parent = 5;
  check(!m.matrices({L"walk", 1}));
  m.bones[0].parent = -1;
  a.tracks[0].times.clear();
  check(!m.matrices({L"walk", 1}));
  auto broken = [&](std::string_view key, std::string_view replacement) {
    auto copy = raw;
    copy.replace(copy.find(key), key.size(), replacement);
    check(!parse_elfreina(copy));
  };
  broken("TransformIndex=4", "TransformIndex=5");
  broken("3,0:1:2", "3,0:1:3");
  broken("NodeName=\"b\"", "NodeName=\"a\"");
  broken("ScaleKeys { 1:1:1 3:3:3 }", "ScaleKeys { 1:1:1 }");
  broken("1:0:0:0:0:1", "1:0");
  check(!parse_elfreina(raw.substr(0, raw.size() - 1)));
  auto bad = parse_elfreina("MeshContainer {\nBoneCount=-1\n}");
  check(!bad && bad.error().line == 2);
  {
    auto const previous = engine::text::script_codepage();
    engine::text::set_script_codepage("cp936");
    auto gbk = raw;
    gbk.replace(gbk.find("a.png"), 5, "\xd6\xd0\xce\xc4.png");
    auto const decoded = parse_elfreina(gbk);
    engine::text::set_script_codepage(
      previous == engine::text::CodepagePreference::cp936   ? "cp936"
      : previous == engine::text::CodepagePreference::cp932 ? "cp932"
                                                            : "auto"
    );
    check(decoded && decoded->materials[1].texture == L"中文.png");
  }
}

void shader_cases() {
  using namespace engine::shader;
  using engine::math::Mat4;
  using engine::math::Vec4;
  ShaderInstanceState state;
  {
    Pass typed;
    typed.cbuffer_size = 48;
    typed.constants    = {
      {.name = "key", .size = 4, .columns = 1, .type = scalar_type::int_type},
      {.name = "ids", .offset = 16, .size = 20, .columns = 1, .elements = 2, .type = scalar_type::uint_type}
    };
    state.set("key", 16777217);
    state.set("ids", std::vector<std::int32_t>{-1, 16777219});
    check(state.integer("key") && *state.integer("key") == 16777217);
    check(state.integer_array("ids") && state.integer_array("ids")->back() == 16777219);
    bytecode packed;
    state.constants(typed, packed);
    std::array<std::int32_t, 12> values{};
    auto                         target = std::as_writable_bytes(std::span{values});
    check(packed.size() <= target.size());
    ranges::copy(packed, target.begin());
    check(values[0] == 16777217 && values[4] == -1 && values[8] == 16777219);
  }
  check(!state.scalar("missing") && !state.vector("missing") && !state.matrix("missing"));
  check(!state.scalar_array("missing") && !state.matrix_array("missing") && !state.texture("missing"));
  auto id = engine::math::identity();
  state.set("x", 0.25f);
  check(state.scalar("x") && *state.scalar("x") == 0.25f);
  state.set("x", Vec4{1, 2, 3, 4});
  check(!state.scalar("x") && state.vector("x") && *state.vector("x") == Vec4{1, 2, 3, 4});
  state.set("x", id);
  check(!state.vector("x") && state.matrix("x") && *state.matrix("x") == id);
  state.set("x", std::vector<float>{1, 2});
  check(!state.matrix("x") && state.scalar_array("x") && *state.scalar_array("x") == std::vector<float>{1, 2});
  state.set("x", std::vector<Mat4>{id});
  check(!state.scalar_array("x") && state.matrix_array("x") && state.matrix_array("x")->front() == id);
  state.set("x", TextureSlot{7});
  check(!state.matrix_array("x") && state.texture("x") && state.texture("x")->index == 7);
  state.set("x", 0.5f);
  check(!state.texture("x") && state.scalar("x") && *state.scalar("x") == 0.5f);
  state.clear_parameter("x");
  check(!state.scalar("x"));
  Program program;
  program.techniques.resize(2);
  program.techniques[1].name = "main";
  check(state.select(program) == 0);
  state.technique("main");
  check(state.select(program) == 1);
  state.technique("missing");
  check(!state.select(program));
  Pass pass;
  pass.cbuffer_size = 64;
  pass.constants.push_back(
    {.name = "x", .size = 64, .rows = 4, .columns = 4, .row_major = true, .type = scalar_type::float_type}
  );
  bytecode bytes;
  state.set("x", std::vector<Mat4>{id});
  state.constants(pass, bytes);
  check(ranges::equal(bytes, std::as_bytes(std::span(&id, 1))));
  state.set("x", Vec4{1, 2, 3, 4});
  state.constants(pass, bytes);
  Vec4 got{};
  check(bytes.size() >= sizeof(got));
  ranges::copy_n(bytes.begin(), sizeof(got), std::as_writable_bytes(std::span{&got, 1}).begin());
  check(got == Vec4{1, 2, 3, 4});
  PassStack<int>   stack;
  std::vector<int> sequence;
  auto             stop  = [&](int h) { sequence.push_back(-h); };
  auto             start = [&](int h, int pass_index) { sequence.push_back(h * 10 + pass_index); };
  check(stack.empty() && !stack.end(1, stop, start));
  stack.begin(1, 2, stop, start);
  stack.begin(1, 3, stop, start);
  check(!stack.empty() && stack.end(1, stop, start));
  stack.begin(2, 1, stop, start);
  check(!stack.end(1, stop, start) && stack.end(2, stop, start) && stack.end(1, stop, start) && stack.empty());
  check(sequence == std::vector<int>{12, -1, 13, -1, 12, -1, 21, -2, 12, -1});
  ShaderRegistry    registry;
  NamedShaders<int> names;
  auto              key = ShaderRegistry::text_key(std::string(100, 'x'));
  check(key != ShaderRegistry::text_key(std::string(100, 'x') + "!"));
  int  builds{};
  auto build = [&]() -> BuildResult {
    ++builds;
    check(registry.empty());
    return program;
  };
  auto first = registry.load(key, build);
  check(first && registry.load(key, build) == first && builds == 1);
  check(!registry.load("bad", []() -> BuildResult {
    return std::unexpected("bad shader");
  }) && registry.last_error() == "bad shader");
  check(!registry.load("aborted", [&]() -> BuildResult {
    registry.clear();
    return program;
  }) && registry.empty());
  std::vector<std::jthread> pool;
  for (int i = 1; i <= 8; ++i)
    pool.emplace_back([&, i] {
      for (int j = 0; j < 50; ++j) {
        auto code = registry.load(key, [&]() -> BuildResult {
          names.set("effect", i);
          return program;
        });
        check(code && code == registry.at(key));
        check(names.publish("other", i) > 0);
        names.set("effect", i);
        check(names.get("effect") > 0);
      }
    });
  pool.clear();
  check(registry.size() == 1);
  names.erase("effect");
  check(names.get("effect") == 0);
}

using engine::script::Value;

struct RegistryHooks {
  struct State {
    std::int64_t id{};
    bool         loaded{}, starting{}, closed{};
  };

  using Ref = std::shared_ptr<State>;

  static auto id(Ref const& s) { return s->id; }

  static int type(Ref const&) { return 4; }

  static bool ended(Ref const& s) { return s->closed; }

  static void end(Ref const& s) { s->closed = true; }

  static bool loaded(Ref const& s) { return s->loaded; }

  static void publish(Ref const& s) { s->loaded = true; }

  static void wait(Ref const& s) { check(s->loaded); }

  static void starting(Ref const& s, bool start) { s->starting = start; }

  static bool initializing(Ref const& s) { return s->starting; }

  static Value result(Ref const& s) { return Value(static_cast<double>(s->id)); }

  static bool needs_cleanup(Ref const&) { return false; }

  static void defer_cleanup(Ref const&) { check(false); }
};

namespace native {
using namespace engine;
using StageInfo = stg::StageInformation<stg::Bounds>;
using Start     = stg::StageStartData<StageInfo>;
struct System;

struct SceneScript {
  explicit SceneScript(System*) {}

  std::vector<int> events;
  bool             finalized{}, started{};

  int load_script_file(std::wstring const&, int role) { return role; }

  void start_loaded_script(int) { started = true; }

  bool is_error() const { return false; }

  std::wstring load_error() const { return {}; }

  void run_frame_step() {}

  void request_event_all(int code) { events.push_back(code); }

  static void add_relative_script_manager_mutual(auto const&, auto const&) {}

  void call_script_finalize_all() { finalized = true; }

  auto is_real_value(auto const& value) -> bool { return !value.is_integer(); }

  struct Result {
    auto is_integer() const noexcept -> bool { return true; }

    auto as_int() const noexcept -> std::int64_t { return -1; }

    double as_real() const noexcept { return -1.0; }
  };

  Result get_result_value() const { return {}; }

  bool has_closing_scripts() const { return false; }
};

struct StagePort {
  explicit StagePort(System* parent): script(std::make_unique<SceneScript>(parent)), owner(parent) {}

  std::shared_ptr<SceneScript> script;

  auto get_script_manager_r() { return script; }

  int captures{};

  void render_to_transition_texture() { ++captures; }

  System*                    owner{};
  std::shared_ptr<StageInfo> info;

  auto get_stage_information() { return info; }

  void initialize_state(std::shared_ptr<Start> const& stage) { info = stage->get_stage_information(); }
};

struct PackagePort {
  explicit PackagePort(System* parent): owner(parent) {}

  std::shared_ptr<SceneScript> get_script_manager() { return {}; }

  System*                                             owner{};
  std::shared_ptr<stg::PackageInformation<StageInfo>> info;

  auto get_package_information() { return info; }

  void initialize_state() {
    info = std::make_unique<stg::PackageInformation<StageInfo>>();
    info->initialize_stage_data();
  }
};

struct ScenePort {
  explicit ScenePort(System* parent): owner(parent) {}

  System* owner{};
  void    start_scene();
};

struct System: stg::SystemController<System, StagePort, PackagePort, ScenePort, ScenePort, StageInfo> {
  using SystemController::start_stg_scene;

  void start_stg_scene(std::shared_ptr<Start> const& stage) { enter(stage); }

  auto create_replay_information() {
    return record_replay([] { return stg::ReplayDate{}; });
  }

  std::vector<stg::Scene> transitions;
};

void ScenePort::start_scene() { owner->transitions.push_back(owner->get_system_information()->scene); }

void scenes() {
  System host;
  host.initialize_state(std::make_unique<stg::SystemInformation>());
  auto                system = host.get_system_information();
  stg::ScriptMetadata data{};
  data.path    = "test/main.dnh";
  data.archive = "main.dat";
  data.type    = stg::ScriptType::stage;
  system->set_main_script_information(std::make_unique<stg::ScriptInformation>(data));
  data.path                                            = "test/player.dnh";
  data.id                                              = "ship";
  data.type                                            = stg::ScriptType::player;
  data.archive                                         = "player.dat";
  std::shared_ptr<stg::ScriptInformation const> player = std::make_unique<stg::ScriptInformation>(data);
  std::vector<std::string>                      mounts;
  auto                                          mount = [&](auto const& name) { mounts.emplace_back(name); };
  stg::ReplayInformation                        invalid;
  host.launch_scene(player, &invalid, mount);
  check(system->is_error() && !host.get_stage_controller());
  system->clear_retry_flag();
  mounts.clear();
  host.launch_scene(player, {}, mount);
  check(mounts == std::vector<std::string>{"main.dat", "player.dat"});
  check(host.get_stage_controller() && system->scene == stg::Scene::stage);
  auto info = host.get_stage_controller()->get_stage_information();
  stg::ExtensionController<System, SceneScript, stg::game::stage_event> pause{&host, stg::Extension::pause};
  pause.start_scene();
  auto current = pause.get_script_manager();
  auto stage   = host.stage_owner();
  check(info->paused && current && current->started && stage->captures == 1);
  bool reset{};
  pause.tick([&] { reset = true; });
  check(reset && !info->paused && current->finalized && !pause.get_script_manager());
  check(stage->script->events == std::vector<int>{16, 17});
  for (auto profile: {script::DialectProfile::ph3sx_default(), script::DialectProfile::zlabel_default()}) {
    stg::game::Services services;
    services.client.dialect = profile;
    stg::game::SessionScope scope{services};
    stage->script->events.clear();
    pause.start_scene();
    check(info->paused && stage->script->events == std::vector<int>{18});
    pause.tick([] {});
    check(!info->paused && stage->script->events == std::vector<int>{18, 19});
  }
  stg::PackageController<System, SceneScript, stg::PackageInformation<StageInfo>> package(&host);
  package.initialize(0, [](auto const& path) { check(path == "test/main.dnh"); }, [] { return 123; });
  check(package.get_script_manager()->started && package.get_package_information()->get_package_start_time() == 123);
  info->set_score(234);
  info->set_replay_data(std::make_unique<stg::ReplayInformation::StageData>());
  host.trans_stg_end_scene();
  auto replay = system->get_active_replay_information();
  check(
    system->scene == stg::Scene::end
    && replay
    && replay->get_total_score() == 234
    && replay->get_stage_data(0) == info->get_replay_data()
  );
  host.trans_replay_save_scene();
  check(system->scene == stg::Scene::save && (host.transitions == std::vector{stg::Scene::stage, stg::Scene::end}));
}
struct Manager;

struct Sprite: script::DxObjectState {
  void* host{};

  void set_object_manager(void* owner) { host = owner; }
};

using Pool = runtime::DxObjectManager<std::shared_ptr<Sprite>, runtime::TextureRef, fixture_dx::Effect>;

struct Base: runtime::ScriptClientBase {
  using ScriptClientBase::extend_path;
  using ScriptClientBase::report_compile_error;
  using ScriptClientBase::report_machine_error;

  struct World {
    void delete_object_by_script_id(std::int64_t) {}
  };

  World* get_object_manager() { return nullptr; }
};

using Client = runtime::ManagedClient<Base, Manager>;

struct Manager: runtime::ScriptManagerCore<Client, Manager> {
  explicit Manager(runtime::VfsHost* files = nullptr): ScriptManagerCore({.files = files}) {}

  void competing_claim(std::shared_ptr<Client> const& script) {
    auto id     = script->get_script_id();
    auto ticket = registry_.enqueue(script, L"worker");
    check(registry_.claim(id) == L"worker");
    registry_.cancel_pending(script, ticket);
    check(!script->is_load() && get_script(id) == script);
    check(!registry_.await_load(id, true, [](auto&&, auto&&) { check(false); }));
    check(load_error() == L"Circular script load");
    registry_.set_error({});
    registry_.publish(script, false);
  }

  void record_error(std::wstring error) { registry_.set_error(std::move(error)); }

  bool is_error() { return registry_.failed(); }

  std::shared_ptr<Client> make_script(int) {
    auto client = std::make_unique<Client>();
    client->set_script_manager(this);
    return client;
  }
};

void review() {
  Base client;
  check(client.Func_RtoS(L"0", 4.5) == L"5");
  check(client.Func_RtoS(L"0", -0.5) == L"-1");
  check(client.Func_RtoS(L"0.00", 1.125) == L"1.13");
  check(client.Func_RtoS(L"0.00", 1.375) == L"1.38");
  check(client.Func_RtoS(L"000.0", -1.25) == L"-1.3");
  check(client.Func_RtoS(L"0.000", 0.0625) == L"0.063");
  check(client.Func_RtoS(L"0.00", std::nextafter(0.125, 0.0)) == L"0.12");
  check(client.Func_RtoS(L"0.00", std::nextafter(0.125, 1.0)) == L"0.13");
  check(client.Func_RtoS(L"0.00", 0.0) == L"0.00");
  check(client.Func_RtoS(L"0..00", 1.0) == L"error format");
  client.report_compile_error();
  client.report_machine_error();
  check(!client.is_error() && client.extend_path(L"./a") == L"./a");
  auto flag    = client.create_boolean_value(true);
  auto text    = client.create_string_value(std::string("abc"));
  auto wide    = client.create_string_value(std::wstring(L"xyz"));
  auto real    = client.create_real_value(3.25);
  auto numbers = client.create_real_array_value(std::array{3.0, 4.0});
  check(
    client.is_boolean_value(flag)
    && client.is_string_value(text)
    && client.is_string_value(wide)
    && client.is_real_value(real)
    && client.is_real_array_value(numbers)
  );
  std::vector<std::string>         names{"A", "B"};
  std::vector<std::wstring>        unicode{L"a"};
  std::vector<script::ScriptValue> values{real};
  check(client.create_string_array_value(names).length_as_array() == 2);
  check(client.create_string_array_value(unicode).length_as_array() == 1);
  check(client.create_value_array_value(values).length_as_array() == 1);
  client.add_argument_value(real);
  check(client.Func_GetScriptArgument(0).as_real() == 3.25);
  check(!client.Func_GetScriptArgument(std::numeric_limits<double>::infinity()).has_data() && client.is_error());
  check(client.Func_GetScriptArgumentCount() == 1);

  struct Rect {
    int left{}, top{}, right{}, bottom{}, padding{77};
  };

  stg::StageInformation<Rect> stage;
  stage.set_shot_auto_delete_clip({-1, 2, 3, 4});
  auto area = stage.get_shot_auto_delete_clip();
  check(area.left == -1 && area.bottom == 4 && stage.get_stg_frame_rect().padding == 77);
  stg::ReplayInformationManager records;
  check(!records.get_information(-1) && records.get_index_list().empty());
  check(!platform::path_before("Boss", "boss") && !platform::path_before("boss", "Boss"));
  runtime::VfsHost files;
  Manager          owner(&files);
  static_assert(std::same_as<decltype(owner.get_main_thread_id()), std::uint64_t>);
  owner.competing_claim(owner.make_script(0));
  std::atomic<bool> started{}, release{};
  int               key{};
  files.subscribe(&key);
  check(files.post(&key, Callback<void()>([&] {
    started.store(true);
    started.notify_one();
    release.wait(false);
  })));
  started.wait(false);
  auto pending = owner.make_script(0);
  auto id      = owner.load_script_in_thread(L"cancel", pending);
  check(id >= 0 && !pending->is_load());
  std::jthread waiter([&] { check(!owner.await_script(id)); });
  files.unsubscribe(&owner);
  std::jthread wake([&] {
    release.store(true);
    release.notify_all();
  });
  owner.start_loaded_script(id);
  files.wait();
  waiter.join();
  check(pending->is_load() && !owner.get_script(id));
  check(!owner.await_script(-1));
  files.shutdown();
  jobs::JobSystem pool;
  check(pool.start({1}).has_value());
  vfs::FileSystem  fs;
  content::Catalog catalog;
  for (int i = 0; i != 8; ++i) {
    runtime::VfsHost vfs;
    vfs.subscribe(&key);
    std::atomic<bool> entered{}, go{};
    check(vfs.post(&key, Callback<void()>([&] {
      entered.store(true);
      entered.notify_all();
      go.wait(false);
    })));
    entered.wait(false);
    std::jthread drain{[&] { vfs.wait(); }};
    std::jthread bind([&] { vfs.bind(pool, fs, &catalog); });
    std::jthread close([&] { vfs.shutdown(); });
    while (!vfs.closed()) std::this_thread::yield();
    go.store(true);
    go.notify_one();
    bind.join();
    close.join();
    drain.join();
    check(vfs.idle() && !vfs.post(&key, Callback<void()>([] {})));
  }
  pool.stop();
}

void run() {
  struct Key {
    int state{};

    int get_key_code() const { return 55; }

    void set_key_state(int input) { state = input; }
  };

  struct Input {
    Key key;

    int get_virtual_key_state(int) { return key.state; }

    Key* get_virtual_key(int id) { return id == 3 ? &key : nullptr; }
  } input;

  stg::ReplayKeys<Input> keys(&input);
  keys.add_target(3);
  check(keys.is_target_key_code(55) && !keys.is_target_key_code(11));
  input.key.state = 1;
  keys.update_state_for_frame();
  record::RecordBuffer buffer;
  keys.write_record(buffer);
  stg::ReplayKeys<Input> playback(&input);
  playback.add_target(3);
  check(playback.read_record(buffer));
  playback.set_manage_state(playback.STATE_REPLAY);
  input.key.state = 0;
  playback.update_state_for_frame();
  check(input.key.state == 1);
  Pool objects(8);
  check(objects.shot_type(-1) == -1 && !objects.get_object(-1));
  check(objects.insert(&objects, {}, false) == -1);
  Sprite negative;
  objects.recycle(&negative);

  std::shared_ptr<Sprite> old   = std::make_unique<Sprite>();
  auto                    first = objects.insert(&objects, old, true);
  check(first >= 0 && objects.get_object(first) == old && old->host == &objects);
  objects.erase_object(first, [](auto, auto&) {});
  check(!objects.is_existing_object(first) && !objects.get_object(-1));
  objects.recycle(old.get());
  std::shared_ptr<Sprite> replacement = std::make_unique<Sprite>();
  auto                    second      = objects.insert(&objects, replacement, false);
  objects.recycle(old.get());
  check(objects.get_object(second) == replacement);
  objects.disconnect();
  check(!replacement->host);
  using Stage = stg::StageInformation<stg::Bounds>;
  stg::PackageInformation<Stage> package;
  package.initialize_stage_data();
  auto stage  = package.get_next_stage_data()->get_stage_information();
  auto player = std::make_unique<stg::PlayerInformation>();
  player->set_life(7);
  stage->set_player_object_information(std::move(player));
  stage->set_score(std::numeric_limits<std::int64_t>::max());
  stage->add_score(1);
  check(stage->get_score() == std::numeric_limits<std::int64_t>::min());
  package.finish_current_stage();
  check(
    package.get_stage_data_list().size() == 1 && package.get_next_stage_data()->get_prev_stage_information() == stage
  );
  check(package.get_next_stage_data()->get_prev_player_information()->get_life() == 7);
  stg::SystemInformation system;
  check(!system.is_package_mode());
  system.set_retry();
  system.clear_retry_flag();
  check(!system.is_retry());
  script::TypeRegistry types;
  auto*                type = types.get_array_type(types.get_real_type());
  script::ScriptValue  other;
  {
    auto data = script::ScriptValue::numbers(type, std::array{5., 6.});
    other     = std::move(data);
    check(other.length_as_array() == 2);
  }
  auto copy = other;
  check(other.index_as_array(0).as_real() == 5. && copy.index_as_array(1).as_real() == 6.);
  Manager manager;
  static_assert(Client::bindings.size() == 13);
  auto client = manager.make_script(1);
  check(!client->request_event(1).has_data());
  check(
    client->set_source(std::string("@Initialize{SetScriptResult(GetOwnScriptID());}")) && client->compile_source_unit()
  );
  check(
    client->run_script("Initialize")
    && client->get_result_value().as_real() == static_cast<double>(client->get_script_id())
  );
  check(manager.load_script_in_thread(L"", client) == -1 && manager.is_error());
}
}  // namespace native

void clients() {
  using Group = engine::script::ScriptGroup<RegistryHooks::Ref, Value, RegistryHooks>;
  std::atomic<std::int64_t> ids{};
  Group                     root(&ids);
  auto                      attach = [](Group& group) {
    auto&              t = group.table();
    RegistryHooks::Ref ref(std::make_unique<RegistryHooks::State>(t.issue()));
    t.enqueue(ref, L"child");
    t.start(ref->id, true, [&](std::wstring path, auto const& s) {
      check(path == L"child");
      t.publish(s, true);
    }, [](auto const& s) { return s->starting; });
    group.work(-1, [](auto const&, bool ending, std::string_view name) {
      check(!ending && name == "MainLoop");
      return true;
    });
    return ref->id;
  };
  auto                      first  = attach(root);
  auto                      second = attach(root);
  std::vector<std::int64_t> calls;
  auto                      send = [&](auto const& ref) {
    calls.push_back(ref->id);
    return true;
  };
  {
    Group peer(&ids);
    Group::mutual(root, peer);
    auto third = attach(peer);
    check(!root.get_script(third, true, false) && root.get_script(third, false, true)->id == third);
    check(root.get_script_result(third, false, true).real() == static_cast<double>(third));
    peer.pause(true);
    root.broadcast(send);
    check(calls == std::vector{first, second});
    peer.pause(false);
    calls.clear();
    peer.broadcast([&](auto const& ref) {
      if (ref->id == first) root.table().close(second, true);
      return send(ref);
    });
    check(calls == std::vector{third, first});
    root.work(-1, [&](auto const& s, bool ending, std::string_view name) {
      check(ending == (s->id == second) && name == (ending ? "Finalize" : "MainLoop"));
      return true;
    });
    check(root.table().result(second).real() == static_cast<double>(second));
    check(peer.get_script_result(second, false, true).kind() == engine::script::Kind::empty);
  }
  calls.clear();
  root.broadcast(send);
  check(calls == std::vector{first});
  root.detach();
  root.broadcast(send);
  check(calls.size() == 1);
}

void runtimes() {
  using namespace engine::runtime;
  TaskQueue<int, int> tasks;
  check(tasks.create(1, 3) && tasks.create(2, 1) && !tasks.create(1, 1));
  check(tasks.add(1) == 0 && tasks.add(2) == 1 && !tasks.add(1));
  check(tasks.enqueue({1, 2}, 2) && tasks.enqueue({1, 0}, 1) && tasks.enqueue({2, 0}, 4) && !tasks.enqueue({2, 1}, 5));
  std::vector<int> calls;
  int              ticks{};
  tasks.run(1, [&](int fn) {
    calls.push_back(fn);
    if (fn == 1) {
      tasks.remove([](int i) { return i == 2; }, std::equal_to{});
      check(tasks.enqueue({1, 0}, 3));
    }
  }, [&](int) { ++ticks; });
  check(calls == std::vector{1, 3} && ticks == 3 && tasks.size() == 1);
  tasks.run(2, [&](int fn) {
    check(fn == 4);
    tasks.clear(true);
  }, [](int) { check(false); });
  check(!tasks.contains(2) && tasks.size() == 0);
  FrameStats stats;
  stats.sample({}, true, true, 1);
  stats.sample(FrameStats::Time{chrono::milliseconds{500}}, false, false, 1);
  stats.sample(FrameStats::Time{chrono::seconds{1}}, true, true, 1);
  check(stats.work_fps == 2 && stats.render_fps == 1);
  FrameControl control;
  control.rate     = 1;
  control.critical = false;
  control.advance_fixed();
  check(control.skip());
  control.advance_fixed();
  check(!control.skip());
  control.fast = true;
  for (int i = 0; i < 11; ++i) {
    control.advance_fixed();
    check(control.skip() == (i < 10));
  }
  control.advance_auto(chrono::nanoseconds{100}, chrono::nanoseconds{0});
  check(control.automatic == 0);
  control.advance_auto(chrono::nanoseconds{100}, chrono::nanoseconds{30});
  check(control.automatic == 3);
  SlowObservers<int> obs;
  obs.add(20);
  obs.add(0);
  auto fps = [](int v) -> std::optional<int> {
    if (v) return v;
    return {};
  };
  check(obs.limit(60, fps) == 20);
  obs.remove([](int v) { return v == 20; });
  check(obs.limit(60, fps) == 60);
  // Frozen 9178663 MinGW sequence, first and last 1000 steps of 10000.
  auto bytes =
    engine::vfs::read_file_bytes(engine::io::utf8_path((fs::path(__FILE__).parent_path() / "mt19937.bin").native()));
  using Row = std::array<std::uint64_t, 7>;
  check(bytes && bytes->size() == 2000 * sizeof(Row));
  {
    using engine::presentation::GameMode;
    using engine::script::DetectedEngine;
    for (auto mode: {GameMode::ph3, GameMode::woo, GameMode::ph3sx}) {
      ScriptRandom stream{314159u};
      stream.set_mode(engine::script::resolve_dialect(mode, DetectedEngine::ph3).semantics.rng);
      if (mode != GameMode::woo) check(stream.seed_rng() == 314159);
      check(stream.get_real(4, 4) == 4);
      if (mode == GameMode::ph3) {
        std::mt19937 mt{314159u};
        for (int i{}; i < 32; ++i) check(stream.get_int() == static_cast<int>(mt() >> 1));
        check(stream.get_real() == mt() * (1. / 4294967295.));
        for (int i{}; i < 4; ++i) {
          check(stream.get_int(-33, 87) == static_cast<int>(mt() * (120. / 4294967295.) - 33));
          check(stream.get_int64(0, 1000) == static_cast<std::int64_t>(mt() * (1000. / 4294967295.)));
        }
      } else if (mode == GameMode::woo) {
        Random expected{314159u};
        check(expected.real(4, 4) == 4);
        for (int i{}; i < 4; ++i) {
          check(stream.get_real(1, 2) == expected.real(1, 2));
          check(stream.get_int(-33, 87) == expected.integer(-33, 87));
        }
      } else {
        constexpr std::array<std::uint64_t, 4> expected{
          0x3fe29c0696ff65a7ULL, 0x3fee9a6ae47473b4ULL, 0x3fdca24a25b05afdULL, 0x3fd2635a6c701fe4ULL
        };
        for (auto bits: expected) check(std::bit_cast<std::uint64_t>(stream.get_real(0, 1)) == bits);
      }
    }
    using engine::script::RngMode;
    ScriptRandom live{0xf543f6aau}, playback;
    check(engine::stg::stage_rng(RngMode::ph3_mt_u32, RngMode::woo_std_uniform, false) == RngMode::ph3_mt_u32);
    live.set_mode(engine::stg::stage_rng(RngMode::ph3_mt_u32, {}, false));
    playback.set_mode(engine::stg::stage_rng(RngMode::woo_std_uniform, RngMode::ph3_mt_u32, true));
    playback.initialize_state(0xf543f6aau);
    for (int i{}; i < 100; ++i) {
      check(live.get_real() == playback.get_real());
      check(live.get_int(-40, 40) == playback.get_int(-40, 40));
    }
    check(
      engine::stg::stage_rng(RngMode::ph3sx_xoshiro256ss, RngMode::ph3_mt_u32, true) == RngMode::ph3sx_xoshiro256ss
    );
    ScriptRandom replay{5489u};
    replay.use_ph3_real(true);
    check(replay.get_real(7, 7) == 7);
    constexpr double scale{1.0 / 4294967295.0};
    check(replay.get_real(1, 0) == 3499211612u * scale);
    check(replay.get_real(-1, 1) == 581869302u * scale * 2 - 1);
    replay.initialize_state(5489u);
    check(replay.get_real(0, 1) == 3499211612u * scale);
    replay.use_ph3_real(false);
    replay.initialize_state(5489u);
    Random reference{5489u};
    check(replay.get_real(0, 1) == reference.real(0, 1));
  }
  {
    static std::vector<std::uint32_t> words;
    words.clear();
    Random           observed{5489u};
    auto             trace = [](std::uint32_t word) { words.push_back(word); };
    constexpr double limit = std::numeric_limits<double>::max();
    check(observed.ph3_real(0, std::numeric_limits<double>::infinity(), trace) == 0);
    check(observed.ph3_real(std::numeric_limits<double>::quiet_NaN(), 0, trace) == 0);
    check(observed.ph3_real(-7, -7, trace) == -7 && words.empty());
    check(std::isfinite(observed.ph3_real(-limit, limit, trace)));
    check(words == std::vector<std::uint32_t>{3499211612u});
  }
  Random      rng(12345);
  std::size_t offset{};
  for (int i = 0; i < 10000; ++i) {
    Row actual{
      static_cast<std::uint64_t>(rng.integer()),
      std::bit_cast<std::uint64_t>(rng.real(-5, 100)),
      static_cast<std::uint64_t>(rng.integer64()),
      std::bit_cast<std::uint64_t>(rng.real()),
      static_cast<std::uint64_t>(rng.integer(-340, 150)),
      static_cast<std::uint64_t>(rng.integer64(-2000, 4000)),
      static_cast<std::uint64_t>(i % 997 ? rng.seed() : rng.reseed())
    };
    if (i < 1000 || i >= 9000) {
      Row expected{};
      check(offset + sizeof(Row) <= bytes->size());
      ranges::copy(std::span{*bytes}.subspan(offset, sizeof(Row)), std::as_writable_bytes(std::span{expected}).begin());
      offset += sizeof(Row);
      check(actual == expected);
    }
  }
}

void rendering() {
  using namespace engine::session;
  Matrices m;
  m.set_size(1);
  check(m.palette(engine::math::identity()).size() == 1);
  auto skin = []<std::size_t N>() {
    SkinBuffer<N> b;
    b.resize(1);
    b.position(0, {2, 3, 4});
    b.blend(0, {0, 5, .25f});
    b.blend(0, {N - 1, 6, 0});
    SkinBatch result;
    b.expand(result);
    result.indices = {0};
    check(result.valid() && b.center().x == 1.5f && b.vertex(-1) == nullptr);
    auto& v = result.vertices[0];
    check(v.indices.x == 5 && v.weights.x == .25f);
    check((N == 2 ? v.weights.y : v.weights.w) == .75f && (N == 2 ? v.indices.y : v.indices.w) == 6);
    result.indices.push_back(1);
    check(!result.valid());
  };
  skin.operator()<2>();
  skin.operator()<4>();
  RenderQueue<int> q;
  q.add(1, true);
  q.add(2, false);
  q.add(3, true);
  std::vector<int> seq;
  q.render([&](bool x) { seq.push_back(x ? 10 : 20); }, [](int) {}, std::identity{}, [&](int i) { seq.push_back(i); });
  check(seq == std::vector{10, 2, 20, 3, 1});
  Fade fade;
  fade.start(2);
  check(fade.step() == 127 && fade.step() == 0 && fade.ended());
  fade.start(0, FadeDirection::in);
  check(fade.ended() && fade.alpha() == 255);
  check(hsv(0xff000000, {120, 255, 255}) == 0xff00ff00);
  check(fade_color(0xffffffff, {.5}) == 0x7f7f7f7f);
  std::array<engine::math::Vec2, 3> poly{
    {{0, 0}, {4, 0}, {0, 4}}
  };
  check(inside({1, 1}, poly) && !inside({3, 3}, poly));
  Triangle tri{
    {{0, 0, 0}, {0, 1, 0}, {1, 0, 0}}
  };
  check(crossing(
          {
            {.25f, .25f, -1},
            {.25f, .25f,  1}
  },
          tri
  )
          .has_value());
  check(transform_point({1, 2, 3, 1}, engine::math::identity()).z == 3);
}

namespace coordination {
using namespace engine;

struct Stage: stg::StageState {
  int seed{};

  Stage* get_mersenne_twister() { return this; }

  void initialize_state(int value) { seed = value; }

  void set_mersenne_twister_seed(int value) { seed = value; }

  int seed_rng() { return seed = 111; }

  bool is_replay() const { return replay; }

  void set_item_object_priority(int value) { items = value; }

  void set_shot_object_priority(int value) { shots = value; }

  std::int64_t get_score() const { return score; }

  void add_score(std::int64_t n) { score += n; }

  void record(auto& data) { data.score = score; }

  auto restore(auto& data) { return score = data.score; }
};

struct Data {
  int          seed{}, *payload{};
  std::int64_t score{};

  void set_rand_seed(int n) { seed = n; }

  int get_rand_seed() const { return seed; }

  int* get_replay_key_record() const { return payload; }
};

struct Keys {
  enum { STATE_REPLAY = 1, STATE_RECORD = 2 };

  int              mode{};
  std::vector<int> targets;

  void set_manage_state(int value) { mode = value; }

  void add_target(int key) { targets.emplace_back(key); }

  bool read_record(int v) const { return v == 1; }
};

struct Package {
  bool ended{};
  int  finished{};

  void set_end() { ended = true; }

  bool is_end() const { return ended; }

  void finish_current_stage() { ++finished; }
};

struct Controller {
  Stage*   stage{};
  Package* package{};
  int      calls{};

  auto get_stage_information() { return stage; }

  auto get_package_information() { return package; }

  auto get_stage_controller() { return this; }

  auto get_player_object() { return this; }

  void run_frame_step() { ++calls; }

  void close_scene() { ++calls; }

  void render_to_transition_texture() { ++calls; }
};

struct System: stg::SystemState {
  bool is_package_mode() const { return true; }

  void set_stg_end() { ended = true; }
};

struct Script {
  std::vector<Script*>* running{};
  int                   calls{};

  bool is_event_exists(std::string_view) const { return true; }

  bool run_script(std::string_view) {
    ++calls;
    if (running) running->clear();
    return true;
  }

  auto error_message_text() const { return L"unexpected failure"; }
};

void run() {
  stg::game::StgStageScript   stage_host(nullptr);
  stg::game::StgPackageScript package_host(nullptr);
  stage_host.Func_AddScore(4);
  package_host.Func_ClosePackage();
  check(!stage_host.player_for_leaf());
  check(!stage_host.Func_GetEnemyIntersectionPosition({0., 0., 1}).has_data());
  stage_host.Func_SetShotRenderPriorityI(-1);
  check(!stage_host.valid_priority(-1) && !stage_host.valid_priority(101) && stage_host.Func_GetScore() == 0);
  Stage      stage;
  Package    package;
  Controller controller{&stage, &package};
  check(stg::game::bounded_increment({0, std::numeric_limits<double>::infinity()}) == 0);
  check(stg::game::bounded_increment({std::numeric_limits<std::int64_t>::max() - 1, 8}) == 1);
  check(
    stg::game::target_distance(
      {std::numeric_limits<int>::min(), std::numeric_limits<int>::min()},
      {std::numeric_limits<int>::max(), std::numeric_limits<int>::max()}
    )
    == std::numeric_limits<std::int64_t>::max()
  );
  package.ended = false;

  Keys keys;
  stg::configure_keys(keys, true, std::array{256, 512});
  check(
    keys.mode == Keys::STATE_REPLAY && keys.targets == std::vector<int>{0, 1, 2, 3, 6, 7, 8, 9, 10, 4, 5, 256, 512}
  );
  Data record;
  int  saved{}, restored{};
  auto prepare = [&] {
    return stg::prepare_replay(stage, record, keys, 12345, [&] { ++saved; }, [&](auto) { ++restored; });
  };
  stage.score = 42;
  check(prepare() && record.seed == 12345 && saved == 1);
  stage.replay = true;
  stage.score  = 0;
  check(!prepare() && restored == 0);
  int payload{};
  record.payload = &payload;
  check(!prepare() && restored == 0);
  payload = 1;
  check(prepare() && saved == 1 && restored == 1 && stage.score == 42);
  check(stg::requested_areas({}).empty());

  System system;
  system.enter_stage([] {});
  stage.ended         = true;
  auto*       current = &controller;
  Controller* none{};
  auto        dispatch = [&] {
    stg::control_scene(system, current, current, none, none, [] { check(false); }, [](auto&) { return false; });
  };
  dispatch();
  check(system.scene == stg::Scene::package && stage.result == stg::Result::cleared && package.finished == 1);
  system.enter_save([] {});
  dispatch();
  check(system.scene == stg::Scene::save);

  std::vector<Script*> running;
  Script               first{&running}, removed;
  running = {&first, &removed};
  stg::finalize_scripts(running, [](auto) { check(false); });
  check(running.empty() && first.calls == 1 && removed.calls == 0);
}
}  // namespace coordination
}  // namespace

auto dx_extensions() -> void {
  namespace dx = engine::dx;
  namespace m  = engine::math;
  engine::runtime::GraphicsHost host{{}};
  engine::session::Camera3D     camera{};
  engine::runtime::InputHost    input{};
  check(input.initialize(false));
  engine::runtime::TextureCatalog textures;
  dx::Device                      device{};
  device.client.dialect = engine::script::DialectProfile::zlabel_default();
  device.services       = {.textures = &textures, .graphics = &host, .input = &input, .camera = &camera};
  dx::configure_device(device);
  dx::DxScript api{device};
  api.set_max_object(64);
  input.keys[255] = 1;
  input.update();
  check(input.key(255) == 2);
  input.pads_state.back().back() = 1;
  input.reset_pads();
  check(input.pads_state.back().back() == 0);
  check(camera.sx);
  camera.reset();
  check(camera.sx);
  auto const identity{m::identity()};
  check(camera.world_to_screen({2, 3, 0}, {640, 480}, identity, identity, true) == m::Vec2{2, 3});
  check(camera.world_to_screen({0, 0, 0}, {640, 480}, identity, identity) == m::Vec2{320, 240});

  auto const base{api.Obj_Create()};
  check(!api.object_table().renderable(base));
  auto const text{api.Func_ObjText_Create()};
  auto&      label{static_cast<dx::Text&>(*api.get_object_pointer(text))};
  check(api.Func_Obj_GetType(text) == 13);
  for (auto family: {"", "Arial", "Latin_12-X y", "黑体", "中文"}) {
    label.text_.set_font_type(family);
    check(label.text_.options.font.charset == 1);
  }
  for (auto family: {"ＭＳ ゴシック", "メイリオ", "游明朝", "あいう"}) {
    label.text_.set_font_type(family);
    check(label.text_.options.font.charset == 128);
  }
  label.b_change_ = false;
  api.ObjText_SetFixedWidth(text, 18);
  check(label.b_change_ && label.text_.get_fixed_width() == 18);
  api.ObjText_SetVerticalAlignment(text, api.ALIGNMENT_BOTTOM);
  api.Func_ObjText_SetHorizontalAlignment({text, 2});
  check(label.text_.options.vertical == engine::text::Align::bottom);
  check(label.text_.options.horizontal == engine::text::Align::center);
  api.ObjText_SetVertexColor(text, 0x80112233);
  check(api.ObjRender_GetColorHex(text) == 0x112233 && api.ObjRender_GetAlpha(text) == 128);
  api.Func_ObjText_SetVertexColor({text, 300, -1, 256, 7});
  check(label.render_tint == 0xff00ff07u);
  auto const mesh{api.Func_ObjMesh_Create()};
  api.ObjMesh_SetColor(mesh, 0x123456);
  check(api.ObjRender_GetColorHex(mesh) == 0x123456);
  api.ObjRender_SetRelativeObject(text, mesh);
  check(label.id_relative_ == mesh);
  auto& table{api.object_table()};
  api.Func_SetFogParam(3, 47, 1, 2, 3);
  check(
    table.is_fog_enable()
    && table.get_fog_start() == 3
    && table.get_fog_end() == 47
    && table.get_fog_color() == 0x00010203u
  );
  api.SetFogParam(3, 47, 0x80010203);
  check(table.get_fog_color() == 0x80010203u);
  api.Func_SetFogEnable(false);
  check(!table.is_fog_enable());
  api.Func_SetFogEnable(true);
  check(table.is_fog_enable() && table.get_fog_start() == 0 && table.get_fog_end() == 0 && table.get_fog_color() == 0u);
  api.Func_Obj_SetRenderPriority({mesh, std::numeric_limits<double>::quiet_NaN()});
  check(api.Func_Obj_GetRenderPriorityI(mesh) == 0);
  api.Func_Obj_SetRenderPriority({mesh, .259});
  check(api.Func_Obj_GetRenderPriorityI(mesh) == 25);
  api.Func_Obj_SetRenderPriorityI({mesh, 12.9});
  check(api.Func_Obj_GetRenderPriorityI(mesh) == 12);
  api.Func_ObjRender_SetPosition(text, .25, .5, 4);
  api.Func_ObjRender_SetPosition(mesh, .25, .5, 10);
  check(api.GetObjectDistanceSq(text, mesh) == 36);
  auto const peer = api.Func_ObjMesh_Create();
  api.Func_ObjRender_SetPosition(mesh, 1., 0., 0.);
  api.Func_ObjRender_SetPosition(peer, 0., 1., 0.);
  check(api.GetObjectDeltaAngle(mesh, peer) == 90.);
  check(api.Func_GetObjectDistance(mesh, peer) == std::sqrt(2.f));
  api.Func_ObjRender_SetPosition(peer, 0., 1., 1.);
  check(std::abs(api.GetObjectDeltaAngle(mesh, peer) - 135.) < .0001);
  api.Func_ObjRender_SetPosition(mesh, .25, .5, 10);
  auto const sprite{api.Func_ObjPrimitive_Create(api.ZL_OBJ_SPRITE_2D)};
  auto&      plane{static_cast<dx::Plane&>(*api.get_object_pointer(sprite))};
  api.Func_ObjRender_SetPosition(sprite, .25, .75, 100);
  check(api.Func_GetObjectDistance(text, sprite) == .25);
  api.Func_ObjRender_SetColorHSV({sprite, -120, 255, 255});
  check(api.ObjRender_GetColorHex(sprite) == 255);
  api.ObjRender_SetTextureFilter(sprite, -1, 2, 9);
  check(plane.filters == std::array{0, 2, 3});
  auto const rect{api.create_real_array_value(std::array{1., 2., 11., 12.})};
  plane.image = dx::dx_texture(api.ports_, textures.target("rt", {32, 32}, true).entry);
  api.ObjSprite2D_SetSourceRect(sprite, rect);
  api.ObjSprite2D_SetDestRect(sprite, rect);
  check(plane.buffer.vertices()[3].texcoord == m::Vec2{11.f / 32, 12.f / 32});
  check(plane.get_vertex_position(3).x == 11);
  check(api.ObjPrim_GetPrimitiveType(sprite) == 5 && api.ObjPrim_GetVertexColorHex(sprite, 0) == 255);
  auto image{plane.image->data->asset()};
  device.image.emplace([data = plane.image->data](std::string const& name, dx::ImageRequest) {
    return name == "rt" ? data : engine::runtime::TextureRef{};
  });
  check(!api.Func_LoadTextureInLoadThread("unknown.png"));
  auto const body{table.world_.insert(engine::world::Kind::shot)};
  table.world_.relocate(
    body, table.shots_.append({.id = body, .script = 17, .kind = 0, .mode = 1, .layer = .5, .user = false})
  );
  auto const shot{static_cast<int>(body)};
  check(api.Obj_GetParentScriptID(shot) == 17);
  api.ObjRender_SetTextureFilterMin(shot, -5);
  api.ObjRender_SetTextureFilterMag(shot, 2);
  api.ObjRender_SetTextureFilterMip(shot, 9);
  api.ObjRender_SetRenderTarget(shot, "rt");
  device.select.emplace([](dx::Image const&) {});
  auto const saved{host.object_filters};
  bool       drawn{};
  table.draw_slot(shot, [&] {
    drawn = true;
    check(device.target && device.target->data == plane.image->data && host.object_filters == std::array{0, 2, 3});
  });
  check(drawn && !device.target && host.object_filters == saved);
  api.ObjRender_SetRenderTarget(shot, "missing");
  check(!table.slot_targets.contains(shot));
  table.delete_object(shot);
  check(!table.sprite_filters.contains(shot));
  device.select.reset();
  api.ObjRender_SetRenderTarget(sprite, "rt");
  check(plane.render_target != nullptr);
  api.ObjRender_SetRenderTarget(sprite, "missing");
  check(!plane.render_target);
  check(api.ClearRenderTargetA2("rt", 1, 2, 3, 4) && image->clears.back().color == 0x01020304u);
  check(api.ClearRenderTargetA2("rt", 300, -5, 7, 8) && image->clears.back().color == 0xff000708u);
  check(api.ClearRenderTargetA3("rt", 300, -5, 7, 8, 0, 0, 3, 3) && image->clears.back().color == 0x082cfb07u);
  check(api.ClearRenderTargetA3("rt", 5, 6, 7, 8, -5, 3, 60, 9));
  check(image->clears.back().rect == engine::graphics::Region{0, 3, 32, 9});
  check(api.ClearRenderTargetA1("rt") && image->clears.empty() && image->pending_clear);
  auto const list{api.ObjParticleList_Create(api.ZL_OBJ_PARTICLE_LIST_2D)};
  auto&      particles{*api.get_object_pointer(list)->prim_part()->particles};
  api.ObjParticleList_SetAutoClearInstance(list, false);
  api.ObjParticleList_AddInstance(list);
  table.work_object();
  check(particles.instances.size() == 1 && api.Obj_GetExistFrame(list) == 1);
  api.ObjParticleList_ClearInstance(list);
  check(particles.instances.empty() && particles.previous.empty());
  engine::session::SpriteList2DBuffer vertices;
  vertices.sx          = true;
  vertices.color       = 0x80112233;
  vertices.destination = {1.25, 2.25, 4, 5};
  engine::session::Transform3D pose{};
  pose.position_.x = 3;
  vertices.add_vertex({8, 8}, pose);
  vertices.close_vertex(pose);
  check(vertices.vertices()[0].position.x == 3.75f && pose.position_.x == 0 && vertices.color == 0xffffffffu);
  api.SetInvalidPositionReturn(-10, -20);
  check(api.ObjRender_GetPosition(-1) == std::vector<double>{-10, -20, 0});
  check(api.Func_GetObject2dPosition(-1) == std::vector<double>{-10, -20});

  auto const id{api.create_real_array_value(api.MatrixIdentity())};
  auto const twice{api.create_real_array_value(api.MatrixAdd(id, id))};
  check(api.MatrixDeterminant(twice) == 16 && api.MatrixDivide(twice, twice) == api.MatrixIdentity());
  check(api.MatrixInverse(twice).front() == .5 && api.MatrixSubtract(twice, id) == api.MatrixIdentity());
  check(api.MatrixTranspose(id) == api.MatrixIdentity());
  auto point = [&](double x, double y, double z) { return api.create_real_array_value(std::array{x, y, z}); };
  check(api.MatrixLookAtLH(point(0, 0, 0), point(0, 0, 1), point(0, 1, 0)) == api.MatrixIdentity());
  check(api.MatrixLookAtRH(point(0, 0, 0), point(0, 0, -1), point(0, 1, 0)) == api.MatrixIdentity());
  auto rotation{api.create_real_array_value(api.MatrixRotate(id, 0, 0, 90))};
  check(std::abs(api.MatrixTransformVector(point(1, 0, 0), rotation)[1] - 1) < 1e-6);
  auto        xy = [&](double x, double y) { return api.create_real_array_value(std::array{x, y}); };
  std::vector points{xy(0, 0), xy(4, 0), xy(4, 4), xy(0, 4)};
  auto const  box{api.create_value_array_value(points)};
  check(box.get_type()->get_element() == points.front().get_type());
  std::vector<engine::script::ScriptValue> empty_values;
  std::vector<std::string>                 empty_text;
  auto*                                    types = api.get_default_script_type_manager();
  check(api.create_value_array_value(empty_values).get_type() == types->get_array_type(nullptr));
  check(api.create_real_array_value({}).get_type()->get_element() == types->get_real_type());
  check(api.create_string_array_value(empty_text).get_type()->get_element() == types->get_string_type());
  check(api.IsIntersected_Point_Polygon(1, 1, box) && !api.IsIntersected_Point_Polygon(5, 5, box));
  check(!api.IsIntersected_Point_Line(1, 1, 0, 0, 3, 0, 2));
  check(api.IsIntersected_Point_Line(1, -1, 0, 0, 3, 0, 2));
  check(api.IsIntersected_Point_Line(1, 2, 0, 0, 3, 0, 1));
  check(!api.IsIntersected_Point_Line(-1, 0, 0, 0, 3, 0, 1));
  check(!api.IsIntersected_Line_Ellipse(0, 0, 1, 0, 2, 0, 0, 2, 2));
  check(api.IsIntersected_Line_Line(0, 0, 1, 0, 1, 0, 1, 1, 1, 1));
  check(!api.IsIntersected_Line_Line(0, 0, 1, 0, 1, 0, 0, 1, 0, 1));
  check(api.IsIntersected_Point_RegularPolygon(0, 0, 0, 0, 3, 4, 45));
  check(api.IsIntersected_Circle_Circle(0, 0, 2, 3, 0, 1) && api.IsIntersected_Circle_Ellipse(0, 0, 2, 3, 0, 1, 4));
  check(
    api.IsIntersected_Circle_Polygon(5, 2, 1, box)
    && !api.IsIntersected_Circle_RegularPolygon(4, 0, 1, 0, 0, 3, 4, 0)
    && api.IsIntersected_Circle_RegularPolygon(4, 0, 1.1, 0, 0, 3, 4, 0)
  );
  check(
    api.IsIntersected_Line_Line(0, 0, 4, 4, 1, 4, 0, 0, 4, 1) && api.IsIntersected_Line_Polygon(2, -1, 2, 5, 2, box)
  );
  check(
    api.IsIntersected_Line_Ellipse(0, 0, 3, 0, 1, 4, 0, 1, 2) && api.IsIntersected_Line_Circle(0, 0, 3, 0, 1, 4, 0, 1)
  );
  check(api.IsIntersected_Line_RegularPolygon(0, 0, 4, 4, 2, 0, 0, 3, 4, 0));
  check(api.IsIntersected_Polygon_Ellipse(box, 4, 4, 2, 1) && api.IsIntersected_Polygon_Polygon(box, box));
  check(!api.IsIntersected_Polygon_RegularPolygon(box, 10, 10, 1, 3, 0));

  check(api.ObjShader_SetShaderT(mesh, "solid", R"(
    float4 paint() : COLOR0 { return float4(1, 0, 0, 1); }
    technique solid { pass p { PixelShader = compile ps_3_0 paint(); } }
  )"));
  auto shader{table.shader_slot_at(mesh)};
  check(shader && api.ObjShader_ValidateTechnique(mesh, "solid") && !api.ObjShader_ValidateTechnique(mesh, "bad"));
  device.shaders.emplace(engine::utility::PathProperty::get_unique("bad.fx"), nullptr);
  check(!api.Func_ObjShader_SetShaderF(mesh, "bad.fx") && shader == table.shader_slot_at(mesh));
  shader->set_texture("image", plane.image);
  api.delete_object(sprite);
  check(api.ObjRender_GetPosition(sprite) == std::vector<double>{-10, -20, 0});
  check(api.ObjShader_GetTexture(mesh, "image") == "rt");
  check(api.SetWindowedDisplayShader(mesh) && host.windowed_shader == shader);
  check(api.SetFullscreenDisplayShader(mesh) && host.display_shader == shader);
  check(!api.SetWindowedDisplayShader(-1) && !host.windowed_shader);
  check(!api.SetFullscreenDisplayShader(-1) && !host.display_shader);
  api.ObjShader_SetInt(mesh, "i", 42);
  api.ObjShader_SetIntArray(mesh, "a", rect);
  check(api.ObjShader_GetInt(mesh, "i") == 42 && api.ObjShader_GetIntArray(mesh, "a").index_as_array(2).as_int() == 11);
  shader->set_scalar_parameter("scalar", .5f);
  shader->set_vector("v", {1, 2, 3, 4});
  shader->set_matrix("m", identity);
  shader->set_matrix_array("ma", {identity, identity});
  check(api.ObjShader_GetFloat(mesh, "scalar") == .5 && api.ObjShader_GetVector(mesh, "v").back() == 4);
  check(
    api.ObjShader_GetMatrix(mesh, "m") == api.MatrixIdentity()
    && api.ObjShader_GetMatrixArray(mesh, "ma").length_as_array() == 2
  );
  api.Func_SetShaderI(mesh, 4.8, 6);
  check(!table.get_shader(3) && table.get_shader(4) == shader && table.get_shader(6) == shader);
  api.Func_ResetShaderI(4, 5);
  check(!table.get_shader(4) && table.get_shader(6) == shader);
  api.Func_SetShader({mesh, -.004, .1});
  check(!table.get_shader(0));
  api.Func_SetShader({mesh, .999, 1});
  check(table.get_shader(100) == shader);

  engine::preload::GpuImage atlas;
  atlas.pixels = {
    .width = 1, .height = 1, .rgba = {255, 255, 255, 255}
  };
  for (int i{}; i < 2048; ++i) {
    auto const value{engine::session::pivot_offset(&atlas, {0, 0, static_cast<double>(i + 3), 3})};
    check(std::isfinite(value[0]));
  }
  auto const first{engine::session::pivot_offset(&atlas, {0, 0, 3, 3})};
  auto const last{engine::session::pivot_offset(&atlas, {0, 0, 2051, 3})};
  check(first == last && atlas.pivot_cache.size() == 2048 && atlas.pivot_cache.contains({0, 0, 2051, 3, 0}));
  check(!atlas.pivot_cache.contains({0, 0, 3, 3, 0}));
}

auto render_semantics() -> void {
  namespace dx  = engine::dx;
  namespace m   = engine::math;
  namespace gfx = engine::graphics;
  namespace fx  = engine::shader;
  engine::runtime::GraphicsHost host{{}};
  host.request.name       = "d3d11";
  host.device.prefer_warp = true;
  host.device.prewarm     = false;
  check(host.open(nullptr, {640, 480}, {640, 480}));
  engine::session::Camera3D       camera;
  engine::session::Camera2D       plane;
  engine::runtime::TextureCatalog textures;
  dx::Device                      device;
  device.client.dialect = engine::script::DialectProfile::zlabel_default();
  device.services       = {.textures = &textures, .graphics = &host, .camera = &camera, .camera2d = &plane};
  dx::configure_device(device);
  dx::DxScript api{device};
  api.set_max_object(16);
  check(plane.sx && host.profile == gfx::blend_profile::ph3sx_separate);
  plane.angle_z_     = 90;
  plane.ratio_x_     = 2;
  plane.ratio_y_     = 3;
  auto const rotated = plane.matrix();
  check(std::abs(rotated.m[0][1] + 1) < 1e-6f && std::abs(rotated.m[1][0] - 1) < 1e-6f);
  plane.angle_z_ = 0;
  plane.ratio_x_ = plane.ratio_y_ = 1;
  dx::Effect custom{std::make_unique<dx::Shader>()};
  dx::Text   label;
  dx::Model  model;
  model.mesh_ = std::make_unique<dx::Mesh>();
  label.set_shader(custom);
  model.set_shader(custom);
  check(label.get_shader() == custom && model.get_shader() == custom && model.mesh_->shader_ == custom);
  api.Func_SetCameraRadius(0);
  check(camera.view().m[3][3] == 1);
  api.SetCameraMode(api.CAMERA_LOOKAT);
  api.SetCameraPosEye(1, 2, 3);
  api.SetCameraPosLookAt(5, 2, 3);
  check(camera.position() == m::Vec3{1, 2, 3});
  check(camera.view() == m::look_at_lh({1, 2, 3}, {5, 2, 3}, {0, 1, 0}));
  host.reset_state(camera.view());
  host.set_viewport({32, 16, 384, 448});
  camera.set_projection(384, 448, 10, 2000);
  api.Func_SetCameraPerspectiveClip(16, 8192);
  auto const projection{camera.mat_projection_};
  check(host.projection == projection && camera.clip_near_ == 16 && camera.clip_far_ == 8192);
  check(std::abs(projection.m[1][1] / projection.m[0][0] - 384.f / 448) < 1e-6f);
  auto target = [&](std::string const& name) {
    dx::Image image{std::make_unique<dx::Texture>()};
    image->data = textures.target(name, {640, 480}, true).entry;
    return image;
  };
  auto outer{target("outer")}, inner{target("inner")};
  host.cull  = 3;
  host.depth = host.write_depth = true;
  host.set_fog(true, 0xff1248c0, {8, 100});
  auto preserved = [&] {
    auto const& vp{host.viewport};
    check(vp.x == 32 && vp.y == 16 && vp.width == 384 && vp.height == 448);
    check(host.view == camera.view() && host.projection == projection && camera.mat_projection_ == projection);
    check(host.cull == 3 && host.depth && host.write_depth && host.fog.enabled && host.blend == 1);
  };
  device.set_render_target(outer);
  check(host.target == outer->data->asset());
  preserved();
  auto const light    = host.light.direction;
  auto const specular = host.specular;
  auto const shade    = host.shade;
  auto const fill     = host.fill;
  device.set_allow_render_target_change(false);
  device.with_render_target(outer, [&] {
    host.light.direction = {3, 4, 5};
    host.specular        = !specular;
    host.shade           = shade + 1;
    host.fill            = fill + 1;
    device.set_allow_render_target_change(true);
  });
  check(!device.is_allow_render_target_change() && host.light.direction == light && host.specular == specular);
  check(host.shade == shade && host.fill == fill);
  device.with_render_target(inner, [] { check(false); });
  device.set_allow_render_target_change(true);
  device.with_render_target(inner, [&] {
    preserved();
    host.reset_state(m::identity());
    camera.set_projection(640, 480, 1, 2);
  });
  check(device.target == outer && host.target == outer->data->asset());
  preserved();
  device.set_render_target({});
  preserved();

  device.image.emplace([data = outer->data](std::string const& name, dx::ImageRequest) {
    return name == "outer" ? data : engine::runtime::TextureRef{};
  });
  api.Func_SetRenderTarget("outer");
  check(host.frame.passes.back().clear_rect == gfx::Region{0, 0, 640, 480});
  check(api.ClearRenderTargetA1("outer"));
  check(host.frame.passes.back().clear_rect == gfx::Region{0, 0, 640, 480});
  check(!device.target && !host.target);
  preserved();
  auto const output{
    fs::temp_directory_path() / std::format("dx_crop_{}.bmp", chrono::steady_clock::now().time_since_epoch().count())
  };
  auto const path{engine::io::utf8_path(output.native())};
  check(!api.save_rendered_texture("outer", path, -8, -8, -1, -1, api.IFF_BMP));
  check(!fs::exists(output));
  check(api.Func_SaveRenderedTextureA1({"outer", path}).as_boolean());
  check(fs::file_size(output) > 640 * 480 && fs::remove(output));
  auto const crop = api.Func_SaveRenderedTextureA2({"outer", path, 0, 0, 8, 8});
  check(crop.get_type() == api.get_default_script_type_manager()->get_boolean_type() && crop.as_boolean());
  check(fs::file_size(output) > 8 * 8 && fs::remove(output));
  for (int format = api.IFF_BMP; format <= api.IFF_PPM; ++format) {
    check(api.save_rendered_texture("outer", path, -8, -8, 8, 8, format));
    check(fs::file_size(output) > 8 && fs::remove(output));
  }
  check(!api.Func_SaveRenderedTextureA2({"outer", path, -8, -8, -1, -1}).as_boolean());
  check(!api.SaveRenderedTextureA3("outer", path, -8, -8, -1, -1, api.IFF_BMP));
  check(api.SaveRenderedTextureA3("outer", path, -8, -8, 8, 8, api.IFF_BMP));
  check(fs::file_size(output) > 8 * 8 && fs::remove(output));
  auto const sprites{api.Func_ObjPrimitive_Create(api.ZL_OBJ_SPRITE_LIST_2D)};
  auto&      batch{static_cast<dx::List&>(*api.get_object_pointer(sprites))};
  batch.image = outer;
  api.Func_ObjSpriteList2D_SetSourceRect({sprites, 0, 0, 16, 32});
  api.Func_ObjSpriteList2D_SetDestRect({sprites, 1.25, 2.5, 17.25, 34.5});
  api.Func_ObjRender_SetPosition(sprites, 10, 20, 0);
  api.Func_ObjRender_SetAngleZ(sprites, 45);
  api.Func_ObjRender_SetScaleXYZ(sprites, 2, 3, 1);
  api.Func_ObjRender_SetAlpha({sprites, 128});
  api.Func_ObjSpriteList2D_AddVertex(sprites);
  api.Func_ObjSpriteList2D_CloseVertex(sprites);
  check(
    batch.position_.x == 0
    && batch.position_.y == 0
    && batch.position_.z == 0
    && batch.angle_.x == 0
    && batch.angle_.y == 0
    && batch.angle_.z == 0
    && batch.scale_.x == 1
    && batch.scale_.y == 1
    && batch.scale_.z == 1
  );
  check(api.ObjRender_GetAlpha(sprites) == 255 && api.ObjPrim_GetVertexAlpha(sprites, 0) == 128);
  api.Func_ObjRender_SetAlpha({sprites, 128});
  batch.render_target = inner;
  for (bool enabled: {true, false}) {
    api.ObjRender_SetEnableDefaultTransformMatrix(sprites, enabled);
    api.ObjRender_Render(sprites);
    check((host.frame.passes.back().draws.back().scratch.front().color >> 24) == 64);
    check(api.ObjPrim_GetVertexAlpha(sprites, 0) == 128);
  }
  preserved();
  auto const flat{api.ObjParticleList_Create(api.ZL_OBJ_PARTICLE_LIST_2D)};
  auto const space{api.ObjParticleList_Create(api.ZL_OBJ_PARTICLE_LIST_3D)};
  auto*      sprite{api.get_object_pointer(flat)->prim_part()};
  auto*      billboard{api.get_object_pointer(space)->prim_part()};
  check(sprite->kind == dx::Class::plane && static_cast<dx::Plane*>(sprite)->actor_sprite());
  check(billboard->kind == dx::Class::billboard);
  for (auto* object: {sprite, billboard}) {
    check(object->get_vertex_count() == 4 && object->topology == engine::session::Primitive::triangle_strip);
    object->image = outer;
  }
  api.Func_ObjSprite2D_SetSourceRect({flat, 0, 0, 16, 32});
  api.Func_ObjSprite2D_SetDestCenter(flat);
  check(sprite->get_vertex_position(0).x == -8);
  api.Func_ObjSprite2D_SetDestRect({flat, 0, 0, 16, 32});
  api.Func_ObjRender_SetPosition(flat, 99, 88, 0);
  api.ObjParticleList_SetPosition(flat, 64, 48, 0);
  api.ObjParticleList_AddInstance(flat);
  sprite->render_target = inner;
  for (auto mode: {api.CULL_CW, api.CULL_CCW}) {
    api.Func_ObjRender_SetCullingMode(flat, mode);
    sprite->render_frame();
    preserved();
    check(!device.target && !host.target);
    auto const& draw{host.frame.passes.back().draws.back()};
    check(draw.cull == (mode == api.CULL_CW ? gfx::cull_mode::front : gfx::cull_mode::back));
    check(draw.scratch.front().x == 32 && draw.scratch.front().y == 32);
  }
  auto& quad{static_cast<dx::Billboard&>(*billboard)};
  quad.set_vertex_coordinates(0, 2, 5, 8);
  check(quad.buffer.vertices().front().position == m::Vec3{1.5f, 4.5f, 8});
  check(quad.get_vertex_position(0) == m::Vec3{2, 5, 8});
  api.Func_ObjSprite3D_SetSourceDestRect({space, 0, 0, 16, 32});
  check(quad.buffer.vertices()[3].texcoord == m::Vec2{15.f / 640, 31.f / 480});
  check(quad.get_vertex_position(3) - quad.get_vertex_position(0) == m::Vec3{16, 32, 0});
  api.Func_ObjSprite3D_SetBillboard(space, true);
  api.Func_ObjRender_SetPosition(space, 90, 80, 70);
  api.ObjParticleList_SetPosition(space, 12, 34, 56);
  api.ObjParticleList_SetAngle(space, 30, 60, 90);
  api.ObjParticleList_AddInstance(space);
  api.Func_SetFogParam(0, 0, 18, 72, 192);
  auto& objects{api.object_table()};
  host.set_fog(objects.is_fog_enable(), objects.get_fog_color(), {objects.get_fog_start(), objects.get_fog_end()});
  billboard->render_frame();
  auto const& fixed{host.frame.passes.back().draws.back()};
  check(fixed.fog.enabled && fixed.fog.start == 0 && fixed.fog.end == 0);
  check(ranges::all_of(fixed.fog.options(), [](float v) { return std::isfinite(v); }));
  auto rotation{m::transpose(host.view)};
  rotation.m[0][3] = rotation.m[1][3] = rotation.m[2][3] = 0;
  auto const& pose{billboard->particles->instances.front().pose};
  check(fixed.camera.view == m::mul(pose.local(&rotation), host.view));
  auto program{fx::compile(R"fx(
    uniform row_major float4x4 objectMatrix : world : register(c0);
    float4x4 cameraMatrix : VIEW, clipMatrix : register(c4) : PROJECTION;
    float4x4 vp : VIEWPROJECTION, combined : WORLDVIEWPROJ;
    bool enabled : FOGENABLE;
    float3 mist : FOGCOLOR;
    float2 limits : FOGDIST;
    float4 tint : ICOLOR;
    struct Input {
      float3 position:POSITION; float4 color:COLOR0; float4 instanceColor:COLOR1;
      float4 offset:TEXCOORD1; float4 angles:TEXCOORD2; float4 extra:TEXCOORD3;
    };
    struct Output { float4 position:POSITION; float4 color:COLOR0; };
    Output vs(Input v) {
      Output o;
      o.position=mul(float4(v.position,1),combined);
      o.color=v.color*tint*v.instanceColor + v.offset + v.angles + v.extra;
      return o;
    }
    float4 ps(Output v):COLOR0 {return v.color;}
    technique draw {pass p {VertexShader=compile vs_3_0 vs(); PixelShader=compile ps_3_0 ps();}}
  )fx")};
  if (!program) std::println("{}", program.error());
  check(program.has_value());
  auto cached{fx::detail::decode_program(fx::detail::encode_program(*program))};
  check(cached && *cached == *program);
  dx::Effect effect{std::make_unique<dx::Shader>()};
  effect->device          = &device;
  effect->effect          = std::make_unique<engine::preload::GpuEffect>();
  effect->effect->program = std::move(*cached);
  auto const& fields{effect->effect->program.techniques.front().passes.front().constants};
  auto        field = [&](std::string_view name, std::string_view key = {}) -> fx::Constant const& {
    auto const it{ranges::find(fields, name, &fx::Constant::name)};
    check(it != fields.end() && it->semantic == key);
    return *it;
  };
  auto value = [&](fx::Constant const& c, unsigned index = 0) {
    auto const& bytes{host.frame.passes.back().draws.back().shader.cbuffer_bytes};
    auto const  offset{c.offset + 4 * index};
    check(offset + 4 <= bytes.size());
    std::array<std::byte, 4> word{};
    ranges::copy_n(bytes.begin() + offset, 4, word.begin());
    return std::bit_cast<float>(word);
  };
  auto matrix = [&](fx::Constant const& c, m::Mat4 const& expected) {
    for (unsigned i{}; i < 4; ++i)
      for (unsigned j{}; j < 4; ++j) check(value(c, c.row_major ? 4 * i + j : 4 * j + i) == expected.m[i][j]);
  };
  host.set_fog(true, 0xff1248c0, {8, 100});
  billboard->shader        = effect;
  billboard->vertex_shader = true;
  billboard->set_rgb_components(196, 49, 23);
  billboard->render_frame();
  check(!host.failed);
  matrix(field("objectMatrix", "WORLD"), rotation);
  matrix(field("cameraMatrix", "VIEW"), host.view);
  matrix(field("clipMatrix", "PROJECTION"), projection);
  matrix(field("vp", "VIEWPROJECTION"), m::mul(host.view, projection));
  matrix(field("combined", "WORLDVIEWPROJ"), m::mul(rotation, m::mul(host.view, projection)));
  check(std::bit_cast<unsigned>(value(field("enabled", "FOGENABLE"))) == 1);
  check(value(field("mist", "FOGCOLOR"), 2) == host.fog.color.b);
  check(value(field("limits", "FOGDIST")) == 8 && value(field("limits", "FOGDIST"), 1) == 100);
  check(value(field("tint", "ICOLOR")) == 196.f / 255);
  auto const& angles{field("i_yz_scale_xy_ang")};
  check(std::abs(value(angles, 2) + m::to_radians(30)) < 1e-6);
  check(std::abs(value(angles, 3) + m::to_radians(60)) < 1e-6);
  check(std::abs(value(field("i_z_ang_extra")) + m::to_radians(90)) < 1e-6);
  api.Func_ObjSprite3D_SetBillboard(space, false);
  billboard->render_frame();
  matrix(field("objectMatrix", "WORLD"), m::identity());
  plane.reset({640, 480});
  plane.b_enable_       = true;
  plane.ratio_x_        = 2;
  sprite->shader        = effect;
  sprite->vertex_shader = true;
  sprite->render_frame();
  auto const ortho{m::ortho_off_center_lh(32, 416, 464, 16, 0, 1)};
  matrix(field("objectMatrix", "WORLD"), m::identity());
  matrix(field("vp", "VIEWPROJECTION"), ortho);
  matrix(field("combined", "WORLDVIEWPROJ"), m::mul(plane.matrix(), ortho));
  auto const id{api.Func_ObjPrimitive_Create(api.ZL_OBJ_SPRITE_2D)};
  auto*      object{api.get_object_pointer(id)};
  api.Func_ObjSprite2D_SetDestRect({id, 0, 0, 32, 32});
  api.Func_ObjRender_SetPosition(id, 40, 30, 0);
  object->vertex_shader = true;
  object->shader        = effect;
  object->render_frame();
  matrix(field("objectMatrix", "WORLD"), m::mul(m::translation(40, 30, 0), plane.matrix()));
  matrix(field("combined", "WORLDVIEWPROJ"), m::mul(plane.matrix(), ortho));
  auto const& raw{host.frame.passes.back().draws.back().scratch.front()};
  check(raw.x == 0 && raw.y == 0);
  check(host.finish(false));
}

void concrete_objects() {
  namespace model = engine::dx;
  {
    model::Device headless;
    headless.client.dialect = engine::script::DialectProfile::zlabel_default();
    engine::runtime::TextureCatalog catalog;
    headless.services.textures = &catalog;
    {
      model::DxScript creator(headless);
      check(creator.CreateRenderTargetEx("shared", 512, 317));
    }
    model::DxScript api(headless);
    {
      auto target = catalog.named("shared");
      check(target && target->get_width() == 512 && target->get_height() == 317);
      check(!api.CreateRenderTargetEx("shared", 1, 1));
      check(!api.CreateRenderTargetEx("large", 9999, 123) && !catalog.named("large"));
      api.Func_RemoveTexture("shared");
      check(!catalog.named("shared") && target->asset());
    }
    check(!catalog.find("shared"));
    auto& objects = api.object_table();
    objects.set_max_object(8);
    check(api.ObjParticleList_Create(model::DxScript::ZL_OBJ_TEXT) == model::DxScript::ID_INVALID);
    check(api.ObjParticleList_Create(model::DxScript::ZL_OBJ_SOUND) == model::DxScript::ID_INVALID);
    auto id = api.ObjParticleList_Create(model::DxScript::ZL_OBJ_PARTICLE_LIST_2D);
    check(id >= 0);
    api.ObjParticleList_SetScaleZ(id, 3);
    api.ObjParticleList_AddInstance(id);
    auto const& instances = api.get_object_pointer(id)->prim_part()->particles->instances;
    check(instances.size() == 1 && instances.front().pose.scale_.z == 3.f);
    objects.work_object();
    check(instances.empty());
  }

  model::Device   context;
  model::DxScript client(context);
  auto&           pool = client.object_table();
  pool.set_max_object(32);
  auto const entries = model::dx_functions();
  check(entries.size() == 450);
  check(ranges::count_if(entries, [](auto const& entry) {
    return entry.dialects == std::to_underlying(engine::script::Dialect::core);
  }) == 222);
  auto primitive = client.Func_ObjPrimitive_Create(client.OBJ_PRIMITIVE_2D);
  check(primitive >= 0);
  auto& indices = client.get_object_pointer(primitive)->prim_part()->indices;
  client.ObjPrim_SetVertexIndex(primitive, client.create_real_array_value(std::array{0., 32768., 65535.}));
  check(indices.size() == 3 && indices[1] == 32768 && indices.back() == 65535);
  client.ObjPrim_SetVertexIndex(primitive, client.create_real_value(7));
  client.ObjPrim_SetVertexIndex(primitive, client.create_real_array_value(std::array{65536.}));
  check(indices.size() == 3 && indices.back() == 65535);
  client.Func_ObjPrimitive_SetVertexCount({primitive, 4});
  client.Func_ObjPrimitive_SetVertexPosition({primitive, 0, 12, 18, 1});
  auto v = client.Func_ObjPrimitive_GetVertexPosition({primitive, 0});
  check(v.size() == 3 && v[0] == 12 && v[1] == 18);
  auto label = client.Func_ObjText_Create();
  check(label >= 0 && static_cast<model::Text&>(*pool.get_object(label)).get_total_width() == 0);
  auto& text_object = static_cast<model::Text&>(*pool.get_object(label));
  client.ObjText_SetFontWeight(label, 500);
  client.ObjText_SetFontUnderLine(label, true);
  check(text_object.text_.options.font.weight == 500 && text_object.text_.options.font.underline);
  auto sound = client.Func_ObjSound_Create();
  check(sound >= 0 && !static_cast<model::Sound&>(*pool.get_object(sound)).get_player());
  {
    engine::audio::AudioSystem    audio{engine::audio::audio_output_mode::silent_virtual_clock};
    engine::runtime::SoundCatalog sounds{audio};
    auto                          wav = fs::path(__FILE__).parent_path() / "packed.wav";
    auto&                         obj = static_cast<model::Sound&>(*pool.get_object(sound));
    obj.player_ =
      sounds.acquire("probe", true, [&] {
      return engine::ByteSource::file(wav.c_str(), {0, fs::file_size(wav)});
    }).value();
    auto const rate = obj.player_->sample_rate();
    check(rate > 0 && client.ObjSound_GetInfo(sound, 2).as_int() == rate);
    client.ObjSound_SetFrequency(sound, rate * 1.5);
    check(obj.player_->snapshot()->frequency_ratio == 1.5f);
    client.ObjSound_SeekSampleCount(sound, rate / 2);
    client.ObjSound_SetResumeEnable(sound, true);
    auto const expected = ranges::min(static_cast<std::uint64_t>(rate / 2), obj.player_->snapshot()->stream.frames);
    check(obj.style_.get_start_time() == static_cast<double>(expected) / rate && obj.style_.is_restart());
    check(client.ObjSound_GetInfo(sound, 7).as_int() == static_cast<std::int64_t>(expected));
    client.ObjSound_Seek(sound, 0.0);
    check(obj.style_.get_start_time() == 0.0 && obj.play() && obj.player_->snapshot()->position == 0);
    obj.stop_binding();
  }
  client.delete_object(sound);
  auto obj = std::shared_ptr<model::Object>(std::make_unique<model::Object>());
  int  id  = pool.add_object(obj);
  auto old = pool.world_.current(id);
  obj->tick.emplace([&] { pool.delete_object(id); });
  pool.work_object();
  check(obj->is_deleted() && !pool.is_existing_object(id));
  obj.reset();
  pool.work_object();
  check(!pool.world_.valid(id, old));
  client.clear_object();
  check(!pool.is_existing_object(primitive) && !pool.is_existing_object(label));
}

void concrete_scene() {
  namespace game = engine::stg::game;
  game::Services services;
  check(!services.clear_at_entry(20, -1) && !services.clear_at_entry(20, 20) && services.clear_at_entry(20, 21));
  services.stage_clear = game::StageClear::enter;
  check(services.clear_at_entry(20, -1) && services.clear_at_entry(20, 20));
  services.stage_clear = game::StageClear::priority;
  auto* original       = &game::context();
  {
    game::SessionScope session(services);
    check(&game::context() == &services);
    game::StgSystemController controller;
    check(controller.run_frame_step() == game::StgSystemController::FrameAction::proceed);
    controller.render_frame();
    controller.initialize_state(std::make_unique<game::StgSystemInformation>());
    check(controller.get_common_data_manager() && !controller.get_stage_controller());
    controller.launch_scene(nullptr, nullptr, [](auto const&) { check(false); });
    check(controller.get_system_information()->is_error() && !controller.get_package_controller());
    static_assert(!std::is_polymorphic_v<game::StgMoveObject>);
    static_assert(!std::is_polymorphic_v<game::StgIntersectionObject>);
    static_assert(!std::is_polymorphic_v<game::ShotContact>);
    game::StgUserExtendSceneScript detached(nullptr);
    game::StgUserExtendSceneScript unstaged(&controller);
    game::StgShotManager           events(nullptr);
    events.set_delete_event_enable_by_type(-1, true);
    check(!events.events_enabled() && !events.is_delete_event_enable(-1) && !events.is_delete_event_enable(9999));
    events.set_delete_event_enable_by_type(game::StgStageShotScript::EV_DELETE_SHOT_FADE, true);
    check(events.events_enabled());
    events.set_delete_event_enable_by_type(game::StgStageShotScript::EV_DELETE_SHOT_FADE, false);
    check(!events.events_enabled());
    game::StgStageController stage(&controller);
    stage.initialize_state(nullptr);
    check(!stage.get_stage_information());
    {
      game::StgStageScript cold{&stage};
      check(cold.Func_GetPlayerSpeed() == std::vector<double>{0., 0.});
      check(cold.Func_GetPlayerClip() == std::vector<double>{0., 0., 0., 0.});
      check(!cold.Func_GetAllEnemyID().has_data() && !cold.Func_GetEnemyBossObjectID().has_data());
      cold.Func_StopSlow(0.);
      cold.Func_SetShotDelayRenderBlendType(7);
      check(cold.Func_GetShotDelayRenderBlendType() == 0);
    }
    {
      auto info = std::make_unique<game::StgStageInformation>();
      info->set_stg_frame_rect({0, 0, 384, 448});
      stage.initialize_combat(std::move(info));
      auto world = stage.get_main_object_manager();
      world->set_max_object(32);
      game::StgStageScript host(&stage);
      host.set_object_manager(world);
      int   player_id = world->create_player_object();
      auto  player    = stage.get_player_object();
      int   child     = static_cast<int>(host.Func_ObjEnemy_Create(game::StgStageScript::OBJ_ENEMY));
      auto* enemy     = game::as_stg<game::StgEnemyObject>(world->get_object_pointer(child));
      check(player && enemy);
      {
        // Riverbed Soul Saver, replay 03 at F385. The script selects homing
        // below 96 pixels, using the position visible to GetObjectDistance.
        // The fixture has no graphics host. Give clipping the stage extent
        // instead of the zero-height screen returned by the empty service.
        auto* items       = stage.get_item_manager();
        items->clip       = game::StgItemManager::Clip{.right = 384, .bottom = 448};
        auto const item   = items->spawn_item(game::StgItemManager::ITEM_USER, 0);
        auto*      motion = world->movement_at(item);
        check(motion && !motion->uses_extended_motion());
        motion->set_position_x(38);
        motion->set_position_y(232);
        motion->get_pattern()->set_to_position({38, 200});
        motion->get_pattern()->set_item_move_type(engine::stg::MovePattern::MOVE_TOPOSITION_A);
        host.move_write<true, true>(player_id, {107, 297});
        check(host.ObjMove_GetPosition(item) == std::vector<double>{38., 232.});
        check(host.Func_GetObjectDistance(player_id, item) == std::sqrt(107. * 107 + 297. * 297));
        world->advance_item_slot(item);
        check(host.ObjMove_GetPosition(item) == std::vector<double>{38., 230.});
        check(host.Func_GetObjectDistance(player_id, item) == std::sqrt(69. * 69 + 67. * 67));
        items->clip.reset();
        world->delete_object(item);
      }
      auto group = host.ObjMoveParent_Create();
      check(group >= 0);
      host.move_write<true, true>(player_id, {100, 150});
      host.move_write<true, true>(child, {112, 157});
      host.ObjMoveParent_SetParentObject(group, player_id);
      host.ObjMoveParent_AddChild(group, child);
      host.ObjMoveParent_SetParentObject(group, -1);
      host.move_write<true, true>(child, {119, 153});
      host.move_write<true, true>(player_id, {124, 160});
      player->apply_movement();
      check(enemy->get_position_x() == 143 && enemy->get_position_y() == 163);
      check(enemy->get_position().x == 143 && enemy->get_position().y == 163);
      host.ObjMoveParent_RemoveChildren(group);
      host.SetEnemyAutoDeleteClip(4, 8, 12, 16);
      enemy->auto_delete = true;
      host.move_write<true, true>(child, {395, 200});
      enemy->simulate();
      check(world->is_existing_object(child));
      host.move_write<true, true>(child, {397, 200});
      enemy->simulate();
      check(!world->is_existing_object(child));
      int pattern = host.ObjPatternShot_Create();
      host.ObjPatternShot_SetShotType(pattern, 135);
      host.ObjPatternShot_SetGraphic(pattern, 1);
      host.ObjPatternShot_SetDelay(pattern, 13);
      host.ObjPatternShot_SetBasePoint(pattern, 41., 22.);
      host.ObjPatternShot_SetBasePointOffset(pattern, .5, -1.);
      host.ObjPatternShot_SetLaserParameter(pattern, 9, 61);
      host.ObjPatternShot_SetShotParent(pattern, group);
      host.ObjPatternShot_AddTransform(pattern, 0, 5., {});
      auto spawned = host.ObjPatternShot_FireReturn(pattern);
      check(spawned.length_as_array() == 1);
      int            laser_id = static_cast<int>(spawned.index_as_array(0).as_int());
      game::ShotView laser{*world, laser_id};
      check(laser.valid() && laser.get_delay() == 13);
      check(laser.data.lasers.width[laser.slot()] == 9 && laser.data.lasers.length[laser.slot()] == 61);
      check(host.ObjMove_GetPosition(laser_id) == std::vector<double>{41.5, 21.});
      check(host.ObjMove_GetParent(laser_id) == group);
      check(world->shot_extras().styles.get(laser_id).transforms.size() == 1);
      int ephemeral = host.ObjPatternShot_Create();
      int anchor    = host.Obj_Create();
      host.ObjPatternShot_SetParentObject(ephemeral, anchor);
      host.ObjPatternShot_SetAutoDelete(ephemeral, true);
      world->delete_object(anchor);
      world->work_stage_objects(*stage.get_intersection_manager());
      check(!world->is_existing_object(ephemeral));
    }
    game::StgStageScript                               script(nullptr);
    std::shared_ptr<game::StgStageScriptObjectManager> objects =
      std::make_unique<game::StgStageScriptObjectManager>(nullptr);
    objects->set_max_object(16);
    script.set_object_manager(objects);
    auto id = objects->insert_shot(1, true, .5);
    check(id >= 0 && objects->is_shot_slot(id));
    game::ShotView shot(*objects, id);
    shot.set_damage(11.25);
    check(shot.get_damage() == 11.25);
    auto old = objects->slot_ticket(id);
    objects->delete_object(id);
    objects->work_object();
    check(!objects->matches_generation(id, old));
    auto first_parent = script.ObjMoveParent_Create();
    auto marker       = script.Obj_Create();
    auto last_parent  = script.ObjMoveParent_Create();
    check(first_parent >= 0 && marker >= 0 && last_parent >= 0);
    script.ObjMoveParent_SetTransformAngularVelocity(first_parent, 5.);
    script.ObjMoveParent_SetTransformAngularVelocity(last_parent, 7.);
    auto* observer = objects->get_object_pointer(marker);
    bool  observed{};
    observer->requires_tick_ = true;
    observer->tick.emplace([&] {
      observed = script.ObjMoveParent_GetTransformAngle(first_parent) == 5.
              && script.ObjMoveParent_GetTransformAngle(last_parent) == 0.;
    });
    objects->work_object();
    check(observed && script.ObjMoveParent_GetTransformAngle(last_parent) == 7.);
    observer->tick.reset();
    game::StgIntersectionManager hits(640, 480);
    hits.add_target(nullptr);
    hits.run_frame_step();
    check(hits.get_all_enemy_target_point()->empty());
    game::StgItemManager items(&stage);
    check(items.get_digit_renderer()->get_blend_type() == game::DirectGraphics::MODE_BLEND_ADD_ARGB);
    check(items.get_item_renderer()->get_blend_type() == game::DirectGraphics::MODE_BLEND_ALPHA);
    game::StgShotDataList data;
    check(!data.get_texture(-1) && !data.get_renderer({.texture = 0, .blend = -1}) && !data.get_renderer_list(100));
  }
  check(&game::context() == original);
}

namespace {
void common_data(fs::path const& root) {
  using Manager = engine::runtime::ScriptCommonDataManager;
  using Field   = engine::world::FieldSlotCache<engine::script::ScriptValue>;

  struct Client final: engine::runtime::ScriptClientBase {
    Field* read{};
    double result{};

    Client() {
      check(!get_common_data_manager()->exclusive_main_thread());
      common_data_manager_ = std::make_unique<Manager>(engine::runtime::client_thread_id());
      add_function("ProbeRead", [](engine::script::VirtualMachine* vm, int n, engine::script::ScriptValue const* args) {
        auto& self  = *static_cast<Client*>(vm->data);
        self.read   = &vm->data_field_site();
        self.result = Func_GetAreaCommonData(vm, n, args).as_real();
        return engine::script::ScriptValue{};
      }, 3);
    }
  } script;

  script.set_source(
    std::string(
      "\xef\xbb\xbf"
      R"(
    @Enums { SetScriptResult(GetCommonDataAreaKeyList()); }
    @Fields { SetScriptResult(GetCommonDataValueKeyList("汉")); }
    @UseKeys { SetAreaCommonData("汉", "龙", 12); SetScriptResult(GetAreaCommonData("汉", "龙", -1)); }
    @Read { ProbeRead("a", "k", -1); }
    @Write { SetAreaCommonData("a", "k", 7); }
    @Default { SetCommonData("k", 13); SetScriptResult(GetCommonData("k", -1)); }
  )"
    )
  );
  script.compile_source_unit();
  auto& manager = *script.get_common_data_manager();
  check(manager.exclusive_main_thread());
  using engine::script::common_key;
  using engine::script::common_name;
  check(common_key(L"東") == "\x93\x8c" && common_key(L"?") == "?" && common_key(L"").empty());
  for (std::wstring const& name:
       {std::wstring(L"汉"), std::wstring(L"龙"), std::wstring(L"🌟"), std::wstring(L"a\0b", 3)}) {
    auto const encoded = common_key(name);
    check(encoded != "?" && common_name(encoded) == name);
    check(manager.intern_name(script.create_string_value(name)) == encoded);
    manager.create_area(encoded);
  }
  auto chinese = manager.get_data(common_key(L"汉"));
  check(chinese && manager.get_data(common_key(L"龙")) != chinese);
  chinese->set_value(common_key(L"龙"), script.create_real_value(1));
  chinese->set_value(common_key(L"汉"), script.create_real_value(2));
  chinese->set_value("?", script.create_real_value(3));
  engine::record::RecordBuffer saved;
  check(chinese->write_record(saved));
  auto main_path = engine::io::utf8_path((root / "Package.dnh").native());
  auto save_path = engine::stg::Paths::get_common_data_path(main_path, "汉");
  check(save_path != engine::stg::Paths::get_common_data_path(main_path, "龙"));
  check(fs::create_directory(root / "data") && saved.write_to_file(save_path));
  engine::record::RecordBuffer disk;
  check(disk.read_from_file(save_path) && disk.encode() == saved.encode());
  check(fs::remove(save_path) && fs::remove(root / "data"));
  chinese->clear_contents();
  check(
    chinese->read_record(disk)
    && chinese->get_value(common_key(L"龙")).as_real() == 1
    && chinese->get_value(common_key(L"汉")).as_real() == 2
    && chinese->get_value("?").as_real() == 3
  );
  auto contains_key = [&](std::wstring_view query) {
    auto keys = script.get_result_value();
    for (unsigned i = 0; i < keys.length_as_array(); ++i)
      if (keys.index_as_array(i).as_string() == query) return true;
    return false;
  };
  check(script.run_script("Enums") && contains_key(L"汉") && contains_key(L"龙"));
  check(script.run_script("Fields") && contains_key(L"汉") && contains_key(L"龙") && contains_key(L"?"));
  check(script.run_script("UseKeys") && script.get_result_value().as_real() == 12);
  manager.create_area("a");
  auto area    = manager.get_data("a");
  auto read    = [&](double expected) { check(script.run_script("Read") && script.result == expected); };
  auto invalid = [&] { check(script.read->slot && script.read->epoch != manager.structure_epoch()); };
  auto epoch   = manager.structure_epoch();
  read(-1);
  check(!script.read->slot);
  check(script.run_script("Write"));
  read(7);
  auto* slot = script.read->slot;
  check(slot && script.read->matches(&script.read->area_held, script.read->key_held, epoch, &manager.get_lock()));
  check(!script.read->matches(&script.read->area_held, script.read->key_held, epoch, nullptr));
  area->set_value("k", script.create_real_value(8));
  area->set_value("other", script.create_real_value(9));
  read(8);
  check(manager.structure_epoch() == epoch && script.read->slot == slot);
  area->delete_value("k");
  invalid();
  read(-1);
  check(!script.read->slot);
  check(script.run_script("Write"));
  read(7);
  engine::record::RecordBuffer record;
  area->write_record(record);
  area->clear_contents();
  invalid();
  read(-1);
  area->set_value("k", script.create_real_value(3));
  read(3);
  check(area->read_record(record));
  invalid();
  read(7);
  manager.copy_area("a", "");
  invalid();
  read(-1);
  check(script.run_script("Write"));
  read(7);
  manager.set_data("a", area);
  invalid();
  read(7);
  manager.set_default_area_name("a");
  invalid();
  check(script.run_script("Default") && script.get_result_value().as_real() == 13);
  read(13);
  {
    Manager::SharedAccessScope shared(manager);
    check(!manager.exclusive_main_thread());
    {
      Manager::SharedAccessScope nested(manager);
      check(!manager.exclusive_main_thread());
    }
    std::jthread worker([&] {
      check(!manager.exclusive_main_thread());
      for (int i = 0; i < 1000; ++i) area->set_value("k", engine::script::ScriptValue(nullptr, 13.));
    });
    for (int i = 0; i < 100; ++i) read(13);
  }
  check(manager.exclusive_main_thread());
  std::shared_ptr<engine::runtime::ScriptCommonData> imported = std::make_unique<engine::runtime::ScriptCommonData>();
  imported->copy_from(area);
  manager.set_data("a", imported);
  invalid();
  read(13);
  check(!script.read->slot);
  imported->delete_value("k");
  read(-1);
  manager.set_data("a", area);
  read(13);
  area->copy_from(imported);
  invalid();
  read(-1);
  check(script.run_script("Write"));
  read(7);
  manager.clear_contents();
  invalid();
  read(-1);
}
}  // namespace

auto batch4_wiring_cases() -> void {
  engine::dx::Label label;
  label.set_fixed_width(24);
  check(label.options.fixed_width == 24 && label.get_fixed_width() == 24);

  engine::image::Image img{
    .width = 2, .height = 2, .rgba = {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 128}
  };
  for (int format = 0; format <= 5; ++format) {
    auto encoded = engine::image::encode_image(img, format);
    check(encoded.has_value() && !encoded->empty());
    auto const& bytes = *encoded;
    if (format == 0) check(bytes.size() > 54 && bytes[0] == std::byte{'B'} && bytes[1] == std::byte{'M'});
    else if (format == 1) check(bytes.size() > 4 && bytes[0] == std::byte{0xff} && bytes[1] == std::byte{0xd8});
    else if (format == 2) check(bytes.size() == 18 + img.rgba.size() && bytes[2] == std::byte{2});
    else if (format == 3) check(bytes.size() > 8 && bytes[0] == std::byte{0x89} && bytes[1] == std::byte{'P'});
    else if (format == 4)
      check(bytes.size() == 128 + img.rgba.size() && bytes[0] == std::byte{'D'} && bytes[3] == std::byte{' '});
    else if (format == 5) check(bytes.size() > 10 && bytes[0] == std::byte{'P'} && bytes[1] == std::byte{'6'});
  }
  check(!engine::image::encode_image(img, 99).has_value());

  auto const dir = fs::temp_directory_path()
                 / ("dnc-vfs-offset-" + std::to_string(chrono::steady_clock::now().time_since_epoch().count()));
  check(fs::create_directory(dir));
  auto const             archive_path = dir / "prefixed.dat";
  auto const             utf8_path    = engine::io::utf8_path(archive_path.native());
  std::vector<std::byte> bytes(16, std::byte{0x5a});
  auto                   put_u32 = [&](std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) bytes.push_back(static_cast<std::byte>((value >> (8u * i)) & 0xffu));
  };
  auto put_str = [&](std::string_view text) {
    put_u32(static_cast<std::uint32_t>(text.size()));
    for (char ch: text) bytes.push_back(static_cast<std::byte>(ch));
  };
  std::string_view const magic{"ArchiveFile"};
  std::string_view const payload{"offset-ok"};
  bytes.insert(bytes.end(), std::as_bytes(std::span(magic)).begin(), std::as_bytes(std::span(magic)).end());
  put_u32(1);
  bytes.push_back(std::byte{0});
  put_u32(0);
  auto const entry_dir  = std::string_view{"sub/"};
  auto const entry_name = std::string_view{"hello.txt"};
  auto const rec_size   = static_cast<std::uint32_t>(4 + entry_dir.size() + 4 + entry_name.size() + 16);
  auto const data_off   = static_cast<std::uint32_t>(20 + 4 + rec_size);
  put_u32(rec_size);
  put_str(entry_dir);
  put_str(entry_name);
  put_u32(0);
  put_u32(static_cast<std::uint32_t>(payload.size()));
  put_u32(static_cast<std::uint32_t>(payload.size()));
  put_u32(data_off);
  bytes.insert(bytes.end(), std::as_bytes(std::span(payload)).begin(), std::as_bytes(std::span(payload)).end());
  check(engine::vfs::write_file_atomic(utf8_path, bytes, false));
  engine::vfs::FileSystem vfs;
  auto const              mounted = vfs.mount(utf8_path, nullptr, {}, 16);
  check(mounted.has_value() && *mounted);
  auto const entry = vfs.resolve("sub/hello.txt");
  check(entry.has_value());
  std::vector<std::byte> read(payload.size());
  check(entry->read(read).has_value() && ranges::equal(read, std::as_bytes(std::span(payload))));
  auto const rels  = vfs.archive_paths(utf8_path, false);
  auto const fulls = vfs.archive_paths(utf8_path, true);
  check(rels.size() == 1 && rels[0] == "sub/hello.txt");
  check(fulls.size() == 1 && fulls[0].ends_with("/sub/hello.txt"));
  fs::remove_all(dir);
}

int main() {
  engine::diag::PrecompileProgress progress{
    .done = 2, .total = 3, .scripts = 1, .shaders = 1, .current_file = "folder\r\nmain.dnh"
  };
  auto const line   = engine::diag::format_progress_line(progress);
  auto const parsed = engine::diag::parse_progress_line(line);
  check(
    parsed
    && parsed->done == 2
    && parsed->total == 3
    && parsed->scripts == 1
    && parsed->shaders == 1
    && parsed->current_file == "folder  main.dnh"
  );
  check(!engine::diag::parse_progress_line(
    "precompile progress done=x total=3 scripts=0 shaders=0 fragments=0 failures=0 file="
  ));
  concrete_scene();
  dx_extensions();
  batch4_wiring_cases();
  render_semantics();
  concrete_objects();
  native::run();
  native::review();
  native::scenes();
  coordination::run();
  std::println("Native STG bindings, replay boundaries and reentrant scene coordination passed");
  auto root = fs::temp_directory_path()
            / ("dnc-components-" + std::to_string(chrono::steady_clock::now().time_since_epoch().count()));
  check(fs::create_directory(root));
  common_data(root);
  native_hosts(root);
  fixture_dx::files(root);
  fixture_dx::objects();
  fixture_dx::catalogs();
  std::println("Native catalogs, object callbacks, bindings and file operations passed");
  records(root);
  dialect_cases();
  utility_cases();
  configs(root);
  check(fs::remove_all(root) == 5);
  std::println("Record, utility, key replay and configuration passed");
  clients();
  runtimes();
  rendering();
  text_cases();
  mesh_cases();
  shader_cases();
  std::println("Layout, Elfreina, shader state, clients, runtime and rendering passed");
}
