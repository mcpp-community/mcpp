import std;
import mcpplibs.mtest;
import mcpp.manifest;

using namespace mcpplibs::mtest;
namespace mm = mcpp::manifest;

namespace {

mm::Manifest parse_ok(std::string_view text) {
    auto m = mm::parse_string(text);
    if (!m) expect(false) << m.error().format();
    return m ? *m : mm::Manifest{};
}

}  // namespace

UTest mutex_group_basic_parsing{"FeatureMutexGroups/BasicParsing", [] {
    auto m = parse_ok(R"(
[package]
namespace = "acme"
name = "http"
version = "1.0.0"

[features]
default = []
tls-openssl = { defines = ["USE_OPENSSL"] }
tls-mbedtls = { defines = ["USE_MBEDTLS"] }
tls-none = { defines = ["USE_NONE"] }
locale = []
locale-icu = { defines = ["USE_ICU"] }
locale-std = { defines = ["USE_STD"] }

[feature-mutex-groups.tls]
members = ["tls-openssl", "tls-mbedtls", "tls-none"]
default = "tls-openssl"

[feature-mutex-groups.locale.locale_backend]
members = ["locale-icu", "locale-std"]
default = "locale-icu"

[target.windows.feature-mutex-groups.tls]
default = "tls-mbedtls"

[target.windows.feature-mutex-groups.locale.locale_backend]
default = "locale-std"
)");
    expect(m.featureMutexGroupOwnerErrors.empty());
    expect(fatal(m.featureMutexGroups.contains("tls")));
    auto const& tls = m.featureMutexGroups.at("tls");
    expect(eq(tls.name, "tls"));
    expect(tls.gate.empty());
    expect(eq(tls.members.size(), 3u));
    expect(tls.hasDefault);
    expect(eq(tls.defaultMember, "tls-openssl"));
    expect(!tls.required);

    expect(fatal(m.featureMutexGroups.contains("locale.locale_backend")));
    auto const& loc = m.featureMutexGroups.at("locale.locale_backend");
    expect(eq(loc.name, "locale_backend"));
    expect(eq(loc.gate, "locale"));
    expect(loc.hasDefault);
    expect(eq(loc.defaultMember, "locale-icu"));

    expect(fatal(!m.conditionalConfigs.empty()));
    auto const& patches = m.conditionalConfigs.front().featureMutexGroupPatches;
    expect(fatal(patches.contains("tls")));
    expect(eq(patches.at("tls").defaultMember, "tls-mbedtls"));
    expect(fatal(patches.contains("locale.locale_backend")));
    expect(eq(patches.at("locale.locale_backend").defaultMember, "locale-std"));
}};

UTest mutex_group_decisions_parsing{"FeatureMutexGroups/DecisionsParsing", [] {
    auto m = parse_ok(R"(
[package]
name = "app"
version = "0.1.0"

[decisions."acme.http"]
features = ["tls-mbedtls", "zstd"]

[decisions.foo.bar]
features = ["opt-a"]
)");
    expect(m.schemaWarnings.empty());
    expect(fatal(m.decisions.contains("acme.http")));
    expect(eq(m.decisions.at("acme.http").namespace_, "acme"));
    expect(eq(m.decisions.at("acme.http").shortName, "http"));
    expect(eq(m.decisions.at("acme.http").features, (std::vector<std::string>{"tls-mbedtls", "zstd"})));
    expect(fatal(m.decisions.contains("foo.bar")));
    expect(eq(m.decisions.at("foo.bar").namespace_, "foo"));
    expect(eq(m.decisions.at("foo.bar").shortName, "bar"));
    expect(eq(m.decisions.at("foo.bar").features, (std::vector<std::string>{"opt-a"})));
}};

UTest mutex_group_owner_errors{"FeatureMutexGroups/OwnerValidationErrors", [] {
    // 1. Member in [features] default
    {
        auto m = parse_ok(R"(
[package]
name = "a"
version = "0.1.0"
[features]
default = ["tls-openssl"]
tls-openssl = []
tls-mbedtls = []
[feature-mutex-groups.tls]
members = ["tls-openssl", "tls-mbedtls"]
)");
        expect(!m.featureMutexGroupOwnerErrors.empty());
        expect(ne(m.featureMutexGroupOwnerErrors.front().find("[features] default"), std::string::npos));
    }
    // 2. Member in [features.<f>] implies
    {
        auto m = parse_ok(R"(
[package]
name = "a"
version = "0.1.0"
[features]
full = ["tls-openssl"]
tls-openssl = []
tls-mbedtls = []
[feature-mutex-groups.tls]
members = ["tls-openssl", "tls-mbedtls"]
)");
        expect(!m.featureMutexGroupOwnerErrors.empty());
        expect(ne(m.featureMutexGroupOwnerErrors.front().find("implies"), std::string::npos));
    }
    // 3. Same feature in two mutex groups
    {
        auto m = parse_ok(R"(
[package]
name = "a"
version = "0.1.0"
[features]
f1 = []
f2 = []
[feature-mutex-groups.g1]
members = ["f1", "f2"]
[feature-mutex-groups.g2]
members = ["f1"]
)");
        expect(!m.featureMutexGroupOwnerErrors.empty());
        expect(ne(m.featureMutexGroupOwnerErrors.front().find("belongs to both"), std::string::npos));
    }
    // 4. Undeclared member
    {
        auto m = parse_ok(R"(
[package]
name = "a"
version = "0.1.0"
[features]
f1 = []
[feature-mutex-groups.g1]
members = ["f1", "ghost"]
)");
        expect(!m.featureMutexGroupOwnerErrors.empty());
        expect(ne(m.featureMutexGroupOwnerErrors.front().find("ghost"), std::string::npos));
    }
    // 5. default + required = true mutually exclusive
    {
        auto m = parse_ok(R"(
[package]
name = "a"
version = "0.1.0"
[features]
f1 = []
f2 = []
[feature-mutex-groups.g1]
members = ["f1", "f2"]
default = "f1"
required = true
)");
        expect(!m.featureMutexGroupOwnerErrors.empty());
        expect(ne(m.featureMutexGroupOwnerErrors.front().find("both"), std::string::npos));
    }
    // 6. Target row setting default on a required = true group
    {
        auto m = parse_ok(R"(
[package]
name = "a"
version = "0.1.0"
[features]
f1 = []
f2 = []
[feature-mutex-groups.g1]
members = ["f1", "f2"]
required = true
[target.linux.feature-mutex-groups.g1]
default = "f1"
)");
        expect(!m.featureMutexGroupOwnerErrors.empty());
        expect(ne(m.featureMutexGroupOwnerErrors.front().find("required = true"), std::string::npos));
    }
    // 7. Target row rewriting members
    {
        auto m = parse_ok(R"(
[package]
name = "a"
version = "0.1.0"
[features]
f1 = []
f2 = []
[feature-mutex-groups.g1]
members = ["f1", "f2"]
default = "f1"
[target.linux.feature-mutex-groups.g1]
members = ["f1"]
)");
        expect(!m.featureMutexGroupOwnerErrors.empty());
        expect(ne(m.featureMutexGroupOwnerErrors.front().find("only override `default`"), std::string::npos));
    }
}};
