// kernel_abi.cpp -- what a package's build program is told of the kernel-abi layer (E13; `observes`,
// 2026.12.13.1): the implementation the layer resolved to, the package that supplies it and the
// interfaces it states, for a package that requires or observes the layer.

module mcpp.build.prepare;
import :state;

import std;
import mcpp.manifest;
import mcpp.targetside;

namespace mcpp::build {

namespace {
bool names_layer(const std::vector<std::string>& entries, std::string_view layer) {
    for (auto const& e : entries) {
        std::string_view v = e;
        if (v.starts_with(layer) && (v.size() == layer.size() || v[layer.size()] == '=')) return true;
    }
    return false;
}
} // namespace

KernelAbiFacts kernel_abi_for(const PrepareState& state, std::size_t i) {
    constexpr std::string_view layer = "mcpp:kernel-abi";
    KernelAbiFacts facts;
    if (i >= state.packages.size()) return facts;
    const auto& m = state.packages[i].manifest;
    // Told to a package that requires the layer, or observes it (2026.12.13.1):
    // what a build program configures from is declared.
    if (!names_layer(m.requires_, layer) && !names_layer(m.privateRequires, layer)
        && !names_layer(m.observes, layer))
        return facts;
    auto join = [](const std::vector<std::string>& names) {
        std::string joined;
        for (auto const& name : names) {
            if (!joined.empty()) joined += ';';
            joined += name;
        }
        return joined;
    };
    // The provider of the instance the package is built in: a graph may hold
    // the target's implementation and the build programs' one.
    const auto inst = package_instances(state);
    const bool target = i < inst.target.size() && inst.target[i];
    for (std::size_t p = 0; p < state.packages.size(); ++p) {
        const auto& pm = state.packages[p].manifest;
        if (!names_layer(pm.provides, layer)) continue;
        const bool same = target ? (p < inst.target.size() && inst.target[p])
                                 : (p < inst.host.size() && inst.host[p]);
        if (!same) continue;
        for (auto const& entry : pm.provides) {
            auto cap = mcpp::targetside::parse_capability(entry);
            if (cap && *cap && (*cap)->layer == mcpp::targetside::CapLayer::KernelAbi) {
                facts.implementation = (*cap)->interfaceName;
                break;
            }
        }
        facts.provider = pm.package.version.empty()
            ? pm.package.name : std::format("{}@{}", pm.package.name, pm.package.version);
        facts.interfaces = join(pm.kernelAbiProvidesInterfaces);
        return facts;
    }
    // No package supplies the layer to the target: the system does (its row
    // states the interfaces, design 2026-11-22 §3.17), or the loader an image
    // is bound by. Neither is a package, so there is no provider to name.
    auto const& l = state.resolvedTargetSide.kernelAbi;
    if (!target || !state.targetSideResolved || l.fromGraph() || l.absent()) return facts;
    facts.implementation = l.interfaceName;
    if (l.interfacesStated) facts.interfaces = join(l.interfaces);
    return facts;
}

std::string kernel_abi_interfaces_for(const PrepareState& state, std::size_t i) {
    return kernel_abi_for(state, i).interfaces;
}

} // namespace mcpp::build
