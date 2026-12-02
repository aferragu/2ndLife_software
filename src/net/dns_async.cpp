#include "net/dns_async.h"

#include <Arduino.h>
#include <lwip/dns.h>

namespace {

DnsLookup lookup;

// Mailbox written by lwIP's task and read by the loop, under a lock because
// they may run at the same time on different cores.
portMUX_TYPE mailbox_lock = portMUX_INITIALIZER_UNLOCKED;
uint32_t mailbox_seq = 0;  // 0: empty
uint32_t mailbox_ip = 0;

uint32_t to_u32(const ip_addr_t* addr) {
    if (addr == nullptr || !IP_IS_V4(addr)) return 0;
    return ip4_addr_get_u32(ip_2_ip4(addr));
}

// Called by lwIP, in its own task, when the answer arrives or the query
// fails (addr == nullptr). The sequence number travels as the argument.
void on_answer(const char*, const ip_addr_t* addr, void* arg) {
    portENTER_CRITICAL(&mailbox_lock);
    mailbox_ip = to_u32(addr);
    mailbox_seq = (uint32_t)(uintptr_t)arg;
    portEXIT_CRITICAL(&mailbox_lock);
}

}  // namespace

void dns_async_start(const char* host, uint32_t now_ms) {
    const uint32_t seq = dns_lookup_begin(lookup, now_ms);
    ip_addr_t addr;
    const err_t err = dns_gethostbyname(host, &addr, on_answer, (void*)(uintptr_t)seq);
    if (err == ERR_OK) {
        dns_lookup_answer(lookup, seq, to_u32(&addr));  // cached by lwIP
    } else if (err != ERR_INPROGRESS) {
        dns_lookup_answer(lookup, seq, 0);  // could not even start
    }
}

DnsState dns_async_poll(uint32_t now_ms, uint32_t timeout_ms) {
    portENTER_CRITICAL(&mailbox_lock);
    const uint32_t seq = mailbox_seq;
    const uint32_t ip = mailbox_ip;
    mailbox_seq = 0;
    portEXIT_CRITICAL(&mailbox_lock);

    if (seq != 0) dns_lookup_answer(lookup, seq, ip);
    dns_lookup_tick(lookup, now_ms, timeout_ms);
    return lookup.state;
}

const DnsLookup& dns_async_lookup() { return lookup; }

void dns_async_reset() { dns_lookup_reset(lookup); }
