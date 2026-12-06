// The options shared by every pack-owned backend drive, including distribution.
export module mcpp.pack.build_options;

import mcpp.build.backend;

export namespace mcpp::pack {

mcpp::build::BuildOptions build_options(bool verbose, bool keepGoing = false);

} // namespace mcpp::pack

module :private;

namespace mcpp::pack {

mcpp::build::BuildOptions build_options(bool verbose, bool keepGoing) {
    mcpp::build::BuildOptions out;
    out.verbose = verbose;
    out.keepGoing = keepGoing;
    return out;
}

} // namespace mcpp::pack
