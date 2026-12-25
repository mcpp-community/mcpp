// mcpp.manifest — manifest data model + the two descriptor formats.
//
// Umbrella module: one data model, two independent surface grammars.
// Split as SEPARATE modules (not partitions): GCC 15's partition handling
// drops implicit template instantiations of module-attached types
// (std::map<..., ScanOverride> etc.) from partition objects, breaking the
// aarch64 cross link; plain modules re-exported here behave identically
// for importers and link everywhere.
//
//   mcpp.manifest.types  shared data model (Manifest, Target, errors)
//   mcpp.manifest.toml   mcpp.toml parsing (projects / packages on disk)
//   mcpp.manifest.xpkg   xpkg .lua `mcpp = {}` segment (index descriptors)
//   mcpp.manifest.flag_words  the words an element of a compile-flag list stands for
//   mcpp.manifest.platform    what a platform states (SPEC-013), and its TOML reader
//   mcpp.manifest.distribution  what `mcpp pack` states of a library package (SPEC-014 §4.9)
//   mcpp.pm.compat.workspace_position  COMPAT(workspace-position): a workspace
//                        root's own tables given to members by position

export module mcpp.manifest;

export import mcpp.manifest.types;
export import mcpp.manifest.toml;
export import mcpp.manifest.xpkg;
export import mcpp.manifest.flag_words;
export import mcpp.manifest.cfg_selector;
export import mcpp.manifest.platform;
export import mcpp.manifest.platform_toml;
export import mcpp.manifest.platform_providers;
export import mcpp.manifest.key_registry;
export import mcpp.manifest.dependency_tables;
export import mcpp.manifest.distribution;
export import mcpp.manifest.xlings_tools;
export import mcpp.pm.compat.workspace_position;
export import mcpp.pm.compat.registry;
