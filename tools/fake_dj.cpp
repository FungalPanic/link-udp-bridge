// A stand-in DJ for testing without DJ software: a Link peer at a set tempo (default 126 BPM).
// Usage: fake_dj [BPM] [SECONDS] [stop]
//   stop: start the session playing (Link start/stop) and stop it halfway, like a DJ ending their set
#include <ableton/Link.hpp>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

int main(int argc, char** argv) {
    const double bpm = argc > 1 ? std::atof(argv[1]) : 126.0;
    const int secs = argc > 2 ? std::atoi(argv[2]) : 60;
    const bool stop = argc > 3 && std::strcmp(argv[3], "stop") == 0;
    ableton::Link link(bpm);
    link.enableStartStopSync(stop);
    link.enable(true);
    std::printf("Fake DJ: a Link session at %.2f BPM for %d s%s\n", bpm, secs, stop ? ", stopping halfway" : "");
    auto set_playing = [&](bool on) {
        auto st = link.captureAppSessionState();
        st.setIsPlaying(on, link.clock().micros());
        link.commitAppSessionState(st);
        std::printf("Fake DJ: %s\n", on ? "playing" : "stopped");
        std::fflush(stdout);
    };
    if (stop) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        set_playing(true);
        std::this_thread::sleep_for(std::chrono::seconds(secs / 2));
        set_playing(false);
        std::this_thread::sleep_for(std::chrono::seconds(secs - secs / 2));
    } else {
        std::this_thread::sleep_for(std::chrono::seconds(secs));
    }
    return 0;
}
