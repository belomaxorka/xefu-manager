"""Generate release notes for HEAD from the full first-parent history and tags."""

import os
import re
import subprocess
import sys


STABLE = re.compile(r"v(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)")
DEFAULT_REPO = "belomaxorka/xefu-manager"


def git(*args):
    return subprocess.check_output(
        ["git", "--no-pager", *args], stderr=subprocess.DEVNULL
    ).decode("utf-8", "replace")


def previous(history):
    # Include lightweight and annotated tags. HEAD may already carry the new tag.
    by_commit = {}
    fmt = "%(refname:strip=2)%09%(objectname)%09%(*objectname)"
    for row in git("for-each-ref", "--format=" + fmt, "refs/tags/v*").split("\n"):
        fields = row.split("\t")
        if len(fields) != 3:
            continue
        tag, obj, peeled = fields
        if STABLE.fullmatch(tag) and len(tag) <= 48:
            by_commit.setdefault(peeled or obj, []).append(tag)
    for index, sha in enumerate(history[1:], 1):
        if sha in by_commit:
            tags = by_commit[sha]
            return index, max(tags, key=lambda t: tuple(map(int, t[1:].split("."))))
    return len(history), None


def area(path):
    if path.startswith(("src/update.", "src/cJSON.")):
        return "profile updates"
    if path.startswith("src/core."):
        return "XeFu core selection and recovery"
    if path.startswith("src/drive."):
        return "access to the compatibility partition"
    if path.startswith(("src/main.", "src/screen.")):
        return "user interface"
    if path.startswith("tests/"):
        return "offline tests"
    if path.startswith((".github/", "tools/changelog.", "tools/bundle.", "src/package.")):
        return "release packaging"
    if path.startswith(("xe-net/", "src/build.", "prepare.", "tools/bootstrap-sdk.")):
        return "build scripts"
    if path.startswith("licenses/"):
        return "license information"
    if path.endswith(".md"):
        return "documentation"
    return "project files"


def summary(sha):
    # Prefer an explicit Release-note trailer over the subject. Never publish
    # message bodies, author names or file paths from Git metadata.
    raw = git("show", "-s", "--format=%s%n%(trailers:key=Release-note,valueonly)", sha)
    lines = [line.strip() for line in raw.splitlines() if line.strip()]
    line = lines[-1] if lines else ""
    # Legacy non-ASCII subjects and unsafe trailers use English component names.
    if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9 ,.()!?:+-]{2,219}", line):
        return None
    if re.search(r"(?i)\b(token|secret|password|bearer|api.key)\b"
                 r"|[a-z0-9]{24}|(?:\d+\.){3}\d+|[a-z0-9-]+\.[a-z]{2,}", line):
        return None
    return line


def description(sha):
    line = summary(sha)
    if line:
        return line
    paths = git("show", "--format=", "--name-only", "--diff-merges=first-parent",
                "--no-renames", "-z", sha).split("\0")
    areas = sorted({area(p) for p in paths if p})
    if len(areas) > 1 and "project files" in areas:
        areas.remove("project files")
    if not areas:
        return "Project maintenance"
    text = " and ".join(areas) if len(areas) < 3 else ", ".join(areas[:-1]) + ", and " + areas[-1]
    return text[0].upper() + text[1:]


def main():
    repo = os.environ.get("GITHUB_REPOSITORY") or DEFAULT_REPO
    if not re.fullmatch(r"[a-zA-Z0-9-]{1,39}/[a-zA-Z0-9._-]{1,100}", repo) or repo.split("/")[1] in (".", ".."):
        raise ValueError
    if git("rev-parse", "--is-shallow-repository").strip() != "false":
        sys.exit("Release notes require the full Git history and tags (fetch-depth: 0).")
    history = git("rev-list", "--first-parent", "HEAD").splitlines()
    if not history or not all(re.fullmatch(r"[0-9a-f]{40}(?:[0-9a-f]{24})?", h) for h in history):
        raise ValueError
    stop, tag = previous(history)
    title = f"Changes since `{tag}`" if tag else "All changes to date"
    lines = ["## " + title, ""]
    for sha in history[:stop]:
        link = f"https://github.com/{repo}/commit/{sha}"
        lines.append(f"- {description(sha)} ([`{sha[:8]}`]({link}))")
    sys.stdout.buffer.write(("\n".join(lines) + "\n").encode("utf-8"))


if __name__ == "__main__":
    try:
        main()
    except (subprocess.CalledProcessError, OSError, ValueError):
        sys.exit("Could not generate release notes. Check the Git history and repository name.")
