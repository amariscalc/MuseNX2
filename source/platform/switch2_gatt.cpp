// MuseNX2 — SPDX-License-Identifier: MIT
#ifdef __SWITCH__
// The console's Bluetooth LE server with what libounce documents: btdrv.h (server, advertising, name) and bt.h (events
// and LeSendIndication, which without confirmation is a notification). Nothing here is kept by the system after it ends:
// the server is taken back, the announcing stops and the adapter's name returns.
#include <switch.h>

#include <cstdio>
#include <cstring>

#include "core/zip.h"
#include "muse/native_radio.h"
#include "platform/platform.h"

namespace mnx::muse {
namespace {
// As they go on the air, the last byte first: 7fdd3d1c-38ea-46cf-8b46-314ecf5f240c and its two characteristics.
constexpr u8 kService[16] = {0x0c, 0x24, 0x5f, 0xcf, 0x4e, 0x31, 0x46, 0x8b, 0xcf, 0x46, 0xea, 0x38, 0x1c, 0x3d, 0xdd, 0x7f};
constexpr u8 kRx[16] = {0x01, 0x9b, 0x8f, 0x5e, 0x2d, 0x3c, 0xf0, 0xa1, 0x6e, 0x4a, 0xa2, 0x28, 0x29, 0x30, 0x59, 0x4d};
constexpr u8 kTx[16] = {0x6c, 0x5b, 0x4a, 0x3f, 0x2e, 0x1d, 0x0a, 0x8f, 0x9c, 0x4e, 0x2b, 0x7b, 0xca, 0xc4, 0x5d, 0xd7};

BtdrvGattAttributeUuid uuid(const u8* bytes, u32 size) {
    BtdrvGattAttributeUuid u{};
    u.size = size;
    std::memcpy(u.uuid, bytes, size);
    return u;
}
bool same(const BtdrvGattAttributeUuid& a, const u8* b) { return a.size == 16 && std::memcmp(a.uuid, b, 16) == 0; }

class Port final : public GattPort {
public:
    ~Port() override { close(); }
    uint32_t open() override {
        Result rc = btdrvInitialize();
        if (R_FAILED(rc)) return rc;
        driver_ = true;
        rc = btInitialize();
        if (R_FAILED(rc)) return rc;
        user_ = true;
        rc = btRegisterBleEvent(&event_);
        heard_ = R_SUCCEEDED(rc);
        return rc;
    }
    void close() override {
        if (renamed_) btdrvSetAdapterProperty(BtdrvAdapterPropertyType_Name, &before_), std::remove(kept().c_str());
        if (heard_) eventClose(&event_);
        if (user_) btExit();
        if (driver_) btdrvExit();
        renamed_ = heard_ = user_ = driver_ = false;
    }
    uint32_t rename(const std::string& name) override {
        Result rc = btdrvGetAdapterProperty(BtdrvAdapterPropertyType_Name, &before_);
        if (R_FAILED(rc)) return rc;
        // Kept in a file until it is put back: if the console stops in between, the next start does it.
        if (FILE* f = std::fopen(kept().c_str(), "wb")) std::fwrite(before_.data, 1, before_.size, f), std::fclose(f);
        BtdrvAdapterProperty p{};
        p.type = BtdrvAdapterPropertyType_Name;
        p.size = u8(std::min<size_t>(name.size() + 1, 0xF8));
        std::memcpy(p.data, name.c_str(), p.size);
        rc = btdrvSetAdapterProperty(BtdrvAdapterPropertyType_Name, &p);
        renamed_ = R_SUCCEEDED(rc);
        return rc;
    }
    uint32_t registerServer() override {
        const BtdrvGattAttributeUuid app = uuid(kService, 16);
        return btdrvRegisterGattServer(&app);
    }
    uint32_t unregisterServer(uint8_t server) override { return btdrvUnregisterGattServer(server); }
    uint32_t add(uint8_t server, Attribute what) override {
        const BtdrvGattAttributeUuid service = uuid(kService, 16);
        if (what == Attribute::Service) return btdrvAddGattService(server, &service, 8, true);
        if (what == Attribute::Descriptor) {
            const u8 config[2] = {0x02, 0x29};
            const BtdrvGattAttributeUuid d = uuid(config, 2);
            return btdrvAddGattDescriptor(server, &service, &d, BtdrvGattAttributePermission_Read | BtdrvGattAttributePermission_Write);
        }
        const bool rx = what == Attribute::Rx;
        const BtdrvGattAttributeUuid c = uuid(rx ? kRx : kTx, 16);
        return btdrvAddGattCharacteristic(server, &service, &c, rx ? BtdrvGattAttributePermission_Write : BtdrvGattAttributePermission_Read,
                                          rx ? BtdrvGattCharacteristicProperty_Write | BtdrvGattCharacteristicProperty_WriteNoResponse
                                             : BtdrvGattCharacteristicProperty_Read | BtdrvGattCharacteristicProperty_Notify);
    }
    uint32_t enable(uint8_t server) override {
        const BtdrvGattAttributeUuid service = uuid(kService, 16);
        return btdrvEnableGattService(server, &service);
    }
    uint32_t announce(bool on) override {
        if (!driver_) return 0;
        if (!on) return btdrvSetBleVisibility(false, false);
        // The Muse app lists a gadget by its name. The service has 128 bits, and this call only announces those of 16.
        BtdrvBleAdvertisePacketData data{};
        data.adv_data_mask = BtdrvBleAdBit_Flags | BtdrvBleAdBit_DeviceName;
        data.flag = BtdrvBleAdFlag_GeneralDiscovery;
        const Result rc = btdrvSetBleAdvertiseData(&data);
        return R_SUCCEEDED(rc) ? btdrvSetBleVisibility(true, true) : rc;
    }
    uint32_t notify(uint8_t server, const uint8_t* data, size_t size) override {
        const BtdrvGattAttributeUuid service = uuid(kService, 16), tx = uuid(kTx, 16);
        return btLeSendIndication(server, &service, &tx, data, size, true);
    }
    uint32_t disconnect(uint8_t connection) override {
        const BtdrvAddress unused{};
        return btdrvDisconnectGattClient(connection, unused);
    }
    bool next(Event& e) override {
        if (!heard_ || R_FAILED(eventWait(&event_, 0))) return false;
        static BtdrvBleEventInfo info;
        BtdrvBleEventType type;
        std::memset(&info, 0, sizeof info);
        if (R_FAILED(btGetLeEventInfo(&info, sizeof info, &type))) return false;
        e = {};
        using K = Event::Kind;
        if (type == BtdrvBleEventType_ServerRegistration) {
            e.kind = K::Registered, e.result = info.server_registration.result;
        } else if (type == BtdrvBleEventType_ServerAddAttribute) {
            const auto& a = info.server_add_attribute;
            e.kind = K::Added, e.result = a.result, e.server = a.server_if, e.attribute = a.attr_id;
            e.what = same(a.uuid, kRx) ? Attribute::Rx : same(a.uuid, kTx) ? Attribute::Tx : a.uuid.size == 2 ? Attribute::Descriptor : Attribute::Service;
        } else if (type == BtdrvBleEventType_ServerConnection) {
            const auto& c = info.server_connection;
            e.kind = c.status == 0 ? K::Connected : K::Disconnected, e.result = c.result, e.server = c.server_if, e.connection = c.conn_id;
        } else if (type == BtdrvBleEventType_ServerAttributeOperation) {
            const auto& o = info.server_attribute_operation;
            if (o.operation == BtdrvGattOperationType_DescriptorWrite) return e.kind = K::Subscribed, e.connection = o.conn_id, true;
            if (o.operation != BtdrvGattOperationType_CharacteristicWrite || o.size > sizeof o.data) return false;
            e.kind = K::Written, e.result = o.result, e.connection = o.conn_id, e.attribute = o.attr_id;
            e.data.assign(o.data, o.data + o.size);
        } else {
            return false;
        }
        return true;
    }
    static std::string kept() { return platform::dataPath("adapter-name.bin"); }

private:
    ::Event event_{};
    BtdrvAdapterProperty before_{};
    bool driver_ = false, user_ = false, heard_ = false, renamed_ = false;
};
}  // namespace

std::unique_ptr<GattPort> makeGattPort() {
    // A name that an unexpected end left changed goes back first.
    std::vector<uint8_t> name;
    if (readFile(Port::kept(), name, 0xF8) && !name.empty() && R_SUCCEEDED(btdrvInitialize())) {
        BtdrvAdapterProperty p{};
        p.type = BtdrvAdapterPropertyType_Name;
        p.size = u8(name.size());
        std::memcpy(p.data, name.data(), name.size());
        if (R_SUCCEEDED(btdrvSetAdapterProperty(BtdrvAdapterPropertyType_Name, &p))) std::remove(Port::kept().c_str());
        btdrvExit();
    }
    return std::make_unique<Port>();
}
}  // namespace mnx::muse
#endif
