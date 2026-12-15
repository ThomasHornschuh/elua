#include "elua_agent_ws.h"

static int valid_opcode(uint8_t opcode)
{
  return opcode == 1 || opcode == 2 || opcode == 8 ||
         opcode == 9 || opcode == 10;
}

int elua_agent_ws_decode(const uint8_t *buffer, size_t length,
                         struct elua_agent_ws_frame *frame, size_t *consumed)
{
  size_t header = 2, payload_length;
  uint8_t opcode, encoded_length;

  if (!buffer || !frame || !consumed)
    return ELUA_AGENT_WS_ERROR;
  if (length < 2)
    return ELUA_AGENT_WS_INCOMPLETE;
  opcode = buffer[0] & 15u;
  /* FIN is mandatory; RSV bits, unknown opcodes and masked server frames
   * are protocol errors. Continuations are deliberately unsupported. */
  if ((buffer[0] & 0xf0u) != 0x80u || !valid_opcode(opcode) ||
      (buffer[1] & 0x80u))
    return ELUA_AGENT_WS_ERROR;
  encoded_length = buffer[1];
  if (opcode >= 8 && encoded_length > 125)
    return ELUA_AGENT_WS_ERROR;
  if (encoded_length == 127)
    return ELUA_AGENT_WS_ERROR; /* Our fixed limit is below 65536. */
  if (encoded_length == 126) {
    if (length < 4)
      return ELUA_AGENT_WS_INCOMPLETE;
    header = 4;
    payload_length = ((size_t)buffer[2] << 8) | buffer[3];
    if (payload_length < 126)
      return ELUA_AGENT_WS_ERROR;
  } else {
    payload_length = encoded_length;
  }
  if (payload_length > ELUA_AGENT_WS_MAX_PAYLOAD ||
      (opcode == 8 && payload_length == 1))
    return ELUA_AGENT_WS_ERROR;
  if (length - header < payload_length)
    return ELUA_AGENT_WS_INCOMPLETE;
  frame->opcode = opcode;
  frame->payload = buffer + header;
  frame->length = payload_length;
  *consumed = header + payload_length;
  return ELUA_AGENT_WS_OK;
}

size_t elua_agent_ws_encode(uint8_t *output, size_t capacity, uint8_t opcode,
                            const uint8_t *payload, size_t length,
                            const uint8_t mask[4])
{
  size_t header, i, mask_offset;

  if (!output || !mask || (!payload && length) || !valid_opcode(opcode) ||
      length > ELUA_AGENT_WS_MAX_PAYLOAD ||
      (opcode >= 8 && length > 125) || (opcode == 8 && length == 1))
    return 0;
  header = length < 126 ? 6 : 8;
  if (capacity < header || length > capacity - header)
    return 0;
  output[0] = 0x80u | opcode;
  if (length < 126) {
    output[1] = 0x80u | (uint8_t)length;
    mask_offset = 2;
  } else {
    output[1] = 0x80u | 126u;
    output[2] = (uint8_t)(length >> 8);
    output[3] = (uint8_t)length;
    mask_offset = 4;
  }
  for (i = 0; i < 4; ++i)
    output[mask_offset + i] = mask[i];
  for (i = 0; i < length; ++i)
    output[header + i] = payload[i] ^ mask[i & 3u];
  return header + length;
}
