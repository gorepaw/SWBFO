"""Publish a staged build to a release channel on the update server (docs/DISTRIBUTION.md).

  set SWBFO_PUBLISH_TOKEN=...
  python -I tools/release/publish.py --stage E:\\swbfo_stage\\player --channel stable --version 2026.11.28.1
  python -I tools/release/publish.py --stage E:\\swbfo_stage\\portable --channel portable --version ...

stable    the player build: game, tools, recipe, launcher; never imported_assets.
          Served from the Worker's /public area (R2).
portable  the developer's portable build: the same plus game/imported_assets.
          Served from the game server's VPS (https://play.swbfo.com/private,
          server/deploy/setup-updates.sh), only with the portable token. Never
          public. Uploaded over ssh (swbfo-updates on the VPS): R2's 10 GB
          free allowance is shared by the whole Cloudflare account, and the
          portable's ~6 GB no longer fits beside the rest; the VPS's disk and
          traffic are already paid for.

Every file becomes a blob named by its SHA-256 (uploaded once, ever); the
channel's manifest lists path, hash and size, is signed with the release key
(swbfo_sign), and goes up last, so a half-finished publish is never live.

Old releases are deleted as part of every publish:

stable    keeps the overlap within R2's storage budget (the Worker's /prune,
          which refuses anything a live manifest names): before uploading, the
          blobs neither the live release nor this one uses, and older
          releases' versioned manifests, are deleted. The live release keeps
          all its files while this one uploads, and after it (a player partway
          through updating to it still finds them) until the next publish, so
          players always have a working release.
portable  uploads only its missing blobs (refused if the VPS would be left
          with under 20 GB free: it holds the game's database), makes the
          release live (the VPS refuses a manifest whose blobs aren't all
          there), then keeps the last 2 releases and deletes the rest.

--keep-old skips the deleting.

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
import tarfile
import threading
import urllib.error
import urllib.request
import zipfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
DEFAULT_URL = os.environ.get("SWBFO_UPDATE_URL", "")
DEFAULT_KEY = os.path.join(os.path.expanduser("~"), ".swbfo", "release_ed25519.key")
DEFAULT_SIGN = r"E:\swbfo_build\release\launcher\Release\swbfo_sign.exe"
AREAS = {"stable": "public", "portable": "private"}
BUCKETS = {"public": "swbfo-public", "private": "swbfo-private"}  # tools/release/worker/wrangler.jsonc
# Channels served from the VPS, not R2 (the Worker's /private redirects there).
VPS_CHANNELS = {"portable"}
PORTABLE_URL = os.environ.get("SWBFO_PORTABLE_URL", "https://play.swbfo.com")  # + /private
PORTABLE_HOST = os.environ.get("SWBFO_PORTABLE_HOST", "ops@31.132.63.135")
SSH_KEY = os.path.join(os.path.expanduser("~"), ".ssh", "swbfo_vps_ed25519")
KEEP_RELEASES = 2
DISK_FLOOR = 20e9  # what a publish leaves free on the VPS at least (the game's database lives there)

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

    def retire(self, channel):
        """Takes the channel's live release down (its latest.json and .sig; private bucket only)."""
        data = json.dumps({"channel": channel}).encode()
        req = urllib.request.Request(self.base + "/retire", data=data, method="POST")
        req.add_header("Authorization", "Bearer " + self.token)
        req.add_header("User-Agent", "swbfo-publish/1")
        req.add_header("Content-Type", "application/json")
        with urllib.request.urlopen(req, timeout=60) as r:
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


def old_manifests(channel_keys, channel, versions):
    """The channel's versioned manifests (and signatures) of releases other than `versions`."""
    ch = "channels/%s/" % channel
    kept = {"latest.json", "latest.json.sig"} | {v + e for v in versions for e in (".json", ".json.sig")}
    return sorted(k for k in channel_keys if k.startswith(ch) and k[len(ch):] not in kept)


def publish(server, area, channel, version, files, body, sig, stage, keep_old=False, threads=8):
    """Uploads the release's missing blobs and then its manifest (see the module docstring)."""
    # The usage guard: never publish what would cross a budget (R2's free
    # allowance is the hard limit: an outage beats an excess charge). Its
    # numbers lag by up to ~10 minutes, so this publish's own size is added.
    guard = server.guard()
    if not guard.get("writes_open"):
        sys.exit("the usage guard has closed uploads: %s" % (guard.get("reason") or "unknown"))
    usage, budgets = guard["usage"], guard["budgets"]
    # The account's other buckets, as measured.
    others = max(0, usage["storage_bytes"] - usage.get("buckets", {}).get(BUCKETS[area], 0))
    stored = server.listing()  # blob key -> size
    by_hash = {}
    for f in files:
        by_hash.setdefault(f["sha256"], os.path.join(stage, *f["path"].split("/")))
    sized = all(s is not None for s in stored.values())
    have = {k.rsplit("/", 1)[-1] for k in stored}
    missing = [(h, p) for h, p in by_hash.items() if h not in have]
    size = sum(os.path.getsize(p) for _, p in missing)

    def check_writes():
        if usage["class_a"] + len(missing) + 10 >= budgets["class_a"]:
            sys.exit("refusing: %d uploads would cross this month's R2 write budget (%d of %d used)"
                     % (len(missing), usage["class_a"], budgets["class_a"]))

    live = None
    if not keep_old and not sized:
        print("(the update server doesn't give blob sizes: not deleting old blobs; deploy tools/release/worker)")
    elif not keep_old:
        live = server.live_manifest(channel)
        # Old releases' blobs out first: what neither the live manifest nor
        # this one names, and their manifests (the launcher
        # reads only latest.json).
        keep = set(by_hash) | ({f["sha256"] for f in live["files"]} if live else set())
        old = sorted(k for k in stored if k.rsplit("/", 1)[-1] not in keep)
        versions = {version} | ({live["version"]} if live else set())
        manifests = old_manifests(server.listing("channels/"), channel, versions)
        if old or manifests:
            print("deleting %d blobs (%.2f GB) %s, and %d old manifests"
                  % (len(old), sum(stored[k] for k in old) / 1e9,
                     "that this release doesn't use" if not live else
                     "neither the live %s %s nor this release uses" % (channel, live["version"]), len(manifests)),
                  flush=True)
            server.prune(old + manifests)
            for k in old:
                del stored[k]

    storage = usage["storage_bytes"]
    if sized:
        # This bucket as it is now (the guard's figure lags, and predates
        # what was just deleted), the account's other buckets as measured.
        storage = others + sum(stored.values()) + sum(s or 0 for s in server.listing("channels/").values())
    if storage + size >= budgets["storage_bytes"]:
        sys.exit("refusing: R2 storage would reach %.2f GB, over its %.2f GB budget"
                 % ((storage + size) / 1e9, budgets["storage_bytes"] / 1e9))
    check_writes()
    print("uploading %d new blobs (%.0f MB); %d already there" % (len(missing), size / 1e6, len(by_hash) - len(missing)),
          flush=True)

    done = [0]

    def upload(item):
        h, p = item
        server.put_file("blobs/%s/%s" % (h[:2], h), p)
        done[0] += 1
        if done[0] % 200 == 0:
            print("  %d / %d" % (done[0], len(missing)), flush=True)

    with concurrent.futures.ThreadPoolExecutor(threads) as pool:
        list(pool.map(upload, missing))

    # The manifest last: the versioned copy, then latest's signature and itself.
    ch = "channels/%s/" % channel
    server.put_bytes(ch + "%s.json" % version, body)
    server.put_bytes(ch + "%s.json.sig" % version, sig)
    server.put_bytes(ch + "latest.json.sig", sig)
    server.put_bytes(ch + "latest.json", body)
    print("published %s %s" % (channel, version))


class VpsStore:
    """The portable channel's store on the VPS: server/deploy/swbfo-updates.py, run over ssh.

    `command` runs it: ssh to the VPS, or (tests) the script on a local folder."""

    def __init__(self, command):
        self.command = command

    @classmethod
    def ssh(cls, host=PORTABLE_HOST, key=SSH_KEY):
        return cls(["ssh", "-i", key, "-o", "BatchMode=yes", "-o", "ConnectTimeout=20",
                    "-o", "ServerAliveInterval=30", host, "swbfo-updates"])

    def _run(self, args, data=b""):
        r = subprocess.run(self.command + args, input=data, capture_output=True)
        if r.returncode != 0:
            raise RuntimeError("swbfo-updates %s failed: %s" % (args[0], (r.stderr or r.stdout).decode().strip()))
        return r.stdout.decode()

    def list(self):
        """{"blobs": {hash: size}, "channels": {key: size}, "free": bytes}"""
        return json.loads(self._run(["list"]))

    def receive(self, items):
        """Uploads [(hash, path)] as one tar stream; each blob goes in place once it checks out."""
        proc = subprocess.Popen(self.command + ["receive"], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE)
        out = {}
        drain = threading.Thread(target=lambda: out.update(stdout=proc.stdout.read(), stderr=proc.stderr.read()))
        drain.start()
        try:
            with tarfile.open(fileobj=proc.stdin, mode="w|", format=tarfile.GNU_FORMAT) as tar:
                for h, path in items:
                    info = tar.gettarinfo(path, arcname="blobs/%s/%s" % (h[:2], h))
                    info.mode, info.uid, info.gid, info.uname, info.gname = 0o644, 0, 0, "", ""
                    with open(path, "rb") as f:
                        tar.addfile(info, f)
            proc.stdin.close()
        except (BrokenPipeError, OSError):
            pass  # the far end stopped: its error says why
        rc = proc.wait()
        drain.join()
        if rc != 0:
            raise RuntimeError("swbfo-updates receive failed: %s" % out.get("stderr", b"").decode().strip())

    def manifest(self, channel, version, body, sig):
        return self._run(["manifest", channel, version, sig.decode().strip()], body)

    def prune(self, channel, keep):
        return self._run(["prune", channel, str(keep)])


def publish_vps(store, channel, version, files, body, sig, stage, keep_old=False, threads=8):
    """The portable channel: missing blobs, then the manifest, then old releases out (the module docstring)."""
    listing = store.list()
    by_hash = {}
    for f in files:
        by_hash.setdefault(f["sha256"], os.path.join(stage, *f["path"].split("/")))
    missing = [(h, p) for h, p in by_hash.items() if listing["blobs"].get(h) != os.path.getsize(p)]
    size = sum(os.path.getsize(p) for _, p in missing)
    if listing["free"] - size < DISK_FLOOR:
        sys.exit("refusing: the VPS would have %.1f GB free after this upload, under its %.0f GB floor"
                 % ((listing["free"] - size) / 1e9, DISK_FLOOR / 1e9))
    print("uploading %d new blobs (%.0f MB) to the VPS; %d already there"
          % (len(missing), size / 1e6, len(by_hash) - len(missing)), flush=True)
    # A few parallel streams, balanced by size (one ssh stream rarely fills the line).
    streams = [[] for _ in range(max(1, min(4, threads, len(missing))))]
    loads = [0] * len(streams)
    for h, p in sorted(missing, key=lambda x: -os.path.getsize(x[1])):
        i = loads.index(min(loads))
        streams[i].append((h, p))
        loads[i] += os.path.getsize(p)
    with concurrent.futures.ThreadPoolExecutor(len(streams)) as pool:
        list(pool.map(store.receive, [s for s in streams if s]))
    print(store.manifest(channel, version, body, sig).strip(), flush=True)
    if not keep_old:
        print(store.prune(channel, KEEP_RELEASES).strip())
    print("published %s %s" % (channel, version))


def launcher_cfg(channel, url, area):
    """launcher.cfg for a bootstrap: a VPS channel's URL is the VPS's, whatever `url` is."""
    if channel in VPS_CHANNELS:
        url, area = PORTABLE_URL, AREAS[channel]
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

    Unzipped, it plays and updates as is (from the VPS, launcher_cfg): its
    state/installed.json is the manifest just published, so the launcher counts
    every file as installed and later downloads only what changes (a fresh
    install from the channel would be one request per file, ~35k), and
    portable.token is in it. The zip holds the assets that token guards, so it
    adds little exposure; keep the zip private, and if it leaks, rotate the
    token: ~/.swbfo/portable.token, the Worker's PORTABLE_TOKEN (wrangler
    secret put) and the VPS's (server/deploy/setup-updates.sh, token.map).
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
    ap.add_argument("--keep-old", action="store_true", help="delete no old releases")
    ap.add_argument("--vps-host", default=PORTABLE_HOST, help="ssh target for the portable channel's store")
    ap.add_argument("--vps-key", default=SSH_KEY)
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
    vps = args.channel in VPS_CHANNELS
    if not args.dry_run and not vps and (not token or not args.url):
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

    if vps:
        publish_vps(VpsStore.ssh(args.vps_host, args.vps_key), args.channel, args.version, files, body, sig, stage,
                    args.keep_old, args.threads)
    else:
        publish(Server(args.url, AREAS[args.channel], token), AREAS[args.channel], args.channel, args.version,
                files, body, sig, stage, args.keep_old, args.threads)
    if args.channel == "stable":
        print("setup:", setup_exe(stage, args.channel, args.url, AREAS[args.channel]))
    else:
        print("bootstrap:", bootstrap_zip(stage, args.channel, args.url, AREAS[args.channel]))
    if args.full_zip:
        print("full:", full_zip(stage, args.channel, args.url, AREAS[args.channel], rels, body))


if __name__ == "__main__":
    main()
