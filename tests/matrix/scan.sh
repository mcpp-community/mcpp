#!/usr/bin/env bash
# tests/matrix/scan.sh — 把「这台机器支持哪些目标」变成一次测量的输出。
#
# 两个入口,各回答自己那半:
#
#   mcpp why toolchain --target T --format json   (C the project's [toolchain] default)
#       这一格**会解析成什么**,以及如果不解析,是因为哪一条规则。结构化,
#       不构建。
#
#   mcpp build --target T
#       解析通过之后**它到底建不建得出来**。
#
# 两个都要,而这是被实测逼出来的。只查不建会把 `llvm × x86_64-windows-gnu`
# 报成绿:它解析得完全正常,失败发生在链接期的封闭性检查上。只建不查则回到老路
# —— 只能靠匹配句子来分辨「拒绝」与「炸了」,而 2026-08-26 同一次会话里,我把
# `cannot emit it` 改成 `cannot be emitted by`,一条断言当场变成空转。
#
# 于是这里**没有一处字符串匹配**。分类全部来自 `data.status` / `data.reason`
# 与构建的退出码。
#
# 不直接问编译器。绕开被测对象去问它的组件,得到的是组件的默认行为而不是 mcpp
# 的行为 —— 分析文档里有一次就是这么错的。
#
# 输出 TSV 到 stdout,一行一格:
#   mode host target compiler compiler-triple c-lib c-abi c++-abi openkal status reason
#
# `mode` 是键的一部分,不是注释。两种体系跑的是同一组 (host, target, compiler),
# 少了它两张表会互相覆盖 —— 而覆盖的方向取决于谁后跑,不取决于谁对。
#
# status 只有三种,而三者的区别是整套验收的核心:
#   ok           解析通过,且真的建出来了
#   unsupported  mcpp 自己拒绝了这个组合(reason 列给出规则名)—— 拒绝也是一种正确
#   mismatch     解析说可以,构建却失败了 —— 需要有人看
set -u
MCPP="${MCPP:-mcpp}"
MODE="${1:-payload}"          # payload | graph

# jq 缺席必须是硬错误。它的失败方式本来是「每一格都空着」,而一张全空的表和
# 一张全绿的表在退出码上没有区别 —— 这正是这套矩阵存在的理由。
command -v jq >/dev/null 2>&1 || {
    echo "scan: jq is required (every GitHub-hosted runner ships it)" >&2
    exit 2
}

# `timeout` IS GNU coreutils AND macOS HAS NEITHER IT NOR `gtimeout`.
#
# Measured on macos-14, the first run that reached this script: every cell came
# back `mismatch / query-failed` — all 20 of them — because the wrapper was not
# a command. `mcpp toolchain list`, which this script does NOT wrap, worked
# fine, which is how the two were told apart.
#
# `tests/e2e/run_all.sh` has had this exact detection since it shipped. The
# defect was not that the problem is hard; it is that a second copy of a
# decision was written without looking at the first.
#
# No timeout command is a legitimate state: the step-level `timeout-minutes` in
# the workflow is the backstop, and running unwrapped beats not running.
TIMEOUT=""
if   command -v timeout  >/dev/null 2>&1; then TIMEOUT=timeout
elif command -v gtimeout >/dev/null 2>&1; then TIMEOUT=gtimeout
fi
[ -n "$TIMEOUT" ] || echo "scan: no timeout/gtimeout here — running unwrapped" >&2
run_limited() {   # seconds cmd… → run with a limit if one is available
    local secs="$1"; shift
    if [ -n "$TIMEOUT" ]; then "$TIMEOUT" "$secs" "$@"; else "$@"; fi
}

work="$(mktemp -d)"; trap 'rm -rf "$work"' EXIT
mkdir -p "$work/src"; cd "$work"

# 构建机是 (os, arch),不是 os。
#
# mcpp 自己发布四份宿主二进制:linux-x86_64 / linux-aarch64 / macosx-arm64 /
# windows-x86_64。两台 Linux 服务的行**不一样** —— `x86_64-linux-gnu` 需要本机
# 架构的 glibc 载荷,所以在 x86_64 上够得着,在 aarch64 上够不着。
#
# 只写 `linux` 会让两台在期望表里用同一个键,后跑的一台把先跑的那台的行「解释掉」,
# 而覆盖的方向取决于谁后跑,不取决于谁对。
case "$(uname -s)" in
  Linux)  HOST_OS=linux ;; Darwin) HOST_OS=macos ;;
  MINGW*|MSYS*|CYGWIN*) HOST_OS=windows ;; *) HOST_OS=unknown ;;
esac
case "$(uname -m)" in
  x86_64|amd64) HOST_ARCH=x86_64 ;;
  aarch64|arm64) HOST_ARCH=$([ "$HOST_OS" = macos ] && echo arm64 || echo aarch64) ;;
  *) HOST_ARCH="$(uname -m)" ;;
esac
HOST="$HOST_OS-$HOST_ARCH"

# 目标与编译器清单都取自 mcpp 自己的机器接口,而不是脚本里再抄一份 —— 抄一份
# 就会漂移,而按列宽解析一张给人看的表,会让列宽变成测试套件的一部分。实测过
# 的代价:两版测试对「版本在第几列」的看法不同,读 `$NF` 的那版取到了
# `(default)` —— 一个恰好只出现在最可能被选中的那一行上的值。
# CR 必须剥掉,而不是指望它不出现。
#
# git-bash 里 jq 以文本模式写 stdout,`\n` 变成 `\r\n`,而 `\r` 不在 IFS 里 ——
# 于是每个词尾都挂着一个 CR。实测 windows-2022:48 格里 38 格是
# `unsupported / other`,因为 `--target "aarch64-linux-gnu\r"` 解析不了。
# 整台机器的扫描测的是一张被污染的目标表。
#
# 剥在**读进来的那一处**,不在每个使用点 —— 后者是同一个决定写 N 遍。
jq_r() { jq -r "$@" | tr -d '\r'; }

LIST="$("$MCPP" toolchain list --format json 2>/dev/null | tr -d '\r')"
[ -n "$LIST" ] || { echo "scan: \`toolchain list --format json\` produced nothing" >&2; exit 2; }

targets() { printf '%s' "$LIST" | jq_r '.data.targets[].target' | sort -u; }

# 每族只取最新的一个。矩阵回答的是「这个目标支不支持」,同一族的三个版本对
# 这个问题给同一个答案,而 5×12 与 2×12 在 CI 上是小时级的差别。
#
# 但收窄必须说出来。被丢掉的版本写到 stderr —— 一次没跑的测量和一次通过的
# 测量,在退出码上没有区别。
#
# 而「装了哪些」不是「这台宿主声明了哪些」,把前者当成后者会让缓存决定判据。
#
# 实测 2026-08-26,同一个提交:PR 的 `scan (windows-x86_64)` 绿,合入 main 后同一
# 个 job 红 —— 因为那次 runner 恢复出来的缓存里多了一个 `gcc@16.1.0`,扫描于是产出
# 24 格,而期望表为这台宿主声明的是 16 格,八格全部报成「表里没有这一格」。
#
# 这台宿主装了什么随缓存变(297 的具名跳过就是围着这个事实写的),而**期望表是一
# 份声明**。让编译器轴跟着声明走,这一整类假红就消失了:`MATRIX_COMPILERS` 由
# workflow 从 expected.tsv 自己那一列算出来传进来。
#
# 不传时退回「装了什么扫什么」,因为本机跑没有期望表可依。
compilers() {
    if [ -n "${MATRIX_COMPILERS:-}" ]; then
        # 收窄仍然要说出来。装着却不在声明里的那些,写到 stderr —— 一次没跑的
        # 测量和一次通过的测量,在退出码上没有区别。
        printf '%s' "$LIST" | jq_r '.data.toolchains[] | .family + "@" + .version' \
        | while IFS= read -r have; do
            case " $MATRIX_COMPILERS " in
              *" $have "*) ;;
              *) echo "scan: 略过 $have —— 本宿主的期望表没有声明它" >&2 ;;
            esac
          done
        printf '%s\n' $MATRIX_COMPILERS
        return
    fi
    printf '%s' "$LIST" | jq_r '.data.toolchains[] | .family + "@" + .version' \
    | awk -F@ '{ if (seen[$1]++) print "scan: 略过 " $0 " —— 每族只取最新" > "/dev/stderr"
                 else print $0 }'
}

# A CELL SAYS WHEN IT ENDS. The table goes to stdout, which the workflow writes
# to a file, and until 2026-11-12 stderr carried only what was skipped: on
# macos-arm64 the payload system is nineteen to twenty-three minutes of cells,
# and the step printed one line before them and none during. A step that is
# working and a step that hangs read the same. Each cell now leaves one line
# on stderr: system, target, compiler, result, and the seconds it took.
emit() {
    printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n' "$@"
    printf 'scan: %s %s × %s: %s/%s (%ss)\n' "$1" "$3" "$4" "${10}" "${11}" "$((SECONDS - cell_began))" >&2
}

# ONE CELL, IN A DIRECTORY OF ITS OWN: its row on standard output, its notes on
# standard error. The cells are independent builds, so they run side by side
# (MATRIX_JOBS, the processors by default) and are printed in the table's
# order. Measured on macos-arm64 (run 43602794812): 59 cells one after another,
# 1762 s, of which no cell used more than one compiler at a time for long.
scan_cell() {
    local tc="$1" t="$2" dir
    dir="$(mktemp -d "$work/cell.XXXXXX")" && cd "$dir" || return
    mkdir -p src
    cell_began=$SECONDS
    # graph 体系不覆盖裸机行,而这是一句声明,不是一次省略。
    #
    # openkal 的这套依赖(`openkal-musl` + `openkal-llvm-runtime`)描述的是一个
    # **有宿主的**系统;把它加到零 libc 的目标上问的不是「图能不能供给这个目标」,
    # 而是一个没有人会写的组合 —— 实测 `x86_64-none-elf` 因此拉进
    # `openkal-opensbi`(RISC-V 的监管者接口)并编译失败。
    #
    # 裸机 × 图由 135/136/292 用正确的包覆盖。这里跳过并说出来。
    #
    # THE SAME PREDICATE AS THE PROBE BELOW, AND IT HAD THE SAME DEFECT.
    # Written as `-none-elf$`, this skipped only the four targets that spell
    # their environment `elf`; the Cortex-M rows spell it `eabi`/`eabihf`, so
    # they were NOT skipped and produced fourteen graph cells describing a
    # combination this paragraph says is out of scope. One rule, two copies —
    # changing one and missing the other is how it failed.
    if [ "$MODE" = graph ] && printf '%s' "$t" | grep -qE -- '-none-[a-z0-9]+$'; then
        echo "scan: 略过 graph × $t —— 裸机行不在这套依赖的论域内" >&2
        return
    fi

    # iOS 行同理,而**理由是被实测出来的一条缺陷,不是一句论域声明**。
    #
    # 实测 2026-09-11(macos-arm64,这套依赖钉的 openkal-musl 0.3.5):
    #
    #   openkal-musl-0.3.5/port/src/okm_syscall.c:444:60: error: incompatible
    #   pointer types passing 'uint64_t *' (aka 'unsigned long *') to
    #   parameter of type 'kal_u64 *' (aka 'unsigned long long *')
    #
    # 同一个宽度,两个类型身份:musl 自己的 `<stdint.h>` 在 LP64 上把 `uint64_t`
    # 拼作 `unsigned long`,而 `kal_u64` 是 `__UINT64_TYPE__` —— clang 为
    # **Darwin** 目标把它定义成 `unsigned long long`。在 Linux/Windows 的 musl
    # 目标上两者同串,所以 openkal-musl 的 CI 从来没有见过这条;它**从未为任何
    # Apple 目标构建过**。当前的 0.13.1 仍是同一种写法。
    #
    # macOS 行**没有**被略过,而这正是这条注释必须说清的地方:
    # `graph × aarch64-macos` 实测是 `ok / none`。所以这不是「Apple 行不能由图
    # 供给」——那句话会被 macOS 当场否掉——而是「这套依赖钉的那个版本服务不了
    # iOS 行」。判据是那条诊断,不是这一族目标。
    #
    # 写 `mismatch` 不是选项:这张表明文不收它,因为写下它就是把一个缺陷声明成
    # 期望。缺陷记在 .agents/docs 的 gap 表里,属于 openkal-musl。
    if [ "$MODE" = graph ] && printf '%s' "$t" | grep -qE -- '-ios(-sim)?$'; then
        echo "scan: 略过 graph × $t —— openkal-musl 0.3.5 编不过 Apple cross(uint64_t/kal_u64 类型身份不同),见 scan.sh 注释" >&2
        return
    fi

    # riscv64 的 Linux 行同理,理由同样是一条实测,属于这套依赖钉的版本而不属于 mcpp。
    #
    # 实测 2026-11-23(linux-x86_64,llvm@23.1.3):目标侧解析给出 musl(graph),
    # 构建进入 openkal-musl 0.3.5 在 Linux 上依赖的 openkal-linux 0.5.4,而它
    # 只实现两种架构:
    #
    #   openkal-linux-0.5.4/src/sys.h:178:2: error: "openkal-linux supports x86_64 and aarch64"
    #
    # riscv64 的实现自 openkal-linux 0.27.1 起才有,经 openkal-platform 0.32.1 的宿主
    # 安排服务这一行(payload 模式测量它)。这套依赖钉的 0.5.x 没有它。判据是那条诊断。
    if [ "$MODE" = graph ] && printf '%s' "$t" | grep -qE -- '^riscv64-linux-'; then
        echo "scan: 略过 graph × $t —— 这套依赖钉的 openkal-linux 0.5.x 没有 riscv64 的实现(0.27.1 起有),见 scan.sh 注释" >&2
        return
    fi

    # The compiler is the project's default, for the query and the build alike. A toolchain named
    # for the build (`--toolchain`) opts a planned row in (2026.11.13.1), so a query that named it
    # would answer a question the build below does not ask.
    { printf '[package]\nname = "mxscan"\nversion = "0.1.0"\n'
      printf '\n[toolchain]\ndefault = "%s"\n' "$tc"
      [ "$MODE" = graph ] && printf '\n[dependencies]\nopenkal-musl = "0.3.5"\nopenkal-llvm-runtime = "0.1.3"\n'
    } > mcpp.toml

    # 探针必须按目标的层级选,一份源码服务不了整张表。
    #
    # 第一版对每一格都写 `#include <cstdio>`,于是四个裸机目标全报
    # `fatal error: 'cstdio' file not found` 并被记成 `mismatch`。那不是 mcpp
    # 的失败 —— 零 libc 的目标本来就没有 `<cstdio>`,是探针问错了问题。
    #
    # 一个自己就编不过的探针,产出的整列都是关于探针的。
    #
    # AND THE PREDICATE IS THE OS FIELD, NOT A FILENAME SUFFIX. This read
    # `-none-elf$` until 2026-09-04, which is a spelling rather than a property:
    # the Cortex-M rows are `…-none-eabi` and `…-none-eabihf`, so they fell into
    # the hosted branch, got `#include <cstdio>` — and produced a whole column of
    # `build-failed` describing the probe rather than the target. Exactly the
    # defect the paragraph above records, reintroduced by matching a substring.
    #
    # A freestanding triple is `arch-none-env`; the OS field is what says so.
    if [ "$MODE" != graph ] && printf '%s' "$t" | grep -qE -- '-none-[a-z0-9]+$'; then
        printf 'extern "C" void kmain() { for (volatile int i = 0; i < 1; ++i) {} }\n' > src/main.cpp
        printf '\n[target.%s]\nsysroot = ""\n' "$t" >> mcpp.toml
    else
        case "$MODE" in
          graph) printf 'import std;\nint main(){ std::println("ok"); }\n' > src/main.cpp ;;
          *)     printf '#include <cstdio>\nint main(){ std::printf("ok\\n"); }\n' > src/main.cpp ;;
        esac
    fi

    # ── 第一问:这一格会解析成什么 ────────────────────────────────────
    # stderr 留到一个文件里,不丢。前一版写的是 `2>/dev/null`,于是
    # `query-failed` 是对的分类而**没有任何证据**说明为什么 —— macOS 上 20 格
    # 全红,原因(`timeout` 不存在)被这个重定向吞掉了。
    # 查询在没有内容的主目录中下载平台并构建它的工具,与旁边的三格同时进行,因此与构建
    # 同一个上限(实测:windows-2022 上第一个 openkal 目标的查询在 300 秒处被截断)。
    q="$(run_limited "${MATRIX_QUERY_TIMEOUT:-600}" \
         "$MCPP" why toolchain --target "$t" --format json \
         2>q.err | tr -d '\r')"
    if [ -z "$q" ]; then
        # 查询本身没跑起来。这不是「这一格不支持」,而是「不知道」—— 两者必须
        # 分开,否则一次环境故障会被整片读成「不支持」。
        echo "scan: $t × $tc 查询无输出: $(head -2 q.err | tr '\n' ' ')" >&2
        emit "$MODE" "$HOST" "$t" "$tc" - - - - - mismatch query-failed
        return
    fi
    jq_get() { printf '%s' "$q" | jq_r "$1" 2>/dev/null; }
    st="$(jq_get '.data.status // "-"')"
    rs="$(jq_get '.data.reason // "-"')"
    tri="$(jq_get '(.data.triple.llvm // "") | if . == "" then "-" else . end')"
    clib="$(jq_get '.data.cLibrary.origin // "-"')"
    # 缺席的层是 `-`,不是 `(none)`。一个空的接口名加一对括号,读起来像
    # 「有这一层而它没名字」,而实际是「这一层不存在」—— 裸机目标的 c-abi
    # 正是后者,那是一句陈述,不是一个空格。
    lay() { jq_get "[.data.layers[] | select(.layer==\"$1\")
                     | if .origin == \"none\" then \"-\"
                       else .interface + \"(\" + .origin + \")\" end][0] // \"-\""; }
    cabi="$(lay 'c-abi')"; cxxabi="$(lay 'c++-abi')"
    okpkg="$(jq_get '[.data.layers[].impl | select(startswith("openkal"))][0] // "-"')"
    : "${tri:=-}" "${clib:=-}" "${cabi:=-}" "${cxxabi:=-}" "${okpkg:=-}"

    if [ "$st" = refused ]; then
        # `other` 是「拒绝了而这一处分支还没有名字」。它是一句可见的承认,
        # 而承认之后要能查 —— 否则下一个人看到的仍是一个没有原因的 unsupported。
        # 拒绝的**消息**在信封的 diagnostics 里,这里把它打出来。构建程序所需
        # 工具的子构建失败时,消息的前三行是链与草稿目录,内层构建的诊断在
        # 其后;只打三行,日志里就只剩「build failed」。
        if [ "$rs" = other ]; then
            echo "scan: $t × $tc 无名拒绝:" >&2
            jq_get '.diagnostics[0].message // "(无消息)"' | head -60 | sed 's/^/    /' >&2
        fi
        emit "$MODE" "$HOST" "$t" "$tc" "$tri" "$clib" "$cabi" "$cxxabi" "$okpkg" \
             unsupported "$rs"
        return
    fi

    # ── 第二问:解析说可以,那它建得出来吗 ────────────────────────────
    #
    # 退出码就是判据。`why` 已经回答了「为什么不」那一半,所以这里不需要再去
    #    读任何一行输出。
    rm -rf target
    if run_limited "${MATRIX_TIMEOUT:-600}" "$MCPP" build --target "$t" \
         >b.out 2>&1; then
        emit "$MODE" "$HOST" "$t" "$tc" "$tri" "$clib" "$cabi" "$cxxabi" "$okpkg" ok none
    else
        # 与查询失败同型:`build-failed` 是对的分类,而没有证据说明为什么。
        # macOS 上 20 格一模一样的红、日志里找不到原因,就是把输出丢掉的代价。
        # 这里只留错误行,不倒整份构建日志 —— 40 格 × 一份完整日志读不动。
        # 三行,**整行**。前一版 `cut -c1-160` 把真正的错误砍在半路 ——
        # macOS 那格只留下 `precompiled file '/private/var/…/target/` 就没了,
        # 而要看的正是后半截。判据的单位是一整行输出。`mcpp:` 行是编译器
        # 监督自身的陈述(哪一次观察判定了失败),它不带 `error:`,却是原因。
        # 一条错误之后缩进的续行属于它(指名索引、做过什么、提示):一格的
        # 「索引里没有该版本」只有一行时,看不出索引是哪一份、刷新过没有。
        echo "scan: $t × $tc 构建失败:" >&2
        awk '{ l = tolower($0) }
             l ~ /^error|error:|^mcpp: / { if (++n > 4) exit; on = 1; c = 0; print; next }
             on && /^[ \t]/ && c < 8 { c++; print; next }
             { on = 0 }' b.out | sed 's/^/    /' >&2
        emit "$MODE" "$HOST" "$t" "$tc" "$tri" "$clib" "$cabi" "$cxxabi" "$okpkg" \
             mismatch build-failed
    fi
}

jobs="${MATRIX_JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 2)}"
n=0
for tc in $(compilers); do
  for t in $(targets); do
    n=$((n + 1)); id="$(printf '%04d' "$n")"
    ( scan_cell "$tc" "$t" > "$work/$id.row" 2> "$work/$id.log" ) &
    # bash 3.2 (macOS's /bin/bash) has no `wait -n`.
    while [ "$(jobs -rp | wc -l | tr -d ' ')" -ge "$jobs" ]; do sleep 1; done
  done
done
wait
for row in "$work"/*.row; do
    [ -e "$row" ] || continue
    cat "${row%.row}.log" >&2
    cat "$row"
done
