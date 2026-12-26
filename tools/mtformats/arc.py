"""Read and write the client's ARC archives (plain ARC and Blowfish-ciphered ARCC)."""

import binascii
import struct
import warnings
import zlib

with warnings.catch_warnings():
    warnings.simplefilter("ignore")
    from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes

KEY = b"ABB(DF2I8[{Y-oS_CCMy(@<}qR}WYX11M)w[5V.~CbjwM5q<F1Iab+-"
ENTRY_SIZE = 80
NAME_SIZE = 64
DATA_ALIGN = 0x8000

# Resource classes this project reads or writes, keyed by class name.
EXTENSIONS = {
    "rGUI": "gui",
    "rGUIMessage": "gmd",
    "rTexture": "tex",
    "rGUIFont": "gfd",
    "rKeyConfigTextTable": "kctt",
    "rTblMenuOption": "tmo",
}


def jamcrc(name):
    return (binascii.crc32(name.encode()) ^ 0xFFFFFFFF) & 0x7FFFFFFF


_EXT_BY_CRC = {jamcrc(cls): ext for cls, ext in EXTENSIONS.items()}
_CRC_BY_EXT = {ext: crc for crc, ext in _EXT_BY_CRC.items()}


def _blowfish():
    with warnings.catch_warnings():
        warnings.simplefilter("ignore")
        return Cipher(algorithms.Blowfish(KEY), modes.ECB())


def _swap_words(data):
    return b"".join(data[i:i + 4][::-1] for i in range(0, len(data), 4))


def _crypt(data, decrypt):
    pad = (-len(data)) % 8
    cipher = _blowfish()
    worker = cipher.decryptor() if decrypt else cipher.encryptor()
    return _swap_words(worker.update(_swap_words(data + b"\0" * pad)) + worker.finalize())


class ArcFile:
    def __init__(self, path, type_crc, data, compression=0):
        self.path = path
        self.type_crc = type_crc
        self.data = data
        self.compression = compression

    @property
    def extension(self):
        return _EXT_BY_CRC.get(self.type_crc & 0x7FFFFFFF, "%08X" % self.type_crc)


class Arc:
    def __init__(self, magic=b"ARCC", version=7, files=None):
        self.magic = magic
        self.version = version
        self.files = files or []

    @property
    def ciphered(self):
        return self.magic == b"ARCC"

    @classmethod
    def load(cls, path):
        with open(path, "rb") as handle:
            return cls.parse(handle.read())

    @classmethod
    def parse(cls, blob):
        magic = blob[:4]
        version, count = struct.unpack_from("<HH", blob, 4)
        if magic not in (b"ARC\0", b"ARCC") or version != 7:
            raise ValueError("not a version 7 ARC archive")
        arc = cls(magic, version)
        for index in range(count):
            entry = blob[8 + index * ENTRY_SIZE:8 + (index + 1) * ENTRY_SIZE]
            if arc.ciphered:
                entry = _crypt(entry, True)
            name = entry[:NAME_SIZE].split(b"\0")[0].decode()
            type_crc, packed_size, flags, offset = struct.unpack_from("<IIII", entry, NAME_SIZE)
            body = blob[offset:offset + packed_size]
            if arc.ciphered:
                body = _crypt(body, True)
            data = zlib.decompressobj().decompress(body)
            if len(data) != flags & 0x1FFFFFFF:
                raise ValueError("size mismatch for " + name)
            arc.files.append(ArcFile(name, type_crc, data, flags >> 29))
        return arc

    def find(self, path, extension=None):
        hits = [f for f in self.files if f.path.lower() == path.lower() and
                (extension is None or f.extension == extension)]
        if len(hits) != 1:
            raise KeyError(path)
        return hits[0]

    def put(self, path, extension, data):
        try:
            self.find(path, extension).data = data
        except KeyError:
            self.files.append(ArcFile(path, _CRC_BY_EXT[extension], data))

    def build(self):
        header = self.magic + struct.pack("<HH", self.version, len(self.files))
        index_end = 8 + ENTRY_SIZE * len(self.files)
        data_start = (index_end // DATA_ALIGN + 1) * DATA_ALIGN
        index = bytearray()
        payload = bytearray()
        for item in self.files:
            packed = zlib.compress(item.data, 9)
            if self.ciphered:
                packed = _crypt(packed, False)
            name = item.path.encode().ljust(NAME_SIZE, b"\0")
            flags = len(item.data) | ((item.compression or 2) << 29)
            entry = name + struct.pack("<IIII", item.type_crc, len(packed), flags, data_start + len(payload))
            index += _crypt(entry, False) if self.ciphered else entry
            payload += packed
        out = bytearray(header + index)
        out += b"\0" * (data_start - len(out))
        out += payload
        return bytes(out)

    def save(self, path):
        with open(path, "wb") as handle:
            handle.write(self.build())
