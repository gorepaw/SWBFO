"""publish.py's server side against an in-memory update server (python -I tools/release/publish_test.py).

The fake keeps the Worker's rules (tools/release/worker/src/index.js): prune
refuses anything a live latest.json names, retire only in the private bucket.
"""
import hashlib
import json
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import publish  # noqa: E402

GB = 10**9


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

    def test_portable_retires_the_live_release_before_uploading(self):
        s = FakeServer("private", budget=10000)
        old = self.run_publish(s, "portable", "1", {"a": b"A" * 3000, "shared": b"S" * 1000})
        s.calls.clear()
        # 3000 + 1000 live, 4500 new: both at once would be 8500 + manifests (over), one at a time fits.
        s.budget = 8000
        new = self.run_publish(s, "portable", "2", {"b": b"B" * 4500, "shared": b"S" * 1000})
        self.assert_live(s, "portable", "2", new)
        kinds = [c[0] for c in s.calls]
        self.assertEqual(kinds[0], "retire")
        self.assertLess(kinds.index("prune"), kinds.index("put"))
        self.assertEqual(s.calls[-1], ("put", "channels/portable/latest.json"))
        self.assertNotIn(blob_key(old[0]["sha256"]), s.objects)  # the old release's own blob
        self.assertNotIn("channels/portable/1.json", s.objects)  # and its manifest
        self.assertLess(s.peak, 8000)

    def test_portable_refuses_before_deleting_anything_if_it_cannot_fit(self):
        s = FakeServer("private", budget=100_000)
        self.run_publish(s, "portable", "1", {"a": b"A" * 3000})
        before = dict(s.objects)
        s.calls.clear()
        s.budget = 6000
        with self.assertRaises(SystemExit) as e:
            self.run_publish(s, "portable", "2", {"b": b"B" * 7000})
        self.assertIn("even with the live portable retired", str(e.exception))
        self.assertEqual(s.calls, [])
        self.assertEqual(s.objects, before)

    def test_portable_counts_the_other_buckets(self):
        s = FakeServer("private", budget=10000, others=6000)
        self.run_publish(s, "portable", "1", {"a": b"A" * 3000})
        s.calls.clear()
        with self.assertRaises(SystemExit):
            self.run_publish(s, "portable", "2", {"b": b"B" * 4500})
        self.assertEqual(s.calls, [])

    def test_portable_rerun_after_a_failed_publish(self):
        s = FakeServer("private", budget=100_000)
        self.run_publish(s, "portable", "1", {"a": b"A" * 3000})
        s.retire("portable")  # a publish that retired, pruned and then failed
        new = self.run_publish(s, "portable", "2", {"b": b"B" * 4000})
        self.assert_live(s, "portable", "2", new)
        self.assertEqual(sorted(k for k in s.objects if k.startswith("blobs/")), [blob_key(new[0]["sha256"])])

    def test_portable_first_publish(self):
        s = FakeServer("private", budget=100_000)
        new = self.run_publish(s, "portable", "1", {"a": b"A" * 3000})
        self.assert_live(s, "portable", "1", new)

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
        s = FakeServer("private", budget=100_000)
        old = self.run_publish(s, "portable", "1", {"a": b"A" * 3000})
        s.calls.clear()
        self.run_publish(s, "portable", "2", {"b": b"B" * 3000}, keep_old=True)
        self.assertEqual({c[0] for c in s.calls}, {"put"})
        self.assertIn(blob_key(old[0]["sha256"]), s.objects)

    def test_old_manifests(self):
        keys = ["channels/portable/%s" % n for n in
                ("latest.json", "latest.json.sig", "1.json", "1.json.sig", "2.json", "2.json.sig")]
        keys.append("channels/stable/1.json")
        self.assertEqual(publish.old_manifests(keys, "portable", {"2"}),
                         ["channels/portable/1.json", "channels/portable/1.json.sig"])


if __name__ == "__main__":
    unittest.main()
