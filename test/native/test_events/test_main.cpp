// Events for ThingsBoard (app/events.h): the queue, the "hace ..." text of
// late events, and the changes events_detect() reports.

#include <stdio.h>
#include <string.h>
#include <unity.h>

#include "app/events.h"

namespace {

char seen[16][EVENT_TEXT_LEN];
int seen_count = 0;

void capture(const char* text) {
    if (seen_count < 16) strncpy(seen[seen_count++], text, EVENT_TEXT_LEN - 1);
}

void detect(const EventSnapshot& a, const EventSnapshot& b) {
    seen_count = 0;
    memset(seen, 0, sizeof(seen));
    events_detect(a, b, capture);
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_queue_in_order() {
    EventQueue q;
    TEST_ASSERT_NULL(event_queue_front(q));
    event_queue_push(q, "one", 10);
    event_queue_push(q, "two", 20);
    TEST_ASSERT_EQUAL_STRING("one", event_queue_front(q)->text);
    TEST_ASSERT_EQUAL_UINT32(10, event_queue_front(q)->ms);
    event_queue_pop(q);
    TEST_ASSERT_EQUAL_STRING("two", event_queue_front(q)->text);
    event_queue_pop(q);
    TEST_ASSERT_NULL(event_queue_front(q));
    event_queue_pop(q);  // empty: nothing happens
    TEST_ASSERT_EQUAL(0, (int)q.count);
}

void test_queue_full_drops_oldest() {
    EventQueue q;
    char text[8];
    for (int i = 0; i < (int)EVENT_QUEUE_LEN + 3; i++) {
        snprintf(text, sizeof(text), "e%d", i);
        event_queue_push(q, text, i);
    }
    TEST_ASSERT_EQUAL((int)EVENT_QUEUE_LEN, (int)q.count);
    TEST_ASSERT_EQUAL_UINT32(3, q.lost);
    TEST_ASSERT_EQUAL_STRING("e3", event_queue_front(q)->text);
}

void test_long_text_is_cut() {
    EventQueue q;
    char text[EVENT_TEXT_LEN + 50];
    memset(text, 'x', sizeof(text) - 1);
    text[sizeof(text) - 1] = '\0';
    event_queue_push(q, text, 0);
    TEST_ASSERT_EQUAL((int)EVENT_TEXT_LEN - 1, (int)strlen(event_queue_front(q)->text));
}

void test_format_on_time_and_late() {
    Event e;
    strcpy(e.text, "fans on");
    e.ms = 1000;
    char out[EVENT_TEXT_LEN + 24];
    event_format(e, 1000 + EVENT_LATE_MS, out, sizeof(out));
    TEST_ASSERT_EQUAL_STRING("fans on", out);
    event_format(e, 1000 + 45000, out, sizeof(out));
    TEST_ASSERT_EQUAL_STRING("fans on (hace 45 s)", out);
    event_format(e, 1000 + 5 * 60000, out, sizeof(out));
    TEST_ASSERT_EQUAL_STRING("fans on (hace 5 min)", out);
    event_format(e, 1000 + 3 * 3600000u, out, sizeof(out));
    TEST_ASSERT_EQUAL_STRING("fans on (hace 3 h)", out);
}

void test_format_across_millis_wraparound() {
    Event e;
    strcpy(e.text, "x");
    e.ms = 0xFFFFFFFFu - 10000;  // 50 s before millis() wraps around
    char out[EVENT_TEXT_LEN + 24];
    event_format(e, 40000, out, sizeof(out));
    TEST_ASSERT_EQUAL_STRING("x (hace 50 s)", out);
}

void test_no_change_no_event() {
    EventSnapshot a;
    detect(a, a);
    TEST_ASSERT_EQUAL(0, seen_count);
}

void test_protections_and_bms() {
    EventSnapshot a, b;
    a.protections.bms_invalid = false;
    b.protections.bms_invalid = true;
    b.protections.temp_high = true;
    detect(a, b);
    TEST_ASSERT_EQUAL(2, seen_count);
    TEST_ASSERT_EQUAL_STRING("prot_temp_high on", seen[0]);
    TEST_ASSERT_EQUAL_STRING("bms data invalid on", seen[1]);
    detect(b, a);
    TEST_ASSERT_EQUAL_STRING("prot_temp_high off", seen[0]);
    TEST_ASSERT_EQUAL_STRING("bms data invalid off", seen[1]);
}

void test_inverter_status_only_while_answering() {
    EventSnapshot a, b;
    a.inv_up = true;
    a.inv_running = true;
    b.inv_up = false;          // stopped answering: its last status is stale
    b.inv_running = false;
    detect(a, b);
    TEST_ASSERT_EQUAL(1, seen_count);
    TEST_ASSERT_EQUAL_STRING("inverter not answering", seen[0]);

    EventSnapshot c = a, d = a;
    d.inv_running = false;
    d.inv_fault = true;
    detect(c, d);
    TEST_ASSERT_EQUAL(2, seen_count);
    TEST_ASSERT_EQUAL_STRING("inverter stopped", seen[0]);
    TEST_ASSERT_EQUAL_STRING("inverter fault flag on", seen[1]);
}

void test_grid_fans_and_command() {
    EventSnapshot a, b;
    a.grid = GridState::OnGrid;
    b.grid = GridState::Island;
    b.fans_on = true;
    b.inverter_on = true;
    detect(a, b);
    TEST_ASSERT_EQUAL(3, seen_count);
    TEST_ASSERT_EQUAL_STRING("grid: island", seen[0]);
    TEST_ASSERT_EQUAL_STRING("fans on", seen[1]);
    TEST_ASSERT_EQUAL_STRING("inverter command: on (650)", seen[2]);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_queue_in_order);
    RUN_TEST(test_queue_full_drops_oldest);
    RUN_TEST(test_long_text_is_cut);
    RUN_TEST(test_format_on_time_and_late);
    RUN_TEST(test_format_across_millis_wraparound);
    RUN_TEST(test_no_change_no_event);
    RUN_TEST(test_protections_and_bms);
    RUN_TEST(test_inverter_status_only_while_answering);
    RUN_TEST(test_grid_fans_and_command);
    return UNITY_END();
}
