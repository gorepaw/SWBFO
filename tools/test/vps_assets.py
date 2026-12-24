"""Bring the VPS test runner's imported_assets up to date (tools/test/vps_test.sh).

  python -I -X utf8 tools/test/vps_assets.py <imported_assets dir> --host H [--user ops] [--key K]

Sends the part of imported_assets the server reads (the folders and file types
tools/release/server_assets.py packs, about 2 GB) to ~/testrunner/assets on the
VPS. Only files whose size or modification time changed since the last sync go,
in one tar over SSH (compressed); files gone here are deleted there. The VPS
keeps the manifest of what it has (~/testrunner/assets/manifest.tsv), so any
checkout can sync. Never touches /opt/swbfo (the live server's copy).
"""
import argparse
import io
import os
import subprocess
import sys
import tarfile
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "release"))
import server_assets  # noqa: E402

REMOTE = "~/testrunner/assets"


def local_manifest(src):
    files = {}
    for top in server_assets.FOLDERS:
        for d, _, fs in os.walk(os.path.join(src, top)):
            for f in fs:
                if f.lower().endswith(server_assets.CLIENT_ONLY):
                    continue
                p = os.path.join(d, f)
                st = os.stat(p)
                rel = os.path.relpath(p, src).replace(os.sep, "/")
                files[rel] = (st.st_size, st.st_mtime_ns)
    return files


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("src", help="the local imported_assets folder")
    ap.add_argument("--host", required=True)
    ap.add_argument("--user", default="ops")
    ap.add_argument("--key", default=os.path.join(os.path.expanduser("~"), ".ssh", "swbfo_vps_ed25519"))
    args = ap.parse_args()
    if not os.path.isdir(os.path.join(args.src, "terrain")):
        sys.exit("no imported_assets at %s (nothing synced)" % args.src)

    ssh = ["ssh", "-i", args.key, "-o", "BatchMode=yes", "-o", "ConnectTimeout=20", "%s@%s" % (args.user, args.host)]
    began = time.time()
    here = local_manifest(args.src)
    out = subprocess.run(ssh + ["cat %s/manifest.tsv 2>/dev/null || true" % REMOTE],
                         check=True, capture_output=True).stdout.decode("utf-8")
    there = {}
    for line in out.splitlines():
        parts = line.split("\t")
        if len(parts) == 3:
            there[parts[2]] = (int(parts[0]), int(parts[1]))
    changed = sorted(p for p, v in here.items() if there.get(p) != v)
    gone = sorted(p for p in there if p not in here)
    if not changed and not gone:
        print("[assets] up to date (%d files, %.1f s)" % (len(here), time.time() - began), flush=True)
        return
    size = sum(here[p][0] for p in changed)
    print("[assets] sending %d changed files (%.0f MB), deleting %d" % (len(changed), size / 1e6, len(gone)), flush=True)

    manifest = "".join("%d\t%d\t%s\n" % (v[0], v[1], p) for p, v in sorted(here.items())).encode("utf-8")
    deleted = "".join(p + "\n" for p in gone).encode("utf-8")
    # Extract, then delete what's gone and take the new manifest: all under the
    # runner's lock, so a test run never sees half a sync.
    remote = (
        "mkdir -p {r}/imported_assets && cd {r} && flock ../.lock sh -c '"
        "nice -n 19 ionice -c3 tar -x -m -f - && "
        "while IFS= read -r p; do rm -f \"imported_assets/$p\"; done < sync_deleted.txt && "
        "mv sync_manifest.tsv manifest.tsv && rm -f sync_deleted.txt'"
    ).format(r=REMOTE)
    proc = subprocess.Popen(ssh[:1] + ["-o", "Compression=yes"] + ssh[1:] + [remote], stdin=subprocess.PIPE)
    with tarfile.open(fileobj=proc.stdin, mode="w|", format=tarfile.PAX_FORMAT) as tar:
        for p in changed:
            if ".." in p.split("/"):
                continue
            tar.add(os.path.join(args.src, p), arcname="imported_assets/" + p, recursive=False)
        for name, data in (("sync_deleted.txt", deleted), ("sync_manifest.tsv", manifest)):
            info = tarfile.TarInfo(name)
            info.size = len(data)
            info.mtime = int(time.time())
            tar.addfile(info, io.BytesIO(data))
    proc.stdin.close()
    if proc.wait() != 0:
        sys.exit("[assets] sync failed (%d)" % proc.returncode)
    print("[assets] synced in %.0f s" % (time.time() - began), flush=True)


if __name__ == "__main__":
    main()
