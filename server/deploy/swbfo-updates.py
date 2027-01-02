#!/usr/bin/env python3
"""The portable update channel's store on the VPS (docs/DISTRIBUTION.md, "The portable channel").

nginx serves <root>/private/<key> at https://play.swbfo.com/private/<key> to
the portable token (swbfo-updates.nginx.conf); this is the publisher's side,
run over ssh by tools/release/publish.py as the ops user:

  swbfo-updates list                        JSON: {"blobs": {hash: size}, "channels": {key: size}, "free": bytes}
  swbfo-updates receive < tar               blobs (members named blobs/<2 hex>/<64 hex>), each checked
                                            against its hash before it goes in place
  swbfo-updates manifest <channel> <version> <sig hex> < latest.json
                                            the release goes live: refused unless every blob it names is
                                            here at its size; <version>.json(.sig), then latest.json.sig,
                                            then latest.json
  swbfo-updates prune <channel> <keep>      keeps the live release and the newest others up to <keep>
                                            releases in all; deletes the rest's manifests, then every blob
                                            no kept manifest (any channel) names
  swbfo-updates usage                       the served-bytes meter (swbfo-updates-meter.py)

<key> is the Worker's: channels/<channel>/<file> or blobs/<2 hex>/<64 hex>.
--root (default /srv/swbfo-updates) is for tests (tools/release/publish_test.py).
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import sys
import tarfile
import time

CHANNEL = re.compile(r"^[a-z0-9_-]{1,32}$")
VERSION = re.compile(r"^[A-Za-z0-9_-][A-Za-z0-9._-]{0,58}$")
BLOB = re.compile(r"^blobs/([0-9a-f]{2})/(\1[0-9a-f]{62})$")
SIG = re.compile(r"^[0-9a-f]{128}$")
METER = "/var/lib/swbfo-updates/meter.json"


def blob_path(root, h):
    return os.path.join(root, "private", "blobs", h[:2], h)


def write_atomic(path, data, root):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    tmp = os.path.join(root, "incoming", "%s.%d.tmp" % (os.path.basename(path), os.getpid()))
    with open(tmp, "wb") as f:
        f.write(data)
        f.flush()
        os.fsync(f.fileno())
    os.chmod(tmp, 0o644)
    os.replace(tmp, path)


def blobs(root):
    out = {}
    base = os.path.join(root, "private", "blobs")
    if os.path.isdir(base):
        for d in os.listdir(base):
            for name in os.listdir(os.path.join(base, d)):
                if BLOB.match("blobs/%s/%s" % (d, name)):
                    out[name] = os.path.getsize(os.path.join(base, d, name))
    return out


def channel_files(root):
    out = {}
    base = os.path.join(root, "private", "channels")
    if os.path.isdir(base):
        for ch in os.listdir(base):
            for name in os.listdir(os.path.join(base, ch)):
                out["channels/%s/%s" % (ch, name)] = os.path.getsize(os.path.join(base, ch, name))
    return out


def cmd_list(root, _args):
    os.makedirs(root, exist_ok=True)
    json.dump({"blobs": blobs(root), "channels": channel_files(root), "free": shutil.disk_usage(root).free},
              sys.stdout)
    print()


def cmd_receive(root, _args):
    incoming = os.path.join(root, "incoming")
    os.makedirs(incoming, exist_ok=True)
    n = 0
    with tarfile.open(fileobj=sys.stdin.buffer, mode="r|") as tar:
        for member in tar:
            m = BLOB.match(member.name)
            if not m or not member.isfile():
                sys.exit("refused: %r is not a blob" % member.name)
            h = m.group(2)
            src = tar.extractfile(member)
            tmp = os.path.join(incoming, h + ".part")
            digest = hashlib.sha256()
            with open(tmp, "wb") as f:
                for chunk in iter(lambda: src.read(1 << 20), b""):
                    digest.update(chunk)
                    f.write(chunk)
            if digest.hexdigest() != h:
                os.remove(tmp)
                sys.exit("refused: %s arrived corrupted" % member.name)
            os.chmod(tmp, 0o644)
            dest = blob_path(root, h)
            os.makedirs(os.path.dirname(dest), exist_ok=True)
            os.replace(tmp, dest)
            n += 1
    print("received %d blobs" % n)


def cmd_manifest(root, args):
    if not CHANNEL.match(args.channel) or not VERSION.match(args.version) or not SIG.match(args.sig):
        sys.exit("refused: bad channel, version or signature")
    body = sys.stdin.buffer.read()
    manifest = json.loads(body)
    if manifest.get("channel") != args.channel or manifest.get("version") != args.version:
        sys.exit("refused: the manifest is for %s %s" % (manifest.get("channel"), manifest.get("version")))
    have = blobs(root)
    gone = [f["path"] for f in manifest["files"] if have.get(f["sha256"]) != f["size"]]
    if gone:
        sys.exit("refused: %d of its files aren't uploaded (%s)" % (len(gone), gone[0]))
    sig = (args.sig + "\n").encode()
    ch = os.path.join(root, "private", "channels", args.channel)
    os.makedirs(os.path.join(root, "incoming"), exist_ok=True)
    write_atomic(os.path.join(ch, args.version + ".json"), body, root)
    write_atomic(os.path.join(ch, args.version + ".json.sig"), sig, root)
    write_atomic(os.path.join(ch, "latest.json.sig"), sig, root)
    write_atomic(os.path.join(ch, "latest.json"), body, root)
    print("live: %s %s" % (args.channel, args.version))


def cmd_prune(root, args):
    if not CHANNEL.match(args.channel) or args.keep < 1:
        sys.exit("refused: bad channel or keep")
    base = os.path.join(root, "private", "channels")
    ch = os.path.join(base, args.channel)
    live = None
    if os.path.exists(os.path.join(ch, "latest.json")):
        with open(os.path.join(ch, "latest.json"), "rb") as f:
            live = json.load(f)["version"]
    versions = []  # (mtime, version): the channel's versioned manifests
    for name in os.listdir(ch) if os.path.isdir(ch) else []:
        if name.endswith(".json") and name != "latest.json":
            versions.append((os.path.getmtime(os.path.join(ch, name)), name[:-len(".json")]))
    versions.sort(reverse=True)
    kept = ([live] if live else []) + [v for _, v in versions if v != live]
    kept = kept[:args.keep]
    dropped = 0
    for name in os.listdir(ch) if os.path.isdir(ch) else []:
        if name.startswith("latest."):
            continue
        version = name[:-len(".json.sig")] if name.endswith(".json.sig") else name[:-len(".json")]
        if version not in kept:
            os.remove(os.path.join(ch, name))
            dropped += 1
    # Every blob a manifest still here names (every channel's) is kept.
    used = set()
    for c in os.listdir(base) if os.path.isdir(base) else []:
        for name in os.listdir(os.path.join(base, c)):
            if name.endswith(".json"):
                with open(os.path.join(base, c, name), "rb") as f:
                    used |= {x["sha256"] for x in json.load(f)["files"]}
    freed = n = 0
    for h, size in blobs(root).items():
        if h not in used:
            os.remove(blob_path(root, h))
            freed += size
            n += 1
    # Uploads a broken connection left behind.
    incoming = os.path.join(root, "incoming")
    for name in os.listdir(incoming) if os.path.isdir(incoming) else []:
        p = os.path.join(incoming, name)
        if time.time() - os.path.getmtime(p) > 24 * 3600:
            os.remove(p)
    print("kept %s; deleted %d old manifest files and %d blobs (%.2f GB)"
          % (", ".join(kept) or "nothing", dropped, n, freed / 1e9))


def cmd_usage(_root, _args):
    try:
        with open(METER, encoding="utf-8") as f:
            print(f.read().strip())
    except FileNotFoundError:
        print("{}")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--root", default="/srv/swbfo-updates")
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("list")
    sub.add_parser("receive")
    m = sub.add_parser("manifest")
    m.add_argument("channel")
    m.add_argument("version")
    m.add_argument("sig")
    p = sub.add_parser("prune")
    p.add_argument("channel")
    p.add_argument("keep", type=int)
    sub.add_parser("usage")
    args = ap.parse_args()
    {"list": cmd_list, "receive": cmd_receive, "manifest": cmd_manifest, "prune": cmd_prune,
     "usage": cmd_usage}[args.cmd](os.path.abspath(args.root), args)


if __name__ == "__main__":
    main()
