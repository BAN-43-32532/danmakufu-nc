export module dnc.engine.runtime.host;
import std;
import dnc.engine.runtime.graphics;
import dnc.engine.runtime.input;
import dnc.engine.runtime.sound;
import dnc.engine.runtime.texture;
import dnc.engine.geometry;

export namespace engine::runtime {
struct Services {
  TextureCatalog*    textures{};
  SoundCatalog*      sounds{};
  GraphicsHost*      graphics{};
  InputHost*         input{};
  session::Camera3D* camera{};
  session::Camera2D* camera2d{};
  [[nodiscard]] auto ready() const noexcept -> bool;
};
}  // namespace engine::runtime
