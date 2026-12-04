# 14 —— Common Package Specification

[English](../14-cps.md) | **简体中文**

**读者：** 库被 CMake 使用的发布者，以及构建要使用 CMake 安装的库的作者。

**本章回答的那一个问题：** mcpp 以 Common Package Specification（CPS，版本 0.15.0）写出与读取什么，每个方向对构建意味着
什么。

**不在这里：** 库包本身见 [12 —— 分发预编译库](12-binary-distribution.md)，构建程序的一般规则见
[30 —— build.mcpp](30-build-mcpp.md)。

## 立场

mcpp 对一个包的描述是它的清单与 `mcpp-package.json`；依赖图中只有 mcpp 的包。CPS 是两条边界上的兼容，不改变两者：

| 方向 | mcpp 的行为 | 章节 |
|---|---|---|
| 向外 | `mcpp pack` 为库包的每条腿写出一份 `.cps`，取自写出 `.pc` 的同一组事实 | [12](12-binary-distribution.md) |
| 向内 | 构建程序声明一个由其他构建系统安装的包，构建得到该包的 `.cps` 所陈述的、即程序会写出的那些指令 | [30](30-build-mcpp.md) |

经 CPS 读取的包不是依赖图的节点：它不进锁，不由索引解析，声明它的包的消费者的编译也看不到它，与 `deps-cmake`、
`deps-vcpkg` 插件映射进来的包相同。

## 向外：库包的 `.cps`

带头文件接口的库包每条腿在 `lib/<triple>/pkgconfig/<identity>.pc` 旁带有
`lib/<triple>/cps/<identity>/<identity>.cps`：

```json
{
  "cps_version": "0.15.0",
  "name": "mathkit",
  "version": "0.1.0",
  "version_schema": "simple",
  "compat_version": "0.1.0",
  "cps_path": "@prefix@/lib/x86_64-linux-gnu/cps/mathkit",
  "platform": { "isa": "x86_64", "kernel": "linux",
                "c_runtime_vendor": "gnu", "cpp_runtime_vendor": "gnu" },
  "x_mcpp_abi": "x86_64-linux-gnu-gcc16-libstdcxx16-c++23",
  "default_components": ["mathkit"],
  "components": {
    "mathkit": {
      "type": "archive",
      "location": "@prefix@/lib/x86_64-linux-gnu/libmathkit.a",
      "includes": ["@prefix@/include"],
      "link_libraries": ["m"],
      "link_languages": ["cpp"]
    }
  }
}
```

| 字段 | 来源 |
|---|---|
| `name` | 包的身份，有命名空间时为 `<namespace>.<name>` |
| `compat_version` | 包兼容的最早版本：`<主>.0.0`，主版本为零时为 `0.<次>.0` |
| `platform` | 该腿的三元组与 C++ 标准库，以 CPS 的词写出 |
| 组件 | 以包名为名；静态库为 `archive`，共享库为 `dylib`，PE 上导入库为 `link_location` |
| `link_libraries` | 包的 `ldflags` 中的 `-l` 词 |
| `link_languages` | 含 C++ 目标文件的归档为 `cpp` |
| `requires` | 每个依赖，以其身份为名，带其要求所容许的最低版本；组件要求 `<依赖>:<名>`，静态库的 `private` 依赖为 `link_requires` |

包没有公开的宏，因此文件不写 `definitions`。每条腿有自己的目录：CMake 不比较 `platform`，腿由文件所在的位置选定。
CMake 4.3 及以后以该腿的目录为前缀找到它：

```cmake
find_package(mathkit REQUIRED)            # CMAKE_PREFIX_PATH=<包>/lib/x86_64-linux-gnu
target_link_libraries(app mathkit::mathkit)
```

在库架构即该三元组的多架构主机上，包的根目录就是前缀。`[pack] descriptions` 选择写出的描述：

```toml
[pack]
descriptions = ["pkg-config", "cps"]    # 默认值；可写 ["pkg-config"]、["cps"] 或 [] 以少写
```

只发布模块接口的包两种描述都不写（`pack/no-header-interface`）：CMake 不经 CPS 导入 C++ 模块。
`mcpp emit xpkg --package` 写出的索引条目给 `.cps` 写入包的绝对 `prefix`，并把它放进环境的
`usr/lib/cps/<identity>/`（`xim.pkgindex.sysroot` 的 `relocate_cps`、`declare_cps`），该环境中的 CMake 以环境的
`usr/` 为前缀即可找到它。

## 向内：`mcpp::cps_package`

构建程序以一个包的 CPS 描述声明它（协议 22）：

```cpp
import mcpp;
int main() {
    mcpp::cps_package imaging;
    imaging.name = "Imaging";
    imaging.prefix("third_party/prefix");    // 相对包的根目录，或绝对路径
    imaging.component("image");               // 不写时取包的默认组件
    imaging.submit();
}
```

| 字段 | 含义 |
|---|---|
| `name` | 包的 CPS 名 |
| `prefix(dir)` | 一个安装前缀，按给出的次序查找 |
| `component(c)` | 构建使用的组件；不写时取包的 `default_components` |
| `version` | 所要求的版本：候选从其 `compat_version` 到其 `version` 满足它 |
| `configuration` | 读取的配置，覆盖 profile 的偏好 |

引擎在程序运行之后读取描述，以下列指令应用它，程序的记录随后持有的就是这些指令：

| 描述陈述的 | 构建得到的 |
|---|---|
| 不分语言的 `includes` | `include-dir` |
| C 或 C++ 的 `includes`、`definitions`、`compile_flags` | `cflag`、`cxxflag` |
| `archive` 或 `dylib` 的库、`link_libraries`、`link_flags` | `link-flag`，库以其路径 |
| `dylib` 所在的目录 | `runtime-search-dir` |
| 读过的每个文件 | `rerun-if-changed` |

编译的一面到达声明它的包，链接的一面到达其消费者的链接，`mcpp pack` 经运行时目录找到共享库，与手写同样的指令
相同。描述改变时程序重新运行。

**查找。** 在每个前缀中依次查找 `cps/<name>/`、`cps/<name>/*/`、`cps/`、`<name>/cps/`、`<name>/*/cps/`、
`lib*/cps/<name>/`、`lib*/cps/<name>/*/`、`lib/*/cps/<name>/`、`lib*/cps/`、`share/cps/<name>/`、
`share/cps/<name>/*/`、`share/cps/` 中原样与小写的 `<name>.cps`。文件旁的 `<name>-*.cps` 增加组件，
`<name>@<配置>.cps` 增加一个配置的属性。

**匹配。** 候选的 `platform` 中写出的字段与这次构建的比较，大小写不计（`isa`、`kernel`、C 与 C++ 运行时的厂商）；
未写出的字段不构成约束。不符的候选，或版本不满足要求的候选，被跳过。

**组件。** 组件的 `requires` 在同一组前缀中读取，其编译与链接的属性都到达构建；`link_requires` 的组件只到达链接，
`compile_requires` 的组件只到达编译。库排在它所需要的库之前。

**配置。** 声明的 `configuration`；否则 profile 的偏好（`dev`：`Debug`；`release`：`Release`、`RelWithDebInfo`、
`MinSizeRel`）；否则包的 `configurations`；否则按名字的第一个。配置的列表接在组件的之后，它的位置取代组件的。

**拒绝与说明。**

| 情形 | 原因码 |
|---|---|
| 前缀中没有该包的描述，或没有一个是为这次构建的平台或所要求的版本；消息列出查找过的位置，或每个候选与它不符的字段 | `cps-no-matching-package` |
| 没有指定组件，包也没有陈述默认组件 | `cps-components-unstated` |
| 指定的或被要求的组件不在它的包中 | `cps-component-not-found` |
| 文件不是 CPS，或无法由 `cps_path`、`prefix` 求得前缀 | `cps-description-invalid` |
| 组件描述 C++ 模块：使用其库与头文件 | 说明 `cps/modules-not-imported` |
| 组件为 `executable`、`module`、`jar` 或 `symbolic`：它不进入编译与链接 | 说明 `cps/component-not-linked` |

**不读取的。** 前缀在构建程序运行时已经存在。由 `prepare` 动作在构建时填好的前缀（CMake 子工程、vcpkg 清单）
以库名使用，如 `deps-cmake`、`deps-vcpkg` 所取，因为一次构建的名字在程序运行时就已固定。
