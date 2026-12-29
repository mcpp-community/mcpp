// mcpp.build.symbol_provision — is every symbol in this image provided ONCE?
//
// THE INVARIANT
//
//   One library, one provider, one form.
//
// mcpp enforces it at two altitudes, because it has two kinds of knowledge.
// `mcpp.build.linkage_form` enforces it over what mcpp DECIDED — packages,
// targets, forms — at plan time, on every platform. This module enforces it
// over what the linker actually PRODUCED, and that is the only altitude that
// can see a library mcpp never knew about: one vendored inside a prebuilt
// package, one arriving through pkg-config, one belonging to the host.
//
// WHY AN IMAGE CAN HIJACK A LIBRARY IT DID NOT MEAN TO
//
// ELF has one flat symbol namespace and the executable is searched first. When
// an executable statically contains `inflate` and a shared object it links
// declares an undefined `inflate`, the linker adds the executable's definition
// to `.dynsym` so that reference will bind — no `-rdynamic` required, and mcpp
// passes none. At run time the shared object then calls the STATIC copy, and
// whatever `libz.so.1` sits beside it is dead weight. The link is silent, the
// loader is silent, and the program usually works.
//
// The mechanism is not a defect; it is what makes `malloc` interposition work.
// What was missing is anyone asking whether it happened on purpose.
//
// THE PREDICATE, IN TWO STAGES
//
//   EXPORTED = defined entries of .dynsym, minus copy relocations
//   CONFLICT = EXPORTED ∩ ⋃ defines(closure)
//
// Stage one is cheap and runs on every changed image; it is empty for a normal
// mcpp binary (measured: 0 of 217 dynamic symbols). Stage two runs only when
// stage one is not, and it is the stage that makes the report TRUE.
//
// STAGE TWO IS NOT OPTIONAL. An executable's dynamic symbol table also holds
// what the linker exported because a shared object references it, and one of
// those shapes is mcpp's own: a static package that several images reach is
// linked into the program, and the shared libraries bind back to it at run
// time. Reporting stage one alone would name that as a finding.
//
// THE ARRANGEMENT IS NOT BENIGN, AND IT IS NO LONGER THE DEFAULT (#646 F1).
// This comment used to call it completely benign, and that held only on ELF
// and only for a program that links the package: the same library refuses
// `-Wl,-z,defs`, a host that did not link the package cannot `dlopen` it,
// Mach-O and PE resolve at link time, and Android loads the library first. A
// static package reachable from ONE shared image is now linked into that image
// (mcpp.build.plan, `place_static_packages`). One reachable from several is
// refused where it cannot work and reported by prepare on ELF, where the
// build still binds to the program's copy; this check then reports what the
// linker exported, which is a true statement about that build.
//
// Design: .agents/docs/2026-08-28-issue519-dependency-linkage-form.md §2.

export module mcpp.build.symbol_provision;

import std;
import mcpp.runtime.elf;

export namespace mcpp::build::symbol_provision {

// A definition this image contributes to the process-wide namespace.
struct Export {
    std::string name;
    bool        isFunc = false;
    // A vague-linkage definition (STB_WEAK): a template instantiation, an
    // inline function, a vtable. Every translation unit that needs one emits
    // it and the loader unifies them; that is the C++ ABI working, not an
    // image displacing a library's own copy.
    bool        isWeak = false;
};

// One object that could also supply a symbol, as the report will name it.
struct Provider {
    std::string              label;    // a path, or "<pkg> (static, merged)"
    std::vector<std::string> defines;  // symbol names it defines
};

// A symbol with more than one provider in one image.
struct Conflict {
    std::string              name;
    bool                     isFunc = false;
    bool                     isWeak = false;
    std::vector<std::string> alsoProvidedBy;
};

// FOUR-VALUED, and the last two are why.
//
//   Clean          the predicate applies, was evaluated, and held
//   Conflict       a symbol has two providers and the static one wins
//   NotApplicable  the predicate does not apply here (a static link, a shared
//                  library, an image whose author asked for exports)
//   NotEvaluated   it applies but could not be computed
//
// `NotApplicable` and `NotEvaluated` exist separately from `Clean` for the
// reason this repository keeps rediscovering: a check that reports "no
// findings" when it never ran is a check that goes green forever.
enum class Status { Clean, Conflict, NotApplicable, NotEvaluated };

std::string_view to_string(Status status);

struct Report {
    Status                status = Status::NotApplicable;
    // |EXPORTED| and the size of the whole dynamic symbol table. Both are
    // reported, always: "0" means nothing without the denominator beside it.
    std::size_t           exported = 0;
    std::size_t           total = 0;
    std::vector<Conflict> conflicts;
    // Shared vague-linkage definitions, counted and not listed.
    //
    // They are NOT a finding: the C++ ABI emits a template instantiation into
    // every image that needs it and expects the loader to keep one. Counting
    // them is still worth doing -- a reader who runs `nm -D` sees them and has
    // to be told which ones this check decided about, or "clean" reads as
    // "did not look".
    std::size_t           sharedWeak = 0;
    // Definitions this image and a library it loads both take from ONE object
    // of this build, counted and not listed. The module initialiser in
    // `std.o` is the case that exists: every C++ image that imports `std`
    // links it, and the function is empty. See `drop_shared_plan_definitions`.
    std::size_t           sharedPlanDefinitions = 0;
    // Allocation functions this program replaces for the C++ runtime it loads,
    // counted and not listed. See `drop_replaced_allocation`.
    std::size_t           replacedAllocation = 0;
    // Why, for the two non-answers. Empty for Clean and Conflict.
    std::string           reason;

    bool actionable() const { return status == Status::Conflict; }
    // Human-readable body. Empty unless there is something to say.
    std::string explain(std::string_view artifact) const;
};

// Did this link ask for its symbols to be exported? Then the whole predicate
// is void: the author requested exactly the thing it detects.
//
// A FUNCTION over the flags rather than a boolean threaded from far away, so
// the vocabulary is written down once and can be tested without a linker.
bool export_dynamic_requested(std::span<const std::string> flags);

// Stage one. Every defined FUNC counts; a defined OBJECT counts unless a copy
// relocation sits at its address (libc data moved into this image).
//
// Returns nullopt when `symbols.copyRelocationsKnown` is false: without the
// machine's COPY relocation type every data symbol would look like a
// conflict, and answering wrongly is worse than declining.
std::optional<std::vector<Export>>
exported_definitions(const mcpp::runtime::elf::DynamicSymbols& symbols);

// Stage two. `closure` is every object the image's loader will consult.
std::vector<Conflict> conflicting_exports(std::span<const Export> exports,
                                          std::span<const Provider> closure);

// Remove what this build put into both images on purpose.
//
// `sharedDefinitions` maps a provider's label to the names defined by the
// objects this build links into BOTH the image being checked and that
// provider. A provider is removed from a conflict whose name it defines only
// through such an object, a conflict left with no provider is dropped, and the
// number of removed (symbol, provider) pairs is returned.
//
// PROVENANCE, NOT A NAME PATTERN. The case this exists for is the `std`
// module's initialiser (`_ZGIW3std`), which every C++ image importing `std`
// links from the same `std.o`; matching `_ZGIW` instead would also excuse a
// real duplicate whose name happens to have that shape (#646 F3).
std::size_t drop_shared_plan_definitions(
    std::vector<Conflict>& conflicts,
    const std::map<std::string, std::set<std::string>>& sharedDefinitions);

// Remove the replacement the C++ standard defines, and return the number of
// symbols it concerned.
//
// A program may define the global `operator new` and `operator delete`, and its
// definitions are then those of the whole process, the C++ runtime included
// ([new.delete], [replacement.functions]); a program with an allocator of its
// own is that shape (mcpp#1167). So the C++ runtime is no second provider of
// them. Any other library is: it brought an allocator of its own.
//
// A HALF REPLACEMENT STAYS A FINDING. Where the program defines a `new` and not
// the `delete` that frees it, or the reverse, one allocator is handed the
// memory of another, and nothing is removed.
std::size_t drop_replaced_allocation(std::vector<Conflict>& conflicts,
                                     std::span<const Export> exports);

// The report an image with no dynamic symbol table gets, and the one an image
// whose author asked for exports gets. Named constructors rather than raw
// struct literals so every non-answer carries its reason.
Report not_applicable(std::string reason);
Report not_evaluated(std::string reason);

} // namespace mcpp::build::symbol_provision

module :private;

import mcpp.build.cxx_runtime;

namespace mcpp::build::symbol_provision {

namespace {

bool allocation_function(std::string_view name) {
    return name.starts_with("_Znw") || name.starts_with("_Zna")
        || name.starts_with("_Zdl") || name.starts_with("_Zda");
}

// What the program's `new` gives, its `delete` takes. A form it does not define
// is the runtime's, which calls the one below it: `new[]` calls `new`,
// `delete[]` calls `delete`, and the sized and nothrow forms call those. The
// aligned forms are a family of their own.
bool replaces_whole_families(std::span<const Export> exports) {
    const auto defines = [&](std::string_view name) {
        return std::ranges::contains(exports, name, &Export::name);
    };
    return std::ranges::all_of(std::array<std::string_view, 2>{"", "St11align_val_t"}, [&](std::string_view aligned) {
        const auto makes = [&](std::string_view form) {   // size_t is `m`, and `j` on a 32-bit system
            return defines(std::format("{}m{}", form, aligned)) || defines(std::format("{}j{}", form, aligned));
        };
        const auto frees = [&](std::string_view form) { return defines(std::format("{}Pv{}", form, aligned)); };
        const bool one = makes("_Znw"), del = frees("_Zdl");
        return one == del && (one || makes("_Zna")) == (del || frees("_Zda"));
    });
}

} // namespace

std::string_view to_string(Status status) {
    switch (status) {
        case Status::Clean:         return "clean";
        case Status::Conflict:      return "conflict";
        case Status::NotApplicable: return "not-applicable";
        case Status::NotEvaluated:  return "not-evaluated";
    }
    return "not-evaluated";
}

bool export_dynamic_requested(std::span<const std::string> flags) {
    // Spellings, not a substring sweep: `--export-dynamic-symbol=foo` and
    // `--dynamic-list=x.txt` restrict the export set rather than requesting
    // one wholesale, but either way the author has taken over the decision.
    static constexpr std::string_view kExact[] = {
        "-rdynamic", "-export-dynamic", "--export-dynamic",
        "-Wl,--export-dynamic", "-Wl,-export-dynamic", "-Wl,-E",
    };
    static constexpr std::string_view kPrefixes[] = {
        "-Wl,--dynamic-list", "--dynamic-list",
        "-Wl,--export-dynamic-symbol", "--export-dynamic-symbol",
    };
    for (auto const& flag : flags) {
        for (auto exact : kExact) if (flag == exact) return true;
        for (auto prefix : kPrefixes) if (flag.starts_with(prefix)) return true;
    }
    return false;
}

std::optional<std::vector<Export>>
exported_definitions(const mcpp::runtime::elf::DynamicSymbols& symbols) {
    if (!symbols.copyRelocationsKnown) return std::nullopt;
    std::vector<Export> out;
    for (auto const& symbol : symbols.defined) {
        // A copy relocation is never a function, so the address lookup is
        // only asked about data — which also keeps a FUNC that happens to
        // share an address with relocated data from being excused.
        if (!symbol.isFunc && symbols.copyRelocations.contains(symbol.value))
            continue;
        out.push_back(Export{ .name = symbol.name, .isFunc = symbol.isFunc,
                              .isWeak = symbol.isWeak });
    }
    std::ranges::sort(out, {}, &Export::name);
    return out;
}

std::vector<Conflict> conflicting_exports(std::span<const Export> exports,
                                          std::span<const Provider> closure) {
    std::vector<Conflict> out;
    for (auto const& exported : exports) {
        Conflict conflict{ .name = exported.name, .isFunc = exported.isFunc,
                           .isWeak = exported.isWeak };
        for (auto const& provider : closure) {
            if (std::ranges::find(provider.defines, exported.name)
                != provider.defines.end())
                conflict.alsoProvidedBy.push_back(provider.label);
        }
        if (!conflict.alsoProvidedBy.empty()) out.push_back(std::move(conflict));
    }
    return out;
}

std::size_t drop_shared_plan_definitions(
    std::vector<Conflict>& conflicts,
    const std::map<std::string, std::set<std::string>>& sharedDefinitions) {
    std::size_t removed = 0;
    for (auto& conflict : conflicts) {
        std::erase_if(conflict.alsoProvidedBy, [&](const std::string& label) {
            auto it = sharedDefinitions.find(label);
            const bool shared = it != sharedDefinitions.end()
                             && it->second.contains(conflict.name);
            if (shared) ++removed;
            return shared;
        });
    }
    std::erase_if(conflicts, [](const Conflict& c) { return c.alsoProvidedBy.empty(); });
    return removed;
}

std::size_t drop_replaced_allocation(std::vector<Conflict>& conflicts,
                                     std::span<const Export> exports) {
    if (!replaces_whole_families(exports)) return 0;
    std::size_t replaced = 0;
    for (auto& conflict : conflicts) {
        if (!allocation_function(conflict.name)) continue;
        replaced += std::erase_if(conflict.alsoProvidedBy, [](const std::string& label) {
            return cxx_runtime::runtime_named_by(label) != cxx_runtime::Runtime::None;
        }) > 0;
    }
    std::erase_if(conflicts, [](const Conflict& c) { return c.alsoProvidedBy.empty(); });
    return replaced;
}

Report not_applicable(std::string reason) {
    return Report{ .status = Status::NotApplicable, .reason = std::move(reason) };
}

Report not_evaluated(std::string reason) {
    return Report{ .status = Status::NotEvaluated, .reason = std::move(reason) };
}

std::string Report::explain(std::string_view artifact) const {
    if (status != Status::Conflict || conflicts.empty()) return {};

    // Cap the list. The names are evidence, not an inventory — a zlib pulled
    // in twice contributes 86 of them, and a diagnostic nobody finishes
    // reading is a diagnostic nobody acts on.
    constexpr std::size_t kShown = 6;
    std::string body = std::format(
        "{}: {} symbol{} in this image {} also provided by a library it loads.\n",
        artifact, conflicts.size(), conflicts.size() == 1 ? "" : "s",
        conflicts.size() == 1 ? "is" : "are");

    std::set<std::string> providers;
    for (std::size_t i = 0; i < conflicts.size(); ++i) {
        auto const& conflict = conflicts[i];
        for (auto const& label : conflict.alsoProvidedBy) providers.insert(label);
        if (i < kShown)
            body += std::format("    {}{}\n", conflict.name,
                                conflict.isFunc ? "()" : "");
        else if (i == kShown)
            body += std::format("    ... and {} more\n", conflicts.size() - kShown);
    }

    body += "  Also provided by:\n";
    for (auto const& label : providers) body += std::format("    {}\n", label);
    if (sharedWeak > 0)
        body += std::format(
            "  ({} vague-linkage definition{} -- template instantiations, inline\n"
            "  functions, vtables -- {} also shared and are NOT part of this\n"
            "  finding: the C++ ABI emits one per image and the loader keeps one.)\n",
            sharedWeak, sharedWeak == 1 ? "" : "s",
            sharedWeak == 1 ? "is" : "are");
    if (sharedPlanDefinitions > 0)
        body += std::format(
            "  ({} definition{} this build links into both images from one object\n"
            "  {} NOT part of this finding either.)\n",
            sharedPlanDefinitions, sharedPlanDefinitions == 1 ? "" : "s",
            sharedPlanDefinitions == 1 ? "is" : "are");
    if (replacedAllocation > 0)
        body += std::format(
            "  ({} allocation function{} this program replaces for the C++ runtime\n"
            "  {} NOT part of this finding either.)\n",
            replacedAllocation, replacedAllocation == 1 ? "" : "s",
            replacedAllocation == 1 ? "is" : "are");

    // WHY it matters, then what to do — IN THE ORDER THAT ACTUALLY WORKS.
    //
    // `dependency_linkage = "shared"` is deliberately NOT first, and that
    // ordering was corrected against a measurement rather than reasoned. On a
    // real graph (a package staging glib, whose libgio pulls libz.so.1, plus a
    // statically built compat.zlib) switching the form does remove the
    // executable's 88 exported symbols — and then TWO zlibs load, because the
    // library mcpp builds is `libzlib.so` while the reference is to
    // `libz.so.1`. That is a worse state than the one being reported: two
    // copies instead of one, and no diagnostic at all, since the check
    // described above only looks at executables.
    //
    // So the first suggestion is the one that is always correct, and the form
    // switch is offered with the condition that makes it work.
    body +=
        "  The executable is searched first, so the copy inside it wins for\n"
        "  every symbol both provide — the library's own copy is never called,\n"
        "  and code inside that library now runs against a build it was not\n"
        "  linked against.\n";

    // THE UNWINDER FAMILY IS NOT ONE MORE DUPLICATE SYMBOL.
    //
    // For every other name the sentence above is the whole consequence: one
    // implementation is called instead of another, and the two are usually
    // interchangeable. For `_Unwind_*` the consequence is that a throw is
    // processed by TWO unwinders and no `catch` runs.
    //
    // A static archive contributes only the members something references, so
    // the interposition is PARTIAL by construction. Measured on a SYCL
    // artifact (mcpp#596): 10 of libgcc_s's 18 entry points came from the
    // executable's libunwind and 8 stayed in libgcc_s, including the context
    // accessors — so libstdc++'s personality routine read an LLVM libunwind
    // `_Unwind_Context` through libgcc's `_Unwind_GetIPInfo`, recovered a
    // meaningless IP, found no landing pad, and `__cxa_call_terminate` ran
    // past a handler three frames up. The program aborted with exit 134 and
    // printed nothing, because `__verbose_terminate_handler` rethrows to name
    // the exception's type and that rethrow terminated as well.
    //
    // Said separately rather than folded into the list below, because none of
    // the three ways out addresses it: the fix is one unwinder in the process,
    // which is a link-line question rather than a packaging one.
    if (std::ranges::any_of(conflicts, [](auto const& c) {
            return c.name.starts_with("_Unwind_"); })) {
        body +=
            "  These include the unwinder's entry points (`_Unwind_*`), and\n"
            "  for those the consequence is stronger: an exception is then\n"
            "  raised by one unwinder and inspected by the other, no `catch`\n"
            "  matches, and the program calls std::terminate past a handler\n"
            "  that should have run. A static archive contributes only the\n"
            "  members something references, so the split is partial and the\n"
            "  program is correct until something throws.\n";
    }

    body +=
        "  Ways out, in the order they apply:\n"
        "    1. stop one side from providing it — usually the package that\n"
        "       ships a copy of a library the graph already builds;\n"
        "    2. make both resolve to ONE file: declare the library's real\n"
        "       SONAME on its target, so the shared copy and the built one are\n"
        "       the same name;\n"
        "    3. `[build] dependency_linkage` / a per-dependency `linkage`\n"
        "       changes which form mcpp builds — it removes THIS finding, but\n"
        "       it only unifies the two providers when (2) holds as well.";
    return body;
}

} // namespace mcpp::build::symbol_provision
