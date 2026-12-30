module;
#include <llfio/llfio.hpp>
export module dnc.vendor.native_file;

export namespace engine::io::bridge {
using Native = LLFIO_V2_NAMESPACE::file_handle;
}  // namespace engine::io::bridge
