"""Read and write GMD version 2 (0x00010302) message files."""

import binascii
import struct

VERSION = 0x00010302
ENTRY_SIZE = 20
BUCKETS = 256


def _crc(text):
    return binascii.crc32(text.encode()) ^ 0xFFFFFFFF


def label_hashes(label):
    return _crc(label + label), _crc(label + label + label)


class Gmd:
    def __init__(self, language, unknown, name, labels, messages):
        self.language = language
        self.unknown = unknown
        self.name = name
        self.labels = labels
        self.messages = messages

    @classmethod
    def load(cls, path):
        with open(path, "rb") as handle:
            return cls.parse(handle.read())

    @classmethod
    def parse(cls, blob):
        if blob[:4] != b"GMD\0":
            raise ValueError("not a GMD file")
        version, language, unknown, label_count, message_count, label_size, message_size, name_len = \
            struct.unpack_from("<IIQIIIII", blob, 4)
        if version != VERSION:
            raise ValueError("unsupported GMD version %08X" % version)
        at = 0x28
        name = blob[at:at + name_len].decode()
        at += name_len + 1
        entries = []
        for index in range(label_count):
            entries.append(struct.unpack_from("<IIIII", blob, at + index * ENTRY_SIZE))
        at += label_count * ENTRY_SIZE
        if label_count:
            at += BUCKETS * 4
        label_blob = blob[at:at + label_size]
        at += label_size
        message_blob = blob[at:at + message_size]
        labels = [None] * message_count
        for index, _h1, _h2, offset, _link in entries:
            labels[index] = label_blob[offset:label_blob.index(b"\0", offset)].decode()
        messages = message_blob.split(b"\0")[:message_count]
        return cls(language, unknown, name, labels, [m.decode() for m in messages])

    def index_of(self, label):
        return self.labels.index(label)

    def add(self, label, text):
        self.labels.append(label)
        self.messages.append(text)
        return len(self.messages) - 1

    def build(self):
        labelled = [(i, l) for i, l in enumerate(self.labels) if l is not None]
        label_blob = bytearray()
        offsets = {}
        for index, label in labelled:
            offsets[index] = len(label_blob)
            label_blob += label.encode() + b"\0"
        buckets = [0] * BUCKETS
        links = [0] * len(labelled)
        last_in_bucket = {}
        for slot, (index, label) in enumerate(labelled):
            bucket = _crc(label) & 0xFF
            if bucket in last_in_bucket:
                links[last_in_bucket[bucket]] = slot
            else:
                # Zero marks an empty bucket, so a chain headed by entry 0 is stored as -1.
                buckets[bucket] = slot if slot else 0xFFFFFFFF
            last_in_bucket[bucket] = slot
        entries = bytearray()
        for slot, (index, label) in enumerate(labelled):
            h1, h2 = label_hashes(label)
            entries += struct.pack("<IIIII", index, h1, h2, offsets[index], links[slot])
        message_blob = b"".join(m.encode() + b"\0" for m in self.messages)
        name = self.name.encode()
        head = b"GMD\0" + struct.pack("<IIQIIIII", VERSION, self.language, self.unknown, len(labelled),
                                      len(self.messages), len(label_blob), len(message_blob), len(name))
        out = head + name + b"\0" + bytes(entries)
        if labelled:
            out += struct.pack("<%dI" % BUCKETS, *buckets)
        return out + bytes(label_blob) + message_blob

    def save(self, path):
        with open(path, "wb") as handle:
            handle.write(self.build())
