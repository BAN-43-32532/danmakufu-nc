module;
#define STBI_NO_STDIO
#define STBI_WRITE_NO_STDIO
#include <stb_image.h>
#include <stb_image_write.h>
export module dnc.vendor.stb;
export {
using ::stbi_image_free;
using ::stbi_info_from_memory;
using ::stbi_load_from_memory;
using ::stbi_write_jpg_to_func;
using ::stbi_write_png_to_func;
}
