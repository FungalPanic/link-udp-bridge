// Hears Link apps on the network without joining Link: listens to the "I'm here" messages every Link app multicasts about
// 4 times a second, and sends nothing. The bridge uses it to stay out of Link until there is a session to follow.
//
// It opens its sockets with Link's own code, so it hears what Link itself would hear on each network interface.
#pragma once

#include <ableton/Link.hpp>
#include <ableton/discovery/v1/Messages.hpp>

#include <algorithm>
#include <chrono>
#include <exception>
#include <iterator>
#include <map>
#include <mutex>
#include <utility>
#include <vector>

class LinkListener {
public:
    using Clock = std::chrono::steady_clock;
    using Id = ableton::link::NodeId;

    LinkListener() { refresh(); }
    ~LinkListener() { io_.stop(); }
    LinkListener(const LinkListener&) = delete;
    LinkListener& operator=(const LinkListener&) = delete;

    // Opens the sockets again on the interfaces there are now (a network can come, go or reconnect). Call every few seconds.
    void refresh() {
        io_.async([this] {
            std::vector<Socket> fresh;
            for (const auto& addr : io_.scanNetworkInterfaces()) {
                try {
                    fresh.push_back(io_.template openMulticastSocket<MAX_BYTES>(addr));
                } catch (const std::exception&) {
                    // (this interface can't multicast)
                }
            }
            for (auto& s : fresh) receive(s);
            sockets_.swap(fresh);   // (the old ones close only now, so nothing is missed in between)
        });
    }

    // The apps to join, or none while there is nobody or one of them has been in Link for less than `settled`.
    std::vector<Id> ready(Clock::duration settled) {
        std::lock_guard<std::mutex> lock(guard_);
        const auto now = Clock::now();
        std::vector<Id> ids;
        for (const auto& a : apps_) {
            if (now - a.second.last > QUIET) continue;
            if (now - a.second.first < settled) return {};
            ids.push_back(a.first);
        }
        return ids;
    }

    // Adds the apps first heard after `since` to `ids`.
    void add_later(std::vector<Id>& ids, Clock::time_point since) {
        std::lock_guard<std::mutex> lock(guard_);
        for (const auto& a : apps_)
            if (a.second.first > since && std::find(ids.begin(), ids.end(), a.first) == ids.end()) ids.push_back(a.first);
    }

    // Has any of these apps been heard within `quiet`?
    bool any_here(const std::vector<Id>& ids, Clock::duration quiet) {
        std::lock_guard<std::mutex> lock(guard_);
        const auto now = Clock::now();
        for (const auto& id : ids) {
            const auto it = apps_.find(id);
            if (it != apps_.end() && now - it->second.last <= quiet) return true;
        }
        return false;
    }

    // Starts over, deaf for a moment: after the bridge leaves Link, so its own last messages don't count as an app.
    void forget() {
        std::lock_guard<std::mutex> lock(guard_);
        apps_.clear();
        deaf_until_ = Clock::now() + std::chrono::milliseconds(300);
    }

private:
    static constexpr std::size_t MAX_BYTES = ableton::discovery::v1::kMaxMessageSize;
    static constexpr std::chrono::milliseconds QUIET{1000};   // (about 4 missed messages: the app may be gone)
    using Io = ableton::link::platform::IoContext;
    using Socket = decltype(std::declval<Io&>().template openMulticastSocket<MAX_BYTES>(
        std::declval<const ableton::discovery::IpAddress&>()));
    struct App {
        Clock::time_point first, last;
    };

    // (moving `s` into sockets_ keeps its mpImpl, so that is how a message finds the socket it came in on)
    void receive(Socket& s) {
        auto* impl = s.mpImpl.get();
        s.receive([this, impl](const ableton::discovery::UdpEndpoint&, const uint8_t* b, const uint8_t* e) {
            heard(b, e);
            listen_again(impl);
        });
    }
    template <typename Impl>
    void listen_again(Impl* impl) {
        for (auto& s : sockets_)
            if (s.mpImpl.get() == impl) {
                receive(s);
                return;
            }
    }

    void heard(const uint8_t* b, const uint8_t* e) {
        namespace v1 = ableton::discovery::v1;
        const auto header = v1::parseMessageHeader<Id>(b, e).first;
        std::lock_guard<std::mutex> lock(guard_);
        const auto now = Clock::now();
        if (now < deaf_until_ || header.groupId != 0) return;
        if (header.messageType == v1::kByeBye) apps_.erase(header.ident);
        if (header.messageType != v1::kAlive) return;
        for (auto it = apps_.begin(); it != apps_.end();)
            it = now - it->second.last > std::chrono::seconds(5) ? apps_.erase(it) : std::next(it);
        const auto added = apps_.insert({header.ident, App{now, now}});
        added.first->second.last = now;
    }

    std::mutex guard_;   // apps_, deaf_until_
    std::map<Id, App> apps_;
    Clock::time_point deaf_until_{};
    Io io_;
    std::vector<Socket> sockets_;   // (only touched on io_'s thread; after io_, so they close before it goes)
};
