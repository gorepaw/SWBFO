"""Publish a staged build to a release channel on the update server (docs/DISTRIBUTION.md).

  set SWBFO_PUBLISH_TOKEN=...
  python -I tools/release/publish.py --stage E:\\swbfo_stage\\player --channel stable --version 2026.11.28.1
  python -I tools/release/publish.py --stage E:\\swbfo_stage\\portable --channel portable --version ...

stable    the player build: game, tools, recipe, launcher; never imported_assets.
          Served from the Worker's /public area.
portable  the developer's portable build: the same plus game/imported_assets.
          Served from /private, only with the portable token. Never public.

Every file becomes a blob named by its SHA-256 (uploaded once, ever); the
channel's manifest lists path, hash and size, is signed with the release key
(swbfo_sign), and goes up last, so a half-finished publish is never live.

Before uploading, the blobs neither the live release nor this one uses (older
releases'), and older releases' versioned manifests, are deleted (the Worker's
/prune, which itself refuses anything live), so a channel's bucket holds about one release plus the
changes of the next and stays within the storage budget: the portable build
can go out with every release. The live release keeps all its files while
this one uploads, and after it (a copy partway through updating to it still
finds them) until the next publish. --keep-old skips the deleting.

Also
writes, next to the stage folder, what players download: for stable,
SWBFO-Setup.exe (launcher.exe with its launcher.cfg appended: run, it installs
itself; launcher/install.h), for portable the bootstrap zip (launcher.exe +
launcher.cfg + portable.flag; the portable token is never in it).
"""
import struct
import argparse
import concurrent.futures
import hashlib
import json
import os
import subprocess
import sys
import urllib.error
import urllib.request
import zipfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
DEFAULT_URL = os.environ.get("SWBFO_UPDATE_URL", "")
DEFAULT_KEY = os.path.join(os.path.expanduser("~"), ".swbfo", "release_ed25519.key")
DEFAULT_SIGN = r"E:\swbfo_build\release\launcher\Release\swbfo_sign.exe"
AREAS = {"stable": "public", "portable": "private"}
BUCKETS = {"public": "swbfo-public", "private": "swbfo-private"}  # tools/release/worker/wrangler.jsonc

# Never published: per-install state, local databases, the bootstrap-only files.
SKIP_TOP = {"state", "launcher.cfg", "portable.flag", "portable.token", "launcher.old.exe"}
SKIP_EXT = (".sqlite", ".sqlite-shm", ".sqlite-wal", ".log", ".pdb", ".tmp", ".part")


def files_to_publish(stage, with_assets):
    out = []
    for d, dirs, files in os.walk(stage):
        rel_dir = os.path.relpath(d, stage).replace("\\", "/")
        rel_dir = "" if rel_dir == "." else rel_dir + "/"
        if rel_dir == "":
            dirs[:] = [x for x in dirs if x not in SKIP_TOP]
        if rel_dir == "game/":
            dirs[:] = [x for x in dirs if with_assets or x != "imported_assets"]
        for f in files:
            rel = rel_dir + f
            if rel in SKIP_TOP or f.lower().endswith(SKIP_EXT):
                continue
            out.append(rel)
    return sorted(out)


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


class Server:
    def __init__(self, url, area, token):
        self.base = url.rstrip("/") + "/" + area
        self.token = token

    def _req(self, method, key, data=None, length=None):
        req = urllib.request.Request(self.base + "/" + key, data=data, method=method)
        req.add_header("Authorization", "Bearer " + self.token)
        req.add_header("User-Agent", "swbfo-publish/1")
        if length is not None:
            req.add_header("Content-Length", str(length))
        return urllib.request.urlopen(req, timeout=300)

    def guard(self):
        """The Worker's usage guard verdict (src/guard.js)."""
        req = urllib.request.Request(self.base.rsplit("/", 1)[0] + "/guard", method="GET")
        req.add_header("Authorization", "Bearer " + self.token)
        req.add_header("User-Agent", "swbfo-publish/1")
        with urllib.request.urlopen(req, timeout=60) as r:
            return json.load(r)

    def listing(self, prefix="blobs/"):
        """{key: size} under prefix (blobs/ or channels/); sizes None from a Worker too old to give them."""
        out, cursor = {}, None
        while True:
            query = "?prefix=" + prefix + ("&cursor=" + urllib.request.quote(cursor) if cursor else "")
            with self._req("GET", "list" + query) as r:
                page = json.load(r)
            sizes = page.get("sizes") or [None] * len(page["keys"])
            out.update(zip(page["keys"], sizes))
            cursor = page.get("cursor")
            if not cursor:
                return out

    def existing_blobs(self):
        return {k.rsplit("/", 1)[-1] for k in self.listing()}

    def live_manifest(self, channel):
        """The channel's live manifest, or None if it has never been published."""
        try:
            with self._req("GET", "channels/%s/latest.json" % channel) as r:
                return json.load(r)
        except urllib.error.HTTPError as e:
            if e.code == 404:
                return None
            raise

    def prune(self, keys):
        """Deletes blobs (the Worker refuses any a live manifest names), 1000 a request."""
        for i in range(0, len(keys), 1000):
            data = json.dumps({"keys": keys[i:i + 1000]}).encode()
            req = urllib.request.Request(self.base + "/prune", data=data, method="POST")
            req.add_header("Authorization", "Bearer " + self.token)
            req.add_header("User-Agent", "swbfo-publish/1")
            req.add_header("Content-Type", "application/json")
            with urllib.request.urlopen(req, timeout=300) as r:
                r.read()

    def put_file(self, key, path):
        size = os.path.getsize(path)
        for attempt in range(3):
            try:
                with open(path, "rb") as f:
                    with self._req("PUT", key, data=f, length=size) as r:
                        r.read()
                return
            except (urllib.error.URLError, ConnectionError, TimeoutError) as e:
                if attempt == 2:
                    raise RuntimeError("upload of %s failed: %s" % (key, e))

    def put_bytes(self, key, data):
        with self._req("PUT", key, data=data, length=len(data)) as r:
            r.read()


def launcher_cfg(channel, url, area):
    return "# SWBFO launcher\nchannel = %s\nurl = %s/%s\n" % (channel, url.rstrip("/"), area)


def setup_exe(stage, channel, url, area):
    """launcher.exe + cfg + u32 LE length + b"SWBFOCFG" (launcher/install.h, read_overlay)."""
    out = os.path.join(os.path.dirname(os.path.abspath(stage)), "SWBFO-Setup.exe")
    cfg = launcher_cfg(channel, url, area).encode()
    with open(os.path.join(stage, "launcher.exe"), "rb") as f:
        exe = f.read()
    with open(out + ".tmp", "wb") as f:
        f.write(exe + cfg + struct.pack("<I", len(cfg)) + b"SWBFOCFG")
    os.replace(out + ".tmp", out)
    return out


def setup_cfg(path):
    """The launcher.cfg inside a SWBFO-Setup.exe, or None."""
    with open(path, "rb") as f:
        f.seek(0, os.SEEK_END)
        size = f.tell()
        f.seek(size - 12)
        tail = f.read(12)
        if tail[4:] != b"SWBFOCFG":
            return None
        n = struct.unpack("<I", tail[:4])[0]
        f.seek(size - 12 - n)
        return f.read(n).decode()


def bootstrap_zip(stage, channel, url, area):
    out = os.path.join(os.path.dirname(os.path.abspath(stage)), "SWBFO-%s.zip" % channel)
    cfg = launcher_cfg(channel, url, area)
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
        z.write(os.path.join(stage, "launcher.exe"), "SWBFO/launcher.exe")
        z.writestr("SWBFO/launcher.cfg", cfg)
        if channel == "portable":
            z.writestr("SWBFO/portable.flag", "")
    return out


def full_zip(stage, channel, url, area, rels, body):
    """The whole build in one zip, assets included (portable: never public).

    Unzipped, it plays and updates as is: its state/installed.json is the
    manifest just published, so the launcher counts every file as installed and
    later downloads only what changes (a fresh install from the channel would
    be one Worker request per file, ~35k), and portable.token is in it. The zip
    holds the assets that token guards, so it adds little exposure; keep the
    zip private, and if it leaks, rotate PORTABLE_TOKEN (wrangler secret put).
    """
    token_file = os.path.join(os.path.expanduser("~"), ".swbfo", "portable.token")
    if not os.path.exists(token_file):
        sys.exit("no portable token at %s" % token_file)
    with open(token_file, encoding="utf-8") as f:
        token = f.read().strip()
    out = os.path.join(os.path.dirname(os.path.abspath(stage)), "SWBFO-%s-full.zip" % channel)
    cfg = launcher_cfg(channel, url, area)
    print("writing %s ..." % out, flush=True)
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED, compresslevel=1) as z:
        for rel in rels:
            z.write(os.path.join(stage, *rel.split("/")), "SWBFO/" + rel)
        z.writestr("SWBFO/launcher.cfg", cfg)
        z.writestr("SWBFO/state/installed.json", body)
        z.writestr("SWBFO/portable.flag", "")
        z.writestr("SWBFO/portable.token", token)
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--stage", required=True, help="a folder tools/release/stage.py made")
    ap.add_argument("--channel", required=True, choices=sorted(AREAS))
    ap.add_argument("--version", required=True)
    ap.add_argument("--url", default=DEFAULT_URL, help="the Worker's base URL (or SWBFO_UPDATE_URL)")
    ap.add_argument("--key", default=DEFAULT_KEY, help="the release secret key (swbfo_sign keygen)")
    ap.add_argument("--sign-tool", default=DEFAULT_SIGN)
    ap.add_argument("--min-launcher", type=int, default=1)
    ap.add_argument("--threads", type=int, default=8)
    ap.add_argument("--dry-run", action="store_true", help="hash and list, upload nothing")
    ap.add_argument("--keep-old", action="store_true",
                    help="don't delete the blobs neither the live release nor this one uses")
    ap.add_argument("--full-zip", action="store_true",
                    help="also write SWBFO-<channel>-full.zip: the whole build, ready to play (portable only)")
    args = ap.parse_args()
    if args.full_zip and args.channel != "portable":
        sys.exit("--full-zip is for the portable channel only (stable's zip stays the small bootstrap)")

    stage = os.path.abspath(args.stage)
    if not os.path.exists(os.path.join(stage, "launcher.exe")):
        sys.exit("%s has no launcher.exe: stage it with tools/release/stage.py" % stage)
    with_assets = args.channel == "portable"
    if with_assets and not os.path.isdir(os.path.join(stage, "game", "imported_assets")):
        sys.exit("the portable channel needs game/imported_assets in the stage (stage.py --assets)")
    token = os.environ.get("SWBFO_PUBLISH_TOKEN", "")
    if not args.dry_run and (not token or not args.url):
        sys.exit("set SWBFO_PUBLISH_TOKEN and --url (or SWBFO_UPDATE_URL)")

    rels = files_to_publish(stage, with_assets)
    print("hashing %d files ..." % len(rels), flush=True)
    with concurrent.futures.ThreadPoolExecutor(args.threads) as pool:
        hashes = list(pool.map(lambda r: sha256_file(os.path.join(stage, r)), rels))
    files = [{"path": r, "sha256": h, "size": os.path.getsize(os.path.join(stage, r))} for r, h in zip(rels, hashes)]
    manifest = {"format": 1, "channel": args.channel, "version": args.version, "min_launcher": args.min_launcher,
                "files": files}
    body = (json.dumps(manifest, indent=1) + "\n").encode()
    total = sum(f["size"] for f in files)
    print("%s %s: %d files, %.0f MB" % (args.channel, args.version, len(files), total / 1e6))

    out_dir = os.path.join(os.path.dirname(stage), "publish_%s" % args.channel)
    os.makedirs(out_dir, exist_ok=True)
    manifest_file = os.path.join(out_dir, "latest.json")
    with open(manifest_file, "wb") as f:
        f.write(body)
    if not os.path.exists(args.key):
        sys.exit("no release key at %s (swbfo_sign keygen)" % args.key)
    if subprocess.run([args.sign_tool, "sign", args.key, manifest_file]).returncode != 0:
        sys.exit("signing failed")
    with open(manifest_file + ".sig", "rb") as f:
        sig = f.read()
    if args.dry_run:
        print("dry run: manifest and signature in", out_dir)
        return

    area = AREAS[args.channel]
    server = Server(args.url, area, token)
    # The usage guard: never publish what would cross a budget (R2's free
    # allowance is the hard limit: an outage beats an excess charge). Its
    # numbers lag by up to ~10 minutes, so this publish's own size is added.
    guard = server.guard()
    if not guard.get("writes_open"):
        sys.exit("the usage guard has closed uploads: %s" % guard.get("reason") or "unknown")
    stored = server.listing()  # blob key -> size
    by_hash = {}
    for f in files:
        by_hash.setdefault(f["sha256"], f["path"])
    sized = all(s is not None for s in stored.values())

    # Old releases' blobs out first: what neither the live manifest nor this
    # one names.
    if not args.keep_old and sized:
        live = server.live_manifest(args.channel)
        keep = set(by_hash) | ({f["sha256"] for f in live["files"]} if live else set())
        old = sorted(k for k in stored if k.rsplit("/", 1)[-1] not in keep)
        # Their manifests too (the launcher reads only latest.json): all but
        # the live release's and this one's.
        ch = "channels/%s/" % args.channel
        versions = {args.version} | ({live["version"]} if live else set())
        kept_names = {"latest.json", "latest.json.sig"} | {v + e for v in versions for e in (".json", ".json.sig")}
        old_manifests = sorted(k for k in server.listing("channels/")
                               if k.startswith(ch) and k[len(ch):] not in kept_names)
        if old or old_manifests:
            print("deleting %d blobs (%.2f GB) neither the live %s %s nor this release uses, and %d old manifests"
                  % (len(old), sum(stored[k] for k in old) / 1e9, args.channel, live["version"] if live else "-",
                     len(old_manifests)), flush=True)
            server.prune(old + old_manifests)
            for k in old:
                del stored[k]
    elif not sized:
        print("(the update server doesn't give blob sizes: not deleting old blobs; deploy tools/release/worker)")

    have = {k.rsplit("/", 1)[-1] for k in stored}
    missing = [(h, p) for h, p in by_hash.items() if h not in have]
    size = sum(os.path.getsize(os.path.join(stage, p)) for _, p in missing)
    usage, budgets = guard["usage"], guard["budgets"]
    storage = usage["storage_bytes"]
    if sized:
        # This bucket as it is now (the guard's figure lags, and predates
        # what was just deleted), the account's other buckets as measured.
        here = sum(stored.values()) + sum(s or 0 for s in server.listing("channels/").values())
        storage = max(0, storage - guard.get("usage", {}).get("buckets", {}).get(BUCKETS[area], 0)) + here
    if storage + size >= budgets["storage_bytes"]:
        sys.exit("refusing: R2 storage would reach %.2f GB, over its %.2f GB budget"
                 % ((storage + size) / 1e9, budgets["storage_bytes"] / 1e9))
    if usage["class_a"] + len(missing) + 10 >= budgets["class_a"]:
        sys.exit("refusing: %d uploads would cross this month's R2 write budget (%d of %d used)"
                 % (len(missing), usage["class_a"], budgets["class_a"]))
    print("uploading %d new blobs (%.0f MB); %d already there" % (len(missing), size / 1e6, len(by_hash) - len(missing)),
          flush=True)

    done = [0]

    def upload(item):
        h, p = item
        server.put_file("blobs/%s/%s" % (h[:2], h), os.path.join(stage, p))
        done[0] += 1
        if done[0] % 200 == 0:
            print("  %d / %d" % (done[0], len(missing)), flush=True)

    with concurrent.futures.ThreadPoolExecutor(args.threads) as pool:
        list(pool.map(upload, missing))

    # The manifest last: the versioned copy, then latest's signature and itself.
    ch = "channels/%s/" % args.channel
    server.put_bytes(ch + "%s.json" % args.version, body)
    server.put_bytes(ch + "%s.json.sig" % args.version, sig)
    server.put_bytes(ch + "latest.json.sig", sig)
    server.put_bytes(ch + "latest.json", body)
    print("published %s %s" % (args.channel, args.version))
    if args.channel == "stable":
        print("setup:", setup_exe(stage, args.channel, args.url, AREAS[args.channel]))
    else:
        print("bootstrap:", bootstrap_zip(stage, args.channel, args.url, AREAS[args.channel]))
    if args.full_zip:
        print("full:", full_zip(stage, args.channel, args.url, AREAS[args.channel], rels, body))


if __name__ == "__main__":
    main()
