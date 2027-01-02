#pragma once

// Client attributes (ESP32 -> ThingsBoard) published only when they change,
// and all of them again after each (re)connection (telemetria.md, section 4).
// Pure code: keeps the current value and the last published value of each
// attribute; the network layer serializes what changed.

#include <stddef.h>
#include <stdint.h>

enum class ClientAttr : uint8_t {
    // From the readings

    BmsDataOk,
    InvCommOk,
    EnvSensorOk,
    GasSensorOk,
    InvRunning,
    InvGridTied,
    BmsChargeCutoffV,
    BmsDischargeCutoffV,
    BmsChargeForbidden,
    BmsDischargeForbidden,
    SysFwVersion,
    InvFwVersion,
    SysConfigRejected,
    SysCanReinits,
    SysResetReason,
    InvGridReconnectS,
    InvIslandDetection,
    InvFvrt,
    InvReconnectVMaxPct,
    InvReconnectVMinPct,
    InvReconnectFMaxHz,
    InvReconnectFMinHz,
    // From the state machines and protections (estados.md)
    OffGrid,
    SysSafeMode,
    SysThermalState,
    BatState,
    ProtTempHigh,
    ProtTempCritical,
    ProtGas,
    ProtSocMin,
    ProtSocMinOffgrid,
    InvShutdown,
    Count
};

constexpr size_t CLIENT_ATTR_COUNT = (size_t)ClientAttr::Count;
constexpr size_t ATTR_TEXT_SIZE = 128;

enum class AttrType : uint8_t { None, Bool, Number, Text };

struct AttrValue {
    AttrType type = AttrType::None;  // None: no value yet, nothing to publish
    bool b = false;
    float n = 0;
    char text[ATTR_TEXT_SIZE] = {};
};

struct AttributeTable {
    AttrValue current[CLIENT_ATTR_COUNT];
    AttrValue published[CLIENT_ATTR_COUNT];
};

const char* client_attr_key(ClientAttr a);

void attr_set_bool(AttributeTable& t, ClientAttr a, bool value);
void attr_set_number(AttributeTable& t, ClientAttr a, float value);
void attr_set_text(AttributeTable& t, ClientAttr a, const char* value);

// True if the attribute has a value that was not published yet.
bool attr_pending(const AttributeTable& t, ClientAttr a);

// Records that the current value was published.
void attr_mark_published(AttributeTable& t, ClientAttr a);

// Forgets what was published, so that everything goes out again
// (called after each connection).
void attr_mark_all_unpublished(AttributeTable& t);
