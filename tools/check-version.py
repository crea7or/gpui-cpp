"""Fails when public headers differ from the release tag that has the same version."""

import pathlib
import re
import subprocess
import sys

root = pathlib.Path(__file__).resolve().parent.parent


def git(*args):
    return subprocess.run(["git", "-C", str(root), *args], capture_output=True, text=True)


def main():
    found = re.search(r"project\(gpui VERSION ([0-9.]+)", (root / "CMakeLists.txt").read_text(encoding="utf-8"))
    if not found:
        sys.exit("No version in CMakeLists.txt")
    version = found[1]
    tag = f"v{version}"
    # A shallow clone has no tags, which would make every check pass.
    if not git("tag", "--list", "v*").stdout.strip():
        sys.exit("No release tags found. Fetch tags first.")
    if git("rev-parse", "--verify", "--quiet", f"refs/tags/{tag}").returncode:
        print(f"{version} is not released yet")
        return
    diff = git("diff", "--name-only", f"refs/tags/{tag}", "--", "include")
    if diff.returncode:
        sys.exit(diff.stderr)
    if diff.stdout:
        sys.exit(f"Public headers changed since {tag}. Raise the project version.\n{diff.stdout}")
    print(f"Public headers match {tag}")


if __name__ == "__main__":
    main()
