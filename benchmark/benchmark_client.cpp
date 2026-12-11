// One nonblocking poll dispatcher, persistent sockets, one outstanding request per peer.
#include "benchmark_config.hpp"
#include "benchmark_metrics.hpp"
#include "message_handler.hpp"
#include "protocol.hpp"
#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <random>
#include <stdexcept>
#include <string_view>
#include <vector>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace {
using Clock = std::chrono::steady_clock;
using Time = Clock::time_point;
using namespace std::chrono;
using Bytes = std::vector<std::uint8_t>;
struct Fixture { Bytes request, expected; unsigned type; };
using Fixtures = std::array<std::vector<Fixture>, 4>;
const std::array<rnp::MessageType,4> types = {rnp::MessageType::PING, rnp::MessageType::ECHO,
    rnp::MessageType::UPPERCASE, rnp::MessageType::BENCH_CPU};

Fixtures fixtures(const bench::Config& c)
{
    Fixtures result;
    std::mt19937_64 rng(c.seed);
    for (unsigned t=0; t<types.size(); ++t)
    {
        if (c.type!="mixed" && c.type!=std::array<const char*,4>{"ping","echo","uppercase","cpu"}[t])
            continue;
        for (unsigned i=0; i<32; ++i)
        {
            Bytes payload(t==0 ? 0 : c.payload);
            for (auto& b:payload) b=static_cast<std::uint8_t>(rng());
            auto expected = payload;
            auto kind=types[t];
            Bytes response;
            if (t==0) response=rnp::encode(rnp::MessageType::PONG,{});
            if (t==1) response=rnp::encode(kind, expected);
            if (t==2) {
                for (auto& b:expected) if (b>='a' && b<='z') b-=32;
                response=rnp::encode(kind,expected);
            }
            if (t==3) {
                // Precompute expensive digest before starting the measurement.
                rnp::Message msg{{rnp::MAGIC,rnp::VERSION,kind,static_cast<std::uint32_t>(payload.size())},payload};
                response=rnp::handle_request(msg,c.cpu_rounds);
            }
            result[t].push_back({rnp::encode(kind,payload,t==3),std::move(response),t});
        }
    }
    return result;
}
struct Peer {
    enum class State { Dead, Connecting, Idle, Sending, Receiving };
    int fd=-1;
    State state=State::Dead;
    Time start{}, deadline{};
    const Fixture* fixture=nullptr;
    std::size_t sent=0, received=0;
    std::uint64_t sequence=0;
    Peer()=default;
    Peer(const Peer&)=delete;
    Peer& operator=(const Peer&)=delete;
    ~Peer(){ close_peer(); }
    void close_peer() {
        if(fd>=0) close(fd);
        fd=-1; state=State::Dead;
    }
};
bool waiting(Peer::State s) { return s==Peer::State::Sending || s==Peer::State::Receiving; }

void failure(Peer& p, bench::Metrics& m, bool timeout)
{
    if (waiting(p.state))
    {
        if (timeout) { ++m.timed_out; ++m.timeouts_by_type[p.fixture->type]; }
        else { ++m.failed; ++m.failures_by_type[p.fixture->type]; }
    }
    else if (p.state==Peer::State::Connecting) ++m.connection_failures;
    p.close_peer();
}

double monotonic_seconds()
{
    timespec ts{};
    if(clock_gettime(CLOCK_MONOTONIC,&ts)) throw std::runtime_error("clock_gettime");
    return ts.tv_sec + ts.tv_nsec/1e9;
}

void poll_checked(std::vector<pollfd>& fds, int timeout)
{
    int code = poll(fds.data(), fds.size(), timeout);
    if (code<0) {
        if (errno!=EINTR) throw std::runtime_error("poll failed");
        for (auto& fd:fds) fd.revents=0;
    }
}

bench::Metrics run_phase(const bench::Config& c, const Fixtures& data, const addrinfo& addr,
                         unsigned seconds, std::uint64_t requests)
{
    bench::Metrics m;
    std::vector<Peer> peers(c.connections);
    std::vector<pollfd> fds(c.connections);
    const auto timeout=milliseconds(c.timeout_ms);
    auto connect_deadline=Clock::now()+timeout;
    for (auto& p:peers)
    {
        p.fd=socket(addr.ai_family,addr.ai_socktype,addr.ai_protocol);
        if (p.fd<0 || fcntl(p.fd,F_SETFL,O_NONBLOCK)<0)
            { ++m.connection_failures; p.close_peer(); continue; }
        int rc=connect(p.fd,addr.ai_addr,addr.ai_addrlen);
        if (rc==0) { p.state=Peer::State::Idle; ++m.connected; }
        else if(errno==EINPROGRESS || errno==EINTR) p.state=Peer::State::Connecting;
        else { ++m.connection_failures; p.close_peer(); }
    }
    while(true)
    {
        bool pending=false;
        for(std::size_t i=0;i<peers.size();++i)
        {
            auto& p=peers[i];
            bool connecting=p.state==Peer::State::Connecting;
            pending |= connecting;
            fds[i]={connecting?p.fd:-1,POLLOUT,0};
        }
        if(!pending) break;
        if(Clock::now()>=connect_deadline) {
            for(auto& p:peers) if(p.state==Peer::State::Connecting) failure(p,m,true);
            break;
        }
        poll_checked(fds,10);
        for(std::size_t i=0;i<peers.size();++i)
        {
            auto& p=peers[i];
            if(p.state!=Peer::State::Connecting || !fds[i].revents) continue;
            int error=0; socklen_t size=sizeof(error);
            if(getsockopt(p.fd,SOL_SOCKET,SO_ERROR,&error,&size)!=0 || error)
                failure(p,m,false);
            else { p.state=Peer::State::Idle; ++m.connected; }
        }
    }
    m.start_monotonic_s=monotonic_seconds();
    const auto start=Clock::now();
    const auto end=seconds ? start+std::chrono::seconds(seconds) : Time::max();
    std::uint64_t ticket=0;
    while(true)
    {
        bool pending=false;
        auto now=Clock::now();
        auto nearest=end;
        for(std::size_t i=0;i<peers.size();++i)
        {
            auto& p=peers[i];
            if(waiting(p.state) && now>=p.deadline) failure(p,m,true);
            if(p.state==Peer::State::Idle && Clock::now()<end && (!requests || m.attempted<requests))
            {
                // Mixed: half PING, half CPU. Rotate seeded fixtures without CPU validation in hot path.
                std::uint64_t index=ticket++;
                unsigned t=c.type=="mixed" ? (index%2 ? 3 : 0) :
                    (c.type=="ping"?0:c.type=="echo"?1:c.type=="uppercase"?2:3);
                p.fixture=&data[t][(p.sequence++ + i*17 + c.seed)%data[t].size()];
                p.start=Clock::now(); p.deadline=p.start+timeout;
                p.sent=p.received=0; p.state=Peer::State::Sending;
                ++m.attempted; ++m.attempts_by_type[t];
            }
            bool active=waiting(p.state);
            pending |= active;
            fds[i]={active?p.fd:-1, static_cast<short>(p.state==Peer::State::Sending?POLLOUT:POLLIN),0};
            if(active) nearest=std::min(nearest,p.deadline);
        }
        if(!pending) break;
        // Continue draining issued requests after the issue deadline.
        if(nearest<=now) nearest=now+milliseconds(1);
        auto wait_ms=std::clamp<long long>(duration_cast<milliseconds>(nearest-now).count(),1,10);
        poll_checked(fds,static_cast<int>(wait_ms));
        for(std::size_t i=0;i<peers.size();++i)
        {
            auto& p=peers[i];
            auto event=fds[i].revents;
            if(!event || !waiting(p.state)) continue;
            if(Clock::now()>=p.deadline) { failure(p,m,true); continue; }
            if((event&POLLNVAL) || ((event&POLLERR) &&
               !(p.state==Peer::State::Receiving && (event&POLLIN))))
                { failure(p,m,false); continue; }
            if(p.state==Peer::State::Sending && (event&POLLOUT))
            {
                const auto& request=p.fixture->request;
                auto n=send(p.fd,request.data()+p.sent,request.size()-p.sent,0);
                if(n>0) {
                    p.sent+=n; m.sent_bytes+=n;
                    if(p.sent==request.size()) p.state=Peer::State::Receiving;
                } else if(n==0 || (errno!=EAGAIN && errno!=EWOULDBLOCK && errno!=EINTR))
                    failure(p,m,false);
            }
            if(p.state==Peer::State::Receiving && (event&(POLLIN|POLLHUP)))
            {
                const auto& expected=p.fixture->expected;
                std::array<std::uint8_t,8192> buf;
                auto n=recv(p.fd,buf.data(),buf.size(),0);
                if(n>0)
                {
                    m.received_bytes+=n;
                    if(static_cast<std::size_t>(n)>expected.size()-p.received ||
                       !std::equal(buf.data(),buf.data()+n,expected.data()+p.received))
                        { ++m.invalid_responses; failure(p,m,false); continue; }
                    p.received+=n;
                    if(p.received==expected.size())
                    {
                        auto elapsed=duration_cast<nanoseconds>(Clock::now()-p.start).count();
                        ++m.successful;
                        m.latency.add(elapsed); m.by_type[p.fixture->type].add(elapsed);
                        p.state=Peer::State::Idle;
                        // Keep successful sockets open until phase ends; reconnecting would hide blocking limits.
                    }
                }
                else if(n==0 || (errno!=EAGAIN && errno!=EWOULDBLOCK && errno!=EINTR))
                    failure(p,m,false);
            }
            if(waiting(p.state) && (event&POLLERR)) failure(p,m,false);
            else if(p.state==Peer::State::Sending && (event&POLLHUP)) failure(p,m,false);
        }
    }
    m.seconds=duration<double>(Clock::now()-start).count();
    m.end_monotonic_s=monotonic_seconds();
    return m;
}
}

int main(int argc,char** argv)
{
    try {
        if(argc==2 && std::string_view(argv[1])=="--help") { bench::usage(); return 0; }
        const auto c=bench::parse(argc,argv);
        std::signal(SIGPIPE,SIG_IGN);
        addrinfo hints{}; hints.ai_family=AF_INET; hints.ai_socktype=SOCK_STREAM;
        addrinfo* raw=nullptr;
        int rc=getaddrinfo(c.host.c_str(),std::to_string(c.port).c_str(),&hints,&raw);
        if(rc) throw std::runtime_error(gai_strerror(rc));
        std::unique_ptr<addrinfo,decltype(&freeaddrinfo)> address(raw,freeaddrinfo);
        const auto data=fixtures(c);
        bench::Metrics warm;
        if(c.warmup) warm=run_phase(c,data,*address,c.warmup,0);
        auto actual=run_phase(c,data,*address,c.duration,c.requests);
        bool ok=actual.successful>0 && !actual.failed && !actual.timed_out &&
            !actual.connection_failures && !warm.failed && !warm.timed_out && !warm.connection_failures &&
            (!c.requests || actual.attempted==c.requests) &&
            (!c.duration || actual.seconds>=c.duration);
        std::ofstream file;
        if(c.output!="-") { file.open(c.output); if(!file) throw std::runtime_error("Cannot open output"); }
        std::ostream& out=c.output=="-"?std::cout:file;
        out<<std::setprecision(12)<<"{\"schema_version\":1,\"connections\":"<<c.connections
           <<",\"payload_size\":"<<(c.type=="ping"?0:c.payload)<<",\"type\":\""<<c.type
           <<"\",\"seed\":"<<c.seed<<",\"requested_count\":"<<c.requests
           <<",\"requested_duration_s\":"<<c.duration<<",\"warmup_s\":"<<c.warmup
           <<",\"timeout_ms\":"<<c.timeout_ms<<",\"cpu_rounds\":"<<c.cpu_rounds
           <<",\"exit_status\":"<<(ok?0:2)<<",\"warmup\":";
        warm.json(out); out<<",\"measurement\":"; actual.json(out); out<<"}\n";
        out.flush();
        if(!out) throw std::runtime_error("Writing results failed");
        return ok?0:2;
    } catch(const std::exception& e) {
        std::cerr<<"benchmark_client: "<<e.what()<<'\n'; return 1;
    }
}
