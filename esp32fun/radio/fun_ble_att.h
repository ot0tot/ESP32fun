/* SPDX-License-Identifier: MIT */
#ifndef FUN_BLE_ATT_H
#define FUN_BLE_ATT_H
#include "fun_radio_packet.h"

/* A small ATT/GATT server, independent of HCI or a vendor controller.
 * The caller supplies one complete, reassembled ATT PDU from L2CAP CID 0x0004.
 * It still needs a working BLE link layer, connection scheduler and L2CAP.
 * No pairing, encryption, bonding, indications, notifications or long writes.
 */
#define FUN_BLE_ATT_MTU 23u
#define FUN_BLE_ATT_LAST_HANDLE 9u
typedef struct { uint32_t value; } fun_ble_att_server;
static const uint8_t fun_ble_att_service_uuid[16] = {
    0x46, 0x32, 0x33, 0x50, 0x53, 0x45, 0x57, 0x8e,
    0x57, 0x4e, 0x57, 0x7e, 0x01, 0x00, 0x57, 0x7e
};

static inline void fun_ble_att_init(fun_ble_att_server *server)
{ server->value = 0; }

static inline unsigned fun_ble_att_group_end(unsigned handle)
{ return handle == 1 ? 5u : handle == 7 ? 9u : handle; }

static inline unsigned fun_ble_att_uuid(unsigned handle, uint8_t *out)
{
    if (handle == 9) {
        fun_radio_move(out, fun_ble_att_service_uuid, 16); out[12] = 2;
        return 16;
    }
    unsigned uuid = handle == 1 || handle == 6 || handle == 7 ? 0x2800u :
                    handle == 3 ? 0x2a00u : handle == 5 ? 0x2a01u : 0x2803u;
    fun_radio_put16(out, (uint16_t)uuid);
    return 2;
}

/* Maximum value size is 19 bytes (128-bit characteristic declaration). */
static inline unsigned fun_ble_att_value(const fun_ble_att_server *server, unsigned handle, uint8_t *out)
{
    if (handle == 1 || handle == 6) {
        fun_radio_put16(out, (uint16_t)(handle == 1 ? 0x1800 : 0x1801)); return 2;
    }
    if (handle == 7) { fun_radio_move(out, fun_ble_att_service_uuid, 16); return 16; }
    if (handle == 3) {
        const uint8_t name[8] = {'e', 's', 'p', '3', '2', 'f', 'u', 'n'};
        fun_radio_move(out, name, sizeof(name)); return sizeof(name);
    }
    if (handle == 5) { fun_radio_put16(out, 0); return 2; }
    if (handle == 9) { fun_radio_put32(out, server->value); return 4; }
    out[0] = (uint8_t)(handle == 8 ? 0x0e : 0x02);
    fun_radio_put16(out + 1, (uint16_t)(handle + 1));
    return 3 + fun_ble_att_uuid(handle + 1, out + 3);
}

static inline int fun_ble_att_error(uint8_t *out, uint8_t request, unsigned handle, uint8_t error)
{
    out[0] = 1; out[1] = request; fun_radio_put16(out + 2, (uint16_t)handle); out[4] = error;
    return 5;
}

/* Returns response bytes, zero for commands/confirmations, or a negative local
 * argument/capacity error. A distinct response buffer of at least MTU bytes is
 * required, even for commands. The transport must keep request storage valid.
 * Invalid writes do not change the value; disconnect/reconnect need not reset it.
 */
static inline int fun_ble_att_process(fun_ble_att_server *server, const uint8_t *request,
                                      size_t bytes, uint8_t *out, size_t capacity)
{
    if (!server || !request || !out || !bytes) return FUN_RADIO_INVALID;
    if (capacity < FUN_BLE_ATT_MTU) return FUN_RADIO_CAPACITY;
    uint8_t op = request[0];
    if (op & 1u || op == 0x1e) return 0; /* Responses and confirmation. */
    if (bytes > FUN_BLE_ATT_MTU) return op & 0x40u ? 0 : fun_ble_att_error(out, op, 0, 4);
    if (op == 0x02) {
        if (bytes != 3 || fun_radio_le16(request + 1) < FUN_BLE_ATT_MTU)
            return fun_ble_att_error(out, op, 0, 4);
        out[0] = 3; fun_radio_put16(out + 1, FUN_BLE_ATT_MTU); return 3;
    }
    if (op == 0x12 || op == 0x52) {
        unsigned handle = bytes >= 3 ? fun_radio_le16(request + 1) : 0;
        uint8_t error = bytes < 3 ? 4 : !handle || handle > FUN_BLE_ATT_LAST_HANDLE ? 1 :
                        handle != 9 ? 3 : bytes != 7 ? 13 : 0;
        if (!error) server->value = fun_radio_le32(request + 3);
        if (op == 0x52) return 0;
        if (error) return fun_ble_att_error(out, op, handle, error);
        out[0] = 0x13; return 1;
    }
    if (op & 0x40u) return 0; /* Unsupported commands have no response. */
    if (op == 0x0a || op == 0x0c) {
        if (bytes != (op == 0x0a ? 3u : 5u)) return fun_ble_att_error(out, op, 0, 4);
        unsigned handle = fun_radio_le16(request + 1);
        if (!handle || handle > FUN_BLE_ATT_LAST_HANDLE) return fun_ble_att_error(out, op, handle, 1);
        uint8_t value[19];
        unsigned length = fun_ble_att_value(server, handle, value);
        unsigned offset = op == 0x0c ? fun_radio_le16(request + 3) : 0;
        if (offset > length) return fun_ble_att_error(out, op, handle, 7);
        unsigned count = length - offset;
        if (count > FUN_BLE_ATT_MTU - 1) count = FUN_BLE_ATT_MTU - 1;
        out[0] = (uint8_t)(op + 1); fun_radio_move(out + 1, value + offset, count);
        return (int)(count + 1);
    }
    if (op == 0x0e) {
        if (bytes < 5 || !(bytes & 1u)) return fun_ble_att_error(out, op, 0, 4);
        unsigned used = 1;
        out[0] = 0x0f;
        for (size_t i = 1; i < bytes; i += 2) {
            unsigned handle = fun_radio_le16(request + i);
            if (!handle || handle > FUN_BLE_ATT_LAST_HANDLE) return fun_ble_att_error(out, op, handle, 1);
            uint8_t value[19];
            unsigned count = fun_ble_att_value(server, handle, value);
            if (count > FUN_BLE_ATT_MTU - used) count = FUN_BLE_ATT_MTU - used;
            fun_radio_move(out + used, value, count); used += count;
        }
        return (int)used;
    }
    if (op == 0x04 || op == 0x06 || op == 0x08 || op == 0x10) {
        if (bytes < 5 || (op == 0x04 && bytes != 5) || (op == 0x06 && bytes < 7) ||
            ((op == 0x08 || op == 0x10) && bytes != 7 && bytes != 21))
            return fun_ble_att_error(out, op, 0, 4);
        unsigned start = fun_radio_le16(request + 1), end = fun_radio_le16(request + 3);
        if (!start || start > end) return fun_ble_att_error(out, op, start, 1);
        if (op == 0x10 && (bytes != 7 ||
            (fun_radio_le16(request + 5) != 0x2800 && fun_radio_le16(request + 5) != 0x2801)))
            return fun_ble_att_error(out, op, start, 16);
        uint8_t uuid[16], value[19];
        unsigned used = op == 0x06 ? 1 : 2, element = 0;
        out[0] = (uint8_t)(op + 1);
        for (unsigned handle = start; handle <= end && handle <= FUN_BLE_ATT_LAST_HANDLE; ++handle) {
            unsigned uuid_bytes = fun_ble_att_uuid(handle, uuid);
            unsigned count = fun_ble_att_value(server, handle, value);
            if (op != 0x04) {
                unsigned requested = op == 0x06 ? 2u : (unsigned)bytes - 5u;
                if (uuid_bytes != requested || !fun_radio_equal(uuid, request + 5, requested)) continue;
                if (op == 0x06 && (count != bytes - 7u || !fun_radio_equal(value, request + 7, count))) continue;
            }
            unsigned size = op == 0x04 ? 2 + uuid_bytes : op == 0x06 ? 4 : op == 0x10 ? 4 + count : 2 + count;
            if (element && size != element) break;
            if (used + size > FUN_BLE_ATT_MTU) break;
            element = size;
            if (op != 0x06) out[1] = (uint8_t)(op == 0x04 ? uuid_bytes == 2 ? 1 : 2 : size);
            fun_radio_put16(out + used, (uint16_t)handle);
            if (op == 0x06 || op == 0x10) fun_radio_put16(out + used + 2, (uint16_t)fun_ble_att_group_end(handle));
            if (op == 0x04) fun_radio_move(out + used + 2, uuid, uuid_bytes);
            else if (op != 0x06) fun_radio_move(out + used + (op == 0x10 ? 4 : 2), value, count);
            used += size;
        }
        if (!element) return fun_ble_att_error(out, op, start, 10);
        return (int)used;
    }
    return fun_ble_att_error(out, op, 0, 6);
}
#endif
