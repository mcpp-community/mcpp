---
subject: pack
status: landed
---

# C++ 模块经由 CPS：写出、读取与两侧的语义

**日期：** 2026-12-30 · **状态：** 已实现（mcpp 2026.12.30.1） · **涉及仓库：** mcpp、mcpp-plugins ·
**规范：** SPEC-007 R2.5、R2.7、R9.2，SPEC-014 §8.1 · **前序：** `2026-11-27-ecosystem-boundary-design.md` §3.12

## 1. 范围

2026.12.4.1 的 CPS 支持只描述头文件：库包写出的 `.cps` 不含模块，只有模块接口的包没有 `.cps`；读取时，描述了模块的组件只取其库
与头文件，并给出说明。本设计使模块在两个方向上完整经过：CMake 直接导入 mcpp 打出的包的模块，mcpp 直接导入 CMake 安装的包的模块。

## 2. 事实

以下各条在 CMake 4.5.1、GCC 16.1、LLVM 23.1.3 上测得，或读自 CMake 4.5 的源码与 CPS 0.15.0 的规范。

| # | 事实 |
|---|---|
| F1 | CPS 0.15.0 以组件或配置的属性 `cpp_module_metadata` 指向一个模块清单，格式为 P3286。libc++ 与 libstdc++ 以同一格式陈述 `std`。 |
| F2 | CMake 4.3 至 4.5 只在组件的 `configurations.<名>` 之下读取该属性，在组件一级写出时不读。 |
| F3 | CMake 为导入者单独编译清单中的单元以取得 BMI，不链接这次编译的目标文件：定义由库提供。 |
| F4 | 该编译所用的语言标准取自组件的 `compile_features`；没有它时，导入者的目标须自行陈述。CMake 写出 `c++23` 形式。 |
| F5 | 消费者的构建类型不在包的配置之中时，CMake 取包的已有配置；只有 `Release` 的包可用于每种构建类型。 |
| F6 | 从 `.cps` 读取的包，其单元导入另一个包的模块时，CMake 4.5 不把那个包交给单元的编译；CMake 自己安装的两个包结果相同。属性 `IMPORTED_CXX_MODULES_LINK_LIBRARIES` 补上这条边。 |
| F7 | 清单文件不存在时 CMake 给出警告，包的库与头文件照常可用；清单指向不存在的源文件时，链接该组件的程序配置失败。 |
| F8 | 发行版格式（`dist-deb`、`dist-rpm`）把 `interface/` 装到 `/usr/include/<包>/`，把 `lib/<腿>/` 装到库目录；`cps/` 下既非 `.pc` 也非 `.cps` 的文件被拒绝。 |
| F9 | 组件指向清单时，CMake 为链接它的每个程序生成编译其单元的目标，与程序是否导入无关：Makefiles 生成器被拒绝（`modules are not supported by this generator`），不支持模块的编译器同样被拒绝，C 程序也不例外。 |
| F10 | `type = "interface"` 的组件可以指向清单，并经 `requires` 得到同一个包的库、头文件目录；`compile_features` 经它到达链接它的程序。 |

2026.12.29.2 及以前，静态库包的归档不含已发布接口单元的目标文件，理由是 mcpp 的使用方自己编译这些单元。由 F3，这样的归档对
CMake 是不完整的；对只包含头文件的 C++ 程序也不完整，接口单元中定义的函数在链接时没有定义。

## 3. 决定

### 3.1 归档是完整的

归档持有包中每个单元的目标文件。mcpp 的使用方得到两份相同的定义，自己的一份在命令行上先出现，归档中的成员不被取用，与先前的
结果相同。移除成员的机制（按目标文件格式选择的命令、名单、`lib.exe /REMOVE:`）随之删除。

没有采用的做法：另写一份只给 CMake 的归档。同一腿会有两个内容不同的同名库，且只用头文件的程序仍然得到不完整的那一份。

### 3.2 写出

- 有模块接口的包写出一份 `interface/<身份>.modules.json`，单元以图中的事实列出：模块名、是否接口单元。它是接口的一部分，对各腿
  只有一份，计入 `interface/` 的摘要。
- 模块是 `.cps` 中单独的组件 `modules`：`requires` 为以包名为名的组件与接口所导入的各依赖的 `modules`，`compile_features` 与配置下的
  `cpp_module_metadata` 写在它之下（F2、F4、F5、F10）。配置为 `Release`，以 `dev` 打的包为 `Debug`。以包名为名的组件与先前相同，
  即库与头文件。
- 只有模块接口的包有 `.cps`，以 `modules` 为默认组件；没有 `.pc`：pkg-config 没有描述模块的字段。
- 依赖以其包自己的身份写出。先前写出的是清单中的键，缺省命名空间的包因此不能被找到。

清单不写在以包名为名的组件上。由 F9，这样做使只用头文件的程序在配置时失败，而它们先前可以构建；库的提供者把模块作为另一个目标
给出也是通行的做法（Vulkan-Headers 的 `Vulkan::HppModule`、fmt 的 `fmt-module`、nlohmann_json 的 `nlohmann_json_modules`）。

清单放在单元旁边而不放在 `.cps` 旁边。放在 `lib/<腿>/cps/` 时，`source-path` 跨越两棵被分别安装的目录，发行版格式的提供者须解析
并重写清单，而已发布的提供者拒绝整个包（F8）。放在单元旁边时，路径为文件名，移动 `interface/` 即移动两者；提供者只重写 `.cps` 中的
一个路径，尚未重写它的提供者写出的包仍可用于头文件（F7）。

### 3.3 读取

描述的读取结果是指令（SPEC-007 R2.5），因此模块也以指令表达，构建程序可以直接写出同样的陈述。

| 清单与组件的陈述 | 指令 |
|---|---|
| 目标文件在包的库中的单元：组件自己是 `archive` 或 `dylib`，或它所要求的本包组件是 | `prebuilt-interface`：编译以取得 BMI，目标文件不进入映像 |
| 其他单元 | `source`：没有库持有其目标文件，由使用方持有 |
| 单元的 `local-arguments` | `source-cxxflag`：一个源文件自己的选项 |
| 标准库的单元 | 不产生指令，`std` 由工具链提供 |

`prebuilt-interface` 是源文件的一种角色（`SourceKind::PrebuiltInterface`），由名单决定而不由扩展名决定。它参与扫描、规划、构建
数据库与缓存，与其他模块单元相同；只有链接与打包按角色区分。文件的内容进入缓存键：安装前缀由其他构建系统更新，路径不变时内容可变。

没有采用的做法：为 CPS 包在依赖图中加一个节点。CPS 包没有 mcpp 的清单、版本求解与锁定记录，加入后每个读取图的机制都须排除它；
与 `deps-cmake`、`deps-vcpkg` 的边界也不一致。

### 3.4 诊断

清单无法读取、缺少必需的字段、版本不符或指向不存在的源文件时拒绝，原因码为既有的 `cps-description-invalid`，消息指明描述、清单与
单元。组件要求的 C++ 标准高于包时给出警告 `cps/standard`：单元可能仍能编译，因此不拒绝。发布的接口导入预编译库的模块时，
`mcpp pack` 拒绝，因为包的使用方没有这个模块。

## 4. 边界

- 名为 `modules` 的包只有一个组件，它同时给出头文件与模块。
- F6 的属性由消费者的 `CMakeLists.txt` 陈述，docs/14 写出这一行。CPS 没有可写出它的字段。
- 没有库持有其目标文件的 `.ixx` 单元由 `[build] module_extensions` 陈述，与包自己的源文件相同；预编译库的单元不需要，因为它的角色由指令
  给出。
- `mcpp.plugins` 0.33.1 的 `dist-deb` 与 `dist-rpm` 重写 `@prefix@/interface/`。更早的版本写出的包用于头文件，导入模块时 CMake 报告
  清单不存在。

## 5. 验证

| 场景 | 用例 |
|---|---|
| CMake 导入静态库包与共享库包的模块：接口分区、实现分区、全局模块片段中的头文件、自带代码、另一个包的模块；未指定、`Debug`、`Release` 三种构建类型 | e2e `pack/cps` |
| 只用头文件的程序以 C++14 构建，不编译任何单元；以 Makefiles 生成器与系统编译器构建 C 程序 | e2e `pack/cps`、`pack/library` |
| 只有模块接口的包写出 `.cps` 与清单，不写 `.pc`；`descriptions` 不含 `cps` 时两者都没有；清单的角色与摘要；依赖以其包的身份写出 | e2e `pack/cps` |
| 归档含已发布单元的目标文件；`cl.exe` 的 `.lib` 同样 | e2e `pack/library`、`windows/libraries` |
| mcpp 导入 mcpp 打出的包与 CMake 安装的包，`dev` 与 `release`，测试程序也导入；前缀重新安装后重新编译 | e2e `build-program/cps` |
| 单元的目标文件不进入映像；共享库只有一份状态 | e2e `build-program/cps` |
| 依赖读取描述的库的程序；该库的打包与拒绝 | e2e `build-program/cps` |
| 单元自己的选项、标准库的单元、更高的 C++ 标准 | e2e `build-program/cps` |
| 清单的七种错误各有原因，改正后重新读取 | e2e `build-program/cps` |
| 清单的读写、可移动性、版本；组件闭合与去重；指令、角色与缓存键 | 单元测试 `modules/cps`、`test_build_directives`、`test_source_kind`、`test_cache_key`、`test_pack_interface` |
