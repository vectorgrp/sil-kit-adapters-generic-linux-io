// SPDX-FileCopyrightText: Copyright 2026 Vector Informatik GmbH
// SPDX-License-Identifier: MIT

#include "DevicesConfig.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <map>
#include <set>

using namespace adapters::Util;

namespace {

using Keys = std::vector<std::string>;

const Keys dataTypes{"int8_t",   "uint8_t", "int16_t",  "uint16_t", "int32_t",
                     "uint32_t", "int64_t", "uint64_t", "float",    "double"};

auto Contains(const Keys& keys, const std::string& key) -> bool
{
    return std::find(keys.begin(), keys.end(), key) != keys.end();
}

class DevicesConfigReader
{
public:
    auto Read(const YamlNode& root) -> DevicesConfig
    {
        DevicesConfig config;

#ifdef QNX_BUILD
        const Keys sections{"advalues", "chardevs"};
#else
        const Keys sections{"advalues", "chardevs", "gpiochips"};
#endif
        CheckMapping(root, sections, "/");

        ReadAdvalues(root["advalues"], config.advalues);
        ReadChardevs(root["chardevs"], config.chardevs);
#ifndef QNX_BUILD
        ReadGpiochips(root["gpiochips"], config.gpiochips);
#endif

        if (config.advalues.empty() && config.chardevs.empty() && config.gpiochips.empty())
        {
            throw root.MakeError("No usable device is configured.");
        }

        return config;
    }

    // also meaningful after Read() has thrown: holds what was found up to that point
    void LogWarnings(SilKit::Services::Logging::ILogger* logger) const
    {
        if (!_warnings.empty())
        {
            logger->Warn("YAML validation returned warnings:" + _warnings);
        }
    }

private:
    void AddWarning(const YamlNode& node, const std::string& message)
    {
        _warnings += "\nAt " + node.Position() + ": " + message;
    }

    // node has to be a mapping without duplicated keys, unknown keys are ignored with a warning
    void CheckMapping(const YamlNode& node, const Keys& allowedKeys, const std::string& schemaPath)
    {
        if (!node.IsMap())
        {
            throw node.MakeError("Expected a mapping for an element of schema path \"" + schemaPath + "\".");
        }

        std::set<std::string> keys;
        for (const auto& child : node)
        {
            const auto key = child.Key();
            if (!Contains(allowedKeys, key))
            {
                AddWarning(child, "Element \"" + key + "\" is being ignored. It is not a sub-element of schema path \""
                                      + schemaPath + "\"");
            }
            else if (!keys.insert(key).second)
            {
                throw child.MakeError("Element \"" + key + "\" is defined more than once.");
            }
        }
    }

    // whether the node holds a list to iterate on: absent and empty lists are skipped, the latter with a warning
    auto HasEntries(const YamlNode& node) -> bool
    {
        if (!node)
        {
            return false;
        }
        if (node.IsEmpty())
        {
            AddWarning(node, "Element \"" + node.Key() + "\" is being ignored. It is empty");
            return false;
        }
        if (!node.IsSequence())
        {
            throw node.MakeError("Element \"" + node.Key() + "\" must be a list.");
        }
        return true;
    }

    auto GetOptional(const YamlNode& node, const std::string& key) -> std::string
    {
        const auto value = node[ryml::to_csubstr(key)];
        return value.IsEmpty() ? std::string{} : value.Value();
    }

    auto GetMandatory(const YamlNode& node, const std::string& key) -> std::string
    {
        const auto value = GetOptional(node, key);
        if (value.empty())
        {
            throw node.MakeError("Missing " + key + " attribute.");
        }
        return value;
    }

    auto GetTopic(const YamlNode& node, const std::string& key) -> std::string
    {
        const auto topic = GetOptional(node, key);
        if (!topic.empty())
        {
            const auto topicNode = node[ryml::to_csubstr(key)];
            const auto inserted = _topics.emplace(topic, topicNode.Position());
            if (!inserted.second)
            {
                throw topicNode.MakeError("Topic \"" + topic + "\" is already used at " + inserted.first->second
                                          + ". Topics must be unique.");
            }
        }
        return topic;
    }

    // add the device if it has at least one topic, otherwise there is nothing to do with it
    void AddDevice(const YamlNode& node, DeviceConfig device, std::vector<DeviceConfig>& devices)
    {
        device.topicSubscribe = GetTopic(node, "topic_subscribe");
        device.topicPublish = GetTopic(node, "topic_publish");

        if (device.topicSubscribe.empty() && device.topicPublish.empty())
        {
            AddWarning(node, "Device is being ignored. It has neither a \"topic_subscribe\" nor a \"topic_publish\"");
            return;
        }
        devices.push_back(std::move(device));
    }

    void ReadAdvalues(const YamlNode& chips, std::vector<DeviceConfig>& devices)
    {
        if (!HasEntries(chips))
        {
            return;
        }

        Keys chipKeys{dataTypes};
        chipKeys.push_back("path");

        for (const auto& chip : chips)
        {
            CheckMapping(chip, chipKeys, "/advalues");
            const auto chipPath = GetMandatory(chip, "path");

            bool hasDataType = false;
            for (const auto& dataTypeNode : chip)
            {
                const auto dataType = dataTypeNode.Key();
                if (!Contains(dataTypes, dataType))
                {
                    continue;
                }
                hasDataType = true;

                if (HasEntries(dataTypeNode))
                {
                    ReadAdvaluesFiles(dataTypeNode, chipPath, dataType, devices);
                }
            }

            if (!hasDataType)
            {
                AddWarning(chip, "Chip \"" + chipPath + "\" is being ignored. It has no data type");
            }
        }
    }

    void ReadAdvaluesFiles(const YamlNode& dataTypeNode, const std::string& chipPath, const std::string& dataType,
                           std::vector<DeviceConfig>& devices)
    {
        const auto schemaPath = "/advalues/" + dataType;

        for (const auto& group : dataTypeNode)
        {
            CheckMapping(group, {"files"}, schemaPath);

            const auto files = group["files"];
            if (!files)
            {
                throw group.MakeError("Missing files attribute.");
            }
            if (!HasEntries(files))
            {
                continue;
            }

            for (const auto& file : files)
            {
                CheckMapping(file, {"name", "topic_subscribe", "topic_publish"}, schemaPath + "/files");

                DeviceConfig device;
                device.path = chipPath + GetMandatory(file, "name");
                device.dataType = dataType;
                AddDevice(file, std::move(device), devices);
            }
        }
    }

    void ReadChardevs(const YamlNode& chardevs, std::vector<DeviceConfig>& devices)
    {
        if (!HasEntries(chardevs))
        {
            return;
        }

        for (const auto& chardev : chardevs)
        {
            CheckMapping(chardev, {"path", "topic_subscribe", "topic_publish"}, "/chardevs");

            DeviceConfig device;
            device.path = GetMandatory(chardev, "path");
            AddDevice(chardev, std::move(device), devices);
        }
    }

    void ReadGpiochips(const YamlNode& chips, std::vector<GpioChipConfig>& gpiochips)
    {
        if (!HasEntries(chips))
        {
            return;
        }

        for (const auto& chipNode : chips)
        {
            CheckMapping(chipNode, {"path", "lines"}, "/gpiochips");

            GpioChipConfig chip;
            chip.path = GetMandatory(chipNode, "path");

            const auto lines = chipNode["lines"];
            if (!lines)
            {
                AddWarning(chipNode, "Chip \"" + chip.path + "\" is being ignored. It has no \"lines\"");
            }
            if (!HasEntries(lines))
            {
                continue;
            }

            for (const auto& line : lines)
            {
                CheckMapping(line, {"offset", "topic_subscribe", "topic_publish"}, "/gpiochips/lines");

                DeviceConfig device;
                device.path = chip.path;
                device.offset = GetOffset(line);
                AddDevice(line, std::move(device), chip.lines);
            }

            if (!chip.lines.empty())
            {
                gpiochips.push_back(std::move(chip));
            }
        }
    }

    auto GetOffset(const YamlNode& line) -> unsigned int
    {
        const auto str = GetMandatory(line, "offset");

        // the gpio mode stores offsets on 8 bits, a greater value would silently address another line
        constexpr unsigned int maxOffset = std::numeric_limits<std::uint8_t>::max();

        // 10 digits can not overflow the conversion
        if (str.size() <= 10 && str.find_first_not_of("0123456789") == std::string::npos)
        {
            const auto offset = std::stoull(str);
            if (offset <= maxOffset)
            {
                return static_cast<unsigned int>(offset);
            }
        }
        throw line["offset"].MakeError("Invalid offset \"" + str + "\". It must be a decimal number between 0 and "
                                       + std::to_string(maxOffset) + ".");
    }

    std::string _warnings;

    // position of each topic already in use
    std::map<std::string, std::string> _topics;
};

} // namespace

namespace adapters {
namespace Util {

auto ReadDevicesConfig(const YamlNode& root, SilKit::Services::Logging::ILogger* logger) -> DevicesConfig
{
    DevicesConfigReader reader;
    try
    {
        auto config = reader.Read(root);
        reader.LogWarnings(logger);
        return config;
    }
    catch (const YamlError&)
    {
        // an ignored element is often the reason of the error, e.g. a misspelled mandatory attribute
        reader.LogWarnings(logger);
        throw;
    }
}

} // namespace Util
} // namespace adapters
