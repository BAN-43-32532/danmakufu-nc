file(GLOB_RECURSE core_sources CONFIGURE_DEPENDS "third_party/core-math/*.c")
list(FILTER core_sources INCLUDE REGEX "/(product_sum|sincos|tan|atan|asin|acos|atan2|log|log10|pow)[.]c$")
add_library(core_math STATIC ${core_sources})
configure_file(third_party/core-math/cases.wc cases.wc COPYONLY)
