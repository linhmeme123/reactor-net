// ReactorNet entry point; same server path for inline and multi-worker variants.
#include "reactor_server.hpp"
#include "net_utils.hpp"

#include <csignal>
#include <cstdlib>
#include <iostream>
#include <pthread.h>
#include <utility>

namespace {
volatile std::sig_atomic_t g_stop = 0;
void on_signal(int) { g_stop = 1; }
}

int main(int argc, char** argv)
{
    ServerConfig config;
    auto parsed = parse_server_config(argc, argv, config);
    if (parsed != ConfigResult::Ok)
        return parsed == ConfigResult::Help ? EXIT_SUCCESS : EXIT_FAILURE;
    struct sigaction sa{};
    sa.sa_handler = on_signal;
    sigemptyset(&sa.sa_mask);
    if (sigaction(SIGINT, &sa, nullptr) || sigaction(SIGTERM, &sa, nullptr))
    {
        std::cerr << net::errno_message("sigaction") << '\n';
        return EXIT_FAILURE;
    }
    // Worker threads inherit the blocked signal set; only reactor receives stop signals.
    sigset_t signals, old;
    sigemptyset(&signals);
    sigaddset(&signals, SIGINT);
    sigaddset(&signals, SIGTERM);
    if (pthread_sigmask(SIG_BLOCK, &signals, &old)) return EXIT_FAILURE;
    try
    {
#ifdef REACTORNET_SINGLE
        ReactorServer server(std::move(config), true);
#else
        ReactorServer server(std::move(config));
#endif
        if (pthread_sigmask(SIG_SETMASK, &old, nullptr)) return EXIT_FAILURE;
        return server.run(g_stop) ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return EXIT_FAILURE;
    }
}
