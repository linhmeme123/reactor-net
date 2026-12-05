#include "net_utils.hpp"
#include "reactor_server.hpp"

#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <iostream>

namespace
{
    constexpr std::uint16_t DEFAULT_PORT = 8080;
    volatile std::sig_atomic_t g_stop = 0;

    void on_signal(int)
    {
        g_stop = 1;
    }

    bool install_signal_handlers()
    {
        struct sigaction sa{};
        sa.sa_handler = on_signal;
        sigemptyset(&sa.sa_mask);
        sa.sa_flags = 0;

        return sigaction(SIGINT, &sa, nullptr) == 0 &&
               sigaction(SIGTERM, &sa, nullptr) == 0;
    }
}

int main(int argc, char *argv[])
{
    std::uint16_t port = DEFAULT_PORT;
    if (argc > 1 && !net::parse_port(argv[1], port))
    {
        std::cerr << "Usage: " << argv[0] << " [port 1-65535]\n";
        return EXIT_FAILURE;
    }

    std::cout.setf(std::ios::unitbuf);
    if (!install_signal_handlers())
    {
        std::cerr << net::errno_message("sigaction") << '\n';
        return EXIT_FAILURE;
    }

    ReactorServer server(port);
    return server.run(g_stop) ? EXIT_SUCCESS : EXIT_FAILURE;
}
