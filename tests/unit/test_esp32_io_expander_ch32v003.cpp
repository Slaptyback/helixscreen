// Copyright (C) 2026 Slaptyback
// SPDX-License-Identifier: GPL-3.0-or-later
//
// TEST_MIRROR_OK: exercises the shipped ESP32 driver header unmodified --
//                 firmware/helixscreen-esp32/main/io_expander_ch32v003.h. That is
//                 production firmware code; this gate only scans include/ and src/, so a
//                 firmware/ include reads to it as no include at all.

/**
 * @file test_esp32_io_expander_ch32v003.cpp
 * @brief The 7B's CH32V003 I/O expander driver, against a recording I2C bus that
 *        stands in for the chip: what each call puts on the wire, and what the
 *        driver keeps when the chip does not answer.
 */

#include "firmware/helixscreen-esp32/main/io_expander_ch32v003.h"

#include <cstdint>
#include <vector>

#include "../catch_amalgamated.hpp"

namespace {

// Stand-in for the I2C bus: records every transfer, answers reads from a fixed
// reply, and fails on demand. No CH32V003 behaviour is modelled.
struct FakeBus {
    struct Xfer {
        std::vector<uint8_t> tx;
        size_t rx_len;
    };
    std::vector<Xfer> log;
    std::vector<uint8_t> reply;
    int fail_from = -1; // index of the first transfer that fails, -1 = none

    static int xfer(void* ctx, const uint8_t* tx, size_t tx_len, uint8_t* rx, size_t rx_len) {
        auto* bus = static_cast<FakeBus*>(ctx);
        const int index = static_cast<int>(bus->log.size());
        bus->log.push_back({std::vector<uint8_t>(tx, tx + tx_len), rx_len});
        if (bus->fail_from >= 0 && index >= bus->fail_from)
            return -1;
        for (size_t i = 0; i < rx_len; ++i)
            rx[i] = i < bus->reply.size() ? bus->reply[i] : 0;
        return 0;
    }
};

using Bytes = std::vector<uint8_t>;

} // namespace

TEST_CASE("CH32V003: init makes every line an output, then writes the start levels",
          "[esp32][ch32v003]") {
    FakeBus bus;
    ch32v003_t dev;
    REQUIRE(ch32v003_init(&dev, FakeBus::xfer, &bus, 0xDF) == 0);
    REQUIRE(bus.log.size() == 2);
    CHECK(bus.log[0].tx == Bytes{CH32V003_REG_MODE, 0xFF});
    CHECK(bus.log[0].rx_len == 0);
    CHECK(bus.log[1].tx == Bytes{CH32V003_REG_OUTPUT, 0xDF});
    CHECK(dev.output == 0xDF);
}

TEST_CASE("CH32V003: a line change writes the whole output byte", "[esp32][ch32v003]") {
    FakeBus bus;
    ch32v003_t dev;
    REQUIRE(ch32v003_init(&dev, FakeBus::xfer, &bus, 0xFF) == 0);
    bus.log.clear();

    REQUIRE(ch32v003_set_level(&dev, 3, false) == 0);
    REQUIRE(ch32v003_set_level(&dev, 5, false) == 0);
    REQUIRE(ch32v003_set_level(&dev, 3, true) == 0);
    REQUIRE(bus.log.size() == 3);
    CHECK(bus.log[0].tx == Bytes{CH32V003_REG_OUTPUT, 0xF7});
    CHECK(bus.log[1].tx == Bytes{CH32V003_REG_OUTPUT, 0xD7});
    CHECK(bus.log[2].tx == Bytes{CH32V003_REG_OUTPUT, 0xDF});
    CHECK(dev.output == 0xDF);
}

TEST_CASE("CH32V003: an unchanged level is written again", "[esp32][ch32v003]") {
    // Waveshare's IO_EXTENSION_Output writes on every call; the chip, not the
    // cache, is the authority after a brown-out.
    FakeBus bus;
    ch32v003_t dev;
    REQUIRE(ch32v003_init(&dev, FakeBus::xfer, &bus, 0xFF) == 0);
    bus.log.clear();
    REQUIRE(ch32v003_set_level(&dev, 2, true) == 0);
    REQUIRE(bus.log.size() == 1);
    CHECK(bus.log[0].tx == Bytes{CH32V003_REG_OUTPUT, 0xFF});
}

TEST_CASE("CH32V003: a failed write leaves the cached levels as the chip has them",
          "[esp32][ch32v003]") {
    FakeBus bus;
    ch32v003_t dev;
    REQUIRE(ch32v003_init(&dev, FakeBus::xfer, &bus, 0xFF) == 0);
    bus.fail_from = static_cast<int>(bus.log.size());
    CHECK(ch32v003_set_level(&dev, 6, false) != 0);
    CHECK(dev.output == 0xFF);

    // The next change is built on what the chip last accepted.
    bus.fail_from = -1;
    REQUIRE(ch32v003_set_level(&dev, 1, false) == 0);
    CHECK(bus.log.back().tx == Bytes{CH32V003_REG_OUTPUT, 0xFD});
}

TEST_CASE("CH32V003: a device whose init failed refuses every call", "[esp32][ch32v003]") {
    FakeBus bus;
    bus.fail_from = 0;
    ch32v003_t dev;
    CHECK(ch32v003_init(&dev, FakeBus::xfer, &bus, 0xFF) != 0);
    const size_t after_init = bus.log.size();
    CHECK(ch32v003_set_level(&dev, 1, true) != 0);
    uint8_t in = 0;
    CHECK(ch32v003_read_inputs(&dev, &in) != 0);
    CHECK(bus.log.size() == after_init);
}

TEST_CASE("CH32V003: lines past EXIO7 are refused without touching the bus", "[esp32][ch32v003]") {
    FakeBus bus;
    ch32v003_t dev;
    REQUIRE(ch32v003_init(&dev, FakeBus::xfer, &bus, 0xFF) == 0);
    bus.log.clear();
    CHECK(ch32v003_set_level(&dev, 8, false) != 0);
    CHECK(bus.log.empty());
    CHECK(dev.output == 0xFF);
}

TEST_CASE("CH32V003: inputs are one byte read from the input register", "[esp32][ch32v003]") {
    FakeBus bus;
    ch32v003_t dev;
    REQUIRE(ch32v003_init(&dev, FakeBus::xfer, &bus, 0xFF) == 0);
    bus.log.clear();
    bus.reply = {0x5A};
    uint8_t in = 0;
    REQUIRE(ch32v003_read_inputs(&dev, &in) == 0);
    CHECK(in == 0x5A);
    REQUIRE(bus.log.size() == 1);
    CHECK(bus.log[0].tx == Bytes{CH32V003_REG_INPUT});
    CHECK(bus.log[0].rx_len == 1);
}

TEST_CASE("CH32V003: the ADC is two bytes, low byte first", "[esp32][ch32v003]") {
    FakeBus bus;
    ch32v003_t dev;
    REQUIRE(ch32v003_init(&dev, FakeBus::xfer, &bus, 0xFF) == 0);
    bus.log.clear();
    bus.reply = {0x34, 0x02};
    uint16_t adc = 0;
    REQUIRE(ch32v003_read_adc(&dev, &adc) == 0);
    CHECK(adc == 0x0234);
    REQUIRE(bus.log.size() == 1);
    CHECK(bus.log[0].tx == Bytes{CH32V003_REG_ADC});
    CHECK(bus.log[0].rx_len == 2);
}

TEST_CASE("CH32V003: PWM is a duty of 255 and never above 97 percent", "[esp32][ch32v003]") {
    FakeBus bus;
    ch32v003_t dev;
    REQUIRE(ch32v003_init(&dev, FakeBus::xfer, &bus, 0xFF) == 0);
    bus.log.clear();
    REQUIRE(ch32v003_set_pwm(&dev, 50) == 0);
    REQUIRE(ch32v003_set_pwm(&dev, 100) == 0);
    REQUIRE(ch32v003_set_pwm(&dev, 0) == 0);
    REQUIRE(bus.log.size() == 3);
    CHECK(bus.log[0].tx == Bytes{CH32V003_REG_PWM, 127});
    CHECK(bus.log[1].tx == Bytes{CH32V003_REG_PWM, 247});
    CHECK(bus.log[2].tx == Bytes{CH32V003_REG_PWM, 0});
}
