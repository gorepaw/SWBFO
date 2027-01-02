"""Release one commit everywhere at once: game server, stable and portable (docs/DISTRIBUTION.md).

  python -I tools/release/release.py --host <server> [--ref HEAD] [--version <v>]
                                     [--no-server] [--server-assets] [--no-portable] [--portable-zip]
                                     [--no-site] [--no-patch-notes]

Clients and server speak one protocol version and drop each other's packets on
any other, so they ship from the same commit, together:

  0. the commit must carry the release's patch notes: a post in the website's
     News (web/site/news.json, tag "patch", "version": the release's version).
     Write it first from `python -I tools/release/patch_notes.py draft`, which
     prints the version this release will get and every commit going out;
     commit it, then release that commit (step 5 deploys it with the site).
     --no-patch-notes skips this, for a fix no player would notice
  1. the release worktree (E:\\swbfo_build\\wt_release) checks out the commit and
     its build dir (E:\\swbfo_build\\release_wt) builds the Release binaries;
     never the shared working tree, whose uncommitted changes aren't released
  2. stage.py stages the player build and the portable build (its
     imported_assets refreshed from game/imported_assets, without the editor's
     .import files)
  3. deploy_server.py deploys the commit to the game server (it rolls back on
     its own if the new server doesn't come up); if that fails, nothing is
     published
  4. publish.py publishes `stable` (to R2, through the update Worker) and
     `portable` (to the game server's VPS over ssh, served at
     https://play.swbfo.com/private): launchers (portable copies too) update
     on their next start, fetching only the files that changed; each publish
     deletes old releases: stable keeps its live release until the new one is
     up, portable keeps the last 2 (publish.py)
  5. the website's wiki (swbfo.com/wiki/) is rebuilt from the commit's game
     data (tools/wiki/build_wiki.py) and the site deployed (wrangler, in
     web/api), unless web/ has uncommitted changes: the deploy sends web/ as
     it stands, so then the wiki's data is written and the deploy left to you

--no-portable skips the portable build (a quick fix that only players
need; a portable copy then stays on its release, and can't join a server on
a newer protocol until the next).

--portable-zip also writes SWBFO-portable-full.zip (~4 GB, the whole build
ready to unzip and play): only needed to set up a NEW portable copy, since an
existing one updates itself through the portable channel.

Steps 1-2 touch nothing live, so the gap between the server switching and the
clients' manifests switching is just the uploads of step 4.

--no-server publishes the clients only: for when the server already runs this
commit's protocol. Secrets come from %USERPROFILE%\\.swbfo (publish.token,
portable.token, release_ed25519.key) unless SWBFO_PUBLISH_TOKEN is set; the
update URL from SWBFO_UPDATE_URL, else the last stable bootstrap zip; the
portable channel's ssh key is ~/.ssh/swbfo_vps_ed25519 (publish.py --vps-key).
"""
import argparse
import datetime
import glob
import json
import os
import re
import shutil
import subprocess
import sys
import zipfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
HERE = os.path.dirname(os.path.abspath(__file__))
SECRETS = os.path.join(os.path.expanduser("~"), ".swbfo")
WORKTREE = r"E:\swbfo_build\wt_release"
BUILD = r"E:\swbfo_build\release_wt"
STAGES = r"E:\swbfo_stage"
TARGETS = ["swbfo_godot", "bf2tool", "swgtool", "swbfo_extract", "launcher", "swbfo_sign", "swbfo_wiki_export"]
# The editor's headless import in stage.py loads these Debug dlls (the main tree's).
DEBUG_DLLS = [os.path.join("game", "bin", "swbfo.windows.template_debug.double.x86_64.dll"),
              os.path.join("game", "addons", "terrain_3d", "bin", "libterrain.windows.debug.x86_64.dll")]


def run(cmd, **kw):
    print("> " + " ".join(cmd), flush=True)
    rc = subprocess.run(cmd, **kw).returncode
    if rc != 0:
        sys.exit("failed (%d): %s" % (rc, cmd[0]))


def git(*args, cwd=ROOT):
    return subprocess.run(["git", *args], cwd=cwd, check=True, capture_output=True, text=True).stdout.strip()


def next_version():
    """Today's date plus one more than the highest build number published today on any channel."""
    d = datetime.date.today()
    prefix = "%d.%d.%d." % (d.year, d.month, d.day)
    n = 0
    for f in glob.glob(os.path.join(STAGES, "publish_*", "latest.json")):
        with open(f, encoding="utf-8") as fh:
            v = json.load(fh).get("version", "")
        if v.startswith(prefix) and v[len(prefix):].isdigit():
            n = max(n, int(v[len(prefix):]))
    return prefix + str(n + 1)


def update_url():
    url = os.environ.get("SWBFO_UPDATE_URL", "")
    if url:
        return url
    setup = os.path.join(STAGES, "SWBFO-Setup.exe")
    if os.path.exists(setup):
        sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
        from publish import setup_cfg
        cfg = setup_cfg(setup) or ""
    else:  # before the setup exe: the old bootstrap zip
        with zipfile.ZipFile(os.path.join(STAGES, "SWBFO-stable.zip")) as z:
            cfg = z.read("SWBFO/launcher.cfg").decode()
    m = re.search(r"^url\s*=\s*(\S+)", cfg, re.M)
    if not m:
        sys.exit("no update URL: set SWBFO_UPDATE_URL")
    return re.sub(r"/public$", "", m.group(1).rstrip("/"))


def publish_token():
    token = os.environ.get("SWBFO_PUBLISH_TOKEN", "")
    if not token:
        with open(os.path.join(SECRETS, "publish.token"), encoding="utf-8") as f:
            token = f.read().strip()
    return token


def stage_all(commit, portable=True):
    junction = os.path.join(WORKTREE, "game", "imported_assets")
    for rel in DEBUG_DLLS:
        shutil.copy2(os.path.join(ROOT, rel), os.path.join(WORKTREE, rel))
    # stage.py emits the recipe from game/imported_assets: a junction to the
    # main tree's. Only ever removed with rmdir (removing it any other way
    # deletes the real assets).
    if not os.path.lexists(junction):
        run(["cmd", "/c", "mklink", "/J", junction, os.path.join(ROOT, "game", "imported_assets")],
            stdout=subprocess.DEVNULL)
    try:
        stage = [sys.executable, "-I", os.path.join("tools", "release", "stage.py"), "--build", BUILD]
        run(stage + ["--out", os.path.join(STAGES, "player")], cwd=WORKTREE)
        if not portable:
            return
        # The portable stage keeps its imported_assets across stagings; bring it
        # up to date first (robocopy copies only what changed; < 8 is success).
        assets = os.path.join(STAGES, "portable", "game", "imported_assets")
        print("> refreshing the portable stage's imported_assets", flush=True)
        rc = subprocess.run(["robocopy", os.path.join(ROOT, "game", "imported_assets"), assets, "/MIR",
                             "/XF", "*.import", "/MT:16", "/NFL", "/NDL", "/NP", "/NJH", "/R:1", "/W:1"]).returncode
        if rc >= 8:
            sys.exit("robocopy failed (%d)" % rc)
        run(stage + ["--out", os.path.join(STAGES, "portable"), "--assets"], cwd=WORKTREE)
    finally:
        if os.path.lexists(junction):
            subprocess.run(["cmd", "/c", "rmdir", junction])
    for d in ("player", "portable") if portable else ("player",):
        with open(os.path.join(STAGES, d, "game", "release_commit.txt"), "w", encoding="utf-8") as f:
            f.write(commit + "\n")


def deploy_site(commit):
    """Step 5: the wiki at the released commit, and the site deployed if web/ is as committed."""
    wiki = [sys.executable, "-I", os.path.join(ROOT, "tools", "wiki", "build_wiki.py"), "--ref", commit]
    # Weapon stats (DPS and the rest) from the release build's swbfo_wiki_export, on the worktree's game
    # data at the commit and the main tree's imported Battlefront II weapons (stage_all has removed the
    # worktree's junction by now); a build from before it existed releases without them.
    export = os.path.join(BUILD, "server", "Release", "swbfo_wiki_export.exe")
    # The export also loads every hub, as the server does (foes at their health and numbers in the game),
    # and hubs read imported_assets: the junction again, removed with rmdir only (stage_all).
    junction = os.path.join(WORKTREE, "game", "imported_assets")
    made = False
    if os.path.exists(export):
        wiki += ["--export", export, "--game", os.path.join(WORKTREE, "game"),
                 "--bf2-items", os.path.join(ROOT, "game", "imported_assets", "items")]
        if not os.path.lexists(junction):
            run(["cmd", "/c", "mklink", "/J", junction, os.path.join(ROOT, "game", "imported_assets")],
                stdout=subprocess.DEVNULL)
            made = True
    try:
        run(wiki)
    finally:
        if made:
            subprocess.run(["cmd", "/c", "rmdir", junction])
    if git("status", "--porcelain", "--", "web"):
        print("web/ has uncommitted changes: the wiki's data is written, but deploy the site yourself "
              "(npx wrangler deploy, in web/api) once they're settled")
        return "not deployed (web/ has uncommitted changes)"
    npx = shutil.which("npx") or shutil.which("npx.cmd")
    if not npx:
        print("npx not found: the wiki's data is written; deploy the site with npx wrangler deploy, in web/api")
        return "not deployed (no npx)"
    run([npx, "wrangler", "deploy"], cwd=os.path.join(ROOT, "web", "api"))
    return "deployed with the wiki"


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--ref", default="HEAD", help="the commit to release")
    ap.add_argument("--version", help="release version (default: today's date + next build number)")
    ap.add_argument("--host", default=os.environ.get("SWBFO_SERVER_HOST"), help="the game server's address")
    ap.add_argument("--no-server", action="store_true", help="publish the clients only")
    ap.add_argument("--server-assets", action="store_true", help="also upload the server's game data")
    ap.add_argument("--no-portable", action="store_true", help="don't stage or publish the portable channel")
    ap.add_argument("--portable-zip", action="store_true",
                    help="also write SWBFO-portable-full.zip (for a new portable copy; existing ones self-update)")
    ap.add_argument("--no-site", action="store_true", help="don't rebuild the website's wiki or deploy the site")
    ap.add_argument("--no-patch-notes", action="store_true",
                    help="release without patch notes in the site's News (a fix no player would notice)")
    args = ap.parse_args()
    args.portable = not args.no_portable
    if args.portable_zip and not args.portable:
        sys.exit("--portable-zip publishes portable: drop --no-portable")
    if not args.no_server and not args.host:
        sys.exit("no host: --host or SWBFO_SERVER_HOST (or --no-server)")

    commit = git("rev-parse", "--short=12", args.ref)
    version = args.version or next_version()
    proto = re.search(r"protocol_version = (\d+)",
                      git("show", "%s:core/include/swbfo/core/net/protocol.h" % commit)).group(1)
    print("releasing %s (%s), protocol %s, as %s" % (commit, git("log", "-1", "--format=%s", commit), proto, version),
          flush=True)
    if not args.no_patch_notes:  # step 0
        sys.path.insert(0, HERE)
        from patch_notes import check
        problem = check(commit, version)
        if problem:
            sys.exit("%s: write the patch notes first (python -I tools/release/patch_notes.py draft --ref %s), "
                     "commit them and release that commit, or pass --no-patch-notes" % (problem, commit))
    url, token = update_url(), publish_token()

    if git("status", "--porcelain", "--untracked-files=no", cwd=WORKTREE):
        sys.exit("the release worktree %s has changes; clean it first" % WORKTREE)
    run(["git", "-C", WORKTREE, "checkout", "-q", "--detach", commit])
    run(["cmake", "--build", BUILD, "--config", "Release", "--target", *TARGETS])
    stage_all(commit, args.portable)

    if not args.no_server:
        deploy = [sys.executable, "-I", os.path.join(HERE, "deploy_server.py"), "--host", args.host, "--ref", commit]
        if args.server_assets:
            deploy += ["--assets", os.path.join(ROOT, "game", "imported_assets")]
        run(deploy)

    env = dict(os.environ, SWBFO_PUBLISH_TOKEN=token, SWBFO_UPDATE_URL=url)
    publish = [sys.executable, "-I", os.path.join(HERE, "publish.py"), "--version", version,
               "--sign-tool", os.path.join(BUILD, "launcher", "Release", "swbfo_sign.exe")]
    run(publish + ["--stage", os.path.join(STAGES, "player"), "--channel", "stable"], env=env)
    if args.portable:
        run(publish + ["--stage", os.path.join(STAGES, "portable"), "--channel", "portable"]
            + (["--full-zip"] if args.portable_zip else []), env=env)
    site = "skipped" if args.no_site else deploy_site(commit)
    print("released %s as %s (protocol %s): server%s, stable%s, website %s" %
          (commit, version, proto, " skipped" if args.no_server else " deployed",
           ", portable" if args.portable else " (portable skipped)", site))
    if args.portable_zip:
        print("portable zip: %s" % os.path.join(STAGES, "SWBFO-portable-full.zip"))
    print("if the launcher changed: copy SWBFO-Setup.exe to web/site/download/ and deploy web/api")


if __name__ == "__main__":
    main()
