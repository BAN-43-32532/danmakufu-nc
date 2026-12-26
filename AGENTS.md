# Danmakufu: New Classic（弹幕风：新典）

唯一代码代称为 `dnc`。开发使用本地 `main`。清除无效代理后运行 `git fetch --tags origin`，用 `git rev-list --left-right --count origin/main...public-main` 核查公开镜像。保留远端和工作树改动，禁止把公开历史合入本地开发分支。

## 源码约定

- 仓库内所有跟踪的文本文件统一使用 LF 行尾。该要求由用户明确指定，后续新增和修改内容均须保持 LF。
- 自建目录、文件、模块、CMake 目标用单数。保留上游路径和集合变量名。
- 使用 C++26 命名模块与 `import std;`。统一使用大括号初始化，多字段优先指定初始化器。
- `app/`、`engine/`、`test/` 禁用裸 C 数组。使用 `std::array`、`std::to_array`、`std::span` 或 `std::string_view`。ABI 结构用静态断言核验标准布局、尺寸和对齐。
- `app/` 不引入 OS 头文件、平台条件编译或原生句柄。应用窗口使用 `SDL_Window*`，系统调用由平台层或后端处理。
- 业务字符串和路径使用 UTF-8。在系统 API、脚本 UTF-16 语义及旧二进制格式边界转换。禁止按作品路径或文件名特判。
- 只运行无头或隔离的隐藏窗口测试，未经授权禁止打开前台窗口。

## 构建与执行效率规范

- 耗时命令在同一次执行脚本内等待进程退出。每次等待 60 秒，禁止每 10 秒返回轮询。仅在退出、出现明确错误或连续 15 分钟无输出时返回处理。
- 修改模块接口前一次检索全部调用方，批量完成接口和调用方修改后统一编译，减少 GCC 模块缓存级联重建。
- 合并独立只读检索，验收时串联构建、策略检查和并行测试。保持原有 PATH。
- MinGW 编译、模块扫描、资源编译和 LTO 链接由 CMake 将临时文件定向到 `build/.tmp`。验证构建时保留 shell 原有的临时目录设置。
- 沙箱限制系统临时目录时，运行 CTest 或 Python 测试前可将当前进程的 `TEMP` 和 `TMP` 指向 `build/.tmp` 的绝对路径。
- 禁止在测试、排障或研究中整份拷贝游戏目录或大体积 `.dat` 资源；需隔离可写工作目录时，对只读资源使用硬链接（修改单个脚本前先断链再写），任务结束后清理临时目录。
- 默认 `cmake --build --preset release` 仅构建三个主体程序及其依赖。迭代时用 `--target` 指定需要的程序和测试，例如 `cmake --build --preset release --target dnc dnc_graphics_test`。全量验收用 `release-tests` 构建 `dnc_tests`，再运行完整 CTest。

## 归档维护交接

- `engine/core/vfs.cpp` 中的 `parse_ph3sx()` 归档解析逻辑由项目维护者本人补充维护。今后任何任务都不得擅自删除、禁用或回退维护者已写好的解析逻辑。合并冲突时保留维护者的实现。

## 标准验收

```powershell
cmake --build --preset release-tests &&
  pwsh -NoProfile -File tool/check-policy.ps1 &&
  python -B tool/check-legacy.py --db build/compile_commands.json &&
  ctest --preset release -j 8
```
