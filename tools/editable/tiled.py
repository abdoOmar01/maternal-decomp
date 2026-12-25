"""Reads and writes the files of Tiled (https://www.mapeditor.org/)."""
import base64
import gzip
import os
import xml.etree.ElementTree as ET
import zlib

from .common import Mistake, write


def save_tileset(folder, name, image, tile, columns, count, width, height):
    write(folder, name, '<?xml version="1.0" encoding="UTF-8"?>\n'
          '<tileset version="1.10" name="%s" tilewidth="%d" tileheight="%d" tilecount="%d" columns="%d">\n'
          ' <image source="%s" width="%d" height="%d"/>\n</tileset>\n' % (
              os.path.splitext(os.path.basename(name))[0], tile, tile, count, columns, image, width, height))


def save_map(folder, name, size, tile, tilesets, layers, objects=None):
    """tilesets: (first number, file); layers: (name, rows, more attributes); objects: ET element"""
    w, h = size
    root = ET.Element("map", version="1.10", orientation="orthogonal", renderorder="right-down", width=str(w), height=str(h),
                      tilewidth=str(tile), tileheight=str(tile), infinite="0", nextlayerid=str(len(layers) + 2), nextobjectid="10000")
    for first, source in tilesets:
        ET.SubElement(root, "tileset", firstgid=str(first), source=source)
    for i, (layer, rows, more) in enumerate(layers):
        e = ET.SubElement(root, "layer", id=str(i + 1), name=layer, width=str(w), height=str(h), **more)
        data = ET.SubElement(e, "data", encoding="csv")
        data.text = "\n" + ",\n".join(",".join(map(str, r)) for r in rows) + "\n"
    if objects is not None:
        objects.set("id", str(len(layers) + 1))
        root.append(objects)
    for i, e in enumerate(root):
        e.tail = "\n" if i == len(root) - 1 else "\n "
    root.text = "\n "
    write(folder, name, '<?xml version="1.0" encoding="UTF-8"?>\n' + ET.tostring(root, encoding="unicode") + "\n")


class Map:
    def __init__(self, folder, name, size):
        self.name = name
        try:
            root = ET.parse(os.path.join(folder, name)).getroot()
        except ET.ParseError as e:
            raise Mistake("%s: %s" % (name, e))
        if root.get("infinite") == "1" or (int(root.get("width")), int(root.get("height"))) != size:
            raise Mistake("%s: the size must stay %d x %d" % ((name,) + size))
        self.size = size
        self.tilesets = sorted((int(t.get("firstgid")), os.path.basename(t.get("source") or "")) for t in root.findall("tileset"))
        self.layers = {e.get("name"): self.numbers(e) for e in root.findall("layer")}
        self.groups = root.findall("objectgroup")

    def numbers(self, layer):
        data = layer.find("data")
        kind, packed = data.get("encoding"), data.get("compression")
        if kind == "csv":
            n = [int(x) for x in data.text.replace("\n", "").split(",") if x.strip()]
        elif kind == "base64" and packed in (None, "", "zlib", "gzip"):
            raw = base64.b64decode(data.text.strip())
            raw = zlib.decompress(raw) if packed == "zlib" else gzip.decompress(raw) if packed == "gzip" else raw
            n = [int.from_bytes(raw[i:i + 4], "little") for i in range(0, len(raw), 4)]
        else:
            raise Mistake("%s: set the map's tile layer format to CSV" % self.name)
        w, h = self.size
        if len(n) != w * h:
            raise Mistake("%s, layer %s: %d tiles instead of %d" % (self.name, layer.get("name"), len(n), w * h))
        return [n[i:i + w] for i in range(0, w * h, w)]

    def layer(self, name):
        if name not in self.layers:
            raise Mistake("%s: the layer %r is missing" % (self.name, name))
        return self.layers[name]

    def tile(self, gid, x, y):
        """-> (tileset file, number in it), None = empty"""
        if not gid:
            return None
        if gid >> 28:
            raise Mistake("%s: the tile at column %d, row %d is mirrored or turned, the game cannot do that" % (self.name, x, y))
        for first, source in reversed(self.tilesets):
            if gid >= first:
                return source, gid - first
        raise Mistake("%s: unknown tile %d" % (self.name, gid))
