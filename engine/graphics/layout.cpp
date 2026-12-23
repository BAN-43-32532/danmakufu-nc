module dnc.engine.graphics;
import std;

namespace engine::graphics {
static_assert(
  std::is_standard_layout_v<Vertex3d>
  && sizeof(Vertex3d) == 36
  && std::meta::offset_of(^^Vertex3d::nx).bytes == 12
  && std::meta::offset_of(^^Vertex3d::u).bytes == 24
  && std::meta::offset_of(^^Vertex3d::color).bytes == 32
);

static_assert(
  std::is_standard_layout_v<SpriteInstance>
  && sizeof(SpriteInstance) == 60
  && std::meta::offset_of(^^SpriteInstance::w).bytes == 12
  && std::meta::offset_of(^^SpriteInstance::origin_x).bytes == 20
  && std::meta::offset_of(^^SpriteInstance::u0).bytes == 32
  && std::meta::offset_of(^^SpriteInstance::color).bytes == 48
  && std::meta::offset_of(^^SpriteInstance::mode).bytes == 52
  && std::meta::offset_of(^^SpriteInstance::bottom_color).bytes == 56
);

static_assert(
  std::meta::offset_of(^^Vertex2d::x).bytes == 0
  && std::meta::offset_of(^^Vertex2d::y).bytes == 4
  && std::meta::offset_of(^^Vertex2d::z).bytes == 8
  && std::meta::offset_of(^^Vertex2d::u).bytes == 12
  && std::meta::offset_of(^^Vertex2d::v).bytes == 16
  && std::meta::offset_of(^^Vertex2d::color).bytes == 20
);
}  // namespace engine::graphics
