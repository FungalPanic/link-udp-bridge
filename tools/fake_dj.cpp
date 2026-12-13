// A stand-in DJ for testing without rekordbox: a Link peer at a set tempo (default 126 BPM).
// Usage: fake_dj [BPM] [SECONDS]
#include <ableton/Link.hpp>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>

int main(int argc, char** argv) {
    const double bpm = argc > 1 ? std::atof(argv[1]) : 126.0;
    const int secs = argc > 2 ? std::atoi(argv[2]) : 60;
    ableton::Link link(bpm);
    link.enable(true);
    std::printf("Fake DJ: a Link session at %.2f BPM for %d s\n", bpm, secs);
    std::this_thread::sleep_for(std::chrono::seconds(secs));
    return 0;
}
