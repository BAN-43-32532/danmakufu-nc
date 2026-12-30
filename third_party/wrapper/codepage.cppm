export module dnc.vendor.codepage;
import std;

export namespace engine::codepage {
[[nodiscard]] auto convert(std::string_view bytes, unsigned page, bool decode) -> std::optional<std::string>;
}
