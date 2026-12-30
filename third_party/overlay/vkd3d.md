# Shader dependencies

- [Wine vkd3d 1.19](https://gitlab.winehq.org/wine/vkd3d/-/tree/5c355b5963ef7a51eb152a8f1544542bf5b25610) is LGPL-2.1-or-later. See the checkout's COPYING and individual source notices. The static build uses the complete shader compiler and its common utilities. Keep the matching source, notices and relinkable objects with distribution materials.
- [SPIRV-Headers](https://github.com/KhronosGroup/SPIRV-Headers/tree/fb1379425b16e58dcbdda7be0f8604a7f5cdce78) supplies the unified grammar declarations. See LICENSE in the checkout.
- [SPIRV-Cross](https://github.com/KhronosGroup/SPIRV-Cross/tree/9386697ee5848b5244ebd39009568822a9d915bb) is Apache-2.0 OR MIT. Only its libraries enable C++ exceptions. The runtime uses the C ABI.

## Rebuilding the generated files

Use a clean vkd3d checkout at the pinned revision with Bison 3.8.2, Flex 2.6.4, mingw-w64-tools 13.0.0, Perl with JSON, GNU tar and xz. Run from the checkout root. The archive contains generated text only, shared by all hosts.

```bash
v=$PWD
d=$(mktemp -d); ln -s "$v/libs" "$d/libs";ln -s "$v/include" "$d/include";cd "$d"
for input in hlsl preproc; do
 bison --no-lines -d -o "$input.tab.c" libs/vkd3d-shader/$input.y
 flex -L -o "$input.yy.c" libs/vkd3d-shader/$input.l
done
for idl in vkd3d_d3dcommon vkd3d_d3dx9shader;do
 x86_64-w64-mingw32-widl -Iinclude -h -o "$idl.h" include/$idl.idl
done
perl libs/vkd3d-shader/make_spirv include/private/spirv.core.grammar.json > "$d/spirv_grammar.h"
cd "$d";
tar --mtime=@0 --owner=0 --group=0 --sort=name -cJf vkd3d-1.19.tar.xz *.c *.h
sha256sum vkd3d-1.19.tar.xz
```

Expected SHA-256 is `31bb408c7df1b0c688e2e7155eae5344fcf6bd6a0cde6367c98df0de633597ca`.
