#include "UdpDevice.h"
#include "drivers/NetworkController.h"

#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>
#include <gtest/gtest.h>

namespace
{
    using controllerlib::NetworkPadReport;
    using controllerlib::Status;
    constexpr Result NoNetworkInReach = 0xd46ed;
    constexpr u64 HalfSecond = 500000000;
    constexpr u32 InitialIp = 0x0100a8c0;
    constexpr u32 ChangedIp = 0x0200a8c0;

    struct Network
    {
        u64 now = 0;
        u32 ip = 0;
        bool link = false;
        NifmRequestState state = NifmRequestState_OnHold;
        unsigned submissions = 0;
        unsigned requestClosures = 0;
        unsigned socketStarts = 0;
        unsigned socketStops = 0;
    } network;

    class LoopbackSender
    {
    public:
        ~LoopbackSender()
        {
            if (fd >= 0)
                close(fd);
        }

        int fd = -1;
        sockaddr_in destination{};

        void Initialize()
        {
            const int temporary = socket(AF_INET, SOCK_DGRAM, 0);
            ASSERT_GE(temporary, 0);
            destination.sin_family = AF_INET;
            destination.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            const int bound = bind(temporary, reinterpret_cast<sockaddr *>(&destination), sizeof(destination));
            socklen_t addressSize = sizeof(destination);
            const int found = getsockname(temporary, reinterpret_cast<sockaddr *>(&destination), &addressSize);
            close(temporary);
            ASSERT_EQ(bound, 0);
            ASSERT_EQ(found, 0);
            ASSERT_NE(destination.sin_port, 0);
            fd = socket(AF_INET, SOCK_DGRAM, 0);
            ASSERT_GE(fd, 0);
        }

        void Send(u32 buttons)
        {
            NetworkPadReport report{};
            report.magic = controllerlib::NetworkPadReportMagic;
            report.version = controllerlib::NetworkPadReportVersion;
            report.connected = 1;
            report.buttons = buttons;
            report.stick_left_x = 1200;
            ASSERT_EQ(sendto(fd, &report, sizeof(report), 0,
                             reinterpret_cast<const sockaddr *>(&destination), sizeof(destination)),
                      static_cast<ssize_t>(sizeof(report)));
        }
    };

    Status Read(syscon::UdpEndpoint &endpoint, NetworkPadReport &report)
    {
        size_t size = sizeof(report);
        const auto status = endpoint.Read(reinterpret_cast<uint8_t *>(&report), &size, 0);
        if (status == Status::Success)
            EXPECT_EQ(size, sizeof(report));
        return status;
    }

    void BringUp(u32 ip)
    {
        network.ip = ip;
        network.link = true;
        network.state = NifmRequestState_Available;
    }
}

Result smInitialize() { return 0; }
void smExit() {}
Result socketInitialize(const SocketInitConfig *) { ++network.socketStarts; return 0; }
void socketExit() { ++network.socketStops; }
Result nifmInitialize(NifmServiceType) { return 0; }
void nifmExit() {}
Result nifmCreateRequest(NifmRequest *, bool) { return 0; }
void nifmRequestClose(NifmRequest *) { ++network.requestClosures; }
Result nifmRequestSubmit(NifmRequest *) { ++network.submissions; return 0; }
Result nifmGetRequestState(NifmRequest *, NifmRequestState *state) { *state = network.state; return 0; }
Result nifmGetCurrentIpAddress(u32 *ip) { *ip = network.ip; return 0; }
Result nifmGetInternetConnectionStatus(NifmInternetConnectionType *, u32 *, NifmInternetConnectionStatus *)
{
    return network.link ? 0 : NoNetworkInReach;
}
u64 armGetSystemTick() { return network.now; }
u64 armNsToTicks(u64 ns) { return ns; }
void svcSleepThread(s64 ns) { network.now += ns; }

namespace syscon::logger
{
    void LogInfo(const char *, ...) {}
    void LogWarning(const char *, ...) {}
    void LogError(const char *, ...) {}
}

TEST(UdpReconnect, RestoresInputAfterRepeatedWifiToggles)
{
    network = {};
    NetworkPadReport report{};
    LoopbackSender sender;
    ASSERT_NO_FATAL_FAILURE(sender.Initialize());
    syscon::UdpEndpoint endpoint(ntohs(sender.destination.sin_port));

    ASSERT_EQ(endpoint.Open(), Status::Success);
    EXPECT_EQ(Read(endpoint, report), Status::Timeout); // Boot with Wi-Fi off.
    EXPECT_EQ(network.submissions, 1u);
    network.now += HalfSecond;
    BringUp(InitialIp);
    EXPECT_EQ(Read(endpoint, report), Status::Timeout); // Listening, but no phantom pad.

    for (unsigned cycle = 0; cycle < 3; ++cycle)
    {
        const u32 buttons = 1u << (cycle + 2);
        ASSERT_NO_FATAL_FAILURE(sender.Send(buttons));
        ASSERT_EQ(Read(endpoint, report), Status::Success);
        EXPECT_EQ(report.connected, 1);
        const u32 receivedButtons = report.buttons;
        EXPECT_EQ(receivedButtons, buttons);

        network.link = false; // Simulate Wi-Fi off despite an accepted request and cached IPv4.
        network.now += HalfSecond;
        ASSERT_EQ(Read(endpoint, report), Status::Success);
        EXPECT_EQ(report.connected, 0);
        const u32 neutralButtons = report.buttons;
        const auto neutralStick = report.stick_left_x;
        EXPECT_EQ(neutralButtons, 0u);
        EXPECT_EQ(neutralStick, 0);
        EXPECT_EQ(Read(endpoint, report), Status::Timeout); // Exactly one disconnect report.
        EXPECT_EQ(network.requestClosures, cycle + 1);

        network.state = NifmRequestState_OnHold;
        network.now += HalfSecond;
        EXPECT_EQ(Read(endpoint, report), Status::Timeout);
        EXPECT_EQ(network.submissions, cycle + 2);
        network.now += HalfSecond;
        EXPECT_EQ(Read(endpoint, report), Status::Timeout); // DHCP is still pending.
        BringUp(InitialIp);
        network.now += HalfSecond;
        EXPECT_EQ(Read(endpoint, report), Status::Timeout);
    }

    ASSERT_NO_FATAL_FAILURE(sender.Send(0x20));
    ASSERT_EQ(Read(endpoint, report), Status::Success);
    EXPECT_EQ(report.connected, 1);
    endpoint.Close();
    EXPECT_EQ(network.socketStarts, network.socketStops);
    EXPECT_EQ(network.submissions, network.requestClosures);
}

TEST(UdpReconnect, ReplacesTimedOutRequestAndRebindsOnAddressChange)
{
    network = {};
    NetworkPadReport report{};
    LoopbackSender sender;
    ASSERT_NO_FATAL_FAILURE(sender.Initialize());
    syscon::UdpEndpoint endpoint(ntohs(sender.destination.sin_port));

    ASSERT_EQ(endpoint.Open(), Status::Success);
    EXPECT_EQ(Read(endpoint, report), Status::Timeout);
    network.now += HalfSecond * 10;
    EXPECT_EQ(Read(endpoint, report), Status::Timeout);
    EXPECT_EQ(network.requestClosures, 1u);
    network.now += HalfSecond;
    EXPECT_EQ(Read(endpoint, report), Status::Timeout);
    BringUp(InitialIp);
    network.now += HalfSecond;
    EXPECT_EQ(Read(endpoint, report), Status::Timeout);

    BringUp(ChangedIp);
    network.now += HalfSecond;
    ASSERT_EQ(Read(endpoint, report), Status::Success);
    EXPECT_EQ(report.connected, 0);
    EXPECT_EQ(network.requestClosures, 2u);
    network.now += HalfSecond;
    EXPECT_EQ(Read(endpoint, report), Status::Timeout);
    network.now += HalfSecond;
    EXPECT_EQ(Read(endpoint, report), Status::Timeout);

    ASSERT_NO_FATAL_FAILURE(sender.Send(0x20));
    ASSERT_EQ(Read(endpoint, report), Status::Success);
    EXPECT_EQ(report.connected, 1);
}
