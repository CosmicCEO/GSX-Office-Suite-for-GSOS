#!/usr/bin/env python3
import os, random, subprocess, sys, tempfile, unittest
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import mkprodos as M

class T(unittest.TestCase):
    def build(self, files, dirs=(), size="4M", vol="TEST.VOL", expect_ok=True):
        td = tempfile.mkdtemp(); self.addCleanup(__import__("shutil").rmtree, td)
        man = ["dir %s" % d for d in dirs]
        for i, (dest, data, ft, aux) in enumerate(files):
            hp = os.path.join(td, "f%d.bin" % i); open(hp, "wb").write(data); man.append("file f%d.bin %s %02X %04X" % (i, dest, ft, aux))
        mp = os.path.join(td, "m.txt"); open(mp, "w").write("\n".join(man) + "\n")
        out = os.path.join(td, "o.po"); mg = os.path.join(td, "o.2mg")
        r = subprocess.run([sys.executable, os.path.join(ROOT, "tools", "mkprodos.py"), "--volume", vol, "--size", size, "--manifest", mp, "--out", out, "--2mg", mg], capture_output=True, text=True)
        if not expect_ok: self.assertNotEqual(r.returncode, 0); return None, None
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr); return out, mg

    def test_sizes_roundtrip(self):
        rnd = random.Random(1); sizes = [0, 1, 511, 512, 513, 1024, 131071, 131072, 131073, 300000, 1000000]
        files = [("/F%d" % i, bytes(rnd.getrandbits(8) for _ in range(s)) if s < 5000 else rnd.randbytes(s), 0x06, i) for i, s in enumerate(sizes)]
        out, mg = self.build(files, size="8M")
        for img in (out, mg):
            vol, n, got = M.verify(img)
            self.assertEqual(vol, "TEST.VOL"); self.assertEqual(n, 16384)
            gd = {p: (t, a, d) for p, t, a, d in got}
            for dest, data, ft, aux in files: self.assertEqual(gd[dest], (ft, aux, data), dest)

    def test_dirs_and_many_entries(self):
        files = [("/APPS/DOC%02d" % i, b"x" * i, 0xF1, 1) for i in range(40)] + [("/APPS/SUB/DEEP", b"deep", 0x04, 0), ("/README", b"hi", 0x04, 0)]
        out, _ = self.build(files, dirs=["/APPS", "/APPS/SUB"])
        vol, n, got = M.verify(out); self.assertEqual(len(got), 42)
        self.assertIn("/APPS/SUB/DEEP", [g[0] for g in got])

    def test_max_size_and_reproducible(self):
        files = [("/A", b"a" * 70000, 0xB3, 0)]
        o1, m1 = self.build(files, size="32M"); o2, _ = self.build(files, size="32M")
        self.assertEqual(os.path.getsize(o1), 65535 * 512); self.assertEqual(open(o1, "rb").read(), open(o2, "rb").read())
        self.assertEqual(open(m1, "rb").read()[:4], b"2IMG"); M.verify(m1)
        self.assertEqual(os.path.getsize(m1), 64 + 65535 * 512)

    def test_verifier_catches_corruption(self):
        out, _ = self.build([("/A", b"a" * 3000, 4, 0)])
        d = bytearray(open(out, "rb").read())
        d[6 * 512] ^= 0x40                      # flip a bitmap bit
        bad = out + ".bad"; open(bad, "wb").write(d)
        with self.assertRaises(M.Bad): M.verify(bad)

    def test_rejects_bad_input(self):
        self.build([("/1BAD", b"x", 4, 0)], expect_ok=False)
        self.build([("/BIG", b"x" * (3 << 20), 4, 0)], size="1M", expect_ok=False)
        self.build([("/A", b"x", 4, 0)], size="33M", expect_ok=False)

if __name__ == "__main__": unittest.main()
