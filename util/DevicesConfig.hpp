// SPDX-FileCopyrightText: Copyright 2026 Vector Informatik GmbH
// SPDX-License-Identifier: MIT

#pragma once

#include <string>
#include <vector>

#include "YamlHelper.hpp"

#include "silkit/services/logging/all.hpp"

namespace adapters {
namespace Util {

// file, character device or GPIO line to attach to SIL Kit
struct DeviceConfig
{
    std::string path;
    std::string topicSubscribe;
    std::string topicPublish;

    // advalues mode only
    std::string dataType;

    // gpio mode only
    unsigned int offset = 0;
};

struct GpioChipConfig
{
    std::string path;
    std::vector<DeviceConfig> lines;
};

struct DevicesConfig
{
    std::vector<DeviceConfig> advalues;
    std::vector<DeviceConfig> chardevs;
    std::vector<GpioChipConfig> gpiochips;
};

// Validate the whole devices configuration and extract the devices from it.
// Elements which can be ignored (unknown, empty or without topic) are reported in one warning
auto ReadDevicesConfig(const YamlNode& root, SilKit::Services::Logging::ILogger* logger) -> DevicesConfig;

} // namespace Util
} // namespace adapters
