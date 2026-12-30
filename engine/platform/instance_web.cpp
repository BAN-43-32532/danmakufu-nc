module dnc.engine.platform;
import std;
import dnc.vendor.sdl;

import dnc.engine.asset.unicode;
import dnc.engine.core.directory;

namespace engine::platform {
auto instance_key(std::string_view app, std::string_view directory) -> std::string;

struct SingleInstance::Impl {};

SingleInstance::SingleInstance() noexcept                 = default;
SingleInstance::SingleInstance(SingleInstance&&) noexcept = default;

auto SingleInstance::operator=(SingleInstance&& other) noexcept -> SingleInstance& {
  if (this == &other) return *this;
  release();
  impl_ = std::move(other.impl_);
  return *this;
}

SingleInstance::~SingleInstance() noexcept { release(); }

auto SingleInstance::acquire(std::string_view app_id, std::string_view directory_utf8) -> bool {
  release();
  if (app_id.empty() || directory_utf8.empty()) return false;
  if (app_id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") != app_id.npos)
    return false;
  auto state = std::make_unique<Impl>();
  impl_      = std::move(state);
  return true;
}

auto SingleInstance::publish_window([[maybe_unused]] SDL_Window* window) noexcept -> void {}

auto SingleInstance::listen([[maybe_unused]] SDL_Window* window, [[maybe_unused]] ReceivePaths receive) -> bool {
  return false;
}

auto SingleInstance::forward([[maybe_unused]] std::span<std::string const> paths) const -> bool { return false; }

auto SingleInstance::activate_existing() const noexcept -> bool { return contact({}); }

auto SingleInstance::contact([[maybe_unused]] std::span<char> payload) const noexcept -> bool { return false; }

auto SingleInstance::release() noexcept -> void { impl_.reset(); }

auto SingleInstance::locked() const noexcept -> bool { return impl_ != nullptr; }
}  // namespace engine::platform
