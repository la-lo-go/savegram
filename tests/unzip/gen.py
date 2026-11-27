"""Make the test ZIP files. usage: gen.py OUTDIR
Valid files come from real tools (Python zipfile, Info-ZIP zip). Hostile files come from a hand-made builder."""
import io, os, random, struct, subprocess, sys, zlib, zipfile

out = sys.argv[1]
os.makedirs(out, exist_ok=True)
random.seed(7)


def save(name, data):
    with open(os.path.join(out, name), "wb") as f:
        f.write(data)


def raw_deflate(data):
    c = zlib.compressobj(6, zlib.DEFLATED, -15)
    return c.compress(data) + c.flush()


def entry(name, data=b"", method=8, **kw):
    """One entry for build(). Every field can be overridden to make hostile files."""
    name = name.encode() if isinstance(name, str) else name
    cdata = kw.pop("cdata", None)
    if cdata is None:
        cdata = raw_deflate(data) if method == 8 else data
    e = dict(name=name, method=method, flags=0, crc=zlib.crc32(data), csize=len(cdata), usize=len(data),
             extra=b"", cextra=b"", cdata=cdata, offset=None, version=20, disk=0)
    e.update(kw)
    return e


def build(entries, comment=b"", **eo):
    body, central = b"", b""
    for e in entries:
        off = len(body) if e["offset"] is None else e["offset"]
        lh = struct.pack("<IHHHHHIIIHH", 0x04034B50, e["version"], e["flags"], e["method"], 0, 0x21, e["crc"],
                         e.get("lcsize", e["csize"]), e.get("lusize", e["usize"]), len(e["name"]), len(e["extra"]))
        body += lh + e["name"] + e["extra"] + e["cdata"]
        central += struct.pack("<IHHHHHHIIIHHHHHII", 0x02014B50, 20, e["version"], e["flags"], e["method"], 0, 0x21,
                               e["crc"], e["csize"], e["usize"], len(e["name"]), len(e["cextra"]), 0, e["disk"], 0, 0,
                               off) + e["name"] + e["cextra"]
        # local offsets are tracked in the body length; "offset" only changes the central copy
    n = eo.get("count", len(entries))
    cd_off = eo.get("cd_off", len(body))
    cd_size = eo.get("cd_size", len(central) + eo.get("cd_delta", 0))
    eocd = struct.pack("<IHHHHIIH", 0x06054B50, eo.get("disk", 0), eo.get("cd_disk", 0), eo.get("count_disk", n), n,
                       cd_size, cd_off, eo.get("comment_len", len(comment))) + comment
    return body + central + eocd


def good(name, data=b"hello save data\n", **kw):
    return entry(name, data, **kw)


# ---- valid files from real tools -------------------------------------------------------------
big = bytes(random.getrandbits(8) for _ in range(300000)) + b"A" * 700000
text = b"save data line\n" * 20000
files = {"zeros4m.bin": b"\0" * (4 << 20), "exact64k.bin": os.urandom(65536), "a/b/c.dat": big, "root.txt": b"root file\n", "empty.bin": b"", "Pokémon Púrpura [Niño]/ñ.dat": text}

for n, d in files.items():  # the expected content of every extracted file
    os.makedirs(os.path.dirname(os.path.join(out, "expected", n)), exist_ok=True)
    open(os.path.join(out, "expected", n), "wb").write(d)

for tag, comp in (("py_deflate", zipfile.ZIP_DEFLATED), ("py_stored", zipfile.ZIP_STORED)):
    with zipfile.ZipFile(os.path.join(out, tag + ".zip"), "w", comp) as z:
        z.writestr("dir/", b"")
        for n, d in files.items():
            z.writestr(n, d)

# Data descriptors (flag bit 3): write to a stream that cannot seek (Windows Explorer, "zip -" do the same)
class NoSeek(io.RawIOBase):
    def __init__(self): self.buf = bytearray()
    def writable(self): return True
    def write(self, b): self.buf += b; return len(b)

ns = NoSeek()
with zipfile.ZipFile(ns, "w", zipfile.ZIP_DEFLATED) as z:
    for n, d in files.items():
        zi = zipfile.ZipInfo(n)
        zi.compress_type = zipfile.ZIP_DEFLATED
        with z.open(zi, "w") as w:
            w.write(d)
save("py_descriptor.zip", bytes(ns.buf))

# Extra fields: extended timestamp (0x5455), unix uid/gid (0x7875), Info-ZIP unicode path (0x7075)
with zipfile.ZipFile(os.path.join(out, "py_extra.zip"), "w", zipfile.ZIP_DEFLATED) as z:
    for n, d in files.items():
        zi = zipfile.ZipInfo(n)
        zi.compress_type = zipfile.ZIP_DEFLATED
        zi.extra = struct.pack("<HHBI", 0x5455, 5, 1, 1700000000) + struct.pack("<HHBBIBI", 0x7875, 11, 1, 4, 1000, 4, 1000)
        z.writestr(zi, d)

with zipfile.ZipFile(os.path.join(out, "py_comment.zip"), "w", zipfile.ZIP_DEFLATED) as z:
    z.comment = b"made by a PC tool"
    z.writestr("root.txt", files["root.txt"])
with zipfile.ZipFile(os.path.join(out, "py_comment_max.zip"), "w") as z:
    z.comment = b"x" * 65535
    z.writestr("root.txt", files["root.txt"])

# Info-ZIP: real files on disk, with and without data descriptors (zip reading from a pipe)
src = os.path.join(out, "src")
os.makedirs(src + "/sub", exist_ok=True)
open(src + "/root.txt", "wb").write(files["root.txt"])
open(src + "/sub/big.dat", "wb").write(big)
subprocess.run(["zip", "-q", "-r", os.path.join(out, "infozip.zip"), "root.txt", "sub"], cwd=src, check=True)
p = subprocess.run(["zip", "-q", "-", "root.txt"], cwd=src, check=True, stdout=subprocess.PIPE)
save("infozip_pipe.zip", p.stdout)  # data descriptor
subprocess.run(["zip", "-q", "-0", os.path.join(out, "infozip_stored.zip"), "root.txt"], cwd=src, check=True)

# Sizes just above a 64 KiB multiple at several levels: inflate can still have output when all the input is used
edge = []
for n in range(65537, 65543):
    edge.append(("zeros_%d_l1" % n, b"\0" * n, 1))
edge += [("zeros_262274_l1", b"\0" * 262274, 1), ("zeros_393432_def", b"\0" * 393432, None),
         ("zeros_131073_l9", b"\0" * 131073, 9)]
for lvl in (1, 6, 9):
    edge.append(("abab_131188_l%d" % lvl, (b"ab" * 70000)[:131188], lvl))
for n in (65535, 65536, 65537, 65600, 131071, 131072, 131073, 131200, 196609):
    for lvl in (1, 6):
        edge.append(("rnd_%d_l%d" % (n, lvl), os.urandom(n), lvl))
os.makedirs(os.path.join(out, "edge_expected"), exist_ok=True)
with zipfile.ZipFile(os.path.join(out, "edge_py.zip"), "w") as z:
    for n, d, lvl in edge:
        open(os.path.join(out, "edge_expected", n), "wb").write(d)
        z.writestr(n, d, compress_type=zipfile.ZIP_DEFLATED, compresslevel=lvl)

# empty archive, empty deflate entry with a 2 byte stream, stored comment trick
save("empty_archive.zip", build([]))
save("comment_fake_eocd.zip", build([good("a.txt")], comment=b"PK\x05\x06" + b"\0" * 18 + b"tail"))
save("limit_10000.zip", build([entry("f%05d" % i, b"", 0) for i in range(10000)]))

# ---- hostile and broken files -----------------------------------------------------------------
save("bad_not_zip.zip", os.urandom(100))
save("bad_tiny.zip", b"PK\x05\x06")
save("bad_zero_bytes.zip", b"")
save("bad_eocd_far.zip", build([good("a.txt")]) + b"\0" * 70000)
save("bad_comment_len.zip", build([good("a.txt")], comment_len=40))
save("bad_cd_off_beyond.zip", build([good("a.txt")], cd_off=100000))
save("bad_cd_size_beyond.zip", build([good("a.txt")], cd_size=100000))
save("bad_cd_overlap_eocd.zip", build([good("a.txt")], cd_delta=10))
save("bad_count_more.zip", build([good("a.txt"), good("b.txt")], count=3))
save("bad_count_less.zip", build([good("a.txt"), good("b.txt")], count=1))
z = bytearray(build([good("a.txt")]))
i = z.index(b"PK\x01\x02"); z[i:i + 4] = b"XXXX"
save("bad_cd_sig.zip", bytes(z))
z = bytearray(build([good("a.txt")]))
i = z.index(b"PK\x01\x02"); struct.pack_into("<H", z, i + 28, 5000)  # name length past the end
save("bad_cd_name_len.zip", bytes(z))
save("bad_offset_beyond.zip", build([good("a.txt", offset=900000)]))
save("bad_csize_beyond.zip", build([good("a.txt", csize=900000)]))
z = bytearray(build([good("a.txt")])); z[0:4] = b"XXXX"
save("bad_local_sig.zip", bytes(z))
z = bytearray(build([good("a.txt")])); struct.pack_into("<H", z, 28, 60000)  # local extra length past the data
save("bad_local_extra_len.zip", bytes(z))

save("zip64_eocd_count.zip", build([good("a.txt")], count=0xFFFF))
save("zip64_eocd_offset.zip", build([good("a.txt")], cd_off=0xFFFFFFFF))
save("zip64_eocd_size.zip", build([good("a.txt")], cd_size=0xFFFFFFFF))
z = build([good("a.txt")])
j = z.rindex(b"PK\x05\x06")
loc = struct.pack("<IIQI", 0x07064B50, 0, j - 56, 1)
rec = struct.pack("<IQHHIIQQQQ", 0x06064B50, 44, 45, 45, 0, 0, 1, 1, 0, 0)
save("zip64_locator.zip", z[:j] + rec + loc + z[j:])
save("zip64_csize.zip", build([good("a.txt", csize=0xFFFFFFFF)]))
save("zip64_usize.zip", build([good("a.txt", usize=0xFFFFFFFF)]))
save("zip64_offset.zip", build([good("a.txt", offset=0xFFFFFFFF)]))
save("enc_flag.zip", build([good("a.txt", flags=1)]))
save("enc_strong.zip", build([good("a.txt", flags=0x41)]))
for m in (1, 6, 9, 12, 14, 93, 99):
    save("method_%d.zip" % m, build([good("a.txt", method=m)]))
save("multi_disk_eocd.zip", build([good("a.txt")], disk=1))
save("multi_disk_cd.zip", build([good("a.txt")], cd_disk=1))
save("multi_disk_count.zip", build([good("a.txt")], count_disk=0))
save("multi_disk_entry.zip", build([good("a.txt", disk=1)]))
save("too_many_entries.zip", build([entry("f%05d" % i, b"", 0) for i in range(10001)]))

# Zip bombs that lie in the central directory (the data is never inflated)
junk = lambda n: os.urandom(n)
mib = 1 << 20
save("total_over_1gib.zip", build([entry("b%d" % i, method=8, cdata=junk(500 * 1024), usize=400 * mib, crc=0)
                                   for i in range(3)]))
save("single_over_1gib.zip", build([entry("b", method=8, cdata=junk(3 * mib), usize=2048 * mib, crc=0)]))
save("total_at_1gib.zip", build([entry("b%d" % i, method=8, cdata=junk(600 * 1024), usize=512 * mib, crc=0)
                                 for i in range(2)]))
save("ratio_over_ok.zip", build([entry("b", method=8, cdata=junk(100), usize=2 * mib, crc=0)]))
# The ratio is not limited. The real data decides: 60 MiB of zeros (about 1030:1) is a valid entry, and a
# stream that is bigger than the declared size must stop at the declared size.
save("zeros_real.zip", build([entry("zeros", b"\0" * (60 * mib))]))
save("lie_bomb.zip", build([entry("zeros", b"\0" * (60 * mib), usize=1000)]))
save("stored_size_mismatch.zip", build([entry("a", b"abcd", 0, usize=3)]))

# Data problems found while extracting
save("crc_bad.zip", build([good("a.txt", crc=0x12345678)]))
data = b"0123456789" * 1000
save("crc_bad_stored.zip", build([entry("a.txt", data, 0, crc=1)]))
save("usize_bigger.zip", build([entry("a.txt", data, 8, usize=len(data) + 5)]))
save("usize_smaller.zip", build([entry("a.txt", data, 8, usize=len(data) - 5)]))
save("inflate_garbage.zip", build([entry("a.txt", method=8, cdata=b"\xff" * 50, usize=1000, crc=0)]))
c = raw_deflate(os.urandom(200000))
save("inflate_cut.zip", build([entry("a.txt", method=8, cdata=c[:len(c) // 2], usize=200000, crc=0)]))
# offsets and sizes near the 32-bit limit (no overflow, no ZIP64 value 0xFFFFFFFF)
save("near_offset.zip", build([good("a.txt", offset=0xFFFFFFFE)]))
save("near_csize.zip", build([entry("a", b"x", 0, csize=0xFFFFFFFE, usize=0xFFFFFFFE)]))
save("near_usize.zip", build([good("a.txt", usize=0xFFFFFFFE)]))
# two entries that share one data block (the central offset of the second points to the first)
save("shared_ok.zip", build([good("one.txt"), good("two.txt", offset=0)]))
save("shared_bomb.zip", build([entry("s%d" % i, method=8, cdata=junk(500 * 1024), usize=400 * mib, crc=0,
                                     offset=0) for i in range(3)]))
# a file and a directory with the same path
save("name_file_and_dir.zip", build([entry("dir/", b"", 0), entry("dir", b"x", 0)]))
# minizip style: ZIP64 local header (sizes 0xFFFFFFFF and extra field 0x0001), normal central sizes
zd = entry("a.txt", text, 8, version=45)
zd["lcsize"] = zd["lusize"] = 0xFFFFFFFF
zd["extra"] = struct.pack("<HHQQ", 1, 16, len(text), zd["csize"])
save("zip64_local.zip", build([zd]))
# the local extra field moves the data start so that the data would end inside the central directory
z = bytearray(build([good("a.txt")])); struct.pack_into("<H", z, 28, 20)
save("bad_local_overlap_cd.zip", bytes(z))
save("deflate_empty_nodata.zip", build([entry("a.txt", b"", 8, cdata=b"")]))
save("crc_bad_empty.zip", build([entry("a.txt", b"", 8, cdata=b"", crc=5)]))
save("deflate_empty_stream.zip", build([entry("a.txt", b"", 8)]))
big2 = bytes(random.getrandbits(8) for _ in range(200000)) * 15  # 3 MB, several 64 KiB chunks
save("cancel.zip", build([entry("big.dat", big2, 8), entry("big_stored.dat", big2, 0)]))

# Names
names = {"abs": b"/etc/passwd", "drive": b"C:/x", "drive_rel": b"C:x", "dotdot_mid": b"a/../b", "dotdot": b"../x",
         "dotdot_only": b"..", "dotdot_dir": b"a/..", "backslash": b"a\\b", "backslash_dotdot": b"..\\x",
         "empty": b"", "colon_abs": b"sdmc:/x", "colon_mid": b"a/b:c", "doubleslash": b"a//b", "nul": b"x\0y", "dot": b"./a", "slash_only": b"/", "dot_end": b"a/."}
for k, v in names.items():
    save("name_%s.zip" % k, build([entry(v, b"x", 0)]))
save("name_dup.zip", build([entry("a.txt", b"1", 0), entry("a.txt", b"2", 0)]))
save("name_ok.zip", build([entry("Zelda [Usuario]/sub/f.bin", b"x", 0), entry("Pokémon/ñ.dat".encode(), b"y", 0),
                           entry("d/", b"", 0), entry("..hidden", b"z", 0), entry("a..b/c...d", b"w", 0)]))
print("fixtures written to", out)
