#pragma once

#include <cstdint>

using u32 = std::uint32_t;
using u64 = std::uint64_t;
using s64 = std::int64_t;
using Result = u32;

#define R_VALUE(rc) ((rc) & 0x3fffff)
#define R_SUCCEEDED(rc) ((rc) == 0)
#define R_FAILED(rc) (!R_SUCCEEDED(rc))

enum BsdServiceType { BsdServiceType_User };
struct SocketInitConfig
{
    u32 tcp_tx_buf_size, tcp_rx_buf_size, tcp_tx_buf_max_size, tcp_rx_buf_max_size;
    u32 udp_tx_buf_size, udp_rx_buf_size, sb_efficiency, num_bsd_sessions;
    BsdServiceType bsd_service_type;
};
enum NifmServiceType { NifmServiceType_User };
enum NifmRequestState { NifmRequestState_Invalid, NifmRequestState_OnHold, NifmRequestState_Available };
enum NifmInternetConnectionType {};
enum NifmInternetConnectionStatus {};
struct NifmRequest {};

Result smInitialize();
void smExit();
Result socketInitialize(const SocketInitConfig *);
void socketExit();
Result nifmInitialize(NifmServiceType);
void nifmExit();
Result nifmCreateRequest(NifmRequest *, bool);
void nifmRequestClose(NifmRequest *);
Result nifmRequestSubmit(NifmRequest *);
Result nifmGetRequestState(NifmRequest *, NifmRequestState *);
Result nifmGetCurrentIpAddress(u32 *);
Result nifmGetInternetConnectionStatus(NifmInternetConnectionType *, u32 *, NifmInternetConnectionStatus *);
u64 armGetSystemTick();
u64 armNsToTicks(u64);
void svcSleepThread(s64);
