/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "protobuf_log_test_helpers.h"

#include <stdint.h>
#include <stdio.h>

#include <pebble/services/protobuf_log/protobuf_log_private.h>

#define TMP_FILE    "tmp_protoc_bytes"
#define TINTIN_PATH "/Users/thoffman/dev/tintin"
#define PROTO_PATH  "/pebble/apps/common/services/protobuf_log/proto"
#define PROTOC_PATH "/usr/local/bin/protoc"

void protobuf_log_test_parse_protoc(uint8_t *msg) {
  PLogMessageHdr *hdr = (PLogMessageHdr *)msg;
  FILE *file = fopen(TMP_FILE, "wb");
  fwrite(msg + sizeof(*hdr), 1, hdr->msg_size, file);
  fclose(file);

  system(PROTOC_PATH " --proto_path=" TINTIN_PATH "" PROTO_PATH
                     " --decode=pebble.pipeline.Payload "
                     "" TINTIN_PATH "" PROTO_PATH "/payload.proto < " TMP_FILE " 2>&1");
}
