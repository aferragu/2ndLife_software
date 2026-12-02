#pragma once

// State of one non-blocking DNS lookup (net/dns_async). Pure code, tested on
// the host.
//
// The answer arrives from another task (lwIP), possibly late. Each lookup
// gets a sequence number; an answer is accepted only if it carries the
// number of the lookup in progress, so a late answer to an abandoned lookup
// is ignored.

#include <stdint.h>

enum class DnsState : uint8_t { Idle, InProgress, Done, Failed };

struct DnsLookup {
    DnsState state = DnsState::Idle;
    uint32_t seq = 0;         // number of the current lookup
    uint32_t started_ms = 0;
    uint32_t ip = 0;          // valid when Done
};

// Starts a new lookup and returns its sequence number (never 0).
uint32_t dns_lookup_begin(DnsLookup& d, uint32_t now_ms);

// Records an answer: `ip` 0 means the name could not be resolved.
void dns_lookup_answer(DnsLookup& d, uint32_t seq, uint32_t ip);

// Gives up a lookup without an answer after `timeout_ms`.
void dns_lookup_tick(DnsLookup& d, uint32_t now_ms, uint32_t timeout_ms);

// Back to Idle once the result was used.
void dns_lookup_reset(DnsLookup& d);
