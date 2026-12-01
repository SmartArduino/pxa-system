"""Block layout for a signed, optional .aot.pxl acceleration file."""

import struct

BLOCK_BYTES = 16 * 1024
MAX_BLOCKS = 4096
AOT_HEADER = b"\0aot" + struct.pack("<III", 6, 0, 48)
MAGIC = b"PXL1"


def aot_blocks(source, pinned):
    """Match the WAMR streaming reader so it can decompress into final buffers."""
    if len(source) < 64 or not source.startswith(AOT_HEADER):
        return None
    blocks = [source[:8], source[8:64]]
    offset = 64
    for section in range(1, 6):
        aligned = (offset + 3) & ~3
        if aligned + 8 > len(source):
            return None
        kind, size = struct.unpack_from("<II", source, aligned)
        body = aligned + 8
        end = body + size
        if kind != section or end > len(source):
            return None
        blocks.append(source[offset:body])
        if section == 1 and pinned and size >= 24:
            blocks.append(source[body:body + 24])
            body += 24
        blocks.extend(source[pos:min(pos + BLOCK_BYTES, end)]
                      for pos in range(body, end, BLOCK_BYTES))
        offset = end
    # Custom sections require the raw, seekable source.
    return blocks if offset == len(source) and len(blocks) <= MAX_BLOCKS else None


def encode_companion(source, pinned, compress):
    if len(source) < 64 * 1024 or len(source) > MAX_BLOCKS * BLOCK_BYTES:
        return None
    blocks = aot_blocks(source, pinned)
    if blocks is None:
        return None
    header = bytearray(struct.pack("<4sII", MAGIC, len(source), len(blocks)))
    payload = bytearray()
    for block in blocks:
        stored = compress(block)
        if len(stored) >= len(block):
            stored = block
        header.extend(struct.pack("<HH", len(block), len(stored)))
        payload.extend(stored)
    if (len(header) + len(payload)) * 10 > len(source) * 9:
        return None
    header.extend(payload)
    return header
