#pragma once

// DNS lookup that never blocks the loop.
//
// WiFi.hostByName() waits up to 15 s when the DNS server does not answer,
// which happens in any internet outage. Here the lookup is handed to lwIP
// (the network stack, the same call hostByName() makes) and the loop checks
// for the answer in the following passes. lwIP keeps each answer only for the
// time-to-live given by the DNS server, so a changed server address is seen
// on the next lookup.

#include <stdint.h>

#include "logic/dns_lookup.h"

// Starts resolving `host` (must stay valid). Returns at once; the answer may
// already be there if lwIP had it cached.
void dns_async_start(const char* host, uint32_t now_ms);

// Moves an arrived answer into the lookup and applies the timeout. Returns
// the current state; the address is in dns_async_lookup().ip when Done.
DnsState dns_async_poll(uint32_t now_ms, uint32_t timeout_ms);

const DnsLookup& dns_async_lookup();
void dns_async_reset();
