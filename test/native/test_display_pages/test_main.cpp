// Display pages (docs/firmware.md, section 7): rotation, alert page and the
// content of the lines, from a simulated system state.

#include <string.h>
#include <unity.h>

#include "app/control.h"
#include "app/display_pages.h"
#include "app/state.h"

void setUp() {}
void tearDown() {}

namespace {

SystemState s;
uint32_t now = 0;
DisplayNet net;
DisplayPage page;

// Healthy and on the grid, charging from it: the bench case of 9 December
// (telemetria.md, section 1).
void healthy() {
    s = SystemState();
    s.params = params_defaults();
    s.params.values[(size_t)ParamId::GridImport] = 40;
    now = 100000;
    net.wifi_up = true;
    net.rssi_dbm = -67;

    s.cloud.connected = true;
    s.cloud.config_messages = 1;

    health_record(s.inverter.health, true, 3);
    s.inverter.condition_rx_ms = now;
    s.inverter.grid_present = true;
    s.inverter.status.running = true;
    s.inverter.ac_rx_ms = now;
    s.inverter.ac.p_kw = -8.9f;
    s.inverter.dc_rx_ms = now;
    s.inverter.dc.v = 347;
    s.inverter.dc.a = -25.3f;
    s.inverter.dc.p_kw = -8.7f;
    s.inverter.grid_rx_ms = now;
    s.inverter.grid.p_kw = 9.0f;
    s.inverter.grid.v_a = 230;

    BmsData& b = s.bms;
    b.soc_pct = 61;
    b.voltage_v = 347;
    b.current_a = 23.2f;
    b.max_charge_a = 24;
    b.max_discharge_a = 81;
    b.temp_cell_max_c = 25;

    health_record(s.env.health, true, 3);
    s.env.temp_c = 28.5f;
    s.env.rx_ms = now;

    health_record(s.gas.health, true, 3);
    s.gas.data.status = GasAlarmStatus::Normal;
    s.gas.rx_ms = now;
}

void tick(uint32_t ms = 1000) {
    for (uint32_t t = 0; t < ms; t += 1000) {
        now += 1000;
        for (int f = 0; f < BMS_FRAME_COUNT; f++) s.bms.rx_ms[f] = now;
        s.bms.received_mask = (1u << BMS_FRAME_COUNT) - 1;
        s.inverter.condition_rx_ms = now;
        s.inverter.ac_rx_ms = s.inverter.dc_rx_ms = s.inverter.grid_rx_ms = now;
        s.env.rx_ms = now;
        s.gas.rx_ms = now;
        control_tick(s, now);
    }
}

void build(PageId id) { display_build(id, s, net, now, page); }

// Index of the first line that contains `text`, or -1.
int find(const char* text) {
    for (int i = 0; i < DISPLAY_LINES; i++) {
        if (strstr(page.lines[i].text, text) != nullptr) return i;
    }
    return -1;
}

void assert_line(const char* text) {
    if (find(text) < 0) {
        char msg[400] = "not found: ";
        strncat(msg, text, 40);
        for (int i = 0; i < DISPLAY_LINES; i++) {
            strcat(msg, "\n|");
            strcat(msg, page.lines[i].text);
        }
        TEST_FAIL_MESSAGE(msg);
    }
}

}  // namespace

void test_every_line_is_padded_to_the_full_width() {
    const PageId pages[] = {PageId::Summary, PageId::Battery, PageId::Inverter,
                            PageId::Grid, PageId::Thermal, PageId::Alert};
    // Healthy, and with nothing known (fresh boot).
    for (int pass = 0; pass < 2; pass++) {
        if (pass == 0) {
            healthy();
            tick();
        } else {
            s = SystemState();
            s.params = params_defaults();
            net = DisplayNet();
        }
        for (PageId id : pages) {
            build(id);
            for (int i = 0; i < DISPLAY_LINES; i++) {
                TEST_ASSERT_EQUAL(DISPLAY_COLS, strlen(page.lines[i].text));
            }
        }
    }
}

void test_rotation_every_5_s_and_back_to_the_summary() {
    healthy();
    tick();
    DisplayRotation r;
    TEST_ASSERT_EQUAL((int)PageId::Summary, (int)display_select(r, s, 0));
    TEST_ASSERT_EQUAL((int)PageId::Summary, (int)display_select(r, s, 4999));
    TEST_ASSERT_EQUAL((int)PageId::Battery, (int)display_select(r, s, 5000));
    TEST_ASSERT_EQUAL((int)PageId::Inverter, (int)display_select(r, s, 10000));
    TEST_ASSERT_EQUAL((int)PageId::Grid, (int)display_select(r, s, 15000));
    TEST_ASSERT_EQUAL((int)PageId::Thermal, (int)display_select(r, s, 20000));
    TEST_ASSERT_EQUAL((int)PageId::Summary, (int)display_select(r, s, 25000));
}

void test_shutdown_protection_holds_the_alert_page() {
    healthy();
    tick();
    DisplayRotation r;
    display_select(r, s, 0);
    s.control.protections.gas = true;
    TEST_ASSERT_EQUAL((int)PageId::Alert, (int)display_select(r, s, 1000));
    TEST_ASSERT_EQUAL((int)PageId::Alert, (int)display_select(r, s, 60000));  // no rotation
    build(PageId::Alert);
    TEST_ASSERT_EQUAL((int)LineColor::AlertTitle, (int)page.lines[0].color);
    assert_line("Inversor APAGADO");
    assert_line("rearme: RPC gas");

    // Released: the rotation starts again from the summary.
    s.control.protections.gas = false;
    TEST_ASSERT_EQUAL((int)PageId::Summary, (int)display_select(r, s, 61000));
}

void test_summary_with_import_positive_and_charger_estimate() {
    healthy();
    tick();
    build(PageId::Summary);
    assert_line("Red: EN RED");
    assert_line("SOC  61 %  CARGANDO");
    assert_line("Red        +9.0 kW");
    assert_line("Inversor   -8.9 kW");
    assert_line("Cargador ~  0.1 kW");  // 9.0 + (-8.9)
    assert_line("WiFi -67 dBm  Nube OK");
    assert_line("Modo seguro: no");
    assert_line("Uptime 00:01:41");     // 101 s
    // Gas detector answering, everything normal.
    TEST_ASSERT_EQUAL((int)LineColor::Good, (int)page.lines[9].color);
}

void test_summary_status_line_shows_the_most_serious_warning() {
    healthy();
    s.gas.health = DeviceHealth();
    for (int i = 0; i < 3; i++) health_record(s.gas.health, false, 3);
    tick();
    build(PageId::Summary);
    assert_line("Detector de gas caido");
    TEST_ASSERT_EQUAL((int)LineColor::Warn, (int)page.lines[9].color);
}

void test_grid_page_limit_and_its_source() {
    healthy();
    tick();
    build(PageId::Grid);
    assert_line("Limite 40 kW (normal)");
    assert_line("Importando   +9.0 kW");

    // ThingsBoard lost for longer than cloud_timeout_ms: safe mode.
    s.cloud.connected = false;
    tick(200000);
    build(PageId::Grid);
    assert_line("(modo seguro)");
}

void test_battery_page_without_bms() {
    healthy();
    tick();
    s.bms = BmsData();
    now += 10000;
    control_tick(s, now);
    build(PageId::Battery);
    assert_line("Sin datos del BMS");
    TEST_ASSERT_EQUAL((int)LineColor::Alarm, (int)page.lines[1].color);
}

void test_inverter_page_shows_what_is_asked() {
    healthy();
    tick();
    build(PageId::Inverter);
    assert_line("Estado: en marcha");
    assert_line("Encendido: si");
    assert_line("Red: importar 40 kW");
    assert_line("Carga max     24.0 A");   // min(25, BMS 24)
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_every_line_is_padded_to_the_full_width);
    RUN_TEST(test_rotation_every_5_s_and_back_to_the_summary);
    RUN_TEST(test_shutdown_protection_holds_the_alert_page);
    RUN_TEST(test_summary_with_import_positive_and_charger_estimate);
    RUN_TEST(test_summary_status_line_shows_the_most_serious_warning);
    RUN_TEST(test_grid_page_limit_and_its_source);
    RUN_TEST(test_battery_page_without_bms);
    RUN_TEST(test_inverter_page_shows_what_is_asked);
    return UNITY_END();
}
