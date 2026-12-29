// Compiler attempts are runtime transactions. A free kernel lock is not proof
// that an earlier writer is gone; the runtime reservation names its unit.
export module mcpp.build.schedule.compiler_transaction;
import std;
import mcpplibs.os.fs;
import mcpplibs.os.error;
import mcpplibs.os.process;
import mcpplibs.os.ipc;
import mcpplibs.os.dirs;
import mcpp.home;
import mcpp.buildopt.keep;
import mcpp.toolchain.fingerprint;
import mcpp.home.files;   // contention_point (SPEC-017 O12)
import mcpp.libs.path_identity;
import mcpp.libs.copy;

export namespace mcpp::build::schedule::transaction {
namespace fs = std::filesystem;
namespace os = mcpplibs::os;
using Fields = std::vector<std::string>;
using Record = std::expected<std::optional<Fields>,std::string>;
using ObserverMap = std::map<std::string,os::process::unit_observer>;

template<class T> bool decimal(std::string_view text) {
    T value{};const auto parsed=std::from_chars(text.data(),text.data()+text.size(),value);
    return !text.empty()&&parsed.ec==std::errc{}&&parsed.ptr==text.data()+text.size();
}
bool digest(std::string_view text);
bool output_stamp(std::string_view size,std::string_view time);

std::string pack(std::string_view tag, const Fields& fields);
// Atomic visibility across process loss; storage durability is not promised.
bool replace_record(const fs::path& path,std::string_view bytes,std::string* diagnostic=nullptr);
bool publish(const fs::path& path,std::string_view tag,const Fields& fields);
// A RECORD THAT EXISTS AND CANNOT YET BE OPENED IS BEING PUBLISHED. On Windows
// the name a rename installs can be refused to a reader for a short interval
// (the rename's own handle, or a scanner holding the new file); a reader that
// took that refusal as the record's content declared a live compiler lost
// (mcpp-community/mcpp#889, measured 10 of 40 Windows cross builds). The open
// is retried with backoff for at most kRecordSettle; a name that is absent is
// absent at once, and a refusal that outlasts the bound is still an error.
inline constexpr auto kRecordSettle=std::chrono::milliseconds(250);
// THE STARTUP GRACE of a compiler's supervision: how long a waiter allows a
// supervisor that has not opened its log, and how long a controller keeps
// registering its unit with the generation's owner. One bound for both, so a
// registration retried within it never outlives the wait for it.
inline constexpr auto kStartupGrace=std::chrono::seconds(10);
// A record that exists and is still refused after kRecordSettle. The refusal
// is a fact about the moment, not about the record's content.
inline constexpr std::string_view kRecordUnreadable="cannot read compiler transaction record";
// How long the witness lets a record be refused before it takes the compiler for lost. The build goes on meanwhile, so
// the bound costs nothing where the record opens again. The startup grace was outlasted on a loaded Windows machine
// (2026-12-23: one of the 70 cells of the target matrix).
inline constexpr auto kRecordRefused=std::chrono::minutes(1);
enum class Opened { yes, absent, refused };
// Opens `path' for reading, waiting out a publication in progress.
Opened open_settled(std::ifstream& input,const fs::path& path);
Record read(const fs::path& path, std::string_view tag);
std::expected<fs::path,std::string> output_identity(const fs::path& path);
std::string spelling(const fs::path& path);
fs::path named(std::string_view path);
// The name beside `path' that ends in `tail', to be opened, renamed or removed: it is longer than the
// output or slot it belongs to, so it is in the spelling the host opens a long name by.
fs::path suffix(const fs::path& path,std::string_view tail);
// A file time in nanoseconds since 1970, whatever the standard library's file clock; nothing when
// it does not fit a record's signed 64 bits.
std::optional<long long> journal_time(fs::file_time_type time);
// A regular file's identity in a record: its size and its modification time in nanoseconds since
// 1970, so that engines built with different standard libraries name one file alike.
std::optional<Fields> identity(const fs::path& path);
bool copy_atomic(const fs::path& from,const fs::path& to);
struct Attempt {
    fs::path directory, bmi, object, slot, dep;
    bool ordinary=false, before_present=false;
    std::string before_size,before_time,before_hash;
    static std::expected<Attempt,std::string> load(const fs::path& directory) {
        auto record=read(directory/"prepared","mcpp-attempt-v1");
        if(!record)return std::unexpected(record.error());
        if(!*record||(**record).size()!=9)return std::unexpected("missing or invalid prepared compiler transaction");
        const auto& v=**record;
        if((v[0]!="ordinary"&&v[0]!="bmi")||(v[5]!="0"&&v[5]!="1"))return std::unexpected("invalid compiler transaction fields");
        Attempt a; a.directory=directory;a.ordinary=v[0]=="ordinary";a.bmi=named(v[1]);a.object=named(v[2]);a.slot=named(v[3]);a.dep=named(v[4]);
        a.before_present=v[5]=="1";a.before_size=v[6];a.before_time=v[7];a.before_hash=v[8];
        if(a.object.empty()||(!a.ordinary&&(a.slot.empty()||a.bmi.empty()))
            ||(a.before_present&&(!decimal<std::uintmax_t>(v[6])||!decimal<long long>(v[7])||!digest(v[8])))
            ||(!a.before_present&&(!v[6].empty()||!v[7].empty()||!v[8].empty())))
            return std::unexpected("invalid prepared compiler output identity");
        for(const auto& p:{a.bmi,a.object,a.slot,a.dep})if(!p.empty()&&!p.is_absolute())return std::unexpected("relative compiler output in transaction");
        return a;
    }
    static std::expected<Attempt,std::string> prepare(const fs::path& generation,bool ordinary,
        const fs::path& bmi,const fs::path& object,const fs::path& slot,const fs::path& dep) {
        Attempt a;a.ordinary=ordinary;
        auto b=output_identity(bmi),o=output_identity(object),s=output_identity(slot),d=output_identity(dep);
        if(!b||!o||!s||!d)return std::unexpected("cannot identify compiler transaction outputs");
        a.bmi=*b;a.object=*o;a.slot=*s;a.dep=*d;
        if(a.object.empty()||(!ordinary&&(a.bmi.empty()||a.slot.empty())))
            return std::unexpected("missing compiler transaction output identity");
        if(!a.bmi.empty())if(auto old=identity(a.bmi)) {
            a.before_present=true;a.before_size=(*old)[0];a.before_time=(*old)[1];a.before_hash=mcpp::toolchain::hash_file(a.bmi);
        } else {
            std::error_code ec;
            if(fs::exists(a.bmi,ec)||ec)return std::unexpected("cannot identify the previous compiler BMI");
        }
        const auto who=os::process::self();if(!who||!who->id||!who->started_ns)return std::unexpected("cannot identify compiler transaction writer");
        static std::atomic<unsigned long long> sequence{0};
        a.directory=generation/"attempts"/std::format("{}-{}-{}",who->id,who->started_ns,sequence++);
        std::error_code ec;fs::create_directories(a.directory,ec);if(ec)return std::unexpected("cannot create compiler transaction");
        if(!publish(a.directory/"prepared","mcpp-attempt-v1",{ordinary?"ordinary":"bmi",spelling(a.bmi),spelling(a.object),spelling(a.slot),spelling(a.dep),a.before_present?"1":"0",a.before_size,a.before_time,a.before_hash}))
            return std::unexpected("cannot publish compiler transaction before output modification");
        if(!a.slot.empty()&&!publish(suffix(a.slot,".transaction"),"mcpp-attempt-pointer-v1",{spelling(a.directory)}))
            return std::unexpected("cannot publish compiler transaction pointer");
        return a;
    }
    fs::path backup() const { return mcpp::libs::path_identity::opened(directory/"baseline.bmi"); }
    std::expected<void,std::string> prepare_backup() const {
        if(bmi.empty())return {};
        fs::path source;std::string hash;
        if(before_present) {source=bmi;hash=before_hash;}
        else {
            auto carried=read(suffix(bmi,".bak.cert"),"mcpp-carried-baseline-v1");
            if(!carried)return std::unexpected(carried.error());
            if(*carried) {
                const auto& v=**carried;
                if(v.size()!=2||v[0]!=spelling(bmi)||!digest(v[1])||!identity(suffix(bmi,".bak"))
                    ||v[1]!=mcpp::toolchain::hash_file(suffix(bmi,".bak")))
                    return std::unexpected("invalid carried compiler baseline");
                source=suffix(bmi,".bak");hash=v[1];
            }
        }
        if(source.empty())return {};
        std::error_code ec=mcpp::libs::copy::file(source,backup());
        if(ec)return std::unexpected("cannot copy the previous BMI");
        const auto time=fs::last_write_time(source,ec);if(ec)return std::unexpected("cannot read the previous BMI time");
        fs::last_write_time(backup(),time,ec);if(ec)return std::unexpected("cannot retain the previous BMI time");
        if(!identity(backup())||mcpp::toolchain::hash_file(backup())!=hash)return std::unexpected("the copied compiler baseline cannot be verified");
        if(!publish(directory/"baseline","mcpp-baseline-v1",{spelling(bmi),hash}))return std::unexpected("cannot certify the previous BMI");
        return {};
    }
    std::expected<bool,std::string> baseline() const {
        auto record=read(directory/"baseline","mcpp-baseline-v1");if(!record)return std::unexpected(record.error());
        if(!*record)return false;
        if((**record).size()!=2||(**record)[0]!=spelling(bmi)||!identity(backup())
            ||(**record)[1]!=mcpp::toolchain::hash_file(backup()))
            return std::unexpected("the certified compiler baseline is incomplete or changed");
        return true;
    }
    std::expected<void,std::string> settle() const {
        if(bmi.empty())return {};
        auto certificate=read(directory/"baseline","mcpp-baseline-v1");
        if(!certificate)return std::unexpected(certificate.error());
        if(!*certificate)return {};
        if(auto certified=baseline();!certified)return std::unexpected(certified.error());
        if(mcpp::buildopt::keep::keeps_previous(bmi,backup())&&!copy_atomic(backup(),bmi))
            return std::unexpected("cannot settle an equivalent BMI");
        return {};
    }
    bool publication() const { return publish(directory/"published","mcpp-publication-v1",{}); }
    // THE ATTEMPT WRITES PATHS OF ITS OWN (design 2026-11-19 §10.6), stated
    // before its compiler is admitted: `directory` holds what it writes, and
    // nothing it did not publish is where a build reads it.
    bool relocate(const fs::path& outputs) const {
        return publish(directory/"relocated","mcpp-relocated-v1",{spelling(outputs)});
    }
    std::expected<std::optional<fs::path>,std::string> relocation() const {
        auto record=read(directory/"relocated","mcpp-relocated-v1");
        if(!record)return std::unexpected(record.error());
        if(!*record)return std::optional<fs::path>{};
        if((**record).size()!=1||!named((**record)[0]).is_absolute())return std::unexpected("invalid compiler relocation record");
        return std::optional<fs::path>{named((**record)[0])};
    }
    bool result(int rc) const { return publish(directory/"result","mcpp-result-v1",{std::to_string(rc)}); }
    bool retired(int rc) const {
        auto output=identity(object);if(!output)output=Fields{"missing","missing"};
        return publish(directory/"retired","mcpp-retired-v1",{std::to_string(rc),(*output)[0],(*output)[1]});
    }
    std::expected<void,std::string> register_unit(os::process::owned_unit& unit,const fs::path& actor,const fs::path& reservation) const;
};

std::expected<std::optional<Attempt>,std::string> for_slot(const fs::path& generation,const fs::path& slot);
std::expected<void,std::string> validate(const Attempt& attempt);
std::expected<bool,std::string> certified_quiet(const Attempt& attempt);
// WHAT AN OBSERVATION OF AN ATTEMPT'S UNIT ANSWERS (design 2026-11-19 §10.2).
// Three facts and a fourth that may pass: the unit is empty, it is occupied,
// it cannot be observed from this process space at all (openkal 0.26 clause
// 7.18: another space, or a native identity not kept), or it cannot be
// decided now. Waiting changes the last only; `unobservable' was folded into
// `unknown', and a build interrupted in another process space was refused for
// ever, `mcpp clean' included.
enum class Observation { empty, occupied, unknown, unobservable };
std::expected<Observation,std::string> observed(const Attempt& attempt,ObserverMap* held=nullptr);
std::expected<bool,std::string> reservation_available(const fs::path& reservation);
bool release_reservation(const fs::path& reservation,const fs::path& attempt);
// WHETHER A CONTROLLER IS RUNNING IS A QUESTION ABOUT A PROCESS, NOT ABOUT A
// FILE. Only an identity that names an ended process answers `ended'; a record
// that cannot be read yet answers `unknown', and the caller keeps waiting
// within its own bounds. A record that is absent is the existing startup case.
enum class Controller { running, ended, unknown };
Controller controller_state(const Attempt& attempt);
std::string_view describe(Controller c);

// One frame of the registration channel. A bounded read (the owner reading a
// request) ends at its bound; an unbounded one (a controller awaiting its
// answer) waits while the peer holds the connection, which only a live owner
// does, and ends when the peer closes it.
std::expected<std::string,std::string> receive(os::ipc::connection& connection,
                                               std::optional<std::chrono::milliseconds> bound);
bool send(os::ipc::connection& connection,std::string_view bytes);

class Witnesses {
public:
    // `runtime` is the local directory the system gives for endpoints (mcpplibs.os
    // `dirs::runtime`), an address (SPEC-020): the listener, the transport record, a
    // controller's connection and the stop's wakeup reach it as the system gave it.
    static std::expected<std::unique_ptr<Witnesses>,std::string> start(const fs::path& generation,
                                                                     const fs::path& runtime) {
        auto result=std::unique_ptr<Witnesses>(new Witnesses);result->generation_=generation;
        result->directory_=mcpp::libs::path_identity::given(runtime);
        result->name_="mc-"+mcpp::toolchain::hash_string(spelling(generation));
        auto listener=os::ipc::listener::listen(result->directory_,result->name_);
        if(!listener)return std::unexpected("cannot create a compiler registration endpoint: "+listener.error().message());
        result->listener_.emplace(std::move(*listener));
        if(!publish(generation/"transport","mcpp-unit-transport-v1",{spelling(result->directory_),result->name_}))
            return std::unexpected("cannot publish compiler registration transport");
        result->thread_=std::jthread([self=result.get()] {self->serve();});
        return result;
    }
    ~Witnesses() { stop(); }
    void stop() {
        { std::lock_guard guard(admission_);if(stopping_.exchange(true))return; }
        // An ordinary local connection wakes the blocking accept. No periodic
        // filesystem scan, extra process, loopback service or native PID code.
        if(auto wake=os::ipc::connection::connect(directory_,name_))send(*wake,"STOP");
        if(thread_.joinable())thread_.join();
        listener_.reset();
    }
    ObserverMap& observers() {return held_;}
    bool failed() const {return failed_.load();}
private:
    fs::path generation_,directory_;
    std::string name_;
    std::optional<os::ipc::listener> listener_;
    std::jthread thread_;
    std::atomic<bool> stopping_{false},failed_{false};
    std::mutex admission_;
    ObserverMap held_;
    // AN UNREADABLE RECORD IS ASKED AGAIN AT THE NEXT AUDIT, as an unknown
    // controller is. A Windows reader can be refused a just-published record
    // for longer than kRecordSettle while the host scans new files; the
    // refusal decides the loss of a compiler only when it outlasts
    // kRecordRefused. Corrupt content is decided at once.
    std::map<std::string,std::chrono::steady_clock::time_point> unreadable_;
    bool settling(const std::string& attempt,std::string_view error) {
        if(error!=kRecordUnreadable)return false;
        const auto now=std::chrono::steady_clock::now();
        const auto first=unreadable_.try_emplace(attempt,now).first->second;
        return now-first<kRecordRefused;
    }
    void fail(std::string_view reason) {
        if(!failed_.exchange(true))
            std::println(std::cerr,"mcpp: compiler witness: {}",reason);
    }
    void audit() {
        for(auto it=held_.begin();it!=held_.end();) {
            const auto directory=named(it->first);
            auto retired=read(directory/"retired","mcpp-retired-v1");
            if(!retired) {if(!settling(it->first,retired.error()))fail(retired.error());++it;continue;}
            if(*retired&&(**retired).size()!=3) {fail("invalid retirement certificate");++it;continue;}
            if(*retired) {unreadable_.erase(it->first);it=held_.erase(it);continue;}
            auto attempt=Attempt::load(directory);
            if(!attempt) {if(!settling(it->first,attempt.error()))fail(attempt.error());++it;continue;}
            unreadable_.erase(it->first);
            const auto state=controller_state(*attempt);
            if(state==Controller::unknown) {++it;continue;}  // asked again at the next audit
            if(state==Controller::ended) {
                // Retirement can be published between the first read and the
                // controller's exit. Observe it again before reporting loss.
                retired=read(directory/"retired","mcpp-retired-v1");
                if(!retired) {if(!settling(it->first,retired.error()))fail(retired.error());}
                else if(*retired&&(**retired).size()!=3)fail("invalid retirement certificate");
                else if(*retired) {unreadable_.erase(it->first);it=held_.erase(it);continue;}
                else fail("controller ended without retirement certificate");
            }
            ++it;
        }
    }
    void serve() {
        auto next_audit=std::chrono::steady_clock::now()+std::chrono::milliseconds(500);
        while(!stopping_.load()) {
            if(std::chrono::steady_clock::now()>=next_audit) {
                audit();next_audit=std::chrono::steady_clock::now()+std::chrono::milliseconds(500);
            }
            auto accepted=listener_->accept_for(std::chrono::milliseconds(500));
            if(!accepted||!*accepted)continue;
            auto connection=std::move(**accepted);
            auto request=receive(connection,std::chrono::milliseconds(500));
            if(!request||stopping_.load())continue;
            const auto attempt=named(*request);
            auto refuse=[&](std::string_view condition) {send(connection,"REFUSED "+std::string(condition));};
            if(attempt.parent_path()!=generation_/"attempts") {refuse("outside-generation");continue;}
            auto prepared=Attempt::load(attempt);
            auto unit=read(attempt/"unit","mcpp-unit-v1");
            if(!prepared||!unit||!*unit||(**unit).size()!=4) {refuse("record-unreadable");continue;}
            const auto actor=named((**unit)[3]);
            if(actor.parent_path()!=generation_/"actors") {refuse("actor-outside");continue;}
            auto lease=os::fs::lock::acquire(actor,os::fs::lock::kind::exclusive,false);
            // The actor's lock is held, so its controller is running; a record
            // still settling does not refuse the registration.
            if(lease||lease.error().code!=os::errc::again) {refuse("actor-not-held");continue;}
            if(controller_state(*prepared)==Controller::ended) {refuse("controller-ended");continue;}
            auto retained=os::process::unit_observer::open((**unit)[0]);
            if(!retained) {refuse("unit-unobservable");continue;}
            std::lock_guard guard(admission_);
            if(stopping_.load()||failed_.load()) {refuse("owner-stopping");continue;}
            held_.insert_or_assign(*request,std::move(*retained));
            send(connection,"ACK");
        }
    }
};

// What the recovery of one generation met (§10.3 C, E): attempts it could not
// settle, by their observation, and attempts it settled as abandoned because
// their units cannot be observed from here.
struct Recovery {
    std::size_t occupied = 0, unknown = 0, unobservable = 0;
    std::size_t pending() const {return occupied+unknown;}
};
// `abandonUnobservable': the caller holds the generation's owner lock and has
// found every actor lock idle. Those are locks of the file system, not of a
// process space, so the generation's controllers, helpers and writers have
// ended in every space that shares this directory, and an attempt whose unit
// cannot be observed is settled as an abandoned one.
// A RELOCATED ATTEMPT IS NOT OBSERVED (§10.6): its compiler, running or not,
// writes only below the attempt, and what it published is complete. It is
// settled at once, its unpublished files discarded.
std::expected<bool,std::string> recover(const Attempt& attempt,ObserverMap* held=nullptr,
                                        Recovery* met=nullptr,bool abandonUnobservable=false);
// A completed generation leaves this quiet-unit proof beside the cached
// status. A later missing object can invalidate its BMI without guessing that
// an old controller's absence means no writer, even after journals are retired.
std::expected<std::optional<int>,std::string> cached_result(const fs::path& slot,const fs::path& requested_object);

std::expected<Recovery,std::string> recover_generation(const fs::path& generation,ObserverMap* held=nullptr,
                                                      bool abandonUnobservable=false);
// Admit Ninja only after certified cached outputs have been checked.
// This reads existing completion certificates; it creates no source-dirty index.
std::expected<void,std::string> admit_cached_outputs(const fs::path& output_directory);

} // namespace mcpp::build::schedule::transaction

module :private;

import mcpp.build.stage;

namespace mcpp::build::schedule::transaction {

bool digest(std::string_view text) {
    return text.size()==16&&std::ranges::all_of(text,[](unsigned char c) {
        return (c>='0'&&c<='9')||(c>='a'&&c<='f');
    });
}

bool output_stamp(std::string_view size,std::string_view time) {
    return (size=="missing"&&time=="missing")
        ||(decimal<std::uintmax_t>(size)&&decimal<long long>(time));
}

std::string pack(std::string_view tag, const Fields& fields) {
    std::string body = std::string(tag) + "\n" + std::to_string(fields.size()) + "\n";
    for (const auto& field : fields) body += std::to_string(field.size()) + "\n" + field;
    return body + "\n" + mcpp::toolchain::hash_string(body) + "\n";
}

Opened open_settled(std::ifstream& input,const fs::path& path) {
    const auto file=mcpp::libs::path_identity::opened(path);
    input.open(file,std::ios::binary);
    if(input)return Opened::yes;
    const auto limit=std::chrono::steady_clock::now()+kRecordSettle;
    auto pause=std::chrono::milliseconds(1);
    for(;;) {
        std::error_code ec;
        const bool present=fs::exists(file,ec);
        if(!present&&!ec)return Opened::absent;
        input.clear();
        input.open(file,std::ios::binary);
        if(input)return Opened::yes;
        if(std::chrono::steady_clock::now()>=limit)return Opened::refused;
        std::this_thread::sleep_for(pause);
        pause=std::min(pause*2,std::chrono::milliseconds(32));
    }
}

// THE COMPLETION CERTIFICATE'S SCHEMA. v2: its times are nanoseconds since 1970 (`journal_time`).
// A v1 certificate, whose times were an earlier engine's standard-library file-clock ticks, was
// written by another engine in this directory: it authorizes nothing, and what it certified is
// compiled again.
constexpr std::string_view kCompleted="mcpp-completed-unit-v2";
constexpr std::string_view kCompletedEarlier="mcpp-completed-unit-v1";
bool earlier_certificate(const fs::path& path) {
    const auto earlier=read(path,kCompletedEarlier);
    return earlier&&earlier->has_value();
}

Record read(const fs::path& path, std::string_view tag) {
    std::ifstream input;
    const auto opened=open_settled(input,path);
    if(opened==Opened::absent)return std::optional<Fields>{};
    if(opened==Opened::refused)return std::unexpected(std::string(kRecordUnreadable));
    std::string bytes(65537,'\0');
    input.read(bytes.data(),bytes.size());bytes.resize(static_cast<std::size_t>(input.gcount()));
    if(input.bad())return std::unexpected(std::string(kRecordUnreadable));
    if (bytes.size() < 18 || bytes.size() > 65536 || bytes[bytes.size()-18] != '\n' || bytes.back() != '\n')
        return std::unexpected("corrupt compiler transaction record");
    const auto body = std::string_view(bytes).substr(0,bytes.size()-18);
    if (mcpp::toolchain::hash_string(body) != std::string_view(bytes).substr(bytes.size()-17,16))
        return std::unexpected("compiler transaction checksum mismatch");
    std::size_t at=0;
    auto word = [&]() -> std::optional<std::string_view> {
        const auto end=body.find('\n',at); if (end==body.npos) return {};
        const auto value=body.substr(at,end-at);at=end+1;return value;
    };
    auto number = [&]() -> std::optional<std::size_t> {
        const auto text=word();if(!text)return {};
        std::size_t value=0;const auto result=std::from_chars(text->data(),text->data()+text->size(),value);
        if(result.ec!=std::errc{}||result.ptr!=text->data()+text->size())return {};return value;
    };
    const auto schema=word();const auto count=number();
    if(!schema||*schema!=tag||!count||*count>32)return std::unexpected("unknown compiler transaction schema");
    Fields fields;
    for(std::size_t i=0;i<*count;++i) {
        const auto n=number();if(!n||*n>body.size()-at)return std::unexpected("truncated compiler transaction record");
        fields.emplace_back(body.substr(at,*n));at+=*n;
    }
    if(at!=body.size())return std::unexpected("unexpected compiler transaction record data");
    return std::optional<Fields>{std::move(fields)};
}

std::expected<fs::path,std::string> output_identity(const fs::path& path) {
    if(path.empty())return fs::path{};
    // An object (SPEC-020): a compiler names its output from its working directory, which a
    // POSIX system reports with its links followed, and mcpp names it from its build directory.
    const auto absolute=mcpp::libs::path_identity::given(path);
    return mcpp::libs::path_identity::resolved(absolute.parent_path())/absolute.filename();
}

std::string spelling(const fs::path& path) { return mcpp::home::spelling(path); }

fs::path named(std::string_view path) { return mcpp::home::from_utf8(path); }

fs::path suffix(const fs::path& path,std::string_view tail) {
    return mcpp::libs::path_identity::opened(named(spelling(path)+std::string(tail)));
}

// A file clock's time on the system clock. libstdc++ and libc++ give `to_sys`; MSVC gives `to_utc`,
// whose clock gives `to_sys`. Every name below depends on the clock, so a library without
// `utc_clock` (libc++) never looks one up.
template<class Clock>
auto system_time_of(const typename Clock::time_point& t) {
    if constexpr(requires { Clock::to_sys(t); }) {
        return Clock::to_sys(t);
    } else {
        const auto utc=Clock::to_utc(t);
        return std::remove_cvref_t<decltype(utc)>::clock::to_sys(utc);
    }
}

std::optional<long long> journal_time(fs::file_time_type time) {
    // THE SYSTEM CLOCK'S EPOCH, NOT THE FILE CLOCK'S. libstdc++'s file clock has an epoch of its
    // own, libc++'s ticks are 128-bit nanoseconds since 1970, and MSVC's are FILETIME's 100 ns
    // since 1601. The release form (libc++, an ok image) certified its outputs in its ticks, a root
    // built with libstdc++ read the same files in its own, and recovery withdrew every output of a
    // successful run (DetachLifetime/ActualGccMixedCapacityUsesOwnedUnits, 2026-12-20). The time
    // is the one std::filesystem reads: mcpplibs.os `stamp_of` asks Windows by name, and an output
    // just renamed into place answered differently to the unit and to the root.
    const auto sys=system_time_of<fs::file_time_type::clock>(time);
    const auto since=sys.time_since_epoch();
    using Rep=typename std::remove_cvref_t<decltype(since)>::rep;
    using Ns=std::chrono::duration<Rep,std::nano>;
    const auto ns=std::chrono::duration_cast<Ns>(since).count();
    if(ns>static_cast<Rep>(std::numeric_limits<long long>::max()))return {};
    if constexpr(std::numeric_limits<Rep>::is_signed)
        if(ns<static_cast<Rep>(std::numeric_limits<long long>::min()))return {};
    return static_cast<long long>(ns);
}

std::optional<Fields> identity(const fs::path& path) {
    if(path.empty())return Fields{"", ""};
    std::error_code ec;
    const auto status=fs::symlink_status(path,ec);
    if(ec||status.type()!=fs::file_type::regular)return {};
    const auto size=fs::file_size(path,ec);if(ec)return {};
    const auto time=fs::last_write_time(path,ec);if(ec)return {};
    const auto ns=journal_time(time);if(!ns)return {};
    return Fields{std::to_string(size),std::to_string(*ns)};
}

// THE FILE A CERTIFICATE NAMES: its size, and its time or that time in whole seconds, which is what a
// copy of a build directory keeps of it (GNU tar's default format, a layer of a container image). A
// compiler's own write has a fraction, so no other output of the same size is taken for it.
bool certified(const Fields& file,std::string_view size,std::string_view time) {
    long long exact{};
    if(file[0]!=size||!decimal<long long>(time))return false;
    std::from_chars(time.data(),time.data()+time.size(),exact);
    return file[1]==time||file[1]==std::to_string(exact-exact%1'000'000'000);
}

bool copy_atomic(const fs::path& from,const fs::path& to) {
    std::error_code ec;const auto temp=suffix(to,".mcpp-restore");
    ec=mcpp::libs::copy::file(from,temp);if(ec)return false;
    const auto time=fs::last_write_time(from,ec);if(ec)return false;
    fs::last_write_time(temp,time,ec);if(ec)return false;
    // The host namespace, as for every record of this module (the copy was
    // written through it); a name in Windows' long spelling stays valid.
    fs::rename(temp,to,ec);
    if(ec) {fs::remove(temp,ec);return false;}
    return true;
}

std::expected<std::optional<Attempt>,std::string> for_slot(const fs::path& generation,const fs::path& slot) {
    auto pointer=read(suffix(slot,".transaction"),"mcpp-attempt-pointer-v1");
    if(!pointer)return std::unexpected(pointer.error());
    if(!*pointer)return std::optional<Attempt>{};
    if((**pointer).size()!=1)return std::unexpected("invalid compiler transaction pointer");
    const auto directory=named((**pointer)[0]);
    if(directory.parent_path()!=generation/"attempts")return std::unexpected("compiler transaction belongs to another generation");
    auto attempt=Attempt::load(directory);if(!attempt)return std::unexpected(attempt.error());
    return std::optional<Attempt>{std::move(*attempt)};
}

std::expected<void,std::string> validate(const Attempt& attempt) {
    struct Shape {const char* file;const char* tag;std::size_t fields;};
    std::set<std::string_view> present;
    for(const auto& shape:std::array{
        Shape{"baseline","mcpp-baseline-v1",2}, Shape{"unit","mcpp-unit-v1",4},
        Shape{"controller","mcpp-controller-v1",3},
        Shape{"reservation","mcpp-reservation-pointer-v1",1}, Shape{"admitted","mcpp-admitted-v1",0},
        Shape{"published","mcpp-publication-v1",0}, Shape{"retired","mcpp-retired-v1",3},
        Shape{"result","mcpp-result-v1",1}, Shape{"relocated","mcpp-relocated-v1",1}}) {
        auto record=read(attempt.directory/shape.file,shape.tag);
        if(!record)return std::unexpected(record.error());
        if(!*record)continue;
        const auto& fields=**record;
        if(fields.size()!=shape.fields)return std::unexpected("invalid compiler transaction record fields");
        const std::string_view file=shape.file;present.insert(file);
        bool valid=true;
        if(file=="retired")valid=decimal<int>(fields[0])&&output_stamp(fields[1],fields[2]);
        else if(file=="result")valid=decimal<int>(fields[0]);
        else if(file=="controller")valid=decimal<std::uint64_t>(fields[0])&&fields[0]!="0"
            &&decimal<std::uint64_t>(fields[1])&&fields[1]!="0"&&named(fields[2]).is_absolute();
        else if(file=="unit")valid=!fields[0].empty()&&decimal<std::uint64_t>(fields[1])&&fields[1]!="0"
            &&decimal<std::uint64_t>(fields[2])&&fields[2]!="0"&&named(fields[3]).is_absolute();
        else if(file=="baseline")valid=fields[0]==spelling(attempt.bmi)&&digest(fields[1]);
        else if(file=="reservation"||file=="relocated")valid=named(fields[0]).is_absolute();
        if(!valid)return std::unexpected("invalid compiler transaction record value");
    }
    const auto has=[&](std::string_view file){return present.contains(file);};
    if((has("admitted")&&(!has("unit")||!has("controller")||!has("reservation")))
        ||((has("published")||has("retired"))&&!has("admitted"))
        ||(has("result")&&(!attempt.ordinary||!has("retired"))))
        return std::unexpected("inconsistent compiler transaction stages");
    return {};
}

std::expected<bool,std::string> certified_quiet(const Attempt& attempt) {
    if(auto valid=validate(attempt);!valid)return std::unexpected(valid.error());
    auto retired=read(attempt.directory/"retired","mcpp-retired-v1");
    if(!retired)return std::unexpected(retired.error());
    if(*retired && (**retired).size()!=3)return std::unexpected("invalid compiler retirement certificate");
    if(*retired)return true;
    auto admitted=read(attempt.directory/"admitted","mcpp-admitted-v1");
    if(!admitted)return std::unexpected(admitted.error());
    if(*admitted && !(**admitted).empty())return std::unexpected("invalid compiler admission record");
    return !*admitted; // publication/ACK precede admission; no compiler otherwise
}

std::expected<Observation,std::string> observed(const Attempt& attempt,ObserverMap* held) {
    const auto quiet=certified_quiet(attempt);if(!quiet)return std::unexpected(quiet.error());
    if(*quiet)return Observation::empty;
    auto unit=read(attempt.directory/"unit","mcpp-unit-v1");if(!unit)return std::unexpected(unit.error());
    if(!*unit||(**unit).size()!=4)return std::unexpected("missing admitted compiler unit reference");
    auto answer=[](const os::result<os::process::unit_state>& value) {
        if(!value)return Observation::unknown;
        return *value==os::process::unit_state::empty ? Observation::empty
             : *value==os::process::unit_state::occupied ? Observation::occupied : Observation::unknown;
    };
    const auto key=spelling(attempt.directory);
    if(held)if(const auto found=held->find(key);found!=held->end())return answer(found->second.observe());
    auto observer=os::process::unit_observer::open((**unit)[0]);
    if(!observer)return observer.error().code==os::errc::not_supported ? Observation::unobservable
                                                                       : Observation::unknown;
    return answer(observer->observe());
}

// What a slot's reservation says of the compiler that had the slot last; the caller holds the slot's lock.
//
// ONE THAT NAMES NOTHING HOLDS NOTHING. A record is replaced whole, so an incomplete one is what the end of the machine
// left, and no compiler outlives that; an attempt that is gone went with its generation, retired under the owner's lock
// once its helpers had ended. Taken for errors, both refused every later build of the configuration, `mcpp clean` or
// not, since the slots are beside target/ (2026-12-23).
std::expected<bool,std::string> reservation_available(const fs::path& reservation) {
    auto previous=read(reservation,"mcpp-reservation-v1");
    if(!previous) {
        if(previous.error()==kRecordUnreadable)return std::unexpected(previous.error());
        return true;
    }
    if(!*previous||(**previous).size()!=1)return true;
    // The attempt's own record is read by the same rule: absent, or incomplete, it names no compiler that runs.
    if(const auto prepared=read(named((**previous)[0])/"prepared","mcpp-attempt-v1");
        prepared ? !*prepared : prepared.error()!=kRecordUnreadable)return true;
    auto attempt=Attempt::load(named((**previous)[0]));if(!attempt)return std::unexpected(attempt.error());
    const auto state=observed(*attempt);if(!state)return std::unexpected(state.error());
    return *state==Observation::empty;
}

bool release_reservation(const fs::path& reservation,const fs::path& attempt) {
    auto current=read(reservation,"mcpp-reservation-v1");
    if(!current&&current.error()==kRecordUnreadable)return false;
    if(current&&!*current)return true;
    if(current&&(**current).size()==1&&(**current)[0]!=spelling(attempt))return true; // a later, separately locked slot
    std::error_code ec;fs::remove(reservation,ec);return !ec;
}

Controller controller_state(const Attempt& attempt) {
    auto controller=read(attempt.directory/"controller","mcpp-controller-v1");
    if(!controller)return Controller::unknown;
    if(!*controller)return Controller::running; // the existing startup bound applies
    if((**controller).size()!=3)return Controller::ended;
    os::process::program who{};const auto& fields=**controller;
    const auto id=std::from_chars(fields[0].data(),fields[0].data()+fields[0].size(),who.id);
    const auto birth=std::from_chars(fields[1].data(),fields[1].data()+fields[1].size(),who.started_ns);
    const bool valid=id.ec==std::errc{}&&id.ptr==fields[0].data()+fields[0].size()
        &&birth.ec==std::errc{}&&birth.ptr==fields[1].data()+fields[1].size()&&who.id&&who.started_ns;
    if(!valid)return Controller::ended;
    return os::process::alive(who) ? Controller::running : Controller::ended;
}

std::string_view describe(Controller c) {
    return c==Controller::running ? "running" : c==Controller::ended ? "ended" : "unknown";
}

std::expected<std::string,std::string> receive(os::ipc::connection& connection,
                                               std::optional<std::chrono::milliseconds> bound) {
    const auto limit=std::chrono::steady_clock::now()+bound.value_or(std::chrono::milliseconds(0));
    auto exact=[&](std::size_t n)->std::expected<std::string,std::string> {
        std::string bytes;
        while(bytes.size()<n) {
            auto left=std::chrono::milliseconds(1000);
            if(bound) {
                left=std::chrono::duration_cast<std::chrono::milliseconds>(limit-std::chrono::steady_clock::now());
                if(left.count()<=0)return std::unexpected("compiler registration acknowledgement timed out");
            }
            auto got=connection.read_for(left,n-bytes.size());
            if(!got)return std::unexpected("compiler registration channel failed: "+got.error().message());
            if(!*got) {
                if(bound)return std::unexpected("compiler registration acknowledgement timed out");
                continue;   // the owner holds the connection and has not answered yet
            }
            if((**got).empty())return std::unexpected("compiler registration channel closed");
            bytes+=**got;
        }
        return bytes;
    };
    auto prefix=exact(8);if(!prefix)return std::unexpected(prefix.error());
    std::size_t size=0;const auto parsed=std::from_chars(prefix->data(),prefix->data()+prefix->size(),size,16);
    if(parsed.ec!=std::errc{}||parsed.ptr!=prefix->data()+prefix->size()||size>65536)return std::unexpected("invalid compiler registration frame");
    return exact(size);
}

bool send(os::ipc::connection& connection,std::string_view bytes) {
    return bool(connection.write(std::format("{:08x}",bytes.size())+std::string(bytes)));
}

std::expected<void,std::string> Attempt::register_unit(os::process::owned_unit& unit,
    const fs::path& actor,const fs::path& reservation) const {
    const auto who=os::process::self();if(!who||!who->id||!who->started_ns)return std::unexpected("cannot identify a compiler controller");
    if(!publish(directory/"unit","mcpp-unit-v1",{unit.reference(),std::to_string(who->id),std::to_string(who->started_ns),spelling(actor)}))
        return std::unexpected("cannot record the compiler unit before admission");
    if(!publish(directory/"reservation","mcpp-reservation-pointer-v1",{spelling(reservation)})
        ||!publish(reservation,"mcpp-reservation-v1",{spelling(directory)}))
        return std::unexpected("cannot reserve compiler capacity before admission");
    const auto generation=directory.parent_path().parent_path();
    auto transport=read(generation/"transport","mcpp-unit-transport-v1");
    if(!transport||!*transport||(**transport).size()!=2)return std::unexpected("missing compiler-run registration channel");
    // THE OWNER ANSWERS ONE REGISTRATION AT A TIME, between its audits of the
    // units it holds, so under load an answer takes as long as the requests
    // before it. The answer is awaited on the connection that carries the
    // request for as long as the owner holds that connection: a live owner
    // answers every request it reads, and a connection it has not yet accepted
    // waits in its queue. A controller that gave up after a fixed wait and sent
    // the request again added a duplicate to that queue with every retry, and a
    // registration failed while its owner was alive and working through them
    // (macOS CI on a two-configuration workspace; Windows CI, the target
    // matrix's x86_64-macos cell: "compiler registration channel closed or
    // timed out" after the startup grace). A closed connection is sent again
    // within the startup grace: the owner closes one whose request it could not
    // read within its own bound, and admits a unit under its attempt's name, so
    // a repeated request admits it once. An owner that has ended accepts no
    // connection, and the controller ends at once, as the next build waits for
    // it. A refusal is final.
    const auto deadline=std::chrono::steady_clock::now()+kStartupGrace;
    for(;;) {
        auto connection=os::ipc::connection::connect(named((**transport)[0]),(**transport)[1]);
        if(!connection||!send(*connection,spelling(directory)))return std::unexpected("cannot register the compiler unit");
        auto ack=receive(*connection,std::nullopt);
        if(ack&&*ack=="ACK")return {};
        // THE OWNER SAYS WHY (§10.3 F): `REFUSED <condition>`. A record it
        // could not yet read is retried within the startup grace, as an
        // unanswered registration is; every other condition is final.
        if(ack) {
            const auto condition=ack->starts_with("REFUSED ") ? ack->substr(8) : std::string("unstated");
            if(condition!="record-unreadable"||std::chrono::steady_clock::now()>=deadline)
                return std::unexpected("compiler-run owner refused unit admission: "+condition
                    +" (state: "+spelling(directory)+")");
            continue;
        }
        if(std::chrono::steady_clock::now()>=deadline)return std::unexpected(ack.error());
    }
}

std::expected<bool,std::string> recover(const Attempt& attempt,ObserverMap* held,
                                        Recovery* met,bool abandonUnobservable) {
    const auto relocation=attempt.relocation();if(!relocation)return std::unexpected(relocation.error());
    if(*relocation) {
        if(auto valid=validate(attempt);!valid)return std::unexpected(valid.error());
    } else {
        const auto state=observed(attempt,held);if(!state)return std::unexpected(state.error());
        if(*state==Observation::unobservable&&abandonUnobservable) {if(met)++met->unobservable;}
        else if(*state!=Observation::empty) {
            if(met)++(*state==Observation::occupied ? met->occupied : met->unknown);
            return false;
        }
    }
    auto retired=read(attempt.directory/"retired","mcpp-retired-v1");
    auto result=attempt.ordinary ? read(attempt.directory/"result","mcpp-result-v1") : Record{std::optional<Fields>{}};
    auto published=read(attempt.directory/"published","mcpp-publication-v1");
    auto admitted=read(attempt.directory/"admitted","mcpp-admitted-v1");
    if(!retired||!result||!published||!admitted)return std::unexpected("cannot validate compiler transaction completion");
    if(*published&&!(**published).empty())return std::unexpected("invalid BMI publication certificate");
    if(*published&&!*admitted)return std::unexpected("BMI publication without registered compiler admission");
    bool committed=false;
    if(*retired) {
        if((**retired).size()!=3)return std::unexpected("invalid compiler retirement certificate");
        const auto& status=(**retired)[0];int rc=0;
        const auto parsed=std::from_chars(status.data(),status.data()+status.size(),rc);
        if(parsed.ec!=std::errc{}||parsed.ptr!=status.data()+status.size())return std::unexpected("invalid retired compiler status");
        if(attempt.ordinary) {
            if(*result&&((**result).size()!=1||(**result)[0]!=status))return std::unexpected("compiler result does not match retirement");
            committed=rc==0&&result->has_value();
        } else {
            std::ifstream completed(suffix(attempt.slot,".rc"));int value=0;std::string extra;
            committed=rc==0&&bool(completed>>value)&&!(completed>>extra)&&value==rc;
        }
        const auto output=identity(attempt.object);
        committed=committed&&output&&(*output)[0]==(**retired)[1]&&(*output)[1]==(**retired)[2];
        if(!attempt.bmi.empty()) {
            const auto bmi=identity(attempt.bmi);
            const bool changed=bmi&&(!attempt.before_present||(*bmi)[0]!=attempt.before_size||(*bmi)[1]!=attempt.before_time);
            committed=committed&&bmi&&(published->has_value()||changed);
        }
    }
    std::error_code ec;
    if(!committed&&*relocation) {
        // What it published before its compile failed or was cut is withdrawn,
        // so that its edges run again, as an in-place attempt's outputs are.
        if(*published&&!attempt.bmi.empty()) {fs::remove(attempt.bmi,ec);if(ec)return std::unexpected("cannot invalidate an abandoned BMI");}
        if(*admitted)for(const auto& path:{attempt.object,attempt.dep})if(!path.empty()) {
            fs::remove(path,ec);if(ec)return std::unexpected("cannot invalidate an abandoned compiler output");
        }
        if(!attempt.slot.empty())for(std::string_view tail:{".rc",".rc.tmp"}) {
            fs::remove(suffix(attempt.slot,tail),ec);if(ec)return std::unexpected("cannot invalidate an abandoned compiler status");
        }
    } else if(!committed) {
        const auto baseline=attempt.baseline();if(!baseline)return std::unexpected(baseline.error());
        if(*baseline) {
            if(*published) {
                // An early BMI edge may already be in Ninja's log. Make it
                // absent to force retry, while retaining a certified baseline
                // for that retry's own failure/semantic-equivalence handling.
                auto certificate=read(attempt.directory/"baseline","mcpp-baseline-v1");
                if(!certificate||!*certificate)return std::unexpected("lost compiler baseline certificate");
                if(!copy_atomic(attempt.backup(),suffix(attempt.bmi,".bak"))
                    ||!publish(suffix(attempt.bmi,".bak.cert"),"mcpp-carried-baseline-v1",{spelling(attempt.bmi),(**certificate)[1]}))
                    return std::unexpected("cannot retain the compiler baseline before invalidation");
                fs::remove(attempt.bmi,ec);if(ec)return std::unexpected("cannot invalidate an abandoned BMI");
            } else if(!copy_atomic(attempt.backup(),attempt.bmi))return std::unexpected("cannot restore the previous verified BMI");
        } else if(attempt.before_present) {
            // No certified copy can precede admission when a previous BMI
            // existed. Before admission, the original is still the baseline.
            if(*admitted)return std::unexpected("an admitted compiler has no certified previous BMI");
            const auto old=identity(attempt.bmi);
            if(!old||(*old)[0]!=attempt.before_size||(*old)[1]!=attempt.before_time
                ||mcpp::toolchain::hash_file(attempt.bmi)!=attempt.before_hash)
                return std::unexpected("the unmodified compiler baseline cannot be verified");
        } else if(!attempt.bmi.empty()) {fs::remove(attempt.bmi,ec);if(ec)return std::unexpected("cannot invalidate an abandoned BMI");}
        if(*admitted)for(const auto& path:{attempt.object,attempt.dep})if(!path.empty()) {
            fs::remove(path,ec);if(ec)return std::unexpected("cannot invalidate an abandoned compiler output");
        }
        if(!attempt.slot.empty())for(std::string_view tail:{".rc",".rc.tmp"}) {
            fs::remove(suffix(attempt.slot,tail),ec);if(ec)return std::unexpected("cannot invalidate an abandoned compiler status");
        }
    } else if(!attempt.bmi.empty()) {
        const auto object=identity(attempt.object),bmi=identity(attempt.bmi);
        if(!object||!bmi||!publish(suffix(attempt.slot,".completed"),kCompleted,{
            spelling(attempt.bmi),spelling(attempt.object),(*object)[0],(*object)[1],(*bmi)[0],(*bmi)[1]}))
            return std::unexpected("cannot retain the verified compiler cache result");
        // Carried baselines are obsolete only after a verified successful
        // result. Normal completion keeps every actual output untouched.
        fs::remove(suffix(attempt.bmi,".bak.cert"),ec);if(ec)return std::unexpected("cannot retire the carried baseline certificate");
        fs::remove(suffix(attempt.bmi,".bak"),ec);if(ec)return std::unexpected("cannot retire the carried baseline");
    }
    // A compiler still running may hold a file of it, which the system does
    // not let go: what remains goes with the build directory's next sweep.
    if(*relocation)fs::remove_all(**relocation,ec);
    auto reservation=read(attempt.directory/"reservation","mcpp-reservation-pointer-v1");
    if(!reservation)return std::unexpected(reservation.error());
    if(*reservation) {
        if((**reservation).size()!=1||!release_reservation(named((**reservation)[0]),attempt.directory))
            return std::unexpected("cannot retire the compiler reservation");
    }
    return true;
}

std::expected<std::optional<int>,std::string> cached_result(const fs::path& slot,const fs::path& requested_object) {
    auto completed=read(suffix(slot,".completed"),kCompleted);
    if(!completed&&earlier_certificate(suffix(slot,".completed"))) {
        // An earlier engine's certificate authorizes nothing (kCompleted): it is invalidated as a
        // changed BMI is, its BMI and the slot's status removed, and the edges run again.
        auto earlier=read(suffix(slot,".completed"),kCompletedEarlier);
        auto object=output_identity(requested_object);
        if(!earlier||!*earlier||(**earlier).size()!=6||!object||(**earlier)[1]!=spelling(*object)
            ||!named((**earlier)[0]).is_absolute())
            return std::unexpected("invalid completed compiler output identity");
        std::error_code ec;
        for(const auto& path:{named((**earlier)[0]),suffix(slot,".rc"),suffix(slot,".completed")}) {
            fs::remove(path,ec);if(ec)return std::unexpected("cannot invalidate an earlier compiler completion certificate");
        }
        return std::optional<int>{1};
    }
    if(!completed)return std::unexpected(completed.error());
    if(!*completed)return std::optional<int>{};
    const auto& v=**completed;
    auto object=output_identity(requested_object);
    if(v.size()!=6||!object||v[1]!=spelling(*object)||!named(v[0]).is_absolute())
        return std::unexpected("invalid completed compiler output identity");
    const auto current=identity(*object);
    if(current&&certified(*current,v[2],v[3]))return std::optional<int>{0};
    const auto bmi=named(v[0]);const auto current_bmi=identity(bmi);
    if(current_bmi) {
        // Admission has settled what an earlier build left: this one changed while the build ran.
        if(!certified(*current_bmi,v[4],v[5]))return std::unexpected(std::format(
            "{} changed during the build, and not by its compiler; run the build again",v[0]));
        if(!copy_atomic(bmi,suffix(bmi,".bak"))
            ||!publish(suffix(bmi,".bak.cert"),"mcpp-carried-baseline-v1",{spelling(bmi),mcpp::toolchain::hash_file(bmi)}))
            return std::unexpected("cannot retain the cached BMI before retry");
    }
    std::error_code ec;
    for(const auto& path:{bmi,suffix(slot,".rc"),suffix(slot,".completed")}) {
        fs::remove(path,ec);if(ec)return std::unexpected("cannot invalidate a missing cached compiler output");
    }
    return std::optional<int>{1};
}

std::expected<Recovery,std::string> recover_generation(const fs::path& generation,ObserverMap* held,
                                                      bool abandonUnobservable) {
    const auto limit=std::chrono::steady_clock::now()+std::chrono::seconds(5);
    for(;;) {
        bool pending=false;std::error_code ec;
        Recovery met;
        const auto directory=generation/"attempts";
        if(!fs::exists(directory,ec))return ec ? std::unexpected("cannot inspect compiler transactions") : std::expected<Recovery,std::string>{met};
        fs::directory_iterator entries(directory,ec);if(ec)return std::unexpected("cannot enumerate compiler transactions");
        for(const auto& entry:entries) {
            auto prepared=read(entry.path()/"prepared","mcpp-attempt-v1");
            if(!prepared)return std::unexpected(prepared.error());
            if(!*prepared) {
                // Preparation's atomic record precedes every modification.
                // An empty, unreferenced staging directory has no outputs. An
                // attempt with a unit and no preparation is therefore what a
                // removal cut short left of a generation recovered before it
                // (a build ended by a signal while it retired one, up to
                // 2026.11.22.1): nothing of it is pending, and it goes. It was
                // refused, and every later build of the configuration with it.
                if(fs::exists(entry.path()/"unit",ec)||fs::exists(entry.path()/"admitted",ec)) {
                    fs::remove_all(entry.path(),ec);
                    if(ec)return std::unexpected("cannot remove the remainder of a retired compiler transaction");
                }
                continue;
            }
            auto attempt=Attempt::load(entry.path());if(!attempt)return std::unexpected(attempt.error());
            const auto done=recover(*attempt,held,&met,abandonUnobservable);if(!done)return std::unexpected(done.error());
            if(!*done)pending=true;
        }
        if(!pending)return met;
        // THE REFUSAL NAMES THE STATE AND THE WAY OUT (§10.3 E).
        if(std::chrono::steady_clock::now()>=limit)return std::unexpected(std::format(
            "{} compiler unit{} of an interrupted build of this configuration may still be running "
            "({} occupied, {} unknown) [compiler-run-occupied]\n"
            "       state: {}\n"
            "       When no compiler of this configuration is running: mcpp clean, then build again.",
            met.pending(),met.pending()==1?"":"s",met.occupied,met.unknown,spelling(generation)));
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

} // namespace mcpp::build::schedule::transaction

namespace mcpp::build::schedule::transaction {

bool replace_record(const fs::path& path,std::string_view bytes,std::string* diagnostic) {
    // No process may observe a partial record. This protects process loss,
    // not power loss; do not change the OS library's durable write_atomic.
    static const auto who=os::process::self();
    static std::atomic<unsigned long long> sequence{0};
    auto fail=[&](std::string_view stage) {
        if(diagnostic)*diagnostic=stage;
        return false;
    };
    if(!who||!who->id||!who->started_ns)return fail("identify writer");
    // The record can fit MAX_PATH while the writer-specific temporary exceeds it.
    // Apply the host opening policy to both complete names, only at the I/O boundary.
    const auto target=mcpp::libs::path_identity::opened(path);
    const auto temporary=mcpp::libs::path_identity::opened(path.parent_path()/named(
        std::format(".mcpp-record-{}-{}-{}",who->id,who->started_ns,sequence++)));
    std::ofstream output(temporary,std::ios::binary|std::ios::out|std::ios::noreplace);
    if(!output)return fail("open temporary"); // Never remove a name this invocation did not create.
    output.write(bytes.data(),static_cast<std::streamsize>(bytes.size()));
    output.flush();
    const bool written=bool(output);
    output.close();
    const bool closed=bool(output);
    if(written&&closed) {
        // The temporary was created through std::filesystem's host namespace.
        // Publish it through the same namespace, in this same directory.
        // The detached controller's OpenKal lookup rejected this exact file
        // on Windows even though the host filesystem could rename it.
        std::error_code renamed;
        fs::rename(temporary,target,renamed);
        if(!renamed)return true;
        if(diagnostic) {
            std::error_code sourceError, targetError;
            const auto source=fs::symlink_status(temporary,sourceError);
            const auto destination=fs::symlink_status(target,targetError);
            *diagnostic=std::format("rename temporary (system {} {}; source regular {} ec {}; target exists {} ec {})",
                renamed.value(),renamed.category().name(),
                fs::is_regular_file(source),sourceError.value(),fs::exists(destination),targetError.value());
        }
    } else if(!written) {
        fail("write/flush temporary");
    } else {
        fail("close temporary");
    }
    std::error_code ec;fs::remove(temporary,ec);return false;
}
bool publish(const fs::path& path,std::string_view tag,const Fields& fields) {
    mcpp::home::contention_point();
    return replace_record(path,pack(tag,fields));
}
namespace {
std::expected<void,std::string> admit_completed(const fs::path& certificate,
                                               const fs::path& output_directory) {
    const auto name=spelling(certificate);
    const auto slot=named(std::string_view(name).substr(0,name.size()-std::string_view(".completed").size()));
    // A certificate that authorizes nothing here: the slot's records go and the object is compiled
    // again; nothing it names is touched.
    const auto drop_slot=[&] {
        std::error_code rec;
        const auto prefix=spelling(slot.filename())+".";
        std::vector<fs::path> records;
        for(const auto& e:fs::directory_iterator(slot.parent_path(),rec))
            if(spelling(e.path().filename()).starts_with(prefix))records.push_back(e.path());
        for(const auto& r:records){std::error_code one;fs::remove(r,one);}
    };
    auto record=read(certificate,kCompleted);
    const bool earlier=!record&&earlier_certificate(certificate);
    if(earlier)record=read(certificate,kCompletedEarlier);
    if(!record||!*record)return std::unexpected("cannot read a cached compiler completion certificate");
    const auto& v=**record;
    if(v.size()!=6||!decimal<std::uintmax_t>(v[2])||!decimal<long long>(v[3])
        ||!decimal<std::uintmax_t>(v[4])||!decimal<long long>(v[5]))
        return std::unexpected("invalid cached compiler completion fields");
    const auto object=named(std::string_view(name).substr(0,name.size()-std::string_view(".sched.completed").size()));
    // A certificate of another directory's object: the directory was taken over, moved or restored
    // elsewhere.
    if(named(v[1])!=object) {drop_slot();return {};}
    const auto bmi=named(v[0]);const auto cache=output_directory/"gcm.cache";
    const auto relative=bmi.lexically_relative(cache);
    if(!bmi.is_absolute()||bmi!=bmi.lexically_normal()||relative.empty()||relative.is_absolute()
        ||*relative.begin()==".."||relative==".")
        return std::unexpected("cached compiler certificate names a BMI outside this configuration");
    std::error_code ec;
    if(earlier) {
        // AN EARLIER ENGINE'S CERTIFICATE of this configuration's object and BMI states times this
        // engine does not read (kCompleted): both go with the slot's records, and ninja runs the
        // BMI edge and the object edge again. An object left without its certificate would be
        // refused when its edge ran ("no verified completed compiler state").
        for(const auto& path:{object,bmi}) {
            fs::remove(path,ec);if(ec)return std::unexpected("cannot retire an earlier compiler output");
        }
        drop_slot();
        return {};
    }
    const bool present=fs::exists(object,ec);
    if(ec)return std::unexpected("cannot inspect a cached compiler object");
    const auto object_now=identity(object),bmi_now=identity(bmi);
    const bool changed=(object_now&&!certified(*object_now,v[2],v[3]))||(bmi_now&&!certified(*bmi_now,v[4],v[5]));
    if(present&&!changed)return {};
    // Parent identity was fixed by the original attempt. A newly redirected
    // cache directory cannot authorize touching a different BMI or baseline.
    const auto current=output_identity(bmi);
    if(!current||*current!=bmi)return std::unexpected("cached compiler BMI directory identity changed");
    const auto state=fs::symlink_status(bmi,ec);
    if(ec&&ec!=std::errc::no_such_file_or_directory)
        return std::unexpected("cannot inspect the cached compiler BMI");
    if(state.type()!=fs::file_type::not_found&&!fs::is_regular_file(state))
        return std::unexpected("cached compiler BMI is not a regular output");
    if(changed) {
        // NOT WHAT THE COMPILER LEFT: a build directory that was copied, restored or edited. The
        // certificate authorizes nothing, so the unit is compiled again. Every build was refused
        // instead ("cached BMI identity changed outside its completed attempt"), from the first one
        // that needed the unit's object, until the directory was cleaned.
        for(const auto& path:{object,bmi}) {
            fs::remove(path,ec);if(ec)return std::unexpected("cannot retire a changed compiler output");
        }
        drop_slot();
        return {};
    }
    // Reuse the same certified-baseline invalidation as an exceptional join.
    // Ninja has not evaluated this BMI edge yet, so it can rebuild normally.
    auto invalidated=cached_result(slot,object);
    if(!invalidated)return std::unexpected(invalidated.error());
    if(!*invalidated||**invalidated!=1)return std::unexpected("cached compiler completion changed during admission");
    return {};
}
}

std::expected<void,std::string> admit_cached_outputs(const fs::path& output_directory) {
    const auto objects=output_directory/"obj";
    std::error_code ec;const auto root=fs::symlink_status(objects,ec);
    if(root.type()==fs::file_type::not_found)return {};
    if(ec||!fs::is_directory(root))return std::unexpected("cannot inspect the compiler object directory");
    fs::recursive_directory_iterator entries(objects,fs::directory_options::none,ec),end;
    std::vector<fs::path> certificates;
    if(ec)return std::unexpected("cannot enumerate cached compiler outputs");
    for(;entries!=end;entries.increment(ec)) {
        if(ec)return std::unexpected("cannot enumerate cached compiler outputs");
        const auto path=entries->path();
        const bool certificate=spelling(path.filename()).ends_with(".sched.completed");
        const auto state=entries->symlink_status(ec);
        // The compilers of a killed build end after it and remove their temporary files while the
        // next build enumerates: a file that has gone since it was listed holds no state.
        if(state.type()==fs::file_type::not_found){ec.clear();continue;}
        if(ec)return std::unexpected("cannot inspect cached compiler state");
        if(fs::is_symlink(state)) {
            if(certificate||entries->is_directory(ec))
                return std::unexpected("symlinked cached compiler state cannot authorize recovery");
            ec.clear();continue;
        }
        if(!certificate)continue;
        if(!fs::is_regular_file(state))return std::unexpected("cached compiler certificate is not a regular file");
        certificates.push_back(path);
    }
    if(ec)return std::unexpected("cannot enumerate cached compiler outputs");
    // Invalidation removes its certificate. Finish enumeration first so those
    // removals cannot change which other cached objects this admission checks.
    for(const auto& path:certificates) {
        // A unit another plan holds is being compiled now (design 2026-11-27
        // §3.7.1): what it leaves is that plan's to settle, not an interrupted
        // build's.
        const auto name=spelling(path.filename());
        const auto object=name.substr(0,name.size()-std::string_view(".sched.completed").size());
        std::optional<mcpp::home::FileLock> idle;
        if(fs::exists(path.parent_path()/(object+".mcpp-unit.lock"),ec)) {
            idle=mcpp::home::FileLock::try_acquire(path.parent_path(),object+".mcpp-unit.lock");
            if(!idle)continue;
        }
        if(auto admitted=admit_completed(path,output_directory);!admitted)return admitted;
    }
    return {};
}
} // namespace mcpp::build::schedule::transaction
