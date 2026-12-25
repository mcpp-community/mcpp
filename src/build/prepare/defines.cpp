// defines.cpp -- assignable macros (design 2026-12-08).
//
// A package declares a finite set in `[defines.<MACRO>]`. Edges write values.
// Equality is the only merge: a decision of the root, of a selected member or
// of `[workspace.dependencies]` wins over a request, two decisions that differ
// are refused, and two requests that differ are refused when nobody decided.
// The resolved word is one `-D` on the package's own compile. An interface
// macro whose word is not its default is also published to consumers.

module mcpp.build.prepare;
import :state;

import std;
import mcpp.build.plan;
import mcpp.build.refusal;
import mcpp.diag;
import mcpp.manifest;
import mcpp.pack.prebuilt;   // is_distribution_package
import mcpp.pm.dep_spec;

namespace mcpp::build {

namespace {

using Define = mcpp::manifest::Manifest::AssignableDefine;
using Value  = mcpp::pm::DefineValue;

namespace pm = mcpp::pm;

bool whitespace(std::string_view s) {
    return s.find_first_of(" \t\r\n") != std::string_view::npos;
}

std::string render(const Define& def, const Value& v) {
    if (v.undefined) return {};
    if (def.type == "integer" && v.integer)
        return std::format("{}{}", v.integerValue, def.suffix);
    return v.text;
}

// What is wrong with `v` for `def`, or empty when the value is one the
// declaration accepts. The rendered word is one preprocessor token.
std::string value_problem(const Define& def, const Value& v) {
    // UNDEFINED ONLY WHERE THE OWNER SAID SO (mcpp#1096): a macro whose
    // default is a value is one the owner's code reads, defined.
    if (v.undefined)
        return def.defaultValue.undefined ? std::string{}
                                          : "its default is a value, so it is always defined";
    if (def.type == "integer") {
        if (!v.integer) return "the type is integer";
        if (def.hasMin && v.integerValue < def.min) return "it is below min";
        if (def.hasMax && v.integerValue > def.max) return "it is above max";
    } else if (v.integer) {
        return std::format("the type is {}", def.type);
    } else if (def.type == "enum"
               && std::ranges::find(def.values, v.text) == def.values.end()) {
        return "it is not one of the declared values";
    }
    if (whitespace(render(def, v))) return "the rendered word contains whitespace";
    return {};
}

void revalidate(mcpp::manifest::Manifest& m) {
    for (auto const& [name, def] : m.assignableDefines) {
        auto bad = [&](std::string_view why) {
            m.defineOwnerErrors.push_back(std::format(
                "[defines.{}] {} [define-owner]", name, why));
        };
        if (def.hasMin && def.hasMax && def.min > def.max)
            bad("min is greater than max");
        if (def.defaultValue.undefined) continue;
        if (def.type == "integer" && def.defaultValue.integer) {
            if (def.hasMin && def.defaultValue.integerValue < def.min)
                bad("default is below min");
            if (def.hasMax && def.defaultValue.integerValue > def.max)
                bad("default is above max");
        }
        if (def.type == "enum"
            && std::ranges::find(def.values, def.defaultValue.text) == def.values.end())
            bad("default is not one of its values");
        if (whitespace(render(def, def.defaultValue)))
            bad("default is not one word");
    }
}

bool names_package(const mcpp::pm::DependencySpec& spec,
                   const mcpp::manifest::Manifest& m) {
    if (spec.shortName.empty() || spec.shortName != m.package.name) return false;
    const bool specDefault = spec.namespace_.empty()
        || spec.namespace_ == mcpp::pm::kDefaultNamespace;
    const bool pkgDefault = m.package.namespace_.empty()
        || m.package.namespace_ == mcpp::pm::kDefaultNamespace;
    if (specDefault && pkgDefault) return true;
    return spec.namespace_ == m.package.namespace_;
}

bool root_speaker(const PrepareState& state, std::size_t consumer) {
    if (consumer == 0) return true;
    return consumer < state.packages.size() && state.packages[consumer].selectedMember;
}

bool serves_target(const PrepareState& state, const DependencyEdge& edge) {
    if (edge.buildTable || !edge.matches_mutex_instance(MutexGroupInstance::Target))
        return false;
    const auto c = edge.consumerPackageIndex;
    if (c == 0) return true;
    return c < state.packages.size() && !state.packages[c].buildTimeOnly;
}

std::string package_label(const PrepareState& state, std::size_t index) {
    if (index >= state.packages.size()) return "the graph";
    auto name = qualified_package_name(state.packages[index].manifest);
    return name.empty() ? std::string("the root") : name;
}

// `define-conflict`: nobody decided and two requests differ (design
// 2026-12-08 §4). `define-decision` is `pm::decision_refusal`, the sentence
// publishing refuses by too.
std::string conflict_refusal(std::string_view macro, const Value& first, std::string_view firstSite,
                             const Value& second, std::string_view secondSite) {
    return std::format(
        "[define-conflict] {} is requested as {} by {} and {} by {}, and the root did not decide\n"
        "       the root writes one value on its dependency edge or in [workspace.dependencies]",
        macro, pm::shown(first), firstSite, pm::shown(second), secondSite);
}

std::expected<void, std::string> refuse(refusal::Code code, std::string message) {
    refusal::record(code);
    return std::unexpected(std::move(message));
}

std::expected<void, std::string>
report_disagreement(const PrepareState& state, const DependencyEdge& edge,
                    const mcpp::pm::DefineDisagreement& d) {
    const auto site = package_label(state, edge.consumerPackageIndex);
    if (d.decision || root_speaker(state, edge.consumerPackageIndex))
        return refuse(refusal::Code::DefineDecision, pm::decision_refusal(d, site));
    return refuse(refusal::Code::DefineConflict, conflict_refusal(
        d.macro, d.workspace, d.firstSite.empty() ? std::string_view(site) : std::string_view(d.firstSite),
        d.member, d.secondSite.empty() ? std::string_view(site) : std::string_view(d.secondSite)));
}

// `site` writes `name = value` for the package `owner` declares: the refusal
// when the declaration does not know the name, or does not accept the value.
std::expected<void, std::string>
check_write(std::string_view site, std::string_view owner, const std::string& name,
            const Value& value, const std::map<std::string, Define>& declared) {
    auto known = declared.find(name);
    if (known == declared.end())
        return refuse(refusal::Code::DefineUnknown, std::format(
            "[define-unknown] {} writes {} for {}, which does not declare it\n"
            "       an assignable macro is a [defines.{}] table of the package that owns it",
            site, name, owner, name));
    if (auto why = value_problem(known->second, value); !why.empty())
        return refuse(refusal::Code::DefineValue, std::format(
            "[define-value] {} writes {} = {} for {}, and {}\n"
            "       the value is the declared type, inside min and max, and one word",
            site, name, pm::shown(value), owner, why));
    return {};
}

void erase_define(std::vector<std::string>& flags, std::string_view name) {
    std::erase_if(flags, [&](const std::string& element) {
        auto words = mcpp::manifest::flag_words(element);
        if (words.size() != 1) return false;
        auto word = std::string_view(words.front());
        if (word.starts_with("-D") || word.starts_with("/D")) word.remove_prefix(2);
        else return false;
        return word.substr(0, word.find('=')) == name;
    });
}

// The macro's one `-D` (any earlier one of the name removed); none where it
// is undefined.
void put_define(std::vector<std::string>& flags, std::string_view name, const Value& value,
                std::string_view word) {
    erase_define(flags, name);
    if (value.undefined) return;
    flags.push_back(mcpp::manifest::flag_element(std::format("-D{}={}", name, word)));
}

struct Vote {
    std::string site;
    Value       value;
    bool        decision = false;
};

std::vector<Value> distinct_values(const std::vector<Vote>& votes, bool decision) {
    std::vector<Value> out;
    for (auto const& v : votes) {
        if (v.decision != decision) continue;
        if (std::ranges::find(out, v.value) == out.end()) out.push_back(v.value);
    }
    return out;
}

std::string sites_of(const std::vector<Vote>& votes, bool decision, const Value& value) {
    std::vector<std::string> seen;
    std::string out;
    for (auto const& v : votes) {
        if (v.decision != decision || v.value != value) continue;
        if (std::ranges::find(seen, v.site) != seen.end()) continue;
        seen.push_back(v.site);
        if (!out.empty()) out += ", ";
        out += v.site;
    }
    return out;
}

bool edge_mentions(const PrepareState& state, std::size_t package) {
    for (auto const& edge : state.dependencyEdges) {
        if (edge.dependencyPackageIndex != package || !serves_target(state, edge)) continue;
        if (!edge.requestedDefines.empty()) return true;
    }
    if (!state.wsManifest) return false;
    for (auto const& [_, spec] : state.wsManifest->workspace.dependencies)
        if (names_package(spec, state.packages[package].manifest) && !spec.defines.empty())
            return true;
    return false;
}

std::expected<void, std::string> resolve_one(PrepareState& state, std::size_t index) {
    auto& pkg = state.packages[index];
    auto const& declared = pkg.manifest.assignableDefines;
    const auto owner = package_label(state, index);
    std::map<std::string, std::vector<Vote>> votes;

    auto add = [&](std::string site, const std::string& name, const Value& value, bool decision)
        -> std::expected<void, std::string>
    {
        if (auto r = check_write(site, owner, name, value, declared); !r) return r;
        votes[name].push_back(Vote{std::move(site), value, decision});
        return {};
    };

    for (auto const& edge : state.dependencyEdges) {
        if (edge.dependencyPackageIndex != index || !serves_target(state, edge)) continue;
        const bool decision = root_speaker(state, edge.consumerPackageIndex);
        const auto site = package_label(state, edge.consumerPackageIndex);
        for (auto const& [name, value] : edge.requestedDefines)
            if (auto r = add(site, name, value, decision); !r) return r;
    }
    if (state.wsManifest) {
        for (auto const& [_, spec] : state.wsManifest->workspace.dependencies) {
            if (!names_package(spec, pkg.manifest)) continue;
            if (!spec.defineValueErrors.empty())
                return refuse(refusal::Code::DefineValue, spec.defineValueErrors.front());
            for (auto const& [name, value] : spec.defines)
                if (auto r = add("[workspace.dependencies]", name, value, true); !r) return r;
        }
    }

    for (auto const& [name, def] : declared) {
        auto const& got = votes[name];
        const auto decisions = distinct_values(got, true);
        const auto requests  = distinct_values(got, false);
        Value chosen = def.defaultValue;
        std::string source = "default";
        if (decisions.size() > 1) {
            return refuse(refusal::Code::DefineDecision, pm::decision_refusal(
                {.macro = name, .workspace = decisions[0], .member = decisions[1],
                 .firstSite = sites_of(got, true, decisions[0]),
                 .secondSite = sites_of(got, true, decisions[1])}, owner));
        }
        if (decisions.size() == 1) {
            chosen = decisions[0];
            source = "decision";
            const auto decider = sites_of(got, true, chosen);
            for (auto const& v : got) {
                if (v.decision || v.value == chosen) continue;
                mcpp::diag::note("define/decision", std::format(
                    "{} requests {} = {}, and {} decides {}",
                    v.site, name, pm::shown(v.value), decider, pm::shown(chosen)));
            }
        } else if (requests.size() > 1) {
            return refuse(refusal::Code::DefineConflict, conflict_refusal(
                name, requests[0], sites_of(got, false, requests[0]),
                requests[1], sites_of(got, false, requests[1])));
        } else if (requests.size() == 1) {
            chosen = requests[0];
            source = "request";
        }

        const auto word = render(def, chosen);
        // An interface macro reaches consumers when it is not its default: a
        // value where the default is undefined, never `-D` for an undefined one.
        // A distribution package's header keeps its source default, so the value
        // the binary was built with reaches a consumer whatever it is.
        const bool publish = def.scope == "interface" && !chosen.undefined
                          && (chosen != def.defaultValue || mcpp::pack::is_distribution_package(pkg.manifest));
        if ((index == 0 || pkg.selectedMember) && def.scope == "interface") {
            auto built = def;
            built.defaultValue = chosen;
            state.interfaceDefines[index].emplace_back(name, std::move(built));
        }
        put_define(pkg.manifest.buildConfig.cflags, name, chosen, word);
        put_define(pkg.manifest.buildConfig.cxxflags, name, chosen, word);
        put_define(pkg.privateBuild.cflags, name, chosen, word);
        put_define(pkg.privateBuild.cxxflags, name, chosen, word);
        if (index == 0) {
            put_define(state.m->buildConfig.cflags, name, chosen, word);
            put_define(state.m->buildConfig.cxxflags, name, chosen, word);
        }
        if (publish) {
            put_define(pkg.publicUsage.cflags, name, chosen, word);
            put_define(pkg.publicUsage.cxxflags, name, chosen, word);
        }
        state.defineResolutions.push_back(DefineResolution{
            .package = owner, .macro = name, .value = chosen.undefined ? std::string("false") : word,
            .source = source,
        });
    }
    return {};
}

}  // namespace

void apply_define_bound_patches(mcpp::manifest::Manifest& m,
                                const mcpp::manifest::ConditionalConfig& cc) {
    for (auto const& [name, patch] : cc.definePatches) {
        auto it = m.assignableDefines.find(name);
        if (it == m.assignableDefines.end()) {
            m.defineOwnerErrors.push_back(std::format(
                "[defines.{}] is rewritten by [target.{}] and is not declared [define-owner]",
                name, cc.predicate));
            continue;
        }
        if (patch.hasDefault) it->second.defaultValue = patch.defaultValue;
        if (patch.hasMin) { it->second.hasMin = true; it->second.min = patch.min; }
        if (patch.hasMax) { it->second.hasMax = true; it->second.max = patch.max; }
    }
}

std::expected<void, std::string> resolve_assignable_defines(PrepareState& state) {
    for (auto const& edge : state.dependencyEdges) {
        if (!edge.defineValueErrors.empty())
            return refuse(refusal::Code::DefineValue, edge.defineValueErrors.front());
    }
    for (auto const& edge : state.dependencyEdges) {
        if (edge.defineDisagreements.empty()) continue;
        if (auto r = report_disagreement(state, edge, edge.defineDisagreements.front()); !r)
            return r;
    }

    // An edge of a build table takes no part in the merge (SPEC-004 §8.2): the
    // library a build program imports is compiled with its declared defaults.
    // Its table is checked as any edge's is, and then said, in the build's own
    // graph and not again in the graph of the build programs.
    if (!state.overrides.build_program_graph)
        for (auto const& edge : state.dependencyEdges) {
            if (!edge.buildTable || edge.requestedDefines.empty()) continue;
            if (edge.dependencyPackageIndex >= state.packages.size()) continue;
            const auto site  = package_label(state, edge.consumerPackageIndex);
            const auto owner = package_label(state, edge.dependencyPackageIndex);
            for (auto const& [name, value] : edge.requestedDefines)
                if (auto r = check_write(site, owner, name, value,
                        state.packages[edge.dependencyPackageIndex].manifest.assignableDefines); !r)
                    return r;
            mcpp::diag::warning("defines", std::format(
                "{} writes defines for {} on an edge of a build table, and that edge takes no part "
                "in the merge of assignable macros: the library a build program imports is compiled "
                "with its declared defaults", site, owner));
        }

    bool any = false;
    for (std::size_t i = 0; i < state.packages.size(); ++i) {
        if (state.packages[i].buildTimeOnly) continue;
        revalidate(state.packages[i].manifest);
        if (!state.packages[i].manifest.defineOwnerErrors.empty())
            return refuse(refusal::Code::DefineOwner,
                          state.packages[i].manifest.defineOwnerErrors.front());
        if (state.packages[i].manifest.assignableDefines.empty() && !edge_mentions(state, i))
            continue;
        any = true;
        if (auto r = resolve_one(state, i); !r) return r;
    }
    if (any && state.computeUsageRequirements) state.computeUsageRequirements();
    return {};
}

}  // namespace mcpp::build
