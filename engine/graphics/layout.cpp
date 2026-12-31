module dnc.engine.graphics;
import std;

namespace meta = std::meta;

namespace engine::graphics {
static_assert(
  std::is_standard_layout_v<Vertex3d>
  && sizeof(Vertex3d) == 36
  && meta::offset_of(^^Vertex3d::nx).bytes == 12
  && meta::offset_of(^^Vertex3d::u).bytes == 24
  && meta::offset_of(^^Vertex3d::color).bytes == 32
);

static_assert(
  std::is_standard_layout_v<SpriteInstance>
  && sizeof(SpriteInstance) == 60
  && meta::offset_of(^^SpriteInstance::w).bytes == 12
  && meta::offset_of(^^SpriteInstance::origin_x).bytes == 20
  && meta::offset_of(^^SpriteInstance::u0).bytes == 32
  && meta::offset_of(^^SpriteInstance::color).bytes == 48
  && meta::offset_of(^^SpriteInstance::mode).bytes == 52
  && meta::offset_of(^^SpriteInstance::bottom_color).bytes == 56
);

static_assert(
  meta::offset_of(^^Vertex2d::x).bytes == 0
  && meta::offset_of(^^Vertex2d::y).bytes == 4
  && meta::offset_of(^^Vertex2d::z).bytes == 8
  && meta::offset_of(^^Vertex2d::u).bytes == 12
  && meta::offset_of(^^Vertex2d::v).bytes == 16
  && meta::offset_of(^^Vertex2d::color).bytes == 20
);
}  // namespace engine::graphics
