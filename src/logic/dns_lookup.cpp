#include "logic/dns_lookup.h"

uint32_t dns_lookup_begin(DnsLookup& d, uint32_t now_ms) {
    d.seq++;
    if (d.seq == 0) d.seq = 1;  // 0 is never a valid number
    d.state = DnsState::InProgress;
    d.started_ms = now_ms;
    d.ip = 0;
    return d.seq;
}

void dns_lookup_answer(DnsLookup& d, uint32_t seq, uint32_t ip) {
    if (d.state != DnsState::InProgress || seq != d.seq) return;  // late or stale
    d.ip = ip;
    d.state = ip != 0 ? DnsState::Done : DnsState::Failed;
}

void dns_lookup_tick(DnsLookup& d, uint32_t now_ms, uint32_t timeout_ms) {
    if (d.state == DnsState::InProgress && now_ms - d.started_ms >= timeout_ms) {
        d.state = DnsState::Failed;
    }
}

void dns_lookup_reset(DnsLookup& d) {
    d.state = DnsState::Idle;
    d.ip = 0;
}
