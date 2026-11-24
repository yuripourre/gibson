#pragma once

// What a device's open ports say about it (Check This Device). A device on the
// local network is tried on a few dozen TCP ports from outside; each open one
// is expected for what the device is, worth a look, or a red flag (ADB on a TV,
// telnet, a proxy). It cannot see what the device says to the internet, nor
// its firmware: the report says so, and never calls a device clean.

#include "ExposureCheck.h"
#include "Neighbours.h"

#include <cstdint>
#include <string>
#include <vector>

namespace Gibson
{
    // What a device looks like from its maker and name.
    enum class DeviceKind
    {
        Unknown,
        // Google Nest, Chromecast, Google/Android TV, a Sony Bravia.
        Speaker,
        Tv,
        Router,
        Phone,
        Computer,
        Printer,
    };
    DeviceKind KindOfDevice(const NetworkDevice& device);
    std::string DeviceKindName(DeviceKind kind);

    // The ports tried, in order.
    const std::vector<uint16_t>& CheckedPorts();

    enum class PortVerdict
    {
        Expected,
        WorthALook,
        RedFlag,
    };

    struct PortFinding
    {
        uint16_t port{};
        PortVerdict verdict{};
        // "ADB (Android debugging)" and why it matters.
        std::string service;
        std::string why;
    };

    struct DeviceAssessment
    {
        DeviceKind kind{};
        std::vector<PortFinding> findings;
        // A red flag was found.
        bool red{};
        // One line for the hover card while it stays red; empty when not red.
        std::string warning;
    };
    DeviceAssessment AssessPorts(DeviceKind kind, const std::vector<uint16_t>& open);
    // The same, with what the non-destructive probes found open (ExposureCheck):
    // each exposure is a red finding in its own right, even with no risky port.
    DeviceAssessment AssessDevice(DeviceKind kind, const std::vector<uint16_t>& open, const std::vector<Exposure>& exposures);

    // The report for the dialog: what was found, what it means, what to do, and
    // what this check cannot see.
    std::string DeviceReport(const NetworkDevice& device, const DeviceAssessment& assessment);
}
