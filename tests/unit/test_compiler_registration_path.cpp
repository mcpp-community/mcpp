import std;
import mcpplibs.mtest;
import mcpplibs.os.dirs;
import mcpplibs.os.ipc;
import mcpp.build.schedule.compiler_transaction;

using namespace mcpplibs::mtest;
namespace fs = std::filesystem;
namespace tx = mcpp::build::schedule::transaction;

namespace {
struct RegistrationState {
    // Keep the physical path short too: this test isolates the caller's
    // spelling, not a backend's independent local-address length limit.
    fs::path root = fs::temp_directory_path() / std::format("mcr-{:08x}", std::random_device{}());
    RegistrationState() { fs::create_directories(root / "generation"); }
    ~RegistrationState() { std::error_code ec; fs::remove_all(root, ec); }
};

void roundtrip(std::unique_ptr<tx::Witnesses> witnesses, const RegistrationState& state, const fs::path& given) {
    auto transport = tx::read(state.root / "generation/transport", "mcpp-unit-transport-v1");
    if (auto&& good = expect(fatal(bool(transport))); !good) good << transport.error();
    expect(fatal(transport->has_value()));
    expect(fatal(eq((**transport).size(), std::size_t{2})));
    expect(eq(tx::named((**transport)[0]), given));
    expect(!(**transport)[1].empty());
    {
        auto connection = mcpplibs::os::ipc::connection::connect(tx::named((**transport)[0]), (**transport)[1]);
        if (auto&& good = expect(fatal(bool(connection))); !good) good << connection.error().message();
        expect(fatal(tx::send(*connection, tx::spelling(state.root / "not-an-attempt"))));
        auto response = tx::receive(*connection, std::chrono::seconds(2));
        if (auto&& good = expect(fatal(bool(response))); !good) good << response.error();
        expect(eq(*response, std::string("REFUSED outside-generation")));
    }
    expect(!witnesses->failed());
    const auto before = std::chrono::steady_clock::now();
    witnesses->stop();
    expect(lt(std::chrono::steady_clock::now() - before, std::chrono::seconds(3)));
    expect(!witnesses->failed());
}
}

UTest runtime_alias_survives_real_transport{"CompilerRegistrationPath/RuntimeAliasSurvivesRealTransport", [] {
    RegistrationState state;
    fs::create_directory(state.root / "r");
    std::error_code ec;
    fs::create_directory_symlink(state.root / "r", state.root / "a", ec);
    if (ec) skip("directory symlink unavailable");
    const auto given = fs::absolute(state.root / "a").lexically_normal();
    expect(ne(given, fs::weakly_canonical(given)));
    auto witnesses = tx::Witnesses::start(state.root / "generation", given);
    if (auto&& good = expect(fatal(bool(witnesses))); !good) good << witnesses.error();
    roundtrip(std::move(*witnesses), state, given);
}};

UTest relative_runtime_is_published_as_absolute{"CompilerRegistrationPath/RelativeRuntimeIsPublishedAsAbsolute", [] {
    RegistrationState state;
    fs::create_directory(state.root / "r");
    const auto runtime = fs::absolute(state.root / "r").lexically_normal();
    // Preserve the spelling here too: relative() would resolve filesystem aliases.
    const auto relative = runtime.lexically_relative(fs::current_path());
    if (relative.empty()) skip("runtime fixture and working directory use different filesystem roots");
    expect(fatal(relative.is_relative()));
    std::error_code ec;
    const auto given = fs::absolute(relative, ec).lexically_normal();
    expect(fatal(!ec));
    expect(eq(given, runtime));
    auto witnesses = tx::Witnesses::start(state.root / "generation", relative);
    if (auto&& good = expect(fatal(bool(witnesses))); !good) good << witnesses.error();
    roundtrip(std::move(*witnesses), state, given);
}};

UTest system_runtime_uses_the_same_protocol{"CompilerRegistrationPath/SystemRuntimeUsesTheSameProtocol", [] {
    RegistrationState state;
    auto runtime = mcpplibs::os::dirs::runtime();
    expect(fatal(runtime.has_value()));
    std::error_code ec;
    const auto given = fs::absolute(*runtime, ec).lexically_normal();
    expect(fatal(!ec));
    auto witnesses = tx::Witnesses::start(state.root / "generation");
    if (auto&& good = expect(fatal(bool(witnesses))); !good) good << witnesses.error();
    roundtrip(std::move(*witnesses), state, given);
}};

UTest unavailable_runtime_does_not_publish_transport{"CompilerRegistrationPath/UnavailableRuntimeDoesNotPublishTransport", [] {
    RegistrationState state;
    const auto witnesses = tx::Witnesses::start(state.root / "generation", state.root / "missing");
    expect(!witnesses);
    expect(!fs::exists(state.root / "generation/transport"));
}};
