"""publish.py's server side (python -I tools/release/publish_test.py).

stable: against an in-memory update server that keeps the Worker's rules
(tools/release/worker/src/index.js): prune refuses anything a live
latest.json names, retire only in the private bucket.
portable: against the VPS's own store script (server/deploy/swbfo-updates.py)
on a temporary folder, run as publish.py runs it over ssh.
"""
import hashlib
import io
import json
import os
import subprocess
import sys
import tarfile
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import publish  # noqa: E402

GB = 10**9
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
STORE_SCRIPT = os.path.join(ROOT, "server", "deploy", "swbfo-updates.py")


class FakeServer:
    def __init__(self, area, budget, others=0):
        self.area = area
        self.objects = {}  # key -> bytes (blobs: just their size, as b"x" * n)
        self.calls = []
        self.peak = 0
        self.budget = budget
        self.others = others

    def size(self):
        return sum(len(v) for v in self.objects.values())

    def _store(self, key, data):
        self.objects[key] = data
        self.peak = max(self.peak, self.size())

    def guard(self):
        return {"writes_open": True,
                "usage": {"storage_bytes": self.others + self.size(), "class_a": 0,
                          "buckets": {publish.BUCKETS[self.area]: self.size()}},
                "budgets": {"storage_bytes": self.budget, "class_a": 800_000}}

    def listing(self, prefix="blobs/"):
        return {k: len(v) for k, v in self.objects.items() if k.startswith(prefix)}

    def live_manifest(self, channel):
        body = self.objects.get("channels/%s/latest.json" % channel)
        return json.loads(body) if body else None

    def _live(self):
        hashes, manifests = set(), set()
        for k, v in self.objects.items():
            if k.endswith("/latest.json"):
                m = json.loads(v)
                hashes |= {f["sha256"] for f in m["files"]}
                d = k[:-len("latest.json")]
                manifests |= {d + m["version"] + ".json", d + m["version"] + ".json.sig"}
        return hashes, manifests

    def prune(self, keys):
        self.calls.append(("prune", list(keys)))
        hashes, manifests = self._live()
        if any((k[-64:] in hashes) if k.startswith("blobs/") else (k in manifests or "/latest." in k) for k in keys):
            raise AssertionError("the Worker would refuse this prune (409): %s" % keys)
        for k in keys:
            self.objects.pop(k, None)

    def retire(self, channel):
        self.calls.append(("retire", channel))
        if self.area != "private":
            raise AssertionError("the Worker refuses to retire a public channel (403)")
        for e in ("latest.json", "latest.json.sig"):
            self.objects.pop("channels/%s/%s" % (channel, e), None)

    def put_file(self, key, path):
        self.calls.append(("put", key))
        with open(path, "rb") as f:
            self._store(key, f.read())

    def put_bytes(self, key, data):
        self.calls.append(("put", key))
        self._store(key, data)


def blob_key(h):
    return "blobs/%s/%s" % (h[:2], h)


class PublishTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.stage = self.tmp.name

    def tearDown(self):
        self.tmp.cleanup()

    def release(self, channel, version, contents):
        """Stages {path: bytes} and returns (files, body, sig) as main() makes them."""
        files = []
        for path, data in sorted(contents.items()):
            full = os.path.join(self.stage, version, *path.split("/"))
            os.makedirs(os.path.dirname(full), exist_ok=True)
            with open(full, "wb") as f:
                f.write(data)
            files.append({"path": version + "/" + path, "sha256": hashlib.sha256(data).hexdigest(), "size": len(data)})
        body = (json.dumps({"format": 1, "channel": channel, "version": version, "files": files}) + "\n").encode()
        return files, body, b"0" * 128

    def run_publish(self, server, channel, version, contents, keep_old=False):
        files, body, sig = self.release(channel, version, contents)
        publish.publish(server, publish.AREAS[channel], channel, version, files, body, sig, self.stage,
                        keep_old=keep_old, threads=2)
        return files

    def assert_live(self, server, channel, version, files):
        self.assertEqual(server.live_manifest(channel)["version"], version)
        for f in files:
            self.assertIn(blob_key(f["sha256"]), server.objects)

    def test_stable_keeps_the_live_release_while_the_new_one_uploads(self):
        s = FakeServer("public", budget=100_000)
        v1 = self.run_publish(s, "stable", "1", {"a": b"A" * 3000})
        v2 = self.run_publish(s, "stable", "2", {"b": b"B" * 3000})
        s.calls.clear()
        v3 = self.run_publish(s, "stable", "3", {"c": b"C" * 3000})
        self.assertNotIn("retire", [c[0] for c in s.calls])
        self.assert_live(s, "stable", "3", v3)
        self.assertIn(blob_key(v2[0]["sha256"]), s.objects)  # the previous live release's: kept
        self.assertNotIn(blob_key(v1[0]["sha256"]), s.objects)  # older: gone
        self.assertIn("channels/stable/2.json", s.objects)
        self.assertNotIn("channels/stable/1.json", s.objects)

    def test_stable_refuses_rather_than_drop_the_live_release(self):
        s = FakeServer("public", budget=100_000)
        self.run_publish(s, "stable", "1", {"a": b"A" * 3000})
        s.calls.clear()
        s.budget = 6000
        with self.assertRaises(SystemExit):
            self.run_publish(s, "stable", "2", {"b": b"B" * 4000})
        self.assertEqual(s.live_manifest("stable")["version"], "1")
        self.assertNotIn("retire", [c[0] for c in s.calls])

    def test_keep_old_deletes_nothing(self):
        s = FakeServer("public", budget=100_000)
        old = self.run_publish(s, "stable", "1", {"a": b"A" * 3000})
        self.run_publish(s, "stable", "2", {"b": b"B" * 3000})
        s.calls.clear()
        self.run_publish(s, "stable", "3", {"c": b"C" * 3000}, keep_old=True)
        self.assertEqual({c[0] for c in s.calls}, {"put"})
        self.assertIn(blob_key(old[0]["sha256"]), s.objects)

    def test_old_manifests(self):
        keys = ["channels/portable/%s" % n for n in
                ("latest.json", "latest.json.sig", "1.json", "1.json.sig", "2.json", "2.json.sig")]
        keys.append("channels/stable/1.json")
        self.assertEqual(publish.old_manifests(keys, "portable", {"2"}),
                         ["channels/portable/1.json", "channels/portable/1.json.sig"])


class RecordingStore(publish.VpsStore):
    """The VPS's store on a local folder; remembers what each publish uploaded."""

    def __init__(self, root):
        super().__init__([sys.executable, "-I", STORE_SCRIPT, "--root", root])
        self.root = root
        self.uploaded = []

    def receive(self, items):
        self.uploaded += [h for h, _ in items]
        super().receive(items)

    def path(self, key):
        return os.path.join(self.root, "private", *key.split("/"))


class PortableVpsTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.stage = os.path.join(self.tmp.name, "stage")
        self.store = RecordingStore(os.path.join(self.tmp.name, "srv"))

    def tearDown(self):
        self.tmp.cleanup()

    release = PublishTest.release

    def run_publish(self, version, contents, keep_old=False, channel="portable"):
        files, body, sig = self.release(channel, version, contents)
        self.store.uploaded = []
        publish.publish_vps(self.store, channel, version, files, body, sig, self.stage, keep_old=keep_old, threads=3)
        return files, body

    def live(self, channel="portable"):
        with open(self.store.path("channels/%s/latest.json" % channel), "rb") as f:
            return f.read()

    def has_blob(self, h):
        return os.path.exists(self.store.path(blob_key(h)))

    def test_first_publish(self):
        files, body = self.run_publish("1", {"a": b"A" * 3000, "b": b"B" * 10, "c": b"C" * 7})
        self.assertEqual(self.live(), body)
        with open(self.store.path("channels/portable/latest.json.sig"), "rb") as f:
            self.assertEqual(f.read(), b"0" * 128 + b"\n")  # as swbfo_sign writes it
        self.assertTrue(os.path.exists(self.store.path("channels/portable/1.json")))
        for f in files:
            self.assertTrue(self.has_blob(f["sha256"]))
        self.assertEqual(sorted(self.store.uploaded), sorted(f["sha256"] for f in files))

    def test_only_missing_blobs_go_up(self):
        self.run_publish("1", {"shared": b"S" * 500, "a": b"A" * 300})
        files, _ = self.run_publish("2", {"shared": b"S" * 500, "b": b"B" * 300})
        self.assertEqual(self.store.uploaded, [hashlib.sha256(b"B" * 300).hexdigest()])

    def test_keeps_the_live_release_and_the_one_before(self):
        v1, _ = self.run_publish("1", {"a": b"A" * 100, "shared": b"S" * 50})
        v2, _ = self.run_publish("2", {"b": b"B" * 100, "shared": b"S" * 50})
        v3, body = self.run_publish("3", {"c": b"C" * 100, "shared": b"S" * 50})
        self.assertEqual(self.live(), body)
        self.assertFalse(self.has_blob(v1[0]["sha256"]))  # release 1's own blob
        self.assertFalse(os.path.exists(self.store.path("channels/portable/1.json")))
        self.assertFalse(os.path.exists(self.store.path("channels/portable/1.json.sig")))
        self.assertTrue(self.has_blob(v2[0]["sha256"]))  # the one before: a launcher partway through it
        self.assertTrue(os.path.exists(self.store.path("channels/portable/2.json")))
        self.assertTrue(all(self.has_blob(f["sha256"]) for f in v3))

    def test_another_channels_blobs_are_never_pruned(self):
        other, _ = self.run_publish("1", {"x": b"X" * 100}, channel="test")
        for v in ("1", "2", "3"):
            self.run_publish(v, {"a": v.encode() * 100})
        self.assertTrue(self.has_blob(other[0]["sha256"]))

    def test_keep_old_deletes_nothing(self):
        v1, _ = self.run_publish("1", {"a": b"A" * 100})
        self.run_publish("2", {"b": b"B" * 100})
        self.run_publish("3", {"c": b"C" * 100}, keep_old=True)
        self.assertTrue(self.has_blob(v1[0]["sha256"]))

    def test_a_manifest_whose_blobs_are_missing_is_refused(self):
        _, body1 = self.run_publish("1", {"a": b"A" * 100})
        files, body, sig = self.release("portable", "2", {"b": b"B" * 100})
        with self.assertRaises(RuntimeError) as e:
            self.store.manifest("portable", "2", body, sig)
        self.assertIn("aren't uploaded", str(e.exception))
        self.assertEqual(self.live(), body1)

    def test_a_corrupted_blob_is_refused(self):
        data = b"not what the name says"
        buf = io.BytesIO()
        with tarfile.open(fileobj=buf, mode="w") as tar:
            info = tarfile.TarInfo(blob_key("ab" + "0" * 62))
            info.size = len(data)
            tar.addfile(info, io.BytesIO(data))
        r = subprocess.run(self.store.command + ["receive"], input=buf.getvalue(), capture_output=True)
        self.assertNotEqual(r.returncode, 0)
        self.assertIn(b"corrupted", r.stderr)
        self.assertEqual(self.store.list()["blobs"], {})

    def test_nothing_but_blobs_is_received(self):
        buf = io.BytesIO()
        with tarfile.open(fileobj=buf, mode="w") as tar:
            info = tarfile.TarInfo("channels/portable/latest.json")
            info.size = 2
            tar.addfile(info, io.BytesIO(b"{}"))
        r = subprocess.run(self.store.command + ["receive"], input=buf.getvalue(), capture_output=True)
        self.assertNotEqual(r.returncode, 0)
        self.assertFalse(os.path.exists(self.store.path("channels/portable/latest.json")))

    def test_refuses_to_fill_the_disk(self):
        old = publish.DISK_FLOOR
        publish.DISK_FLOOR = 1e18
        try:
            with self.assertRaises(SystemExit) as e:
                self.run_publish("1", {"a": b"A" * 100})
        finally:
            publish.DISK_FLOOR = old
        self.assertIn("floor", str(e.exception))
        self.assertEqual(self.store.uploaded, [])

    def test_bootstraps_point_at_the_vps(self):
        self.assertIn("url = https://play.swbfo.com/private\n",
                      publish.launcher_cfg("portable", "https://swbfo-updates.example.workers.dev", "private"))
        self.assertIn("url = https://u.example/public\n", publish.launcher_cfg("stable", "https://u.example", "public"))


if __name__ == "__main__":
    unittest.main()
