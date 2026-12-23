#pragma once

namespace desktop {
bool emit_bytes(std::string_view text);
bool emit_line(std::string_view text);
bool emit_error(std::string_view text);
}  // namespace desktop
