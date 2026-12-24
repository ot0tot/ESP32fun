/* SPDX-License-Identifier: MIT
 * framed/resumable OTA transport adapter over fun_boot_update. */
#include "fun_ota.h"

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void wr16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
}

static void wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
    p[2] = (uint8_t)((v >> 16) & 0xffu);
    p[3] = (uint8_t)((v >> 24) & 0xffu);
}

uint32_t fun_ota_crc32(const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0; i < len; ++i) {
        crc ^= p[i];
        for (unsigned b = 0; b < 8u; ++b)
            crc = (crc >> 1) ^ (UINT32_C(0xedb88320) & (0u - (crc & 1u)));
    }
    return ~crc;
}

int fun_ota_init(fun_ota_session *ota, fun_boot_update *engine,
                 uint32_t max_payload, uint32_t max_retries)
{
    if (!ota || !engine) return FUN_RUNTIME_INVALID;
    if (!max_payload) max_payload = FUN_OTA_MAX_PAYLOAD;
    if (max_payload > FUN_OTA_MAX_PAYLOAD) return FUN_RUNTIME_INVALID;
    if (!max_retries) max_retries = FUN_OTA_DEFAULT_MAX_RETRIES;
    *ota = (fun_ota_session){0};
    ota->engine = engine;
    ota->max_payload = max_payload;
    ota->max_retries = max_retries;
    return FUN_RUNTIME_OK;
}

static void write_reply(const fun_ota_session *ota, uint8_t req_op,
                        uint32_t session_id, uint32_t seq, int32_t rc,
                        uint8_t *out, size_t *out_len)
{
    fun_boot_update_status st = {0};
    st.confirmed = UINT32_MAX;
    st.candidate = UINT32_MAX;
    if (ota && ota->engine)
        (void)fun_boot_update_get_status(ota->engine, &st);
    out[0] = 'O'; out[1] = 'T'; out[2] = 'A'; out[3] = '1';
    out[4] = (uint8_t)FUN_OTA_VERSION;
    out[5] = (uint8_t)(rc == 0 ? FUN_OTA_OP_ACK : FUN_OTA_OP_NACK);
    out[6] = req_op;
    out[7] = (uint8_t)(st.phase & 0xffu);
    wr32(out + 8, session_id);
    wr32(out + 12, seq);
    wr32(out + 16, (uint32_t)rc);
    wr32(out + 20, st.received);
    wr32(out + 24, st.total);
    wr32(out + 28, st.confirmed);
    wr32(out + 32, st.candidate);
    wr32(out + 36, (uint32_t)(st.sequence & 0xffffffffu));
    uint32_t rem = (ota && ota->consecutive_errors < ota->max_retries)
                       ? (ota->max_retries - ota->consecutive_errors) : 0u;
    wr32(out + 40u, rem);
    wr32(out + 44u, fun_ota_crc32(out, 44u));
    *out_len = FUN_OTA_REPLY_BYTES;
}

static int record_error(fun_ota_session *ota, int rc, uint32_t *budget)
{
    if (ota->session_active) {
        ++ota->consecutive_errors;
        ++ota->stats.retries_used;
        if (ota->consecutive_errors >= ota->max_retries) {
            (void)fun_boot_update_abort(ota->engine, budget);
            ota->session_active = 0;
            ota->session_id = 0;
            ota->total_bytes = 0;
            ++ota->stats.sessions_aborted;
            return FUN_OTA_RETRY_EXHAUSTED;
        }
    }
    return rc;
}

int fun_ota_handle_packet(fun_ota_session *ota,
                          const uint8_t *packet, size_t packet_len,
                          uint8_t *reply_out, size_t reply_cap, size_t *reply_len,
                          uint32_t *budget)
{
    if (reply_len) *reply_len = 0;
    if (!ota || !ota->engine || !packet || !reply_out || !reply_len || !budget ||
        reply_cap < FUN_OTA_REPLY_BYTES)
        return FUN_RUNTIME_INVALID;

    ++ota->stats.packets_rx;
    if (packet_len < FUN_OTA_REQ_OVERHEAD || packet_len > FUN_OTA_MAX_PACKET ||
        packet[0] != 'O' || packet[1] != 'T' || packet[2] != 'A' || packet[3] != '1' ||
        packet[4] != (uint8_t)FUN_OTA_VERSION) {
        ++ota->stats.corrupt_packets;
        write_reply(ota, 0u, ota->session_id, 0u, FUN_OTA_BAD_FRAME, reply_out, reply_len);
        return FUN_OTA_BAD_FRAME;
    }

    uint8_t op = packet[5];
    uint8_t flags = packet[6];
    uint8_t slot = packet[7];
    uint32_t session_id = rd32(packet + 8);
    uint32_t seq = rd32(packet + 12);
    uint32_t offset = rd32(packet + 16);
    uint16_t payload_len = rd16(packet + 20);
    uint16_t reserved = rd16(packet + 22);

    if (reserved != 0u || (size_t)payload_len + FUN_OTA_REQ_OVERHEAD != packet_len ||
        payload_len > ota->max_payload) {
        ++ota->stats.corrupt_packets;
        write_reply(ota, op, session_id, seq, FUN_OTA_BAD_FRAME, reply_out, reply_len);
        return FUN_OTA_BAD_FRAME;
    }

    const uint8_t *payload = packet + FUN_OTA_REQ_HEADER_BYTES;
    uint32_t expected_pkt_crc = rd32(packet + packet_len - 4u);
    uint32_t actual_pkt_crc = fun_ota_crc32(packet, packet_len - 4u);
    if (expected_pkt_crc != actual_pkt_crc) {
        ++ota->stats.corrupt_packets;
        write_reply(ota, op, session_id, seq, FUN_BOOT_CHUNK_CRC, reply_out, reply_len);
        return FUN_BOOT_CHUNK_CRC;
    }

    uint32_t payload_crc = rd32(packet + packet_len - 8u);
    uint32_t expected_payload_crc = payload_len ? fun_ota_crc32(payload, payload_len) : 0u;
    if (payload_crc != expected_payload_crc) {
        ++ota->stats.corrupt_packets;
        write_reply(ota, op, session_id, seq, FUN_BOOT_CHUNK_CRC, reply_out, reply_len);
        return FUN_BOOT_CHUNK_CRC;
    }

    int rc = FUN_RUNTIME_INVALID;
    switch (op) {
    case FUN_OTA_OP_STATUS:
        if (payload_len != 0u) {
            rc = FUN_OTA_BAD_FRAME;
        } else {
            rc = FUN_RUNTIME_OK;
        }
        write_reply(ota, op, ota->session_active ? ota->session_id : session_id,
                    seq, rc, reply_out, reply_len);
        return rc;

    case FUN_OTA_OP_BEGIN: {
        if (payload_len != 0u || !session_id || slot > 1u || !offset) {
            rc = FUN_RUNTIME_INVALID;
            break;
        }
        fun_boot_update_status st = {0};
        rc = fun_boot_update_get_status(ota->engine, &st);
        if (rc != FUN_RUNTIME_OK)
            break;
        if (!st.active)
            ota->session_active = 0u;
        if (ota->session_active) {
            if (ota->session_id != session_id) {
                rc = (flags & FUN_OTA_FLAG_FORCE_RESTART) ? FUN_OTA_BAD_SESSION : FUN_RUNTIME_BUSY;
                break;
            }
            if (!(flags & FUN_OTA_FLAG_FORCE_RESTART) &&
                st.ready &&
                ota->slot == slot &&
                ota->total_bytes == offset) {
                /* Idempotent resume for the same active session. */
                ota->consecutive_errors = 0u;
                ota->last_seq = seq;
                rc = FUN_RUNTIME_OK;
                break;
            }
            if (!(flags & FUN_OTA_FLAG_FORCE_RESTART)) {
                rc = FUN_RUNTIME_BUSY;
                break;
            }
            (void)fun_boot_update_abort(ota->engine, budget);
            ota->session_active = 0u;
            ota->session_id = 0u;
            ota->total_bytes = 0u;
            ++ota->stats.sessions_aborted;
            st.active = 0u;
            st.ready = 0u;
            (void)fun_boot_update_get_status(ota->engine, &st);
        }
        if (!st.ready && !st.active) {
            int scan_rc = fun_boot_update_rescan(ota->engine, budget);
            if (scan_rc != FUN_RUNTIME_OK && scan_rc != FUN_BOOT_META_EMPTY) {
                rc = scan_rc;
                break;
            }
        }
        unsigned factory = (flags & FUN_OTA_FLAG_FACTORY) ? 1u : 0u;
        rc = fun_boot_update_begin(ota->engine, slot, offset, factory, budget);
        if (rc == FUN_RUNTIME_OK) {
            ota->session_active = 1u;
            ota->session_id = session_id;
            ota->slot = slot;
            ota->total_bytes = offset;
            ota->consecutive_errors = 0u;
            ota->last_seq = seq;
            ++ota->stats.sessions_started;
        }
        break;
    }

    case FUN_OTA_OP_CHUNK: {
        if (!ota->session_active || session_id != ota->session_id) {
            rc = FUN_OTA_BAD_SESSION;
            break;
        }
        if (!payload_len) {
            rc = record_error(ota, FUN_RUNTIME_INVALID, budget);
            break;
        }
        fun_boot_update_status st = {0};
        (void)fun_boot_update_get_status(ota->engine, &st);
        if (!st.active) {
            ota->session_active = 0u;
            ota->session_id = 0u;
            ota->total_bytes = 0u;
            rc = FUN_RUNTIME_STATE;
            break;
        }
        if (offset > st.received) {
            ++ota->stats.out_of_order_chunks;
            rc = record_error(ota, FUN_OTA_OUT_OF_ORDER, budget);
            break;
        }
        if ((uint64_t)offset + payload_len > st.total) {
            rc = record_error(ota, FUN_RUNTIME_INVALID, budget);
            break;
        }
        int is_dup = (offset + payload_len <= st.received);
        rc = fun_boot_update_write(ota->engine, offset, payload, payload_len, payload_crc, budget);
        if (rc == FUN_RUNTIME_OK) {
            if (is_dup)
                ++ota->stats.duplicate_chunks;
            else
                ++ota->stats.chunks_accepted;
            ota->consecutive_errors = 0u;
            ota->last_seq = seq;
        } else {
            fun_boot_update_status after = {0};
            (void)fun_boot_update_get_status(ota->engine, &after);
            if (!after.active) {
                ota->session_active = 0u;
                ota->session_id = 0u;
                ota->total_bytes = 0u;
            } else {
                rc = record_error(ota, rc, budget);
            }
        }
        break;
    }

    case FUN_OTA_OP_FINISH: {
        if (!ota->session_active || session_id != ota->session_id) {
            rc = FUN_OTA_BAD_SESSION;
            break;
        }
        if (payload_len != 0u) {
            rc = FUN_OTA_BAD_FRAME;
            break;
        }
        rc = fun_boot_update_finish(ota->engine, budget);
        if (rc == FUN_RUNTIME_OK) {
            ota->session_active = 0u;
            ota->consecutive_errors = 0u;
            ota->last_seq = seq;
            ++ota->stats.sessions_finished;
        } else {
            /* Signature/image rejection or incomplete transfer: keep active
             * slot untouched; clear session state if engine left active. */
            fun_boot_update_status st = {0};
            (void)fun_boot_update_get_status(ota->engine, &st);
            if (!st.active) {
                ota->session_active = 0u;
                ota->session_id = 0u;
                ota->total_bytes = 0u;
            } else {
                rc = record_error(ota, rc, budget);
            }
        }
        break;
    }

    case FUN_OTA_OP_ABORT: {
        if (payload_len != 0u) {
            rc = FUN_OTA_BAD_FRAME;
            break;
        }
        if (ota->session_active && session_id != ota->session_id) {
            rc = FUN_OTA_BAD_SESSION;
            break;
        }
        rc = fun_boot_update_abort(ota->engine, budget);
        ota->session_active = 0u;
        ota->session_id = 0u;
        ota->total_bytes = 0u;
        ota->consecutive_errors = 0u;
        ++ota->stats.sessions_aborted;
        break;
    }

    default:
        ++ota->stats.corrupt_packets;
        rc = FUN_OTA_BAD_FRAME;
        break;
    }

    write_reply(ota, op, session_id, seq, rc, reply_out, reply_len);
    return rc;
}

void fun_ota_stream_init(fun_ota_stream *stream)
{
    if (!stream) return;
    stream->used = 0u;
    stream->expected_len = 0u;
}

int fun_ota_stream_feed(fun_ota_stream *stream, fun_ota_session *ota,
                        const uint8_t *bytes, size_t len,
                        fun_ota_tx_fn tx, void *tx_user, uint32_t *budget)
{
    if (!stream || !ota || (!bytes && len) || !tx || !budget)
        return FUN_RUNTIME_INVALID;
    size_t pos = 0u;
    while (pos < len) {
        if (stream->used < 2u) {
            stream->buf[stream->used++] = bytes[pos++];
            if (stream->used == 2u) {
                stream->expected_len = rd16(stream->buf);
                if (stream->expected_len < FUN_OTA_REQ_OVERHEAD ||
                    stream->expected_len > FUN_OTA_MAX_PACKET) {
                    stream->used = 0u;
                    stream->expected_len = 0u;
                    return FUN_OTA_BAD_FRAME;
                }
            }
            continue;
        }
        size_t want = 2u + (size_t)stream->expected_len;
        size_t need = want - stream->used;
        size_t take = (len - pos < need) ? (len - pos) : need;
        for (size_t i = 0; i < take; ++i)
            stream->buf[stream->used + i] = bytes[pos + i];
        stream->used += take;
        pos += take;
        if (stream->used == want) {
            uint8_t frame_out[2u + FUN_OTA_REPLY_BYTES];
            size_t reply_len = 0u;
            (void)fun_ota_handle_packet(ota, stream->buf + 2u, stream->expected_len,
                                        frame_out + 2u, FUN_OTA_REPLY_BYTES,
                                        &reply_len, budget);
            stream->used = 0u;
            stream->expected_len = 0u;
            if (reply_len != FUN_OTA_REPLY_BYTES)
                return FUN_RUNTIME_STATE;
            wr16(frame_out, (uint16_t)reply_len);
            int tx_rc = tx(tx_user, frame_out, 2u + reply_len);
            if (tx_rc) return tx_rc;
        }
    }
    return FUN_RUNTIME_OK;
}

int fun_ota_ble_init(fun_ota_ble *ble, uint16_t att_payload_max)
{
    if (!ble || att_payload_max < 6u || att_payload_max > 244u)
        return FUN_RUNTIME_INVALID;
    ble->used = 0u;
    ble->expected_total = 0u;
    ble->next_index = 0u;
    ble->att_mtu = att_payload_max;
    return FUN_RUNTIME_OK;
}

int fun_ota_ble_write(fun_ota_ble *ble, fun_ota_session *ota,
                      const uint8_t *frag, size_t frag_len,
                      fun_ota_tx_fn notify_tx, void *tx_user, uint32_t *budget)
{
    if (!ble || !ota || !frag || !notify_tx || !budget || ble->att_mtu < 6u || ble->att_mtu > 244u)
        return FUN_RUNTIME_INVALID;
    if (frag_len < 3u || frag_len > ble->att_mtu) {
        ble->used = 0u; ble->expected_total = 0u; ble->next_index = 0u;
        return FUN_OTA_BAD_FRAME;
    }
    uint8_t idx = frag[0];
    uint8_t total = frag[1];
    if (!total || idx >= total) {
        ble->used = 0u; ble->expected_total = 0u; ble->next_index = 0u;
        return FUN_OTA_BAD_FRAME;
    }
    if (idx == 0u) {
        ble->used = 0u;
        ble->expected_total = total;
        ble->next_index = 0u;
    } else if (idx != ble->next_index || total != ble->expected_total) {
        ble->used = 0u; ble->expected_total = 0u; ble->next_index = 0u;
        return FUN_OTA_OUT_OF_ORDER;
    }
    size_t chunk = frag_len - 2u;
    if (ble->used + chunk > sizeof(ble->buf)) {
        ble->used = 0u; ble->expected_total = 0u; ble->next_index = 0u;
        return FUN_OTA_BAD_FRAME;
    }
    for (size_t i = 0; i < chunk; ++i)
        ble->buf[ble->used + i] = frag[2u + i];
    ble->used += chunk;
    ++ble->next_index;
    if (ble->next_index < ble->expected_total)
        return FUN_RUNTIME_OK;

    uint8_t reply[FUN_OTA_REPLY_BYTES];
    size_t reply_len = 0u;
    (void)fun_ota_handle_packet(ota, ble->buf, ble->used,
                                reply, sizeof(reply), &reply_len, budget);
    ble->used = 0u;
    ble->expected_total = 0u;
    ble->next_index = 0u;
    if (reply_len != FUN_OTA_REPLY_BYTES)
        return FUN_RUNTIME_STATE;

    size_t max_part = (size_t)ble->att_mtu - 2u;
    uint8_t parts = (uint8_t)((reply_len + max_part - 1u) / max_part);
    size_t off = 0u;
    uint8_t out_frag[244];
    for (uint8_t p = 0u; p < parts; ++p) {
        size_t take = (reply_len - off < max_part) ? (reply_len - off) : max_part;
        out_frag[0] = p;
        out_frag[1] = parts;
        for (size_t i = 0; i < take; ++i)
            out_frag[2u + i] = reply[off + i];
        int tx_rc = notify_tx(tx_user, out_frag, 2u + take);
        if (tx_rc) return tx_rc;
        off += take;
    }
    return FUN_RUNTIME_OK;
}

int fun_ota_encode_request(uint8_t op, uint8_t flags, uint8_t slot,
                           uint32_t session_id, uint32_t seq, uint32_t offset,
                           const void *payload, uint16_t payload_len,
                           uint8_t *out, size_t out_cap)
{
    if (!out || payload_len > FUN_OTA_MAX_PAYLOAD || (payload_len && !payload))
        return FUN_RUNTIME_INVALID;
    size_t total = FUN_OTA_REQ_OVERHEAD + (size_t)payload_len;
    if (out_cap < total) return FUN_RUNTIME_FULL;
    out[0] = 'O'; out[1] = 'T'; out[2] = 'A'; out[3] = '1';
    out[4] = (uint8_t)FUN_OTA_VERSION;
    out[5] = op;
    out[6] = flags;
    out[7] = slot;
    wr32(out + 8, session_id);
    wr32(out + 12, seq);
    wr32(out + 16, offset);
    wr16(out + 20, payload_len);
    wr16(out + 22, 0u);
    const uint8_t *src = (const uint8_t *)payload;
    for (size_t i = 0; i < payload_len; ++i)
        out[FUN_OTA_REQ_HEADER_BYTES + i] = src[i];
    uint32_t pcrc = payload_len ? fun_ota_crc32(src, payload_len) : 0u;
    wr32(out + FUN_OTA_REQ_HEADER_BYTES + payload_len, pcrc);
    uint32_t fcrc = fun_ota_crc32(out, total - 4u);
    wr32(out + total - 4u, fcrc);
    return (int)total;
}

int fun_ota_decode_reply(const uint8_t *data, size_t len, fun_ota_reply *out)
{
    if (!data || !out || len != FUN_OTA_REPLY_BYTES)
        return FUN_RUNTIME_INVALID;
    if (data[0] != 'O' || data[1] != 'T' || data[2] != 'A' || data[3] != '1' ||
        data[4] != (uint8_t)FUN_OTA_VERSION)
        return FUN_OTA_BAD_FRAME;
    if (data[5] != (uint8_t)FUN_OTA_OP_ACK && data[5] != (uint8_t)FUN_OTA_OP_NACK)
        return FUN_OTA_BAD_FRAME;
    if (rd32(data + 44u) != fun_ota_crc32(data, 44u))
        return FUN_BOOT_CHUNK_CRC;
    out->op = data[5];
    out->req_op = data[6];
    out->phase = data[7];
    out->session_id = rd32(data + 8u);
    out->seq = rd32(data + 12u);
    out->rc = (int32_t)rd32(data + 16u);
    out->received = rd32(data + 20u);
    out->total = rd32(data + 24u);
    out->confirmed = rd32(data + 28u);
    out->candidate = rd32(data + 32u);
    out->sequence_lo = rd32(data + 36u);
    out->retries_remaining = rd32(data + 40u);
    return FUN_RUNTIME_OK;
}
