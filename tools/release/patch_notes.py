"""Patch notes for a release: a post in the website's News (web/site/news.json, tag "patch").

  python -I tools/release/patch_notes.py draft [--ref HEAD] [--since origin/main] [--version <v>]
  python -I tools/release/patch_notes.py check [--ref HEAD] --version <v>

Every release has one (release.py refuses to release without it, unless
--no-patch-notes): what changed for players since the last release, written
for them in the site's plain style (comprehensive, not verbose).

draft prints the version the release will get, then every commit going out
(those since --since: origin/main, the last release, as each release is
pushed), each with its message, and a stub post to fill in. Write the post's
body_html from them: what players will notice, grouped (New, Changes, Fixes),
in plain words; leave out work they never see (tests, tools, the website's
own plumbing) unless it changes something for them. Put it at the top of
news.json and commit it with (or after) the release's last commit, then
release that commit: the site deploys from it, so the notes go live with the
release.

A post: {"date": "YYYY-MM-DD", "title": "Patch notes: <version>", "tag":
"patch", "version": "<version>", "body_html": "<p>...</p>"}.

check exits 1 unless news.json at --ref has a patch post for --version with
a body (release.py runs it before building anything).
"""
import argparse
import datetime
import json
import os
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
NEWS = "web/site/news.json"


def git(*args):
    return subprocess.run(["git", *args], cwd=ROOT, check=True, capture_output=True, text=True,
                          encoding="utf-8").stdout


def news_at(ref):
    try:
        return json.loads(git("show", "%s:%s" % (ref, NEWS)))
    except (subprocess.CalledProcessError, json.JSONDecodeError):
        return []


def find_post(ref, version):
    """news.json's patch post for `version` at `ref`, or None."""
    for post in news_at(ref):
        if isinstance(post, dict) and post.get("tag") == "patch" and post.get("version") == version:
            return post
    return None


def check(ref, version):
    """'' if `ref` has the patch notes for `version`, else what's missing."""
    post = find_post(ref, version)
    if post is None:
        return "%s at %s has no patch post for %s" % (NEWS, ref, version)
    if not str(post.get("body_html", "")).strip() or not post.get("title") or not post.get("date"):
        return "the patch post for %s at %s needs a date, a title and a body" % (version, ref)
    return ""


def draft(ref, since, version):
    commits = git("log", "--reverse", "--format=%H", "%s..%s" % (since, ref)).split()
    print("Version: %s (if released today, next after today's last publish)" % version)
    print("Commits %s..%s: %d\n" % (since, ref, len(commits)))
    for h in commits:
        msg = git("log", "-1", "--format=%B", h).strip()
        lines = [l for l in msg.splitlines() if not l.startswith("Co-Authored-By:")]
        print("== %s" % h[:9])
        print("\n".join(lines).strip())
        files = git("show", "--stat=120", "--format=", h).strip().splitlines()
        if files:
            print("   (%s)" % files[-1].strip())
        print()
    stub = {"date": datetime.date.today().isoformat(), "title": "Patch notes: %s" % version, "tag": "patch",
            "version": version, "body_html": "<h3>New</h3><ul><li>...</li></ul><h3>Changes</h3><ul><li>...</li></ul>"
            "<h3>Fixes</h3><ul><li>...</li></ul>"}
    print("Stub post for the top of %s:\n%s" % (NEWS, json.dumps(stub, indent=2)))


def main():
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("action", choices=["draft", "check"])
    ap.add_argument("--ref", default="HEAD")
    ap.add_argument("--since", default="origin/main", help="the last release (draft)")
    ap.add_argument("--version", help="the release's version (default, draft: the next one release.py would use)")
    args = ap.parse_args()
    if args.action == "check":
        if not args.version:
            sys.exit("check needs --version")
        problem = check(args.ref, args.version)
        if problem:
            sys.exit(problem)
        print("patch notes for %s found" % args.version)
        return
    if not args.version:
        from release import next_version
        args.version = next_version()
    draft(args.ref, args.since, args.version)


if __name__ == "__main__":
    main()
