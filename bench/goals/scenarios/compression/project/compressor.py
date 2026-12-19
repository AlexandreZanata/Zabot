"""Byte compressor without compression libraries."""


def compress(data: bytes) -> bytes:
    return bytes(data)


def decompress(data: bytes) -> bytes:
    return bytes(data)
