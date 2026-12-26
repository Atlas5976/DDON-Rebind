"""Read and write MT Framework XFS (version 15) serialized object files."""

import struct

T_CLASS = 1
T_CLASSREF = 2
T_BOOL = 3
T_U8 = 4
T_U16 = 5
T_U32 = 6
T_S32 = 10
T_F32 = 12

_SCALARS = {
    T_BOOL: "<B",
    T_U8: "<B",
    T_U16: "<H",
    T_U32: "<I",
    T_S32: "<i",
    T_F32: "<f",
}

PROP_SIZE = 24


class Prop:
    def __init__(self, name, type_id, attr, size):
        self.name = name
        self.type_id = type_id
        self.attr = attr
        self.size = size


class ClassDef:
    def __init__(self, dti, props):
        self.dti = dti
        self.props = props


class Obj:
    def __init__(self, class_index, values):
        self.class_index = class_index
        self.values = values

    def __getitem__(self, name):
        value = self.values[name]
        return value[0] if len(value) == 1 else value

    def __setitem__(self, name, value):
        self.values[name] = value if isinstance(value, list) else [value]


class Xfs:
    def __init__(self, header, classes, root):
        self.header = header
        self.classes = classes
        self.root = root

    @classmethod
    def load(cls, path):
        with open(path, "rb") as handle:
            return cls.parse(handle.read())

    @classmethod
    def parse(cls, blob):
        if blob[:4] != b"XFS\0":
            raise ValueError("not an XFS file")
        version, = struct.unpack_from("<H", blob, 4)
        if version != 15:
            raise ValueError("unsupported XFS version %d" % version)
        header = blob[4:16]
        class_count, def_size = struct.unpack_from("<II", blob, 16)
        base = 0x18
        offsets = struct.unpack_from("<%dI" % class_count, blob, base)

        def name_at(offset):
            start = base + offset
            return blob[start:blob.index(b"\0", start)].decode()

        classes = []
        for offset in offsets:
            dti, count = struct.unpack_from("<II", blob, base + offset)
            props = []
            for index in range(count):
                at = base + offset + 8 + index * PROP_SIZE
                name_off, type_id, attr, size = struct.unpack_from("<IBBH", blob, at)
                props.append(Prop(name_at(name_off), type_id, attr, size))
            classes.append(ClassDef(dti, props))
        reader = _Reader(blob, base + def_size, classes)
        root = reader.obj()
        if reader.at != len(blob):
            raise ValueError("trailing bytes after the root object")
        return cls(header, classes, root)

    def build(self):
        names = []
        name_offsets = {}
        for item in self.classes:
            for prop in item.props:
                if prop.name not in name_offsets:
                    name_offsets[prop.name] = None
                    names.append(prop.name)
        table_size = 4 * len(self.classes)
        defs = bytearray()
        class_offsets = []
        for item in self.classes:
            class_offsets.append(table_size + len(defs))
            defs += struct.pack("<II", item.dti, len(item.props))
            defs += b"\0" * (PROP_SIZE * len(item.props))
        strings = bytearray()
        string_base = table_size + len(defs)
        for name in names:
            name_offsets[name] = string_base + len(strings)
            strings += name.encode() + b"\0"
        for item, offset in zip(self.classes, class_offsets):
            for index, prop in enumerate(item.props):
                at = offset - table_size + 8 + index * PROP_SIZE
                struct.pack_into("<IBBH", defs, at, name_offsets[prop.name], prop.type_id, prop.attr, prop.size)
        definition = struct.pack("<%dI" % len(self.classes), *class_offsets) + defs + strings
        writer = _Writer(self.classes)
        writer.obj(self.root)
        head = b"XFS\0" + self.header + struct.pack("<II", len(self.classes), len(definition))
        return head + definition + bytes(writer.out)

    def save(self, path):
        with open(path, "wb") as handle:
            handle.write(self.build())


class _Reader:
    def __init__(self, blob, at, classes):
        self.blob = blob
        self.at = at
        self.classes = classes

    def take(self, fmt):
        value = struct.unpack_from(fmt, self.blob, self.at)
        self.at += struct.calcsize(fmt)
        return value[0]

    def obj(self):
        tag = self.take("<H")
        self.take("<H")
        if not tag & 1:
            raise ValueError("unsupported object tag %04X at %X" % (tag, self.at - 4))
        class_index = tag >> 1
        end = self.at + self.take("<I")
        values = {}
        for prop in self.classes[class_index].props:
            count = self.take("<I")
            items = []
            for _ in range(count):
                if prop.type_id in (T_CLASS, T_CLASSREF):
                    items.append(self.obj())
                elif prop.type_id in _SCALARS:
                    items.append(self.take(_SCALARS[prop.type_id]))
                else:
                    raise ValueError("unsupported property type %d (%s)" % (prop.type_id, prop.name))
            values[prop.name] = items
        if self.at != end:
            raise ValueError("object size mismatch at %X" % self.at)
        return Obj(class_index, values)


class _Writer:
    def __init__(self, classes):
        self.classes = classes
        self.out = bytearray()
        self.next_id = 0

    def obj(self, item):
        self.out += struct.pack("<HH", item.class_index << 1 | 1, self.next_id)
        self.next_id += 1
        size_at = len(self.out)
        self.out += b"\0\0\0\0"
        for prop in self.classes[item.class_index].props:
            values = item.values.get(prop.name, [])
            self.out += struct.pack("<I", len(values))
            for value in values:
                if prop.type_id in (T_CLASS, T_CLASSREF):
                    self.obj(value)
                else:
                    self.out += struct.pack(_SCALARS[prop.type_id], value)
        struct.pack_into("<I", self.out, size_at, len(self.out) - size_at)
