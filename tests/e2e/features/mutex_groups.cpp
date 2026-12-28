// Feature mutex groups (mcpp#1071): mutually exclusive feature groups declared
// by a library in `[feature-mutex-groups.*]` and arbitrated by the root via
// `override = true` + `features = [...]`, `[workspace.dependencies]`, or
// `[decisions."<pkg>"]`.
import std;
import mcpplibs.mtest;
import mcpp.test.support;
import nlohmann.json;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {

bool failed(const e2e::outcome& r) { return r.started && r.status != 0; }

e2e::outcome run_built(const s::project& p, std::string_view name = "app") {
    const auto bin = p.artifact(s::exe(name));
    expect(fatal(bin.has_value())) << "no binary " << name;
    return s::run(*bin);
}

void write_dep_lib(const fs::path& dir, std::string_view name, int value) {
    s::project dep{dir, {
        {"mcpp.toml", std::format(R"([package]
name = "{0}"
version = "0.1.0"

[targets.{0}]
kind = "lib"
)", name)},
        {std::format("src/{}.cppm", name),
         std::format("export module {0};\nexport int {0}_id() {{ return {1}; }}\n", name, value)},
    }};
}

// Multi-backend library `http` with a `tls` mutex group (default = "tls-openssl"),
// a `codec` mutex group (default = "codec-gzip"), an additive feature `zstd`,
// and per-member `[feature-deps]`.
void write_http_lib(const fs::path& base, bool brokenOpensslDep = false) {
    if (!brokenOpensslDep)
        write_dep_lib(base / "dep_openssl", "dep_openssl", 10);
    write_dep_lib(base / "dep_mbedtls", "dep_mbedtls", 20);

    s::project http{base / "http", {
        {"mcpp.toml", R"([package]
name = "http"
version = "1.0.0"

[features]
default = []
tls-openssl = { sources = ["src/tls_openssl.cpp"], defines = ["HTTP_TLS_OPENSSL"] }
tls-mbedtls = { sources = ["src/tls_mbedtls.cpp"], defines = ["HTTP_TLS_MBEDTLS"] }
tls-none    = { sources = ["src/tls_none.cpp"],    defines = ["HTTP_TLS_NONE"] }
codec-gzip  = { defines = ["HTTP_CODEC_GZIP"] }
codec-brotli = { defines = ["HTTP_CODEC_BROTLI"] }
zstd        = { defines = ["HTTP_WITH_ZSTD"] }

[feature-deps.tls-openssl]
dep_openssl = { path = "../dep_openssl" }

[feature-deps.tls-mbedtls]
dep_mbedtls = { path = "../dep_mbedtls" }

[feature-mutex-groups.tls]
members = ["tls-openssl", "tls-mbedtls", "tls-none"]
default = "tls-openssl"

[feature-mutex-groups.codec]
members = ["codec-gzip", "codec-brotli"]
default = "codec-gzip"

[targets.http]
kind = "lib"
)"},
        {"src/http.cppm", R"(export module http;
export int tls_backend_id();
export int codec_id() {
#if defined(HTTP_CODEC_GZIP) && defined(HTTP_CODEC_BROTLI)
#error "both codecs active"
#elif defined(HTTP_CODEC_GZIP)
    return 1;
#elif defined(HTTP_CODEC_BROTLI)
    return 2;
#else
    return 0;
#endif
}
export int has_zstd() {
#ifdef HTTP_WITH_ZSTD
    return 1;
#else
    return 0;
#endif
}
)"},
        {"src/tls_openssl.cpp", R"(module http;
import dep_openssl;
int tls_backend_id() { return dep_openssl_id(); }
)"},
        {"src/tls_mbedtls.cpp", R"(module http;
import dep_mbedtls;
int tls_backend_id() { return dep_mbedtls_id(); }
)"},
        {"src/tls_none.cpp", R"(module http;
int tls_backend_id() { return 0; }
)"},
    }};
}

void write_mid_lib(const fs::path& dir, std::string_view name, std::string_view httpEdge,
                   std::string_view extraBody = "") {
    s::project mid{dir, {
        {"mcpp.toml", std::format(R"([package]
name = "{0}"
version = "0.1.0"

[dependencies]
http = {1}
{2}
[targets.{0}]
kind = "lib"
)", name, httpEdge, extraBody)},
        {std::format("src/{}.cppm", name),
         std::format("export module {0};\nimport http;\nexport int {0}_tls() {{ return tls_backend_id(); }}\n", name)},
    }};
}

E2E mutex_groups{"mutex_groups", s::home_fixture, [] {
    "default fallback and single request replacing default without pulling unused dep"_test = [] {
        // 1a: default fallback works out of the box.
        {
            const auto tmp = s::case_dir();
            write_http_lib(tmp);
            s::project app{tmp / "app", {
                {"mcpp.toml", R"([package]
name = "app"
version = "0.1.0"

[dependencies]
http = { path = "../http" }

[targets.app]
kind = "bin"
main = "src/main.cpp"
)"},
                {"src/main.cpp", R"(import http;
int main() { return (tls_backend_id() == 10 && codec_id() == 1) ? 0 : 1; }
)"},
            }};
            expect(fatal(e2e::succeeded(app.mcpp({"build"})))) << "default build failed";
            expect(e2e::succeeded(run_built(app)));
            auto why = app.mcpp({"why", "features"});
            expect(fatal(e2e::succeeded(why))) << s::text(why);
            expect(e2e::contains(s::text(why), "group tls: tls-openssl (default)")) << s::text(why);
        }
        // 1b: single request cleanly replaces default; dep_openssl does not even exist
        // on disk, proving unused default's [feature-deps] is never pulled!
        {
            const auto tmp = s::case_dir();
            write_http_lib(tmp, /*brokenOpensslDep=*/true);
            write_mid_lib(tmp / "lib_a", "lib_a", R"({ path = "../http" })");
            write_mid_lib(tmp / "lib_b", "lib_b", R"({ path = "../http", features = ["tls-mbedtls"] })");
            s::project app{tmp / "app", {
                {"mcpp.toml", R"([package]
name = "app"
version = "0.1.0"

[dependencies]
lib_a = { path = "../lib_a" }
lib_b = { path = "../lib_b" }

[targets.app]
kind = "bin"
main = "src/main.cpp"
)"},
                {"src/main.cpp", R"(import lib_a;
import lib_b;
int main() { return (lib_a_tls() == 20 && lib_b_tls() == 20) ? 0 : 1; }
)"},
            }};
            expect(fatal(e2e::succeeded(app.mcpp({"build"})))) << "single request replace failed";
            expect(e2e::succeeded(run_built(app)));
            auto why = app.mcpp({"why", "features", "--format", "json"});
            expect(fatal(e2e::succeeded(why))) << s::text(why);
            const auto doc = nlohmann::json::parse(why.out);
            expect(eq(doc["data"]["status"].get<std::string>(), "ok"));
            bool sawTls = false;
            for (auto const& g : doc["data"]["groups"]) {
                if (g["group"] == "tls") {
                    sawTls = true;
                    expect(eq(g["active"].get<std::string>(), "tls-mbedtls"));
                    expect(eq(g["source"].get<std::string>(), "request"));
                    expect(eq(g["default"].get<std::string>(), "tls-openssl"));
                }
            }
            expect(sawTls);
        }
    };

    "diamond conflict refused with grouped diagnostics, json report, and multi-group override fix"_test = [] {
        const auto tmp = s::case_dir();
        write_http_lib(tmp);
        write_mid_lib(tmp / "lib_a", "lib_a",
                      R"({ path = "../http", features = ["tls-openssl", "codec-gzip"] })");
        write_mid_lib(tmp / "lib_b", "lib_b",
                      R"({ path = "../http", features = ["tls-mbedtls", "codec-brotli"] })");
        s::project app{tmp / "app", {
            {"mcpp.toml", R"([package]
name = "app"
version = "0.1.0"

[dependencies]
lib_a = { path = "../lib_a" }
lib_b = { path = "../lib_b" }

[targets.app]
kind = "bin"
main = "src/main.cpp"
)"},
            {"src/main.cpp", R"(import lib_a;
import lib_b;
int main() { return (lib_a_tls() == 20 && lib_b_tls() == 20) ? 0 : 1; }
)"},
        }};

        e2e::expect_diagnostic("\\[feature-mutex-group-conflict\\]");
        auto bad = app.mcpp({"build"});
        expect(fatal(failed(bad))) << "diamond conflict should be refused";
        const auto msg = s::text(bad);
        expect(e2e::contains(msg, "feature-mutex-group-conflict")) << msg;
        expect(e2e::contains(msg, "group tls")) << msg;
        expect(e2e::contains(msg, "group codec")) << msg;
        expect(e2e::contains(msg, "lib_a")) << msg;
        expect(e2e::contains(msg, "lib_b")) << msg;
        expect(e2e::contains(msg, "override = true")) << msg;

        // Machine-readable JSON report on refusal.
        auto whyJson = app.mcpp({"why", "features", "--format", "json"});
        expect(fatal(failed(whyJson))) << s::text(whyJson);
        const auto doc = nlohmann::json::parse(whyJson.out);
        expect(eq(doc["data"]["status"].get<std::string>(), "refused"));
        expect(eq(doc["data"]["reason"].get<std::string>(), "feature-mutex-group-conflict"));
        expect(fatal(doc["data"]["groups"].size() >= 2u));
        for (auto const& g : doc["data"]["groups"]) {
            expect(eq(g["status"].get<std::string>(), "conflict"));
            expect(g.contains("requests"));
            expect(g.contains("default"));
            expect(g.contains("required"));
            expect(g.contains("decision"));
            expect(g.contains("fix"));
            expect(g.contains("alternatives"));
            expect(eq(g["requests"].size(), 2u));
        }

        // Arbitrate both groups + additive feature `zstd` with one override = true.
        app.write("mcpp.toml", R"([package]
name = "app"
version = "0.1.0"

[dependencies]
lib_a = { path = "../lib_a" }
lib_b = { path = "../lib_b" }
http  = { path = "../http", override = true, features = ["tls-mbedtls", "codec-brotli", "zstd"] }

[targets.app]
kind = "bin"
main = "src/main.cpp"
)");
        app.write("src/main.cpp", R"(import http;
import lib_a;
import lib_b;
int main() {
    return (lib_a_tls() == 20 && lib_b_tls() == 20 && codec_id() == 2 && has_zstd() == 1) ? 0 : 1;
}
)");
        auto ok = app.mcpp({"build"});
        expect(fatal(e2e::succeeded(ok))) << s::text(ok);
        // Decision note lists overridden requests from lib_a.
        expect(e2e::contains(s::text(ok), "overrides request(s)")) << s::text(ok);
        expect(e2e::succeeded(run_built(app)));
    };

    "deep transitive single-package root arbitration via [decisions]"_test = [] {
        const auto tmp = s::case_dir();
        write_http_lib(tmp);
        write_mid_lib(tmp / "lib_a", "lib_a", R"({ path = "../http", features = ["tls-openssl"] })");
        write_mid_lib(tmp / "lib_b", "lib_b", R"({ path = "../http", features = ["tls-mbedtls"] })");
        s::project app{tmp / "app", {
            {"mcpp.toml", R"([package]
name = "app"
version = "0.1.0"

[dependencies]
lib_a = { path = "../lib_a" }
lib_b = { path = "../lib_b" }

[decisions."http"]
features = ["tls-mbedtls"]

[targets.app]
kind = "bin"
main = "src/main.cpp"
)"},
            {"src/main.cpp", R"(import lib_a;
import lib_b;
int main() { return (lib_a_tls() == 20 && lib_b_tls() == 20) ? 0 : 1; }
)"},
        }};
        auto ok = app.mcpp({"build"});
        expect(fatal(e2e::succeeded(ok))) << s::text(ok);
        expect(e2e::succeeded(run_built(app)));
    };

    "workspace arbitration via [workspace.dependencies] and conflicting decisions error"_test = [] {
        const auto tmp = s::case_dir();
        write_http_lib(tmp);
        write_mid_lib(tmp / "lib_a", "lib_a", R"({ path = "../http", features = ["tls-openssl"] })");
        write_mid_lib(tmp / "lib_b", "lib_b", R"({ path = "../http", features = ["tls-mbedtls"] })");

        s::project ws{tmp, {
            {"mcpp.toml", R"([workspace]
members = ["app"]

[workspace.dependencies]
http = { path = "http", override = true, features = ["tls-mbedtls"] }
)"},
            {"app/mcpp.toml", R"([package]
name = "app"
version = "0.1.0"

[dependencies]
lib_a = { path = "../lib_a" }
lib_b = { path = "../lib_b" }

[targets.app]
kind = "bin"
main = "src/main.cpp"
)"},
            {"app/src/main.cpp", R"(import lib_a;
import lib_b;
int main() { return (lib_a_tls() == 20 && lib_b_tls() == 20) ? 0 : 1; }
)"},
        }};
        auto ok = ws.mcpp({"build", "-p", "app"});
        expect(fatal(e2e::succeeded(ok))) << s::text(ok);

        // Conflicting decisions: workspace picks tls-mbedtls, selected member picks tls-openssl.
        ws.write("app/mcpp.toml", R"([package]
name = "app"
version = "0.1.0"

[dependencies]
lib_a = { path = "../lib_a" }
lib_b = { path = "../lib_b" }
http  = { path = "../http", override = true, features = ["tls-openssl"] }

[targets.app]
kind = "bin"
main = "src/main.cpp"
)");
        e2e::expect_diagnostic("\\[feature-mutex-group-decision\\]");
        auto bad = ws.mcpp({"build", "-p", "app"});
        expect(fatal(failed(bad))) << "conflicting decisions should fail";
        expect(e2e::contains(s::text(bad), "feature-mutex-group-decision")) << s::text(bad);
    };

    "library override and [decisions] are ignored with warning"_test = [] {
        const auto tmp = s::case_dir();
        write_http_lib(tmp);
        write_mid_lib(tmp / "lib_a", "lib_a",
                      R"({ path = "../http", override = true, features = ["tls-openssl"] })",
                      "[decisions.\"http\"]\nfeatures = [\"tls-openssl\"]\n");
        write_mid_lib(tmp / "lib_b", "lib_b",
                      R"({ path = "../http", features = ["tls-mbedtls"] })");
        s::project app{tmp / "app", {
            {"mcpp.toml", R"([package]
name = "app"
version = "0.1.0"

[dependencies]
lib_a = { path = "../lib_a" }
lib_b = { path = "../lib_b" }

[targets.app]
kind = "bin"
main = "src/main.cpp"
)"},
            {"src/main.cpp", "import lib_a;\nimport lib_b;\nint main() { return 0; }\n"},
        }};
        e2e::expect_diagnostic("`override` on 'http' is ignored");
        e2e::expect_diagnostic("\\[feature-mutex-group-conflict\\]");
        auto bad = app.mcpp({"build"});
        expect(fatal(failed(bad))) << "library override must not decide";
        const auto out = s::text(bad);
        expect(e2e::contains(out, "feature-mutex-group-conflict")) << out;
        expect(e2e::contains(out, "is ignored")) << out;
    };

    "three policies: required unset, optional none active, and explicit none override"_test = [] {
        const auto tmp = s::case_dir();
        // Required group with no request -> feature-mutex-group-unset.
        s::project reqLib{tmp / "req_lib", {
            {"mcpp.toml", R"([package]
name = "req_lib"
version = "0.1.0"

[features]
a = { defines = ["REQ_A"] }
b = { defines = ["REQ_B"] }

[feature-mutex-groups.mode]
members = ["a", "b"]
required = true

[targets.req_lib]
kind = "lib"
)"},
            {"src/req.cppm", "export module req_lib;\nexport int req_val() { return 1; }\n"},
        }};
        s::project reqApp{tmp / "req_app", {
            {"mcpp.toml", R"([package]
name = "req_app"
version = "0.1.0"

[dependencies]
req_lib = { path = "../req_lib" }

[targets.req_app]
kind = "bin"
main = "src/main.cpp"
)"},
            {"src/main.cpp", "import req_lib;\nint main() { return req_val() - 1; }\n"},
        }};
        e2e::expect_diagnostic("\\[feature-mutex-group-unset\\]");
        auto unset = reqApp.mcpp({"build"});
        expect(fatal(failed(unset))) << "required group without selection must fail";
        expect(e2e::contains(s::text(unset), "feature-mutex-group-unset")) << s::text(unset);

        // Optional group (no default, no required) -> 0 active members is legal.
        s::project optLib{tmp / "opt_lib", {
            {"mcpp.toml", R"([package]
name = "opt_lib"
version = "0.1.0"

[features]
tls-openssl = { defines = ["OPT_OPENSSL"] }
tls-none    = { defines = ["OPT_NONE"] }

[feature-mutex-groups.tls]
members = ["tls-openssl", "tls-none"]

[targets.opt_lib]
kind = "lib"
)"},
            {"src/opt.cppm", R"(export module opt_lib;
export int opt_state() {
#if defined(OPT_OPENSSL)
    return 1;
#elif defined(OPT_NONE)
    return 2;
#else
    return 0;
#endif
}
)"},
        }};
        s::project optApp{tmp / "opt_app", {
            {"mcpp.toml", R"([package]
name = "opt_app"
version = "0.1.0"

[dependencies]
opt_lib = { path = "../opt_lib" }

[targets.opt_app]
kind = "bin"
main = "src/main.cpp"
)"},
            {"src/main.cpp", "import opt_lib;\nint main() { return opt_state() == 0 ? 0 : 1; }\n"},
        }};
        expect(fatal(e2e::succeeded(optApp.mcpp({"build"}))));
        expect(e2e::succeeded(run_built(optApp, "opt_app")));
        auto why = optApp.mcpp({"why", "features"});
        expect(fatal(e2e::succeeded(why))) << s::text(why);
        expect(e2e::contains(s::text(why), "group tls: none active (optional; no request, no default)"))
            << s::text(why);

        // Force-disable optional group via explicit `tls-none` member when a child requested tls-openssl.
        s::project optMid{tmp / "opt_mid", {
            {"mcpp.toml", R"([package]
name = "opt_mid"
version = "0.1.0"

[dependencies]
opt_lib = { path = "../opt_lib", features = ["tls-openssl"] }

[targets.opt_mid]
kind = "lib"
)"},
            {"src/mid.cppm", "export module opt_mid;\nimport opt_lib;\nexport int mid_state() { return opt_state(); }\n"},
        }};
        optApp.write("mcpp.toml", R"([package]
name = "opt_app"
version = "0.1.0"

[dependencies]
opt_mid = { path = "../opt_mid" }
opt_lib = { path = "../opt_lib", override = true, features = ["tls-none"] }

[targets.opt_app]
kind = "bin"
main = "src/main.cpp"
)");
        optApp.write("src/main.cpp", "import opt_mid;\nint main() { return mid_state() == 2 ? 0 : 1; }\n");
        expect(fatal(e2e::succeeded(optApp.mcpp({"build"}))));
        expect(e2e::succeeded(run_built(optApp, "opt_app")));
    };

    "gated group: dormant when gate off, active when gate on, gate error when member requested without gate"_test = [] {
        const auto tmp = s::case_dir();
        // dep_icu intentionally absent to prove dormant/std never pull it!
        s::project boost{tmp / "boost_mini", {
            {"mcpp.toml", R"([package]
name = "boost_mini"
version = "1.0.0"

[features]
locale     = { defines = ["WITH_LOCALE"] }
locale-icu = { defines = ["LOCALE_ICU"] }
locale-std = { defines = ["LOCALE_STD"] }

[feature-deps.locale-icu]
dep_icu = { path = "../dep_icu" }

[feature-mutex-groups.locale.locale_backend]
members = ["locale-icu", "locale-std"]
default = "locale-icu"

[targets.boost_mini]
kind = "lib"
)"},
            {"src/boost.cppm", R"(export module boost_mini;
export int locale_kind() {
#if defined(LOCALE_ICU)
    return 1;
#elif defined(LOCALE_STD)
    return 2;
#else
    return 0;
#endif
}
)"},
        }};
        // 1. Gate off -> dormant, dep_icu not pulled.
        s::project app{tmp / "app", {
            {"mcpp.toml", R"([package]
name = "app"
version = "0.1.0"

[dependencies]
boost_mini = { path = "../boost_mini" }

[targets.app]
kind = "bin"
main = "src/main.cpp"
)"},
            {"src/main.cpp", "import boost_mini;\nint main() { return locale_kind() == 0 ? 0 : 1; }\n"},
        }};
        expect(fatal(e2e::succeeded(app.mcpp({"build"}))));
        expect(e2e::succeeded(run_built(app)));

        // 2. Request member without gate -> feature-mutex-group-gate error.
        app.write("mcpp.toml", R"([package]
name = "app"
version = "0.1.0"

[dependencies]
boost_mini = { path = "../boost_mini", features = ["locale-std"] }

[targets.app]
kind = "bin"
main = "src/main.cpp"
)");
        e2e::expect_diagnostic("\\[feature-mutex-group-gate\\]");
        auto gateErr = app.mcpp({"build"});
        expect(fatal(failed(gateErr))) << "requesting gated member without gate must fail";
        expect(e2e::contains(s::text(gateErr), "feature-mutex-group-gate")) << s::text(gateErr);

        // 3. Gate on + locale-std -> activates locale-std without pulling dep_icu.
        app.write("mcpp.toml", R"([package]
name = "app"
version = "0.1.0"

[dependencies]
boost_mini = { path = "../boost_mini", features = ["locale", "locale-std"] }

[targets.app]
kind = "bin"
main = "src/main.cpp"
)");
        app.write("src/main.cpp", "import boost_mini;\nint main() { return locale_kind() == 2 ? 0 : 1; }\n");
        expect(fatal(e2e::succeeded(app.mcpp({"build"}))));
        expect(e2e::succeeded(run_built(app)));
    };

    "target conditional default override and owner error"_test = [] {
        const auto tmp = s::case_dir();
        s::project lib{tmp / "tlib", {
            {"mcpp.toml", R"([package]
name = "tlib"
version = "0.1.0"

[features]
be-a = { defines = ["BE_A"] }
be-b = { defines = ["BE_B"] }

[feature-mutex-groups.backend]
members = ["be-a", "be-b"]
default = "be-a"

[target.'cfg(any(os = "linux", os = "macos", os = "windows"))'.feature-mutex-groups.backend]
default = "be-b"

[targets.tlib]
kind = "lib"
)"},
            {"src/tlib.cppm", R"(export module tlib;
export int be_val() {
#ifdef BE_B
    return 2;
#else
    return 1;
#endif
}
)"},
        }};
        s::project app{tmp / "app", {
            {"mcpp.toml", R"([package]
name = "app"
version = "0.1.0"

[dependencies]
tlib = { path = "../tlib" }

[targets.app]
kind = "bin"
main = "src/main.cpp"
)"},
            {"src/main.cpp", "import tlib;\nint main() { return be_val() == 2 ? 0 : 1; }\n"},
        }};
        expect(fatal(e2e::succeeded(app.mcpp({"build"}))));
        expect(e2e::succeeded(run_built(app)));

        // Owner error: member also listed in [features] default.
        lib.write("mcpp.toml", R"([package]
name = "tlib"
version = "0.1.0"

[features]
default = ["be-a"]
be-a = []
be-b = []

[feature-mutex-groups.backend]
members = ["be-a", "be-b"]
default = "be-a"

[targets.tlib]
kind = "lib"
)");
        e2e::expect_diagnostic("\\[feature-mutex-group-owner\\]");
        auto ownerErr = app.mcpp({"build"});
        expect(fatal(failed(ownerErr))) << "owner error must be refused";
        expect(e2e::contains(s::text(ownerErr), "feature-mutex-group-owner")) << s::text(ownerErr);
    };

    "target and build instances are isolated"_test = [] {
        const auto tmp = s::case_dir();
        s::project shared{tmp / "shared_lib", {
            {"mcpp.toml", R"([package]
name = "shared_lib"
version = "0.1.0"

[features]
mode-a = { defines = ["SHARED_MODE_A"] }
mode-b = { defines = ["SHARED_MODE_B"] }

[feature-mutex-groups.mode]
members = ["mode-a", "mode-b"]
default = "mode-a"

[targets.shared_lib]
kind = "lib"
)"},
            {"src/shared.cppm", R"(export module shared_lib;
export int shared_mode() {
#ifdef SHARED_MODE_B
    return 2;
#elif defined(SHARED_MODE_A)
    return 1;
#else
    return 0;
#endif
}
)"},
        }};
        s::project app{tmp / "app", {
            {"mcpp.toml", R"([package]
name = "app"
version = "0.1.0"

[dependencies]
shared_lib = { path = "../shared_lib", override = true, features = ["mode-b"] }

[build-dependencies]
shared_lib = { path = "../shared_lib" }

[targets.app]
kind = "bin"
main = "src/main.cpp"
)"},
            {"build.mcpp", R"(import std;
import mcpp;
import shared_lib;
int main() {
    if (shared_mode() == 1) mcpp::define("BUILD_SAW_MODE_1");
    return 0;
}
)"},
            {"src/main.cpp", R"(import shared_lib;
int main() {
#ifdef BUILD_SAW_MODE_1
    const int b = 1;
#else
    const int b = 0;
#endif
    // Target override chose mode-b (2), while build program saw default mode-a (1).
    return (shared_mode() == 2 && b == 1) ? 0 : 1;
}
)"},
        }};
        auto ok = app.mcpp({"build"});
        expect(fatal(e2e::succeeded(ok))) << s::text(ok);
        expect(e2e::succeeded(run_built(app)));
    };

    "dependency build.mcpp receives resolved mutex winners without overridden losers"_test = [] {
        const auto tmp = s::case_dir();
        s::project plug{tmp / "pluglib", {
            {"mcpp.toml", R"([package]
name = "pluglib"
version = "0.1.0"

[features]
mode-a = { defines = ["PLUG_MODE_A"] }
mode-b = { defines = ["PLUG_MODE_B"] }

[feature-mutex-groups.mode]
members = ["mode-a", "mode-b"]
default = "mode-a"

[targets.pluglib]
kind = "lib"
)"},
            {"build.mcpp", R"(import std;
import mcpp;
int main() {
    const bool a = mcpp::has_feature("mode-a");
    const bool b = mcpp::has_feature("mode-b");
    if (a && b) return 1;
    if (a) mcpp::define("BP_SAW_MODE_A");
    if (b) mcpp::define("BP_SAW_MODE_B");
    return 0;
}
)"},
            {"src/pluglib.cppm", R"(export module pluglib;
export int plug_bp_mode() {
#if defined(BP_SAW_MODE_A) && defined(BP_SAW_MODE_B)
    return 99;
#elif defined(BP_SAW_MODE_A)
    return 1;
#elif defined(BP_SAW_MODE_B)
    return 2;
#else
    return 0;
#endif
}
)"},
        }};

        // 1. Default member must be visible to dependency build.mcpp.
        s::project defApp{tmp / "def_app", {
            {"mcpp.toml", R"([package]
name = "def_app"
version = "0.1.0"

[dependencies]
pluglib = { path = "../pluglib" }

[targets.def_app]
kind = "bin"
main = "src/main.cpp"
)"},
            {"src/main.cpp", R"(import pluglib;
int main() { return plug_bp_mode() == 1 ? 0 : 1; }
)"},
        }};
        auto defOk = defApp.mcpp({"build"});
        expect(fatal(e2e::succeeded(defOk))) << s::text(defOk);
        expect(e2e::succeeded(run_built(defApp, "def_app")));

        // 2. Arbitrated diamond via [decisions]: loser mode-b must NOT leak into build.mcpp.
        s::project midA{tmp / "mid_a", {
            {"mcpp.toml", R"([package]
name = "mid_a"
version = "0.1.0"
[dependencies]
pluglib = { path = "../pluglib", features = ["mode-a"] }
[targets.mid_a]
kind = "lib"
)"},
            {"src/mid_a.cppm", "export module mid_a;\nimport pluglib;\nexport int mid_a_v() { return plug_bp_mode(); }\n"},
        }};
        s::project midB{tmp / "mid_b", {
            {"mcpp.toml", R"([package]
name = "mid_b"
version = "0.1.0"
[dependencies]
pluglib = { path = "../pluglib", features = ["mode-b"] }
[targets.mid_b]
kind = "lib"
)"},
            {"src/mid_b.cppm", "export module mid_b;\nimport pluglib;\nexport int mid_b_v() { return plug_bp_mode(); }\n"},
        }};
        s::project arbApp{tmp / "arb_app", {
            {"mcpp.toml", R"([package]
name = "arb_app"
version = "0.1.0"

[dependencies]
mid_a = { path = "../mid_a" }
mid_b = { path = "../mid_b" }

[decisions."pluglib"]
features = ["mode-a"]

[targets.arb_app]
kind = "bin"
main = "src/main.cpp"
)"},
            {"src/main.cpp", R"(import mid_a;
import mid_b;
int main() { return (mid_a_v() == 1 && mid_b_v() == 1) ? 0 : 1; }
)"},
        }};
        auto arbOk = arbApp.mcpp({"build"});
        expect(fatal(e2e::succeeded(arbOk))) << s::text(arbOk);
        expect(e2e::succeeded(run_built(arbApp, "arb_app")));
    };

    "root build.mcpp receives mutex group default and cli override"_test = [] {
        const auto tmp = s::case_dir();
        s::project app{tmp / "root_app", {
            {"mcpp.toml", R"([package]
name = "root_app"
version = "0.1.0"

[features]
mode-a = []
mode-b = []

[feature-mutex-groups.mode]
members = ["mode-a", "mode-b"]
default = "mode-a"

[targets.root_app]
kind = "bin"
main = "src/main.cpp"
)"},
            {"build.mcpp", R"(import std;
import mcpp;
int main() {
    const bool a = mcpp::has_feature("mode-a");
    const bool b = mcpp::has_feature("mode-b");
    if (a && b) return 1;
    if (a) mcpp::define("ROOT_BP_MODE=1");
    if (b) mcpp::define("ROOT_BP_MODE=2");
    return 0;
}
)"},
            {"src/main.cpp", R"(int main() {
#ifndef ROOT_BP_MODE
    return 99;
#else
    return ROOT_BP_MODE;
#endif
}
)"},
        }};
        auto defOk = app.mcpp({"build"});
        expect(fatal(e2e::succeeded(defOk))) << s::text(defOk);
        auto defRun = run_built(app, "root_app");
        expect(defRun.started && defRun.status == 1) << "expected default mode-a (1), got " << defRun.status;

        auto ovrOk = app.mcpp({"build", "--features", "mode-b"});
        expect(fatal(e2e::succeeded(ovrOk))) << s::text(ovrOk);
        auto ovrRun = run_built(app, "root_app");
        expect(ovrRun.started && ovrRun.status == 2) << "expected override mode-b (2), got " << ovrRun.status;
    };

    "capability-default provider resolves mutex groups and accepts root [decisions]"_test = [] {
        const auto tmp = s::case_dir();
        s::project greetA{tmp / "greet-a", {
            {"mcpp.toml", R"([package]
name = "greet-a"
version = "0.1.0"
provides = ["acme:greeter"]

[features]
m1 = { defines = ["GREET_VAL=1"] }
m2 = { defines = ["GREET_VAL=2"] }

[feature-mutex-groups.mode]
members = ["m1", "m2"]
default = "m1"

[targets.greet-a]
kind = "lib"
)"},
            {"src/greet_a.cppm", R"(export module greet_a;
export int greet_val() {
#ifndef GREET_VAL
    return -1;
#else
    return GREET_VAL;
#endif
}
)"},
        }};
        s::project lib{tmp / "lib", {
            {"mcpp.toml", R"([package]
name = "lib"
version = "0.1.0"
requires = ["acme:greeter"]

[defaults."acme:greeter"]
"*" = { path = "../greet-a" }

[targets.lib]
kind = "lib"
)"},
            {"src/lib.cppm", R"(export module lib;
import greet_a;
export int lib_greet() { return greet_val(); }
)"},
        }};
        s::project app{tmp / "app", {
            {"mcpp.toml", R"([package]
name = "app"
version = "0.1.0"

[dependencies]
lib = { path = "../lib" }

[targets.app]
kind = "bin"
main = "src/main.cpp"
)"},
            {"src/main.cpp", R"(import lib;
int main() { return lib_greet(); }
)"},
        }};

        auto defBuild = app.mcpp({"build"});
        expect(fatal(e2e::succeeded(defBuild))) << s::text(defBuild);
        auto defRun = run_built(app);
        expect(defRun.started && defRun.status == 1) << "expected default GREET_VAL=1, got " << defRun.status;

        auto defWhy = app.mcpp({"why", "features"});
        expect(fatal(e2e::succeeded(defWhy))) << s::text(defWhy);
        expect(e2e::contains(s::text(defWhy), "group mode: m1 (default)")) << s::text(defWhy);

        // Root [decisions] can also arbitrate a capability-default provider's mutex group.
        app.write("mcpp.toml", R"([package]
name = "app"
version = "0.1.0"

[dependencies]
lib = { path = "../lib" }

[decisions."greet-a"]
features = ["m2"]

[targets.app]
kind = "bin"
main = "src/main.cpp"
)");
        auto decBuild = app.mcpp({"build"});
        expect(fatal(e2e::succeeded(decBuild))) << s::text(decBuild);
        auto decRun = run_built(app);
        expect(decRun.started && decRun.status == 2) << "expected decided GREET_VAL=2, got " << decRun.status;

        auto decWhy = app.mcpp({"why", "features"});
        expect(fatal(e2e::succeeded(decWhy))) << s::text(decWhy);
        expect(e2e::contains(s::text(decWhy), "group mode: m2 (decision)")) << s::text(decWhy);
    };

    "root [decisions] targeting unknown or non-mutex package warns and fails under --strict"_test = [] {
        const auto tmp = s::case_dir();
        s::project plainDep{tmp / "plain_dep", {
            {"mcpp.toml", R"([package]
name = "plain_dep"
version = "0.1.0"

[features]
extra = { defines = ["PLAIN_EXTRA=1"] }

[targets.plain_dep]
kind = "lib"
)"},
            {"src/plain_dep.cppm", R"(export module plain_dep;
export int plain_has_extra() {
#ifdef PLAIN_EXTRA
    return 1;
#else
    return 0;
#endif
}
)"},
        }};
        s::project app{tmp / "app", {
            {"mcpp.toml", R"([package]
name = "app"
version = "0.1.0"

[dependencies]
plain_dep = { path = "../plain_dep" }

[decisions."no_such_pkg"]
features = ["m1"]

[targets.app]
kind = "bin"
main = "src/main.cpp"
)"},
            {"src/main.cpp", R"(import plain_dep;
int main() { return plain_has_extra(); }
)"},
        }};

        e2e::expect_diagnostic("not in this build's target dependency graph");
        auto warnUnknown = app.mcpp({"build"});
        expect(fatal(e2e::succeeded(warnUnknown))) << s::text(warnUnknown);
        expect(e2e::contains(s::text(warnUnknown), "no_such_pkg")) << s::text(warnUnknown);
        expect(e2e::contains(s::text(warnUnknown), "not in this build's target dependency graph"))
            << s::text(warnUnknown);

        auto strictUnknown = app.mcpp({"build", "--strict"});
        expect(fatal(failed(strictUnknown))) << "expected --strict to refuse unknown [decisions] target";
        expect(e2e::contains(s::text(strictUnknown), "no_such_pkg")) << s::text(strictUnknown);

        // Targeting an existing package with no [feature-mutex-groups] also warns / fails under --strict.
        app.write("mcpp.toml", R"([package]
name = "app"
version = "0.1.0"

[dependencies]
plain_dep = { path = "../plain_dep" }

[decisions."plain_dep"]
features = ["extra"]

[targets.app]
kind = "bin"
main = "src/main.cpp"
)");
        e2e::expect_diagnostic("declares no \\[feature-mutex-groups\\]");
        auto warnNoGroup = app.mcpp({"build"});
        expect(fatal(e2e::succeeded(warnNoGroup))) << s::text(warnNoGroup);
        expect(e2e::contains(s::text(warnNoGroup), "declares no [feature-mutex-groups]"))
            << s::text(warnNoGroup);
        expect(e2e::succeeded(run_built(app)));

        auto strictNoGroup = app.mcpp({"build", "--strict"});
        expect(fatal(failed(strictNoGroup))) << "expected --strict to refuse non-mutex [decisions] target";
    };

    "workspace override = true does not inject features into packages without mutex groups"_test = [] {
        const auto tmp = s::case_dir();
        s::project ws{tmp / "ws", {
            {"mcpp.toml", R"([workspace]
members = ["app"]

[workspace.dependencies]
plain_lib = { path = "plain_lib", override = true, features = ["extra"] }
)"},
            {"plain_lib/mcpp.toml", R"([package]
name = "plain_lib"
version = "0.1.0"

[features]
extra = { defines = ["PLAIN_EXTRA=1"] }

[targets.plain_lib]
kind = "lib"
)"},
            {"plain_lib/src/plain_lib.cppm", R"(export module plain_lib;
export int plain_extra_active() {
#ifdef PLAIN_EXTRA
    return 1;
#else
    return 0;
#endif
}
)"},
            {"mid/mcpp.toml", R"([package]
name = "mid"
version = "0.1.0"

[dependencies]
plain_lib = { path = "../plain_lib" }

[targets.mid]
kind = "lib"
)"},
            {"mid/src/mid.cppm", R"(export module mid;
import plain_lib;
export int mid_extra() { return plain_extra_active(); }
)"},
            {"app/mcpp.toml", R"([package]
name = "app"
version = "0.1.0"

[dependencies]
mid = { path = "../mid" }

[targets.app]
kind = "bin"
main = "src/main.cpp"
)"},
            {"app/src/main.cpp", R"(import mid;
int main() { return mid_extra(); }
)"},
        }};

        auto r = ws.mcpp({"build", "-p", "app"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        auto bin = ws.artifact(s::exe("app"));
        expect(fatal(bin.has_value()));
        auto run = s::run(*bin);
        expect(run.started && run.status == 0) << "expected PLAIN_EXTRA not active (0), got " << run.status;

        auto why = ws.mcpp({"why", "features", "--format", "json"});
        expect(fatal(e2e::succeeded(why))) << s::text(why);
        const auto doc = nlohmann::json::parse(why.out);
        bool sawPlain = false;
        for (auto const& pkg : doc["data"]["packages"]) {
            if (pkg["package"]["name"] != "plain_lib") continue;
            sawPlain = true;
            for (auto const& activeFeat : pkg["features"]["active"])
                expect(activeFeat.get<std::string>() != "extra")
                    << "extra must remain inactive on non-mutex package";
        }
        expect(sawPlain);
    };

    "default-features = false suppresses [features] default without suppressing active mutex group default"_test = [] {
        const auto tmp = s::case_dir();
        s::project dfLib{tmp / "df_lib", {
            {"mcpp.toml", R"([package]
name = "df_lib"
version = "0.1.0"

[features]
default = ["banner"]
banner  = { defines = ["DF_BANNER=1"] }
m1      = { defines = ["DF_MODE=10"] }
m2      = { defines = ["DF_MODE=20"] }
g1      = { defines = ["DF_GATED=1"] }
g2      = { defines = ["DF_GATED=2"] }

[feature-mutex-groups.mode]
members = ["m1", "m2"]
default = "m1"

[feature-mutex-groups.banner.gated]
members = ["g1", "g2"]
default = "g1"

[targets.df_lib]
kind = "lib"
)"},
            {"src/df_lib.cppm", R"(export module df_lib;
export int df_banner() {
#ifdef DF_BANNER
    return DF_BANNER;
#else
    return 0;
#endif
}
export int df_mode() {
#ifdef DF_MODE
    return DF_MODE;
#else
    return 0;
#endif
}
export int df_gated() {
#ifdef DF_GATED
    return DF_GATED;
#else
    return 0;
#endif
}
)"},
        }};
        s::project app{tmp / "app", {
            {"mcpp.toml", R"([package]
name = "app"
version = "0.1.0"

[dependencies]
df_lib = { path = "../df_lib", default-features = false }

[targets.app]
kind = "bin"
main = "src/main.cpp"
)"},
            {"src/main.cpp", R"(import df_lib;
int main() {
    if (df_banner() != 0) return 1;
    if (df_mode() != 10) return 2;
    if (df_gated() != 0) return 3;
    return 0;
}
)"},
        }};

        auto ok = app.mcpp({"build"});
        expect(fatal(e2e::succeeded(ok))) << s::text(ok);
        expect(e2e::succeeded(run_built(app)));

        auto why = app.mcpp({"why", "features"});
        expect(fatal(e2e::succeeded(why))) << s::text(why);
        expect(e2e::contains(s::text(why), "group mode: m1 (default)")) << s::text(why);
        expect(e2e::contains(s::text(why), "group banner.gated: dormant (gate 'banner' inactive)"))
            << s::text(why);
    };

    "deferred mutex member feature-deps restatement validates as ordinary activation"_test = [] {
        const auto tmp = s::case_dir();
        write_dep_lib(tmp / "dep_old", "dep_old", 10);
        write_dep_lib(tmp / "dep_other", "dep_other", 20);
        s::project badLib{tmp / "bad_lib", {
            {"mcpp.toml", R"([package]
name = "bad_lib"
version = "0.1.0"

[features]
m1 = {}
m2 = {}

[feature-mutex-groups.mode]
members = ["m1", "m2"]
default = "m1"

[dependencies]
dep_old = { path = "../dep_old" }

[feature-deps.m1]
dep_old = { path = "../dep_other" }

[targets.bad_lib]
kind = "lib"
)"},
            {"src/bad_lib.cppm", "export module bad_lib;\nexport int bad_id() { return 0; }\n"},
        }};
        s::project badApp{tmp / "bad_app", {
            {"mcpp.toml", R"([package]
name = "bad_app"
version = "0.1.0"

[dependencies]
bad_lib = { path = "../bad_lib" }

[targets.bad_app]
kind = "bin"
main = "src/main.cpp"
)"},
            {"src/main.cpp", "import bad_lib;\nint main() { return bad_id(); }\n"},
        }};
        e2e::expect_diagnostic("restates the dependency");
        auto bad = badApp.mcpp({"build"});
        expect(fatal(failed(bad))) << "a feature-deps restatement of another source must be refused";
        expect(e2e::contains(s::text(bad), "restates the dependency 'dep_old'"))
            << s::text(bad);
        expect(e2e::contains(s::text(bad), "[feature-deps.m1]")) << s::text(bad);

        // Same source, additive request: the deferred merge still combines features.
        s::project goodLib{tmp / "good_lib", {
            {"mcpp.toml", R"([package]
name = "good_lib"
version = "0.1.0"

[features]
m1 = {}
m2 = {}

[feature-mutex-groups.mode]
members = ["m1", "m2"]
default = "m1"

[dependencies]
dep_old = { path = "../dep_old" }

[feature-deps.m1]
dep_old = { path = "../dep_old", features = ["extra"] }

[targets.good_lib]
kind = "lib"
)"},
            {"src/good_lib.cppm", "export module good_lib;\nexport int good_id() { return 0; }\n"},
        }};
        s::project goodApp{tmp / "good_app", {
            {"mcpp.toml", R"([package]
name = "good_app"
version = "0.1.0"

[dependencies]
good_lib = { path = "../good_lib" }

[targets.good_app]
kind = "bin"
main = "src/main.cpp"
)"},
            {"src/main.cpp", "import good_lib;\nint main() { return good_id(); }\n"},
        }};
        auto good = goodApp.mcpp({"build"});
        expect(fatal(e2e::succeeded(good))) << s::text(good);
    };

    "target and build instances isolate mutex member feature-deps"_test = [] {
        const auto tmp = s::case_dir();
        write_dep_lib(tmp / "dep_build", "dep_build", 11);
        write_dep_lib(tmp / "dep_target", "dep_target", 21);
        s::project shared{tmp / "shared_lib", {
            {"mcpp.toml", R"([package]
name = "shared_lib"
version = "0.1.0"

[features]
mode-a = { sources = ["src/mode_a.cpp"] }
mode-b = { sources = ["src/mode_b.cpp"] }

[feature-deps.mode-a]
dep_build = { path = "../dep_build" }

[feature-deps.mode-b]
dep_target = { path = "../dep_target" }

[feature-mutex-groups.mode]
members = ["mode-a", "mode-b"]
default = "mode-a"

[targets.shared_lib]
kind = "lib"
)"},
            {"src/shared_lib.cppm", "export module shared_lib;\nexport int mode_id();\n"},
            {"src/mode_a.cpp", "module shared_lib;\nimport dep_build;\nint mode_id() { return dep_build_id(); }\n"},
            {"src/mode_b.cpp", "module shared_lib;\nimport dep_target;\nint mode_id() { return dep_target_id(); }\n"},
        }};
        s::project app{tmp / "app", {
            {"mcpp.toml", R"([package]
name = "app"
version = "0.1.0"

[dependencies]
shared_lib = { path = "../shared_lib", override = true, features = ["mode-b"] }

[build-dependencies]
shared_lib = { path = "../shared_lib" }

[targets.app]
kind = "bin"
main = "src/main.cpp"
)"},
            {"build.mcpp", R"(import std;
import mcpp;
import shared_lib;
int main() {
    if (mode_id() == 11) mcpp::define("BUILD_SAW_DEP_BUILD");
    return 0;
}
)"},
            {"src/main.cpp", R"(import shared_lib;
int main() {
    if (mode_id() != 21) return 1;
#ifdef BUILD_SAW_DEP_BUILD
    return 0;
#else
    return 2;
#endif
}
)"},
        }};
        auto ok = app.mcpp({"build"});
        expect(fatal(e2e::succeeded(ok))) << s::text(ok);
        const auto run = run_built(app);
        expect(run.started && run.status == 0)
            << "target/build winners' feature-deps crossed instances (status " << run.status << ")";

        const auto jsons = s::glob(app.at("target"), ".build/*/resolution.json");
        expect(fatal(!jsons.empty())) << "no target resolution.json";
        const auto doc = s::json_file(jsons.front());
        bool sawTarget = false, sawBuild = false;
        for (const auto& pkg : doc["graph"]["packages"]) {
            const auto name = pkg["package"]["name"].get<std::string>();
            if (name == "dep_target") {
                sawTarget = true;
                for (const auto& inst : pkg["instances"])
                    expect(inst.get<std::string>() == "target")
                        << "dep_target must be target-only: " << pkg.dump();
            } else if (name == "dep_build") {
                sawBuild = true;
                for (const auto& inst : pkg["instances"])
                    expect(inst.get<std::string>() == "build-program")
                        << "dep_build must be build-program-only: " << pkg.dump();
            }
        }
        expect(fatal(sawTarget && sawBuild)) << doc.dump();
    };

    "decisions in a build-only dependency warn once as ignored"_test = [] {
        const auto tmp = s::case_dir();
        s::project tool{tmp / "plugin_tool", {
            {"mcpp.toml", R"([package]
name = "plugin_tool"
version = "0.1.0"

[decisions."whatever"]
features = ["x"]

[targets.plugin_tool]
kind = "lib"
)"},
            {"src/plugin_tool.cppm", "export module plugin_tool;\nexport int plugin_tool_id() { return 1; }\n"},
        }};
        s::project app{tmp / "app", {
            {"mcpp.toml", R"([package]
name = "app"
version = "0.1.0"

[build-dependencies]
plugin_tool = { path = "../plugin_tool" }

[targets.app]
kind = "bin"
main = "src/main.cpp"
)"},
            {"src/main.cpp", "int main() { return 0; }\n"},
        }};
        e2e::expect_diagnostic("ignored in a dependency");
        auto ok = app.mcpp({"build"});
        expect(fatal(e2e::succeeded(ok))) << s::text(ok);
        const auto text = s::text(ok);
        const auto first = text.find("ignored in a dependency");
        expect(fatal(first != std::string::npos)) << text;
        expect(text.find("ignored in a dependency", first + 1) == std::string::npos)
            << "the ignored [decisions] warning was printed more than once:\n" << text;
        expect(e2e::contains(text, "plugin_tool")) << text;
    };

    "default member feature forward is validated when the member activates"_test = [] {
        const auto tmp = s::case_dir();
        s::project fw{tmp / "fw_lib", {
            {"mcpp.toml", R"([package]
name = "fw_lib"
version = "0.1.0"

[features]
m1 = { forward = ["ghost/x"] }
m2 = {}

[feature-mutex-groups.mode]
members = ["m1", "m2"]
default = "m1"

[targets.fw_lib]
kind = "lib"
)"},
            {"src/fw_lib.cppm", "export module fw_lib;\nexport int fw_id() { return 1; }\n"},
        }};
        s::project app{tmp / "app", {
            {"mcpp.toml", R"([package]
name = "app"
version = "0.1.0"

[dependencies]
fw_lib = { path = "../fw_lib" }

[targets.app]
kind = "bin"
main = "src/main.cpp"
)"},
            {"src/main.cpp", "import fw_lib;\nint main() { return fw_id(); }\n"},
        }};
        e2e::expect_diagnostic("forwards to dependency 'ghost'");
        auto warn = app.mcpp({"build"});
        expect(fatal(e2e::succeeded(warn))) << s::text(warn);
        expect(e2e::contains(s::text(warn), "forwards to dependency 'ghost'"))
            << s::text(warn);
        auto strict = app.mcpp({"build", "--strict"});
        expect(fatal(failed(strict))) << "--strict accepted a default member's undeclared forward";
        expect(e2e::contains(s::text(strict), "forwards to dependency 'ghost'"))
            << s::text(strict);
    };
}};

}  // namespace
