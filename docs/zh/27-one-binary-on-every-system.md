# 27 —— 一份二进制用于各系统

**读者：** 程序的使用者分布在 Linux、macOS 与 Windows 上的人。

**本章回答的那一个问题：** 一次构建怎样供三个系统使用，以及何时不能。

**不在这里：** 从一台机器构建每个系统自己的可执行文件，见
[24 —— 在 openkal 之上交叉编译](24-openkal-cross.md)；包所用的容器，见
[10 —— 打包应用以供发布](10-pack-and-release.md)。

```sh
mcpp run  --target x86_64-openkal                     # 构建映像，并在本机运行
mcpp test --target x86_64-openkal                     # 在本系统上运行它的测试
mcpp pack --target openkal --pkg-format polyglot      # 使用者在每个系统上直接启动的一个文件
mcpp pack --target openkal --pkg-format okb           # 只有映像，以 `okrun app.okb` 运行
```

`mcpp.toml` 中不需要写任何内容，源码不需要改动，构建的机器也不需要其他系统的工具链。

| 交付 | 命令 | 使用者需要 |
|---|---|---|
| 可以自行启动的一个文件 | `mcpp pack --target openkal --pkg-format polyglot` | 无 |
| 映像 | `mcpp pack --target openkal --pkg-format okb` | `okrun`（`xlings install okrun`） |
| 某一个系统的可执行文件 | `mcpp pack --target x86_64-openkal --pkg-format single-file` | 无 |
| 每个系统的原生程序 | [24](24-openkal-cross.md) | 无 |

## 目标 `<arch>-openkal`（mcpp 2026.10.26.2）

每个原生 target 都是每个操作系统一个产物：源码共享，程序不共享。target
`<arch>-openkal` 每种**架构**产出一个产物 —— *ok 映像*（openkal SPEC 第 12 章）——
由加载器在该架构的每个系统上运行。`okrun` 是 Linux、macOS 与 Windows 上的加载器。

```toml
[package]
name    = "app"
version = "0.1.0"
```

```sh
mcpp build --target x86_64-openkal      # bin/app.oke
mcpp run   --target x86_64-openkal      # okrun bin/app.oke
```

无需其他声明（2026.10.27.1+）：目标表为两行选择 `openkal-platform`，由平台陈述工具链、各层、工具、下表的约定
与 runner（[35](35-platforms.md)）。

两个内置 openkal 目标默认选择平台 0.24.0（2026.11.7.1+）。显式 `platform` 配置可覆盖默认选择；
该平台的最终 ThinLTO 链接保持 emulated TLS 约定。

OS 0.3 使用 OpenKal 0.24 依赖组。保留 OS 0.2.9 的工程显式选择匹配的 0.23 平台组；
不兼容的 OpenKal 次版本要求在依赖解析阶段被拒绝。

| | 平台的陈述 | 原因 |
|---|---|---|
| 编译 | `--target=<arch>-unknown-none-elf -fPIC -femulated-tls -fvisibility=hidden -fasynchronous-unwind-tables -Xclang -fstack-clash-protection`；AArch64 另加 `-ffixed-x18 -mno-outline-atomics`；依赖图不提供 C 库时加 `-ffreestanding` | 映像按“无操作系统”编译；不访问线程指针，不使用两个系统保留的平台寄存器；只导出源码标注 `visibility("default")` 的名字 |
| 链接 | `ld.lld -shared -z max-page-size=65536 -z now --gc-sections --eh-frame-hdr`，入口 `ok_main`；被其他映像加载的映像（`kind = "shared"`）为带名字的 `lib<name>.okso` | ET_DYN，每个段按各系统中最大的保护粒度对齐；丢弃不可达的代码，需求 note 只列出程序实际使用的接口 |
| 收尾 | `okld note` 由映像的强导入写入所需接口；`okld check` 对映像及其所需的 `.okso` 检查每一条约定；通过后才发布 `bin/<name>.oke` | 加载器拒绝需要实现所缺接口的映像并指名该接口；违反约定的映像不会被发布 |
| 运行 | `okrun` 是该 target 的默认 runner，依次在依赖图为本机构建的程序、声明的载荷、PATH 中查找 | 加载器持有 openkal 实现，映像不携带实现 |

**内核接口固定，其上每一层都是一个包。** C 库与 C++ 运行时是平台命名的包（`openkal-musl`、
`openkal-llvm-runtime`），报告为 `platform`；依赖图中提供该层的包取代平台的包。两者都没有的映像也合法：
`[target.'cfg(platform = "openkal")'.layers]` 关闭它们，映像自行定义 `ok_main` 并提供
`__emutls_get_address`。载荷的 libc++ 为载荷自身的系统配置，不提供给映像；依赖图中没有 C++ 运行时时，
`import std;` 在编译之前被拒绝，并指出该层在何处被关闭。

**缺少 `okld` 是拒绝而非警告。** 没有需求 note 的映像会被每个加载器拒绝；拒绝（`platform-tool-absent`）
指名构建它的包。

## 两种角色，不分等级（mcpp 2026.11.8.1）

映像行与原生行不是彼此的等级，而是两种角色。

- **发布形态。** 只需要文件、进程、网络与终端的程序，可以把每种架构一份映像作为唯一的
  发布物，并在每个真实系统上测试这份映像。生态的应用即如此：mcppls-clangd、mcppls 与
  mcpp-ide 的后端。
- **构建目标。** 原生行（`*-linux-gnu`、`*-linux-musl`、`*-windows-msvc`、`aarch64-macos`、
  Android、iOS、`wasm32-emscripten`、`*-none-elf`）是完整支持的目标，保证与映像相同。
  只有原生行适用于：
  - 按系统发布、以编译期选择调用系统接口的程序（mcpp 本身）；
  - 库，它随使用者的目标编译进使用者；
  - 链接系统或厂商库的程序（Qt、Vulkan 或 Metal、CUDA 或 SYCL、Android 的
    `native_activity`、iOS 应用）；
  - 映像不覆盖的平台（Android、iOS、Web、裸机）。

两个映像行都是 `verified`（[21](21-the-target-triple.md)）：每台宿主都构建它们，Linux、
macOS 与 Windows 在 mcpp 的 CI 中各自运行本架构的映像。

## 另一架构的映像（mcpp 2026.10.29.1）

`okrun` 运行其自身架构的映像（`host = "same-arch"`）。在另一架构的机器上，`mcpp run` 与 `mcpp test`
拒绝该映像，并指出 `run_under` —— 陈述执行宿主的键。给出执行宿主后，runner 在那里运行，其程序是平台为映像
架构准备的 runner：mcpp 为本机系统与该架构构建不携带任何内容的平台载体，即 self-contained 的映像树放在
`libexec/okrun/<os>-<arch>/` 中的程序。用户态模拟器就是一种执行宿主；在装有 `qemu-aarch64` 的 x86_64 Linux 上：

```toml
[package]
name    = "app"
version = "0.1.0"

[target.aarch64-openkal]
run_under = ["qemu-aarch64"]
```

```
$ mcpp run --target aarch64-openkal
     Packing okrun for linux-aarch64 (openkal-platform 0.18.0's carrier, the runner on the execution host)
     Running `okrun … target/aarch64-openkal/dev/bin/app.oke`
         Via qemu-aarch64  [/…/app/mcpp.toml:6]
```

`mcpp test --target aarch64-openkal` 以同样的方式运行测试。`MCPP_TARGET_AARCH64_OPENKAL_RUN_UNDER=qemu-aarch64`
为一次运行指定执行宿主，`~/.mcpp/config.toml` 中的 `[target.aarch64-openkal] run_under` 为一台机器指定。
`mcpp self env --target aarch64-openkal` 报告 runner 的程序与其架构、执行宿主的程序，或本机拒绝运行的原因。
一个映像的单文件（`--pkg-format single-file`）是本机系统、映像架构的程序；它的 self-contained 包是带该运行器的
映像树（[10](10-pack-and-release.md)）。

## ok 映像与 Web

ok 映像是 x86_64 与 aarch64 上位置无关的 ELF，只导入 `kal_*`，在其加载器发布的可执行内存中运行；okb 只装 ok 映像。
Web 经 `wasm32-emscripten` 目标到达，其包由 `dist-web` 提供者写成页面；以 openkal API 写的代码经
`openkal-emscripten`（见上文）到达 Web。

## 参考

- 映像所依据的接口与映像的格式：[openkal](https://github.com/openkal-org/openkal) 与
  [openkal-image](https://github.com/openkal-org/openkal-image)
- 目标的各行，以及陈述它们的平台：[21](21-the-target-triple.md)、[35](35-platforms.md)
- 容器、签名与更新渠道：[10](10-pack-and-release.md)
