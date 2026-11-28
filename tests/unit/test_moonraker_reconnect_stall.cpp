// Copyright (C) 2025-2026 356C LLC
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_moonraker_reconnect_stall.cpp
 * @brief A stalled reconnect keeps dialing after it is reported FAILED.
 *
 * A Moonraker that accepts TCP and never answers the WebSocket upgrade leaves the
 * client on a socket nothing closes: libhv's connect timeout covers the TCP
 * connect only, and its ping heartbeat starts once a session has opened. The
 * health timer's stall check is the one thing still running, so it has to put the
 * dial back in motion as well as report it.
 */

#include "../../include/moonraker_client.h"
#include "../test_helpers/moonraker_client_test_access.h"
#include "hv/EventLoopThread.h"

#include <arpa/inet.h>
#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <netinet/in.h>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <vector>

#include "../catch_amalgamated.hpp"

using namespace helix;

namespace {

// Accepts every TCP connection on a loopback port and never writes a byte, the
// way a hung Moonraker does.
class MuteListener {
  public:
    MuteListener() {
        fd_ = ::socket(AF_INET, SOCK_STREAM, 0);
        REQUIRE(fd_ >= 0);
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;
        REQUIRE(::bind(fd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0);
        socklen_t len = sizeof(addr);
        REQUIRE(::getsockname(fd_, reinterpret_cast<sockaddr*>(&addr), &len) == 0);
        port_ = ntohs(addr.sin_port);
        REQUIRE(::listen(fd_, 8) == 0);
        thread_ = std::thread([this]() {
            for (;;) {
                const int conn = ::accept(fd_, nullptr, nullptr);
                if (conn < 0) {
                    return;
                }
                std::lock_guard<std::mutex> lk(m_);
                held_.push_back(conn);
                accepted_.fetch_add(1);
            }
        });
    }

    ~MuteListener() {
        ::shutdown(fd_, SHUT_RDWR);
        ::close(fd_);
        thread_.join();
        for (const int conn : held_) {
            ::close(conn);
        }
    }

    int accepted() const {
        return accepted_.load();
    }

    std::string url() const {
        return "ws://127.0.0.1:" + std::to_string(port_) + "/websocket";
    }

  private:
    int fd_ = -1;
    int port_ = 0;
    std::thread thread_;
    std::mutex m_;
    std::vector<int> held_;
    std::atomic<int> accepted_{0};
};

struct LoopClient {
    LoopClient() : loop_(std::make_shared<hv::EventLoopThread>()) {
        loop_->start();
        client_ = std::make_unique<MoonrakerClient>(loop_->loop());
    }
    ~LoopClient() {
        // JOIN before destroying the client (#1146).
        loop_->stop();
        loop_->join();
        client_.reset();
    }

    std::shared_ptr<hv::EventLoopThread> loop_;
    std::unique_ptr<MoonrakerClient> client_;
};

bool wait_for(const std::function<bool()>& done, std::chrono::seconds limit) {
    const auto deadline = std::chrono::steady_clock::now() + limit;
    while (std::chrono::steady_clock::now() < deadline) {
        if (done()) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }
    return done();
}

} // namespace

TEST_CASE("A stalled reconnect on an unanswered upgrade is redialed, and again while FAILED",
          "[moonraker][client][reconnect_stall][eventloop][slow]") {
    MuteListener hung;
    LoopClient c;

    std::atomic<int> stalled_events{0};
    c.client_->register_event_handler([&](const MoonrakerEvent& e) {
        if (e.type == MoonrakerEventType::CONNECTION_FAILED) {
            stalled_events.fetch_add(1);
        }
    });

    c.client_->connect(hung.url().c_str(), []() {}, []() {});
    REQUIRE(wait_for([&]() { return hung.accepted() == 1; }, std::chrono::seconds(5)));

    // The socket is up and the upgrade will never be answered: no further dial
    // happens by itself.
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    REQUIRE(hung.accepted() == 1);

    // A dropped session whose reconnect has run past the stall window.
    MoonrakerClientTestAccess::age_reconnect(*c.client_, std::chrono::seconds(61));
    MoonrakerClientTestAccess::health_tick(*c.client_);

    CHECK(c.client_->get_connection_state() == ConnectionState::FAILED);
    CHECK(stalled_events.load() == 1);
    REQUIRE(wait_for([&]() { return hung.accepted() >= 2; }, std::chrono::seconds(5)));

    // A tick inside the next stall window leaves the new dial alone.
    MoonrakerClientTestAccess::health_tick(*c.client_);
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    CHECK(hung.accepted() == 2);

    // Still FAILED a window later: dialed again, reported only the once.
    MoonrakerClientTestAccess::age_reconnect_anchor(*c.client_, std::chrono::seconds(61));
    MoonrakerClientTestAccess::health_tick(*c.client_);
    REQUIRE(wait_for([&]() { return hung.accepted() >= 3; }, std::chrono::seconds(5)));
    CHECK(c.client_->get_connection_state() == ConnectionState::FAILED);
    CHECK(stalled_events.load() == 1);

    c.client_->disconnect();
}
