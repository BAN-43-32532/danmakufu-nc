import std;
import dnc.engine.core.type;
import dnc.engine.script.file;
import dnc.engine.session.render_session;
import dnc.engine.session.render_type;
import dnc.engine.core.math;

namespace {
using namespace engine::session;
using namespace engine::script;
namespace m  = engine::math;
namespace fs = std::filesystem;

void check(bool ok, std::source_location loc = std::source_location::current()) {
  if (!ok) {
    std::println("scene check failed at line {}", loc.line());
    std::terminate();
  }
}

void text_files(fs::path const& root) {
  ScriptTextFile   text;
  auto             in   = root / "input";
  std::string_view data = "first\r\nsecond\nthird\rlast\r";
  check(static_cast<bool>(engine::io::atomic_write(in.native(), std::as_bytes(std::span(data)))));
  check(text.open_read(in.wstring()) && text.size() == data.size());
  check(
    text.line_count() == 5
    && text.line(1) == L"first"
    && text.line(2) == L"second"
    && text.line(3) == L"third"
    && text.line(4) == L"last"
    && text.line(5).empty()
  );
  for (auto i: {0, -1, std::numeric_limits<int>::min(), 6}) check(text.line(i).empty());
  auto out = root / "sub" / "out";
  check(!text.open_write({.path = (root / ".." / "other" / "x").wstring(), .allowed_root = root.wstring()}));
  auto sibling = root.parent_path() / (root.filename().wstring() + L"-suffix");
  check(
    !text.open_write({.path = (sibling / "file").wstring(), .allowed_root = root.wstring()}) && !fs::exists(sibling)
  );
  check(text.open_write({.path = out.wstring(), .allowed_root = root.wstring()}));
  text.clear_lines();
  text.add_line(L"one");
  text.add_line(L"");
  text.add_line(L"two");
  check(text.store() && text.store() && text.size() == 10 && fs::file_size(out) == 10);
  text.close();
  ScriptBinaryFile raw;
  check(raw.open_read(out.wstring()) && raw.size() == 10);
  check(raw.read_string(10, engine::text::CodePage::utf8) == L"one\r\n\r\ntwo");
  raw.close();
  check(text.open_write({.path = out.wstring(), .allowed_root = root.wstring()}));
  text.close();
  check(text.open_read(out.wstring()) && !text.line_count() && !text.size());
  constexpr std::string_view bom = "\xef\xbb\xbf"
                                   "longer";
  check(text.open_bytes(std::as_bytes(std::span{bom})));
  check(text.open_write({.path = out.wstring(), .allowed_root = root.wstring()}));
  check(text.store());
  text.set_line(1, L"x");
  check(text.store() && text.size() == 4 && fs::file_size(out) == 4);
  text.close();
  check(text.open_read(out.wstring()) && text.line(1) == L"x");
  check(!text.open_read((root / "missing").wstring()));
  check(fs::remove(in) && fs::remove(out) && fs::remove(out.parent_path()));
}

void binary_files(fs::path const& root) {
  using Page                  = engine::text::CodePage;
  auto                   path = root / "binary";
  std::vector<std::byte> data;
  for (bool big: {false, true}) {
    auto put = [&](auto value) {
      auto bytes = std::bit_cast<std::array<std::byte, sizeof(value)>>(value);
      if (big != (std::endian::native == std::endian::big)) std::ranges::reverse(bytes);
      data.insert(data.end(), bytes.begin(), bytes.end());
    };
    put(std::uint8_t{1});
    put(std::int8_t{-128});
    put(std::uint8_t{255});
    put(std::int16_t{-123});
    put(std::uint16_t{65000});
    put(std::int32_t{-123456});
    put(std::uint32_t{0xdeadbeef});
    put(std::int64_t{-100000000000});
    put(std::uint64_t{0xff88776655443322});
    put(-1.5f);
    put(1.25);
  }
  for (unsigned char c: std::string_view("\x95\x5c\xe8\xa1\xa8\x68\x88\x88\x68")) data.push_back(std::byte{c});
  check(static_cast<bool>(engine::io::atomic_write(path.native(), data)));
  ScriptBinaryFile file;
  check(file.open_read(path.wstring()));
  for (auto order: {ByteOrder::little, ByteOrder::big}) {
    file.set_byte_order(order);
    check(file.byte_order() == order && file.read_bool());
    check(file.read_i8() == -128 && file.read_u8() == 255);
    check(file.read_i16() == -123 && file.read_u16() == 65000);
    check(file.read_i32() == -123456 && file.read_u32() == 0xdeadbeef);
    check(file.read_i64() == -100000000000 && file.read_u64() == 0xff88776655443322);
    check(file.read_f32() == -1.5f && file.read_f64() == 1.25);
  }
  check(file.read_string(2, Page::shift_jis) == L"\u8868");
  check(file.read_string(3, Page::utf8) == L"\u8868");
  check(file.read_string(2, Page::utf16_le) == L"\u8868");
  check(file.read_string(2, Page::utf16_be) == L"\u8868");
  check(file.position() == data.size() && file.read_i64() == 0);
  file.seek(data.size() - 1);
  check(!file.readable(std::numeric_limits<std::size_t>::max()) && file.read_bytes(2).size() == 1);
  check(file.last_read_size() == 1 && file.position() == data.size());
  check(file.read_string(2, Page::utf8).empty() && file.last_read_size() == 0);
  file.seek(data.size() + 1);
  check(!file.readable(1));
  file.seek(0);
  check(file.read_bool());
  file.close();
  check(!file.size() && !file.position() && fs::remove(path));
  check(file.open_rw({.path = path.wstring(), .allowed_root = root.wstring()}));
  file.set_byte_order(ByteOrder::big);
  check(file.write_i64(-9007199254740993LL) && file.write_f64(2.25) && file.write_string(L"表", Page::utf8));
  check(file.write_u8(42) && file.store());
  check(file.open_rw({.path = path.wstring(), .allowed_root = root.wstring()}));
  file.set_byte_order(ByteOrder::big);
  check(file.read_i64() == -9007199254740993LL && file.read_f64() == 2.25);
  check(file.read_string(3, Page::utf8) == L"表");
  check(file.read_u16() == 42 * 256 && file.last_read_size() == 1);
  check(file.read_u16() == 0 && file.last_read_size() == 0);
  file.close();
  check(fs::remove(path));
}

void scene() {
  ScenePool<int, int, int> pool(4);
  pool.expanded = [](int old, int next) { check(old == 4 && next == 6); };
  auto a = pool.add_sprite(11), b = pool.add_sprite(12), c = pool.add_sprite(11);
  check(pool.world_.capacity() == 6 && pool.valid_ids() == std::vector<int>{0, 1, 2});
  auto row = pool.view(b);
  row.set_vertex_position(0, 3, 9);
  check(row.vertices()[0].position == m::Vec4{2.5f, 8.5f, 1, 1} && row.vertex_position(0) == m::Vec3{3, 9, 0});
  row.set_source_rect(8, 16, 24, 48, 64, 64);
  row.set_dest_center(64, 64);
  check(row.vertices()[0].texcoord == m::Vec2{.125f, .25f} && row.vertex_position(3) == m::Vec3{8, 16, 0});
  row.set_source_rect(0, 0, 0, 0, 0, 64);
  row.set_source_rect(0, 0, 0, 0, 64, 0);
  check(row.vertices()[0].texcoord == m::Vec2{.125f, .25f});
  row.set_vertex_uv(0, std::numeric_limits<float>::infinity(), 1);
  row.set_dest_center(64, 64);
  check(row.vertex_position(3) == m::Vec3{8, 16, 0});
  row.set_vertex_count(6);
  row.set_primitive_type(4);
  row.set_alpha(-5);
  row.set_color(270, -1, 7);
  row.set_vertex_alpha({.index = 5, .alpha = 260});
  row.set_vertex_color(5, 7, 15, 22);
  check(row.vertices()[0].diffuse_color == 0x00ff0007 && row.vertices()[5].diffuse_color == 0xff070f16);
  auto packed = row.vertices()[5].diffuse_color;
  check(
    get_color_a(packed) == 255 && get_color_r(packed) == 7 && get_color_g(packed) == 15 && get_color_b(packed) == 22
  );
  row.set_vertex_count(-1);
  check(row.vertex_count() == 6);
  row.set_vertex_count(4);
  check(row.vertices()[3].diffuse_color == 0xffffffff);
  pool.activate(a, false);
  pool.compact([](int) { return false; });
  pool.activate(a, true);
  check(!pool.prepare([](int) { return true; }, [](int) { return .5; }));
  auto& buckets = pool.buckets_;
  check(buckets.size() == 101 && buckets.bucket(50) == std::vector<unsigned>{b, c, a});
  buckets.set_shader_range(7, .2, .9);
  buckets.set_shader_range(8, .3, .5);
  buckets.reset_shader_range(.4, .4);
  check(
    buckets.shader_at(19) == 0
    && buckets.shader_at(20) == 7
    && buckets.shader_at(30) == 8
    && buckets.shader_at(40) == 0
    && buckets.shader_at(50) == 8
    && buckets.shader_at(90) == 7
  );
  buckets.reset_all_shaders();
  check(buckets.shader_at(50) == 0);
  buckets.set_fog(true, 0xffff0000u, {1, 5});
  check(buckets.fog_enabled_ && buckets.fog_end_ == 5 && buckets.fog_color_ == 0xffff0000u);
  pool.delete_by_script_id(11, [](int v) { return v; }, [&](unsigned id) { pool.erase_columns(id); });
  pool.compact([](int) { return false; });
  check(!pool.exists(a) && pool.exists(b) && !pool.exists(c) && pool.view(b).vertex_count() == 4);
  check(pool.valid_ids() == std::vector<int>{1});
}

void geometry_boundaries() {
  TransformedVertex flat;
  LitVertex         lit;
  NormalVertex      normal;
  check(flat.position == m::Vec4{} && !flat.diffuse_color && flat.texcoord == m::Vec2{});
  check(lit.position == m::Vec3{} && !lit.diffuse_color && lit.texcoord == m::Vec2{});
  check(normal.position == m::Vec3{} && normal.normal == m::Vec3{} && normal.texcoord == m::Vec2{});
  RenderSession session({});
  Transform3D   transform;
  transform.position_ = {3, 6, 9};
  auto camera         = m::translation(1, 2, 3);
  auto fallback       = m::mul(transform.calculate_world_matrix(), camera);
  auto screen         = [&] { return transform.screen_matrix(session, &camera); };
  session.viewport    = {0, 0, 640, 480};
  session.view        = m::identity();
  session.projection  = {};
  check(screen() == fallback);
  session.view       = m::scale(1, 0, 1);
  session.projection = m::identity();
  check(screen() == fallback);
  session.view = m::identity();
  check(screen() != fallback);
  session.viewport           = {32, 16, 384, 448};
  session.projection.m[2][3] = 2.f;
  session.submit_vertices({Primitive::points, 1, &lit, {}, 1, false, false}, {});
  auto const& clip = session.frame.passes.back().draws.back().camera.projection;
  check(clip.m[3][0] == 1.f / 384 && clip.m[3][1] == -1.f / 448);
  check(clip.m[2][0] == 2.f / 384 && clip.m[2][1] == -2.f / 448 && clip.m[2][3] == 2.f);
  session.projection       = m::identity();
  session.lighting         = true;
  session.light.direction  = {0, 0, -2};
  session.light.diffuse    = {1, 0, 0, 1};
  session.light.ambient    = {0, 1, 0, 1};
  session.material.diffuse = {1, 1, 1, 1};
  session.material.ambient = {0, 1, 1, 1};
  normal.normal            = {0, 0, 1};
  session.submit_vertices({Primitive::points, 1, &normal, {}, 2, false, false}, {});
  check(session.frame.passes.back().draws.back().scratch.front().color == 0xffffff00u);
  session.light.direction.z = 1;
  session.submit_vertices({Primitive::points, 1, &normal, {}, 2, false, false}, {});
  check(session.frame.passes.back().draws.back().scratch.front().color == 0xff00ff00u);
  session.lighting = false;
  session.submit_vertices({Primitive::points, 1, &flat, {}, 0, false, false}, {});
  auto const& raw = session.frame.passes.back().draws.back();
  check(!raw.projected && raw.scratch[0].x == -31.5f && raw.scratch[0].y == -15.5f);
  session.submit_vertices(
    {
      Primitive::triangles, 1, &lit, std::array<std::uint16_t, 2>{0, 0},
          1, false, false
  },
    {}
  );
  check(session.failed && session.frame.passes.back().draws.size() == 4);
  Primitive2DBuffer quad;
  quad.set_vertex_count(4);
  quad.set_vertex_uv(0, {1, 2});
  SpriteList2DBuffer list;
  Camera3D           projection;
  projection.set_projection(640, 480, 1, 2000);
  auto expected = projection.mat_projection_;
  for (Extent size: {
         Extent{ 0,  1},
         { 1,  0},
         {-1,  1},
         { 1, -1}
  }) {
    session.viewport = {0, 0, size.width, size.height};
    Transform3D::coordinate_matrices(session);
    check(screen() == fallback && session.projection == m::identity());
    projection.set_projection(static_cast<float>(size.width), static_cast<float>(size.height), 1, 2000);
    check(projection.mat_projection_ == expected);
    quad.set_source_rect({1, 2, 3, 4}, size);
    check(quad.vertex(0)->texcoord == m::Vec2{1, 2});
    list.add_vertex(size);
    check(list.vertex_count() == 0);
  }
  engine::image::Image image;
  std::string          report;
  check(!session.report_capture(image, report));
  image.width = 1;
  check(!session.report_capture(image, report));
  image.height = 1;
  check(!session.report_capture(image, report) && report.empty());
}

void transformed_text() {
  engine::runtime::GraphicsHost graphics{{}};
  graphics.present.filter   = engine::graphics::present_filter::sharp_bilinear;
  auto const position       = engine::math::Vec3{12.75f, -8.25f, .3f};
  graphics.present.subpixel = false;
  check(graphics.display_position(position) == position);
  graphics.scale = 2.f;
  check(graphics.display_position(position) == engine::math::Vec3{12, -8, .3f});
  graphics.present.subpixel = true;
  check(graphics.display_position(position) == position);
  engine::runtime::TextBatch batch;
  batch.sprites.push_back({
    .destination = {0, 0, 9.5, 11.5},
    .source      = {0, 0,  10,   12},
    .page        = std::make_unique<engine::runtime::TextureEntry>(),
    .side        = 16
  });
  for (bool subpixel: {false, true}) {
    graphics.scale = subpixel ? 2.f : 1.f;
    check(graphics.subpixel_rendering() == subpixel);
    for (float angle: {90.f, 180.f}) {
      int draws{};
      batch.draw(
        {
          graphics
      },
        {.angle = {0, 0, angle}, .scale = {2, 2, 1}},
        [&](VertexStream stream, auto*) {
        ++draws;
        check(stream.count == 2);
        auto const* vertices = static_cast<TransformedVertex const*>(stream.vertices);
        // Stored coordinates precede the final half-pixel correction in pixel_edge.
        auto const  x        = (vertices[0].position.x + vertices[3].position.x) * .5f;
        auto const  y        = (vertices[0].position.y + vertices[3].position.y) * .5f;
        auto const  expected = subpixel ? m::Vec2{4.25f, 5.25f} : m::Vec2{3.5f, angle == 90.f ? 5.5f : 4.5f};
        check(std::abs(x - expected.x) < 1e-5f && std::abs(y - expected.y) < 1e-5f);
      }
      );
      check(draws == 1);
    }
  }
}

void geometry() {
  geometry_boundaries();
  Camera3D camera;
  camera.angle_elevation_ = 0;
  camera.angle_azimuth_   = 0;
  check(camera.position() == m::Vec3{500, 0, 0});
  camera.set_projection(640, 480, 1, 2000);
  check(camera.view() == m::look_at_lh({500, 0, 0}, {0, 0, 0}, {0, 1, 0}));
  check(camera.project({0, 0, 0}) == m::Vec2{320, 240});
  auto p = camera.project({0, 10, 0});
  check(std::abs(p.y - (240. - 240. * 10. / 500. / std::tan(std::numbers::pi / 8))) < 0.00005);
  camera.reset();
  check(camera.radius_ == 500 && camera.clip_near_ == 10);
  Camera2D flat;
  flat.reset({641, 481});
  check(flat.matrix() == m::identity());
  flat.pos_     = {330, 235};
  flat.ratio_x_ = 2;
  flat.ratio_y_ = .5;
  check(flat.origin() == m::Vec2{-340, 122.5f});
  check(flat.matrix() == m::mul(m::scale(2, .5, 1), m::translation(-340, 122.5f, 0)));
  flat.reset({640, 480}, m::Vec2{320.25f, 240.75f});
  check(flat.origin(true) == m::Vec2{-.25f, -.75f});
  check(flat.origin() == m::Vec2{});
  Transform3D t;
  t.position_     = {4, 6, 1};
  t.scale_        = {2, 3, 4};
  t.mat_relative_ = m::translation(7, 9, 11);
  check(t.calculate_world_matrix() == m::mul(m::mul(m::scale(2, 3, 4), m::translation(4, 6, 1)), t.mat_relative_));
  Primitive2DBuffer buffer;
  buffer.set_vertex_count(4);
  buffer.set_source_rect({0, 0, 8, 16}, {32, 32});
  buffer.set_dest_center({32, 32});
  auto out = buffer.expand(t);
  check(out[0].position == m::Vec4{-5, -19.5f, 5, 1} && buffer.vertex(0)->position.x == -4.5f);
  buffer.set_dest_center({8, 16});
  Transform3D subpixel_pose;
  subpixel_pose.position_ = {100.3f, 100.7f, 0};
  subpixel_pose.scale_    = {2, 3, 1};
  subpixel_pose.angle_.z  = 90;
  auto subpixel_out       = buffer.expand(subpixel_pose, nullptr, true);
  auto center             = m::Vec2{};
  for (auto const& vertex: subpixel_out) {
    center.x += vertex.position.x / static_cast<float>(subpixel_out.size());
    center.y += vertex.position.y / static_cast<float>(subpixel_out.size());
  }
  check(std::abs(center.x - 99.8f) < 1e-4f && std::abs(center.y - 100.2f) < 1e-4f);
  {
    auto make_atlas = [](int tw, int th) {
      engine::preload::GpuImage img;
      img.pixels.width  = static_cast<unsigned>(tw);
      img.pixels.height = static_cast<unsigned>(th);
      img.pixels.rgba.assign(static_cast<std::size_t>(tw) * th * 4uz, 0);
      return img;
    };
    auto set_px =
      [](engine::preload::GpuImage& img, int x, int y, std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a) {
      auto const i           = (static_cast<std::size_t>(y) * img.pixels.width + static_cast<std::size_t>(x)) * 4uz;
      img.pixels.rgba[i + 0] = r;
      img.pixels.rgba[i + 1] = g;
      img.pixels.rgba[i + 2] = b;
      img.pixels.rgba[i + 3] = a;
    };
    auto paint_circle =
      [&](engine::preload::GpuImage& img, double cx, double cy, double rad, int x0, int y0, int x1, int y1) {
      for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x)
          if (std::hypot(x - cx, y - cy) <= rad) set_px(img, x, y, 255, 255, 255, 255);
    };
    auto atlas = make_atlas(256, 256);
    // 0..63 closed-grid circle centered at 31.5 -> pivot_offset (+0.5, +0.5).
    paint_circle(atlas, 31.5, 159.5, 8.0, 0, 128, 64, 192);
    // 1..64 closed-grid circle centered at 31.5 -> pivot_offset (-0.5, -0.5).
    paint_circle(atlas, 31.5, 31.5, 8.0, 0, 0, 64, 64);
    // 0..30 non-(%8==7) closed-grid circle over pixels 128..158 centered at 143.0 (edge 143.5) -> (+0.5, +0.5).
    paint_circle(atlas, 143.0, 15.0, 6.0, 128, 0, 159, 31);
    // Solid 63x63 opaque UI box -> must stay {0, 0}.
    for (int y = 64; y < 127; ++y)
      for (int x = 64; x < 127; ++x) set_px(atlas, x, y, 200, 200, 200, 255);
    // True odd 15x15 circle centered at 7.0 -> {0, 0}.
    paint_circle(atlas, 207.0, 7.0, 5.0, 200, 0, 215, 15);
    // Asymmetric wedge -> {0, 0}.
    for (int y = 200; y < 220; ++y)
      for (int x = 200; x <= 200 + (y - 200) / 2; ++x) set_px(atlas, x, y, 255, 100, 0, 255);
    // Single-axis symmetric arrow centered at x=16.0 inside [0, 31) (w=31, symmetric at dx=+0.5).
    for (int y = 200; y < 220; ++y) {
      int const half = std::ranges::max(0, (y - 200) / 3);
      for (int x = 16 - half; x <= 16 + half; ++x) set_px(atlas, x, y, 255, 255, 255, 255);
    }

    check(pivot_offset(&atlas, {0, 128, 63, 191}) == std::array{.5f, .5f});
    check(pivot_offset(&atlas, {1, 1, 64, 64}) == std::array{-.5f, -.5f});
    check(pivot_offset(&atlas, {128, 0, 158, 30}) == std::array{.5f, .5f});
    check(pivot_offset(&atlas, {64, 64, 127, 127}) == std::array{0.f, 0.f});
    check(pivot_offset(&atlas, {200, 0, 215, 15}) == std::array{0.f, 0.f});
    check(pivot_offset(&atlas, {200, 200, 231, 231}) == std::array{0.f, 0.f});
    check(pivot_offset(&atlas, {0, 200, 31, 231}) == std::array{.5f, 0.f});

    {
      auto source = make_atlas(600, 64);
      paint_circle(source, 31.5, 31.5, 8.0, 0, 0, 64, 64);
      source.remember_alpha();
      auto png = engine::image::encode_image(source.pixels, 2);
      check(png.has_value());
      source.encoded = std::move(*png);
      source.pixels.rgba.clear();
      RenderSession context{{}};
      auto&         scratch = context.pivot_source;
      check(pivot_offset(&source, {600, 64, 0, 0}, &scratch) == std::array{0.f, 0.f});
      check(pivot_offset(&source, {599, 64, 900, 0}, &scratch) == std::array{0.f, 0.f});
      check(scratch.decodes == 0);
      check(pivot_offset(&source, {-600, 0, 63, 63}, &scratch) == std::array{.5f, .5f});
      check(scratch.decodes == 1 && scratch.slots.front().image_id == source.image_id);
      auto const* storage = scratch.slots.front().pixels.rgba.data();
      check(pivot_offset(&source, {64, 64, 1, 1}, &scratch) == std::array{-.5f, -.5f});
      check(scratch.slots.front().pixels.rgba.data() == storage);
      source.keyed = true;
      check(pivot_offset(&source, {0, 0, 63, 63}, &scratch) == std::array{.5f, .5f});
      check(scratch.decodes == 2 && scratch.slots[1].keyed);
      auto blank = make_atlas(600, 64);
      auto other = engine::image::encode_image(blank.pixels, 2);
      check(other.has_value());
      blank.encoded = std::move(*other);
      blank.keyed   = true;
      blank.pixels.rgba.clear();
      check(pivot_offset(&blank, {0, 0, 63, 63}, &scratch) == std::array{0.f, 0.f});
      check(scratch.slots[2].image_id == blank.image_id);
      source.keyed = false;
      static_cast<void>(pivot_offset(&source, {0, 0, 62, 62}, &scratch));
      check(scratch.decodes == 3 && scratch.slots.front().pixels.rgba.data() == storage);
      context.collect();
      static_cast<void>(pivot_offset(&source, {1, 1, 62, 62}, &scratch));
      check(scratch.decodes == 3 && scratch.slots.front().pixels.rgba.data() == storage);
    }

    // After GPU upload clears pixels, cache hits remain valid and encoded fallback decodes lazily.
    atlas.pixels.rgba.clear();
    check(pivot_offset(&atlas, {0, 128, 63, 191}) == std::array{.5f, .5f});
    check(pivot_offset(&atlas, {1, 1, 64, 64}) == std::array{-.5f, -.5f});

    Primitive2DBuffer sprite;
    sprite.set_vertex_count(4);
    constexpr Rect   source{0, 128, 63, 191};
    constexpr Extent size{256, 256};
    sprite.set_source_rect(source, size);
    sprite.set_dest_center(size, &atlas);
    check(sprite.pivot_offset == std::array{.5f, .5f});
    check(sprite.expand({}, nullptr, true)[0].position.x == -32.5f);
    for (float angle: {0.f, 45.f, 90.f, 180.f, 270.f}) {
      Transform3D pose;
      pose.position_ = {100.25f, 150.75f, 0};
      pose.angle_.z  = angle;
      auto verify    = [&](auto const& a, auto const& b, auto const& c, bool subpixel) {
        auto const u       = (32. / 256 - a.texcoord.x) / (b.texcoord.x - a.texcoord.x);
        auto const v       = (160. / 256 - a.texcoord.y) / (c.texcoord.y - a.texcoord.y);
        auto       project = [&](double origin, double right, double bottom) {
          return origin + u * (right - origin) + v * (bottom - origin) + (subpixel ? .5 : 0.);
        };
        check(std::abs(project(a.position.x, b.position.x, c.position.x) - pose.position_.x) < 1e-4);
        check(std::abs(project(a.position.y, b.position.y, c.position.y) - pose.position_.y) < 1e-4);
      };
      for (bool subpixel: {false, true}) {
        auto vertices = sprite.expand(pose, nullptr, subpixel);
        verify(vertices[0], vertices[1], vertices[2], subpixel);
      }
      SpriteList2DBuffer batch;
      batch.source = source;
      batch.center_list(&atlas);
      batch.add_vertex(size, pose, true);
      verify(*batch.vertex(0), *batch.vertex(2), *batch.vertex(1), true);
      batch.set_list_rect({0, 0, 63, 63});
      check(batch.pivot_offset == std::array{0.f, 0.f});
    }
    sprite.set_dest_rect({0, 0, 63, 63});
    check(sprite.pivot_offset == std::array{0.f, 0.f} && sprite.expand({}, nullptr, true)[0].position.x == -.5f);
    sprite.set_dest_center(size, &atlas);
    sprite.set_vertex_position(0, {1, 1, 1, 1});
    check(sprite.pivot_offset == std::array{0.f, 0.f});
    for (auto rect: {
           Rect{  0,  0,  64,  64},
           Rect{ 64, 64, 127, 127},
           Rect{200,  0, 215,  15}
    }) {
      sprite.set_source_rect(rect, size);
      sprite.set_dest_center(size, &atlas);
      check(sprite.pivot_offset == std::array{0.f, 0.f});
      check(sprite.dest_rect().left == -(rect.right - rect.left) / 2);
    }
    using Row = SpriteRowView<int, int>;
    Row::Columns columns;
    Row          row{columns, columns.append({1, 1, 0, 0, white_vertex()})};
    row.set_source_rect(0, 128, 63, 191, 256, 256);
    row.set_dest_center(256, 256, &atlas);
    check(columns.flags[row.row].pivot_offset == std::array{.5f, .5f});
    row.set_vertex_position(0, 1, 2);
    check(columns.flags[row.row].pivot_offset == std::array{0.f, 0.f});
    row.set_dest_center(256, 256, &atlas);
    row.set_dest_rect(0, 0, 63, 63);
    check(columns.flags[row.row].pivot_offset == std::array{0.f, 0.f});
  }
  buffer.indices = {0, 2, 1, 1, 2, 3};
  check(buffer.stream(Primitive::triangles, buffer.vertices()).count == 2);
  SpriteList2DBuffer list;
  list.source      = {0, 0, 8, 16};
  list.destination = {1.9, 2.7, 9.9, 18.6};
  list.add_vertex({32, 32});
  check(list.vertex_count() == 6);
  constexpr std::array order{0, 2, 1, 1, 2, 3};
  for (int i = 0; i < 6; ++i) {
    auto& v = *list.vertex(i);
    check(v.position == m::Vec4{(order[i] & 1) ? 8.5f : .5f, (order[i] & 2) ? 17.5f : 1.5f, 1, 1});
    check(v.texcoord == buffer.vertex(order[i])->texcoord);
  }
  list.clear_vertex_count();
  list.destination = {1.25, 2.75, 9.25, 18.75};
  list.add_vertex({32, 32}, {}, true);
  check(list.vertex(0)->position.x == .75f && list.vertex(0)->position.y == 2.25f);
  check(list.vertex(5)->position.x == 8.75f && list.vertex(5)->position.y == 18.25f);
  list.add_vertex({32, 32}, t);
  list.close_vertex(t);
  list.add_vertex({32, 32});
  check(list.vertex_count() == 12 && !t.changed() && list.vertex(6)->position.x == 5);
  list.clear_vertex_count();
  check(!list.closed && list.vertex_count() == 0);
  auto view      = m::look_at_lh({10, 0, 0}, {0, 0, 0}, {0, 1, 0});
  auto billboard = Sprite3DBuffer::world({}, &view);
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j) check(billboard.m[i][j] == view.m[j][i]);
  Sprite3DBuffer sprite;
  sprite.set_vertex_count(4);
  sprite.set_dest_rect({1, 2, 3, 4});
  sprite.set_source_rect({4, 8, 12, 32}, {16, 64});
  check(sprite.vertex(0)->texcoord == m::Vec2{.25f, .125f} && sprite.vertex(1)->texcoord == m::Vec2{.25f, .5f});
  check(sprite.vertex(2)->texcoord == m::Vec2{.75f, .125f} && sprite.vertex(3)->texcoord == m::Vec2{.75f, .5f});
  check(buffer.vertex(1)->texcoord == m::Vec2{.25f, 0} && buffer.vertex(2)->texcoord == m::Vec2{0, .5f});
  check(sprite.vertex(1)->position == m::Vec3{.5f, 3.5f, 0} && sprite.vertex(2)->position == m::Vec3{2.5f, 1.5f, 0});
  NormalPrimitive3D normal;
  normal.set_vertex_count(1);
  normal.set_normal(0, {0, 0, -1});
  check(normal.vertex(0)->normal.z == -1);
  Trajectory3DBuffer trail;
  trail.set_initial_line({0, 0, 1}, {2, 0, 1});
  trail.add_point(m::identity());
  trail.advance();
  trail.add_point(m::translation(0, 2, 0));
  trail.advance();
  trail.add_point(m::translation(0, 4, 0));
  check(trail.segments.size() == 9 && trail.segments[0].alpha == 215 && trail.segments[2].alpha == 241);
  LitPrimitive3D lit;
  trail.generate(lit, 2);
  check(lit.vertex_count() == 18 && lit.vertex(1)->position.x == 1.5f && lit.vertex(0)->diffuse_color == 0xd7d7d7d7);
  check(lit.vertex(2)->texcoord.x == static_cast<float>(1. / 2 / 9) && lit.vertex(3)->texcoord.y == 1);
  for (int invalid: {0, -1}) {
    trail.generate(lit, invalid);
    check(!lit.vertex_count());
  }
  for (int i = 0; i < 13; ++i) trail.advance();
  trail.generate(lit, 2);
  check(lit.vertex_count() == 0);
  trail.decay = std::numeric_limits<int>::min();
  for (int i = 0; i < 3; ++i) trail.add_point(m::identity());
  trail.advance();
  check(trail.segments.front().alpha == std::numeric_limits<int>::max());
  trail.generate(lit, 1);
  check(lit.vertex(0)->diffuse_color == 0xffffffffu);
  trail.decay = std::numeric_limits<int>::max();
  trail.advance();
  trail.advance();
  check(trail.segments.empty());
}

auto trimmed_sprites() -> void {
  std::shared_ptr<GpuImage> img{std::make_unique<GpuImage>()};
  img->src_width = img->src_height = 16;
  img->opaque_bounds               = {5, 4, 10, 11, true};
  // A 90 degree rotation with independent X/Y scale and both UV axes flipped.
  gfx::SpriteInstance q{32, 0, 32, 48, 0, 0, 0, 48, 1, 1, 0, 0, 0xffffffffu, gfx::sprite_mode::transformed_quad};
  auto                original{q};
  check(trim_quad(q, *img));
  check(q.u0 == .75f && q.v0 == 13.f / 16 && q.u1 == 3.f / 16 && q.v1 == .125f);
  check(
    q.x == 26
    && q.y == 12
    && q.z == 26
    && q.w == 39
    && q.h == 4
    && q.origin_x == 12
    && q.origin_y == 4
    && q.angle_rad == 39
  );
  q    = original;
  q.u0 = 2;
  check(trim_quad(q, *img) && q.u0 == 2 && q.x == 32 && q.y == 0);
  q          = original;
  q.origin_y = 3;
  check(trim_quad(q, *img) && q.u0 == 1 && q.x == 32);
  RenderSession render{{}};
  render.viewport = {0, 0, 16, 16};
  render.cull     = 1;
  render.fill     = 3;
  render.blend    = std::to_underlying(gfx::blend_mode::alpha);
  std::array<TransformedVertex, 4> v{};
  for (unsigned i{}; i < v.size(); ++i) {
    auto const u{static_cast<float>(i % 2)}, w{static_cast<float>(i / 2)};
    v[i] = {
      {u * 16, w * 16, 0, 1},
      0xffffffffu, {u, w}
    };
  }
  auto draw{[&] { render.submit_vertices({Primitive::triangle_strip, 2, v.data(), {}, 0, true, false}, img); }};
  img->opaque_bounds = {};
  draw();
  check(render.frame.passes.back().draws.empty());
  render.blend = std::to_underlying(gfx::blend_mode::add_rgb);
  draw();
  check(render.frame.passes.back().draws.back().instance_count == 1);
  render.blend                     = std::to_underlying(gfx::blend_mode::alpha);
  render.binding.shader.generation = 1;
  draw();
  auto const& custom{render.frame.passes.back().draws.back()};
  check(
    !custom.instance_count
    && custom.stream().size() == 6
    && custom.stream().front().u == 0
    && custom.stream().back().u == 1
  );
}

auto texture_lifetime() -> void {
  RenderSession session{{}};
  session.width = session.height = 16;
  session.device                 = {.width = 16, .height = 16, .prefer_warp = true, .prewarm = false};
  session.request.name           = "d3d11";
  session.request.strict         = true;
  check(session.start());
  {
    std::string          report;
    engine::image::Image sample{
      2, 1, {0, 0, 0, 255, 0, 0, 0, 255}
    };
    ++session.frames;
    check(!session.report_capture(sample, report));
    sample.rgba = {120, 120, 120, 255, 120, 120, 120, 255};
    check(!session.report_capture(sample, report));
    sample.rgba = {0, 0, 0, 255, 120, 120, 120, 255};
    report.clear();
    check(session.report_capture(sample, report) && report.contains("nonblack=1 colored=0"));
    --session.frames;
  }
  engine::runtime::TextureCatalog catalog;
  auto                            ticket{catalog.reserve("coverage")};
  auto                            data{
    engine::image::encode_image({2, 1, {255, 100, 0, 128, 0, 100, 50, 0}},
    2)
  };
  check(data.has_value() && ticket.fresh);
  auto bytes{[&](bool) -> engine::runtime::ImageBytes { return *data; }};
  check(catalog.complete(ticket.entry, &session, bytes).has_value());
  auto transient = catalog.reserve("transient");
  auto attempts  = 0;
  auto recovered = catalog.complete(transient.entry, &session, [&](bool) -> engine::runtime::ImageBytes {
    if (!attempts++) return std::vector<std::byte>(data->size());
    return *data;
  });
  check(recovered && recovered->contains("header_invalid") && recovered->contains("same_fingerprint=false"));
  check(attempts == 2 && transient.entry->asset());
  auto broken  = catalog.reserve("broken");
  attempts     = 0;
  auto failure = catalog.complete(broken.entry, &session, [&](bool) -> engine::runtime::ImageBytes {
    ++attempts;
    return std::vector<std::byte>(8);
  });
  check(!failure && failure.error().contains("same_fingerprint=true") && attempts == 2);
  auto replacement = catalog.reserve("broken");
  check(replacement.fresh && replacement.entry != broken.entry && catalog.complete(replacement.entry, &session, bytes));
  auto item{ticket.entry->asset()};
  check(item && item->src_width == 2 && item->src_height == 1);
  session.cache_limit = 0;
  check(session.resolve(item).generation && !item->premult_handle.generation);
  session.cache_limit = engine::preload::Residency::premult_budget;
  check(session.start() && !item->handle.generation && session.resolve(item).generation);
  check(item->premult_handle.generation && item->pixels.rgba.empty() && session.premult_bytes == 8);
  check(item->opaque_bounds == engine::image::Image::Bounds{0, 0, 1, 1, true} && item->has_semi_alpha);
  gfx::Draw2d draw{};
  for (auto mode:
       {gfx::blend_mode::alpha,
        gfx::blend_mode::add_argb,
        gfx::blend_mode::premultiplied_alpha,
        gfx::blend_mode::add_rgb,
        gfx::blend_mode::multiply,
        gfx::blend_mode::shadow,
        gfx::blend_mode::alpha_inv}) {
    draw.blend = mode;
    for (auto profile:
         {gfx::blend_profile::native, gfx::blend_profile::ph3_legacy, gfx::blend_profile::ph3sx_separate}) {
      draw.profile = profile;
      item->bind_texture(draw, false);
      auto const copy{profile != gfx::blend_profile::ph3_legacy && gfx::zero_alpha_identity(mode)};
      check(draw.texture == (copy ? item->premult_handle : item->handle));
      check(draw.scope == (copy ? gfx::alpha_scope::premultiplied : gfx::alpha_scope::straight));
    }
  }
  draw.blend                    = gfx::blend_mode::alpha;
  draw.shader.shader.generation = 1;
  item->bind_texture(draw, false);
  check(draw.texture == item->handle);
  catalog.invalidate();
  check(!item->premult_handle.generation && !item->handle.generation);
  check(session.start() && !item->premult_handle.generation && !session.premult_bytes);
  check(session.resolve(item).generation && item->premult_handle.generation && session.resident_ == 16);
  ticket.entry.reset();
  item.reset();
  session.scene(1);
  session.collect();
  while (session.drain_retired_step()) {}
  check(
    session.finish_retirements()
    && session.images.empty()
    && !session.premult_bytes
    && !session.resident_
    && session.stale_maps.empty()
    && session.retirement.resources >= 2
  );
}
}  // namespace

int main() {
  auto folder =
    fs::current_path() / std::format("scene-test-{}", std::chrono::steady_clock::now().time_since_epoch().count());
  check(fs::create_directory(folder));
  text_files(folder);
  binary_files(folder);
  check(fs::remove(folder));
  trimmed_sprites();
  texture_lifetime();
  scene();
  geometry();
  transformed_text();
  std::println("Script files, scene pool, cameras, transformed streams, billboards and trajectories passed");
}
