// SPDX-FileCopyrightText: Copyright 2025 Vector Informatik GmbH
// SPDX-License-Identifier: MIT

#include "AdapterFactory.hpp"

#include "util/DevicesConfig.hpp"
#include "util/FileHelper.hpp"

#include "advalues/adapter/AdAdapter.hpp"
#include "chardev/adapter/ChardevAdapter.hpp"

#ifndef QNX_BUILD
#include "gpio/adapter/GpioAdapter.hpp"
#include "gpio/adapter/GpioWrapper.hpp"
#endif

using namespace adapters;
using namespace adapters::Util;
using namespace SilKit::Services::PubSub;

void HandleTopics(const DeviceConfig& device, std::unique_ptr<PubSubSpec>& subDataSpec,
                  std::unique_ptr<PubSubSpec>& pubDataSpec, std::string& subscriberName, std::string& publisherName)
{
    if (!FileExists(device.path))
    {
        throw std::runtime_error("file " + device.path + " does not exist");
    }

    std::string pathToFile_ = device.path;
    for (std::size_t i = 0; i < pathToFile_.size(); ++i)
    {
        if (pathToFile_[i] == '/')
        {
            pathToFile_.replace(pathToFile_.begin() + i, pathToFile_.begin() + i + 1, "_");
        }
    }

    // manage topic_subscribe
    if (!device.topicSubscribe.empty())
    {
        subDataSpec = std::make_unique<PubSubSpec>(device.topicSubscribe, SilKit::Util::SerDes::MediaTypeData());
        subDataSpec->AddLabel("KeyA", "ValueA", SilKit::Services::MatchingLabel::Kind::Optional);
        subscriberName = "sub" + pathToFile_;
    }

    // manage topic_publish
    if (!device.topicPublish.empty())
    {
        pubDataSpec = std::make_unique<PubSubSpec>(device.topicPublish, SilKit::Util::SerDes::MediaTypeData());
        pubDataSpec->AddLabel("KeyA", "ValueB", SilKit::Services::MatchingLabel::Kind::Optional);
        publisherName = "pub" + pathToFile_;
    }
}

void AdapterFactory::ConstructAdAdapters(const std::vector<DeviceConfig>& devices,
                                         std::vector<std::unique_ptr<IOAdapter>>& ioAdapters,
                                         SilKit::IParticipant* participant, asio::io_context& ioc)
{
    auto logger = participant->GetLogger();

    if (devices.empty())
    {
        logger->Debug("No advalues chips found in the YAML configuration file.");
        return;
    }

    logger->Debug("Advalues chips found in the YAML configuration file.");

    for (const auto& device : devices)
    {
        std::unique_ptr<PubSubSpec> subDataSpec, pubDataSpec;
        std::string publisherName, subscriberName;

        HandleTopics(device, subDataSpec, pubDataSpec, subscriberName, publisherName);

        auto newAdapter = std::make_unique<AdAdapter>(participant, publisherName, subscriberName, pubDataSpec.get(),
                                                      subDataSpec.get(), device.path, device.dataType, ioc);

        ioAdapters.push_back(std::move(newAdapter));
    }
}

void AdapterFactory::ConstructChardevAdapters(const std::vector<DeviceConfig>& devices,
                                              std::vector<std::unique_ptr<IOAdapter>>& ioAdapters,
                                              SilKit::IParticipant* participant, asio::io_context& ioc)
{
    auto logger = participant->GetLogger();

    if (devices.empty())
    {
        logger->Debug("No character devices found in the YAML configuration file.");
        return;
    }

    logger->Debug("Character devices found in the YAML configuration file.");

    for (const auto& device : devices)
    {
        std::unique_ptr<PubSubSpec> subDataSpec, pubDataSpec;
        std::string subscriberName, publisherName;

        HandleTopics(device, subDataSpec, pubDataSpec, subscriberName, publisherName);

        auto newAdapter = std::make_unique<ChardevAdapter>(participant, publisherName, subscriberName,
                                                           pubDataSpec.get(), subDataSpec.get(), device.path, ioc);

        ioAdapters.push_back(std::move(newAdapter));
    }
}

#ifndef QNX_BUILD
void AdapterFactory::ConstructGpioAdapters(const std::vector<GpioChipConfig>& chipConfigs,
                                           std::vector<std::unique_ptr<IOAdapter>>& ioAdapters,
                                           std::vector<std::unique_ptr<GpioWrapper::Chip>>& chips,
                                           SilKit::IParticipant* participant, asio::io_context& ioc)
{
    auto logger = participant->GetLogger();

    if (chipConfigs.empty())
    {
        logger->Debug("No GPIO chips found in the YAML configuration file.");
        return;
    }

    logger->Debug("GPIO chips found in the YAML configuration file.");
    // for each gpio chip
    for (const auto& chipConfig : chipConfigs)
    {
        if (!FileExists(chipConfig.path))
        {
            throw std::runtime_error("GPIO chip " + chipConfig.path + " does not exist");
        }

        auto chip = std::make_unique<GpioWrapper::Chip>(ioc, chipConfig.path);

        // manage each line specified in the YAML config file
        for (const auto& line : chipConfig.lines)
        {
            std::unique_ptr<PubSubSpec> pubDataSpec, subDataSpec;
            std::string publisherName, subscriberName;

            HandleTopics(line, subDataSpec, pubDataSpec, subscriberName, publisherName);

            const std::string offset = std::to_string(line.offset);
            subscriberName += offset;
            publisherName += offset;

            auto newAdapter =
                std::make_unique<GpioAdapter>(participant, publisherName, subscriberName, pubDataSpec.get(),
                                              std::move(subDataSpec), chip.get(), ioc, line.offset);

            ioAdapters.push_back(std::move(newAdapter));
        }

        chips.push_back(std::move(chip));
    }

    // after initialization the data subscribers can be created
    for (const auto& adapter : ioAdapters)
    {
        adapter->CreateDataSubscriber();
    }
}
#endif
