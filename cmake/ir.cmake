# Only the exact source revisions verified against 698311a share its v25 IR.
# Preserve all other inputs, including the target, compiler, settings and
# unrelated VM sources. A later edit automatically gets a different identity.
# The native signature itself is never rewritten.
set(classic_ir_signature "${native_signature}")
# cache.cpp
string(REPLACE "8e6922943af8dd427392514dd5c8ac3ee3c612af5b8f4a40bf2770dcf2c81f93"
    "58a52622115de9b3f83587cb47df12954187d6aeb893b2e726ccf24a10d8222c"
    classic_ir_signature "${classic_ir_signature}")
# diagnostic.cppm
string(REPLACE "fcdaa34233ba314ccab796f3ad99c45e722b320757b9711fc4c028cf01214680"
    ""
    classic_ir_signature "${classic_ir_signature}")
# frontend.cpp
string(REPLACE "f260e051cf6a79bd2efccbd5679adac2aa0a843c7a4dd32f01b8916c2453b257"
    "5b784756a51acf739553dd46dba269c11d4c9fa66102b3213d2233742cee4c86"
    classic_ir_signature "${classic_ir_signature}")
# host.cpp
string(REPLACE "e730afbecebe63c36c657cfa1353fae03d40dc39de855e40bcb9cb780cb5a496"
    "f9df5c35e5700968780a0e51b89a4a5d1c33b7749ddef330bce1e2c7cb5d2d80"
    classic_ir_signature "${classic_ir_signature}")
# vm.cppm
string(REPLACE "888aa0d48ed4326abb65eaea354774ee26443a419d80bf60a4f9bb8ec88dfd16"
    "047463acc2ae968ffdf515c8ce47fcef8bde0ccd1829c3bc30d59e9eee8eba9f"
    classic_ir_signature "${classic_ir_signature}")

string(SHA256 classic_ir_signature "${classic_ir_signature}")
string(SUBSTRING "${classic_ir_signature}" 0 16 classic_ir_signature)
configure_file(engine/script/cache_build.cppm.in wrapper/cache_build.cppm @ONLY)
target_sources(dnc_engine PRIVATE FILE_SET ir_identity TYPE CXX_MODULES
    BASE_DIRS "${CMAKE_CURRENT_BINARY_DIR}/wrapper" FILES "${CMAKE_CURRENT_BINARY_DIR}/wrapper/cache_build.cppm")
