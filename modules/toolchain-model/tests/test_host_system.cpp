import std;
import mcpplibs.mtest;
import mcpp.toolchain.builtin_targets;
import mcpp.toolchain.target_rows;
import mcpp.toolchain.target_schema;
import mcpp.toolchain.target_select;
import mcpp.toolchain.triple;

using namespace mcpplibs::mtest;

// THE SYSTEM mcpp RUNS ON, AS A FUNCTION OF ITS INPUTS (SPEC-013 §4.3, design 2027-01-01 §6.1). No machine here starts
// images itself, so every decision that reads the host takes the host as its input and is judged here.

namespace tr = mcpp::toolchain::triple;
namespace tg = mcpp::toolchain::target;

UTest an_image_the_system_started_runs_on_openkal{"HostSystem/AnImageTheSystemStartedRunsOnOpenkal", [] {
    // Only an image with no loader says the system is openkal: a loader's image runs upon the loader's system, and a
    // program built for a system runs upon that system, whatever it is told of a loader.
    const auto own = tr::host_triple_of("x86_64", "linux", /*image=*/true, /*loaded=*/false);
    expect(eq(own.str(), std::string("x86_64-openkal")));
    expect(eq(tr::host_triple_of("aarch64", "macos", true, false).str(), std::string("aarch64-openkal")));
    expect(eq(tr::host_triple_of("x86_64", "linux", true, true).str(), std::string("x86_64-linux-gnu")));
    expect(eq(tr::host_triple_of("x86_64", "windows", true, true).str(), std::string("x86_64-windows-msvc")));
    expect(eq(tr::host_triple_of("x86_64", "linux", false, false).str(), std::string("x86_64-linux-gnu")));
    expect(eq(tr::host_triple_of("aarch64", "macos", false, false).str(), std::string("aarch64-macos")));
}};

UTest what_a_system_that_starts_images_changes{"HostSystem/WhatASystemThatStartsImagesChanges", [] {
    const auto openkal = tr::host_triple_of("x86_64", "linux", true, false);
    const auto linux_  = tr::host_triple_of("x86_64", "linux", false, false);
    const auto windows = tr::host_triple_of("x86_64", "windows", false, false);
    expect(tr::starts_images_itself(openkal) && !tr::starts_images_itself(linux_) && !tr::starts_images_itself(windows));
    // The platform's runner is how another system starts an image, not one that starts it itself; an image of another
    // architecture still needs one.
    const auto own = tr::parse("x86_64-openkal"), other = tr::parse("aarch64-openkal");
    expect(fatal(own.has_value() && other.has_value()));
    expect(!tr::platform_runner_applies(openkal, *own));
    expect(tr::platform_runner_applies(openkal, *other));
    expect(tr::platform_runner_applies(linux_, *own));
}};

UTest the_defaults_of_a_system_that_starts_images{"HostSystem/TheDefaultsOfASystemThatStartsImages", [] {
    // Every `[[default]]` a host reads, for the hosts of openkal.
    const auto use = [](std::string_view of, std::string_view arch) {
        auto const* d = tg::default_of(mcpp::toolchain::builtin::kDefaults, of, "openkal", arch);
        return d ? std::string(d->use) : std::string();
    };
    for (auto arch : {"x86_64", "aarch64"}) {
        expect(eq(use("toolchain", arch), std::string("llvm@23.1.3"))) << arch;
        expect(!use("ninja", arch).empty()) << arch;
        expect(!use("okrun", arch).empty()) << arch;
    }
}};

UTest the_default_target_of_an_environment{"HostSystem/TheDefaultTargetOfAnEnvironment", [] {
    // `[[default]] of = "target"`: the platform the environment's order begins with chooses it, on another system.
    for (auto arch : {"x86_64", "aarch64"}) {
        for (auto os : {"linux", "macos", "windows"}) {
            auto const* d = tg::default_of(mcpp::toolchain::builtin::kDefaults, "target", os, arch, "openkal");
            expect(fatal(d != nullptr)) << os << " " << arch;
            expect(eq(std::string(d->use), std::string("{arch}-openkal")));
            expect(tg::default_of(mcpp::toolchain::builtin::kDefaults, "target", os, arch, "linux") == nullptr);
        }
        expect(tg::default_of(mcpp::toolchain::builtin::kDefaults, "target", "openkal", arch, "openkal") == nullptr);
    }
}};

UTest the_providers_an_openkal_host_is_offered{"HostSystem/TheProvidersAnOpenkalHostIsOffered", [] {
    // The providers of the ok-image rows are offered to an openkal host, and one whose data names another system is not.
    for (auto arch : {"x86_64", "aarch64"}) {
        const auto host = tg::host_pair("openkal", arch);
        std::size_t images = 0;
        for (auto const* p : tg::providers()) {
            if (!std::ranges::contains(p->serves, std::string_view("*-openkal"))) continue;
            ++images;
            expect(tg::available_on(*p, host, arch)) << p->name << " on " << host;
        }
        expect(images > 0) << "no provider of the ok-image rows";
    }
}};
