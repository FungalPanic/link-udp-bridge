// Link UDP Bridge: joins the Ableton Link session on this computer's network (rekordbox in Performance mode with Link
// on, Traktor, Ableton Live, ...) and sends its tempo and beat as plain OSC over UDP, so any program on the network
// (lighting, visuals, a microcontroller) can follow Link without carrying Link itself.
//
// Follower only: it never sets the session's tempo or moves its beat, and it joins Link only while there is a session to
// follow, so its own placeholder session can't pull anyone's decks.
//
// Sends 20 times a second, by UDP broadcast to port 9101 (or to one address with --to), one OSC 1.0 message:
//   /link/state ,iidddi  version (1), peers, bpm, beat (quantum 4, at the bridge's time), bridge time (s),
//                       playing (the session's start/stop: 1 playing, 0 stopped or not sent by any app)
//
// Licence: GPL-2.0-or-later (it uses Ableton Link, GPL-2.0-or-later). See LICENSE.

#include "link_listener.hpp"

#include <ableton/Link.hpp>

#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#ifndef BRIDGE_VERSION
#define BRIDGE_VERSION "dev"
#endif

namespace {

constexpr int PORT = 9101;
constexpr double QUANTUM = 4.0;
constexpr int PROTOCOL = 1;
// When the bridge joins Link. Link merges two sessions into the older one, but picks one by a random id when they started
// less than 0.5 s apart, so the bridge must start its own clearly later than the session it wants to follow.
constexpr std::chrono::milliseconds SETTLED{1500};    // an app must have been in Link this long
constexpr std::chrono::seconds JOIN_LIMIT{3};         // in Link without having found the app's session: leave
constexpr std::chrono::seconds GONE{2};               // an app not heard for this long has crashed or lost the network
                                                      // (Link itself waits 5 s, and would keep its session until then)
constexpr std::chrono::seconds OWN_VOICE{1};          // on one computer the bridge hears itself too, first within this
                                                      // time of joining: what comes later is another app
constexpr std::chrono::seconds REFRESH{5};            // look for new network interfaces
std::atomic<bool> running{true};

void put_padded(std::vector<uint8_t>& o, const char* s) {
    const size_t n = std::strlen(s);
    o.insert(o.end(), s, s + n);
    o.insert(o.end(), 4 - n % 4, 0);
}
void put_be(std::vector<uint8_t>& o, uint64_t v, int bytes) {
    for (int k = bytes - 1; k >= 0; --k) o.push_back((uint8_t)(v >> (8 * k)));
}
void put_double(std::vector<uint8_t>& o, double d) {
    uint64_t u;
    std::memcpy(&u, &d, 8);
    put_be(o, u, 8);
}

std::vector<uint8_t> packet(int peers, double bpm, double beat, double t, bool playing) {
    std::vector<uint8_t> o;
    put_padded(o, "/link/state");
    put_padded(o, ",iidddi");
    put_be(o, (uint32_t)PROTOCOL, 4);
    put_be(o, (uint32_t)peers, 4);
    put_double(o, bpm);
    put_double(o, beat);
    put_double(o, t);
    put_be(o, playing ? 1u : 0u, 4);
    return o;
}

void usage() {
    std::printf(
        "Link UDP Bridge %s\n"
        "Sends the Ableton Link tempo and beat to this network as OSC (UDP port 9101).\n\n"
        "  link-udp-bridge            broadcast to everything on the network\n"
        "  link-udp-bridge --to IP    send to one device only (if broadcast is blocked)\n"
        "  link-udp-bridge --version\n\n"
        "Leave this window open while you play. Close it (or press Ctrl+C) to stop.\n",
        BRIDGE_VERSION);
}

}  // namespace

int main(int argc, char** argv) {
    std::string to = "255.255.255.255";
    for (int k = 1; k < argc; ++k) {
        const std::string a = argv[k];
        if (a == "--to" && k + 1 < argc) to = argv[++k];
        else if (a == "--version") {
            std::printf("%s\n", BRIDGE_VERSION);
            return 0;
        } else {
            usage();
            return a == "--help" || a == "-h" ? 0 : 1;
        }
    }
    std::signal(SIGINT, [](int) { running = false; });
    std::signal(SIGTERM, [](int) { running = false; });

#ifdef _WIN32
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) {
#else
    int s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s < 0) {
#endif
        std::printf("Could not open a network socket. Is the network on?\n");
        return 1;
    }
    int one = 1;
    setsockopt(s, SOL_SOCKET, SO_BROADCAST, (const char*)&one, sizeof one);
    sockaddr_in dest{};
    dest.sin_family = AF_INET;
    dest.sin_port = htons(PORT);
    if (inet_pton(AF_INET, to.c_str(), &dest.sin_addr) != 1) {
        std::printf("\"%s\" is not an IP address (for example 192.168.1.50).\n", to.c_str());
        return 1;
    }

    ableton::Link link(120.0);   // (our own tempo until we find the session; we never change the session's)
    link.enableStartStopSync(true);   // (to hear the session's start/stop; we never start or stop it)
    LinkListener listener;
    std::printf("Link UDP Bridge %s\n", BRIDGE_VERSION);
    std::printf("Sending to %s, port %d. Leave this window open while you play; Ctrl+C to stop.\n\n", to.c_str(), PORT);
    std::printf("In rekordbox: Performance mode, then turn on LINK at the top of the screen.\n\n");

    int last_peers = -1, ticks = 0, errors = 0;
    const auto start = link.clock().micros();
    std::vector<LinkListener::Id> following;   // the other apps heard in Link
    auto joined = std::chrono::steady_clock::now(), refreshed = joined;
    bool found = false;   // has the bridge shared a session since it joined?
    while (running) {
        auto now = link.clock().micros();
        const auto tick = std::chrono::steady_clock::now();
        if (tick - refreshed > REFRESH) {
            listener.refresh();
            refreshed = tick;
        }
        // Out of Link until an app has been heard long enough, and out again as soon as the bridge is alone: a session of
        // the bridge's own must never be there for a DJ app that turns Link on.
        if (!link.isEnabled()) {
            following = listener.ready(SETTLED);
            if (!following.empty()) {
                link.enable(true);
                joined = tick;
                found = false;
            }
        } else {
            found = found || link.numPeers() > 0;
            listener.add_later(following, joined + OWN_VOICE);
            const bool alone = found ? link.numPeers() == 0 : tick - joined > JOIN_LIMIT;
            if (alone || !listener.any_here(following, GONE)) {
                link.enable(false);
                listener.forget();
            }
        }
        const auto state = link.captureAppSessionState();   // (read only: never committed back)
        const int peers = (int)link.numPeers();
        const double bpm = state.tempo();
        const double beat = state.beatAtTime(now, QUANTUM);
        const double t = std::chrono::duration<double>(now - start).count();
        const bool playing = state.isPlaying();
        const auto pk = packet(peers, bpm, beat, t, playing);
        if (sendto(s, (const char*)pk.data(), (int)pk.size(), 0, (sockaddr*)&dest, sizeof dest) < 0) ++errors;
        if (peers != last_peers || ticks % 20 == 0) {
            if (peers == 0)
                std::printf("\rNo Link session found yet (turn on Link in rekordbox)              ");
            else
                std::printf("\rLink: %d %s, %6.2f BPM, beat %d of 4%s%s          ", peers, peers == 1 ? "app" : "apps", bpm,
                            (int)std::floor(std::fmod(beat < 0 ? beat + 1e6 * QUANTUM : beat, QUANTUM)) + 1,
                            playing ? ", playing" : "", errors ? "  (network send errors)" : "");
            std::fflush(stdout);
            last_peers = peers;
            errors = 0;
        }
        ++ticks;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    link.enable(false);
#ifdef _WIN32
    closesocket(s);
    WSACleanup();
#else
    close(s);
#endif
    std::printf("\nStopped.\n");
    return 0;
}
