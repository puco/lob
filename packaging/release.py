#!/usr/bin/env python3
"""Prepare a release: bump the version everywhere and turn the changelog's
"Unreleased" section into the new version's entry.

    packaging/release.py 0.6 [--date YYYY-MM-DD]

CHANGELOG.md is the only release notes anyone writes by hand. The AppStream
<release> entry, the Fedora %changelog and the GitHub release notes are all
derived from it, because three hand-kept copies of the same notes drift, and the
one that drifts is always the one nobody reads before shipping.

This edits files and stops. It does not commit, tag or push: the diff is worth a
look first, and the printed commands do the rest.
"""

import argparse
import datetime
import re
import shutil
import subprocess
import sys
import textwrap
from pathlib import Path
from xml.sax.saxutils import escape

ROOT = Path(__file__).resolve().parent.parent
CHANGELOG = ROOT / "CHANGELOG.md"
CMAKE = ROOT / "CMakeLists.txt"
METAINFO = ROOT / "data/io.github.puco.lob.metainfo.xml"
PKGBUILD = ROOT / "packaging/aur/lob/PKGBUILD"
SPEC = ROOT / "packaging/fedora/lob.spec"

UNRELEASED = "## Unreleased"


def die(message):
    sys.exit(f"release: {message}")


def sub_once(pattern, replacement, text, what):
    """re.sub that insists on exactly one match, so a reformatted file fails
    loudly instead of releasing with a stale version in it."""
    result, count = re.subn(pattern, replacement, text, count=1, flags=re.M)
    if count != 1:
        die(f"could not find {what}")
    return result


def current_version():
    match = re.search(r"^project\(lob VERSION ([0-9.]+)", CMAKE.read_text(), re.M)
    if not match:
        die("no version in CMakeLists.txt")
    return match.group(1)


def split_unreleased(text):
    """Return (before, body, after) around the Unreleased section's body."""
    start = text.find(UNRELEASED + "\n")
    if start < 0:
        die(f'CHANGELOG.md has no "{UNRELEASED}" heading')
    body_start = start + len(UNRELEASED) + 1
    next_heading = re.search(r"^## ", text[body_start:], re.M)
    body_end = body_start + next_heading.start() if next_heading else len(text)
    return text[:body_start], text[body_start:body_end], text[body_end:]


def parse_entry(body):
    """Split a changelog section into its summary paragraph and its items.

    Markdown continuation lines are joined, so wrapping in CHANGELOG.md never
    shows up as a stray line break in the generated formats."""
    summary, items = [], []
    for line in body.splitlines():
        if line.startswith("- "):
            items.append(line[2:].strip())
        elif line.startswith((" ", "\t")) and line.strip() and items:
            items[-1] += " " + line.strip()
        elif line.strip():
            if items:
                die(f"unexpected text after the list in Unreleased: {line!r}")
            summary.append(line.strip())
    return " ".join(summary), items


def commits_since_last_tag():
    """Commit subjects since the last tag, as a first draft when nobody wrote
    the Unreleased section. Release commits say nothing to a user."""
    try:
        tag = subprocess.run(["git", "describe", "--tags", "--abbrev=0"], cwd=ROOT,
                             check=True, capture_output=True, text=True).stdout.strip()
        log = subprocess.run(["git", "log", "--reverse", "--no-merges", "--format=%s",
                              f"{tag}..HEAD"], cwd=ROOT, check=True,
                             capture_output=True, text=True).stdout
    except subprocess.CalledProcessError as error:
        die(f"git failed: {error.stderr.strip()}")
    return [s for s in log.splitlines() if s and not s.startswith("Release ")]


def plain(text):
    """Drop Markdown code spans: AppStream and rpm show them literally."""
    return re.sub(r"`([^`]*)`", r'"\1"', text)


def wrap(text, indent, width=80):
    return textwrap.fill(text, width=width, initial_indent=indent,
                         subsequent_indent=indent + "  ", break_on_hyphens=False)


def metainfo_release(version, date, summary, items):
    lines = [f'    <release version="{version}" date="{date}">', "      <description>"]
    if summary:
        lines.append(textwrap.fill(f"<p>{escape(plain(summary))}</p>", width=80,
                                   initial_indent=" " * 8, subsequent_indent=" " * 8,
                                   break_on_hyphens=False))
    if items:
        lines.append("        <ul>")
        for item in items:
            lines.append(textwrap.fill(f"<li>{escape(plain(item))}</li>", width=80,
                                       initial_indent=" " * 10,
                                       subsequent_indent=" " * 10,
                                       break_on_hyphens=False))
        lines.append("        </ul>")
    lines += ["      </description>", "    </release>"]
    return "\n".join(lines) + "\n"


def first_sentence(item):
    """rpm changelog lines are one-liners; the first sentence of a changelog
    item is written to stand on its own."""
    sentence = re.split(r"(?<=[.!?])\s+(?=[A-Z\"])", plain(item), maxsplit=1)[0]
    # rpm expands macros even inside %changelog.
    return sentence.rstrip(".").replace("%", "%%")


def spec_changelog(version, date, spec_text, items, summary):
    # Reuse the previous entry's packager rather than inventing one.
    packager = re.search(r"^%changelog\n\* \w{3} \w{3} \d{2} \d{4} (.+?) - ", spec_text, re.M)
    if not packager:
        die("could not find the packager of the last %changelog entry")
    # rpmbuild rejects an entry whose weekday does not match its date, which is
    # why this is computed rather than typed. %a/%b are locale-dependent.
    day = datetime.date.fromisoformat(date)
    weekdays = ["Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"]
    months = ["Jan", "Feb", "Mar", "Apr", "May", "Jun",
              "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"]
    stamp = f"{weekdays[day.weekday()]} {months[day.month - 1]} {day.day:02d} {day.year}"
    lines = [f"* {stamp} {packager.group(1)} - {version}-1"]
    for entry in (items or [summary]):
        lines.append(wrap(f"- {first_sentence(entry)}", ""))
    return "\n".join(lines) + "\n\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("version", help="the new version, e.g. 0.6")
    parser.add_argument("--date", default=datetime.date.today().isoformat(),
                        help="release date, YYYY-MM-DD (default: today)")
    args = parser.parse_args()

    version, date = args.version, args.date
    if not re.fullmatch(r"\d+(\.\d+)+", version):
        die(f"'{version}' is not a version like 0.6")
    try:
        datetime.date.fromisoformat(date)
    except ValueError:
        die(f"'{date}' is not a YYYY-MM-DD date")
    old = current_version()
    if [int(n) for n in version.split(".")] <= [int(n) for n in old.split(".")]:
        die(f"{version} is not newer than the current {old}")

    changelog = CHANGELOG.read_text()
    if re.search(rf"^## {re.escape(version)}\b", changelog, re.M):
        die(f"CHANGELOG.md already has an entry for {version}")
    before, body, after = split_unreleased(changelog)
    summary, items = parse_entry(body)
    if not summary and not items:
        # Draft the section and stop: commit subjects are written for
        # developers, and release notes should not ship without a human pass.
        commits = commits_since_last_tag()
        if not commits:
            die("Unreleased is empty and there are no commits since the last tag")
        draft = "".join(wrap(f"- {s}", "") + "\n" for s in commits)
        CHANGELOG.write_text(f"{before}\n{draft}\n{after}")
        print("Unreleased was empty, so CHANGELOG.md now has a draft made from the\n"
              "commits since the last tag. Rewrite it for users, then run this again.")
        return

    # Leave an empty Unreleased on top for the next round of changes.
    CHANGELOG.write_text(f"{before}\n## {version} - {date}\n{body.rstrip()}\n\n{after}")

    CMAKE.write_text(sub_once(r"^(project\(lob VERSION )[0-9.]+", rf"\g<1>{version}",
                              CMAKE.read_text(), "the version in CMakeLists.txt"))

    pkgbuild = sub_once(r"^pkgver=.*$", f"pkgver={version}", PKGBUILD.read_text(),
                        "pkgver in the PKGBUILD")
    PKGBUILD.write_text(sub_once(r"^pkgrel=.*$", "pkgrel=1", pkgbuild,
                                 "pkgrel in the PKGBUILD"))

    spec = SPEC.read_text()
    entry = spec_changelog(version, date, spec, items, summary)
    spec = sub_once(r"^(Version:\s+).*$", rf"\g<1>{version}", spec, "Version: in the spec")
    spec = sub_once(r"^(Release:\s+)\d+", r"\g<1>1", spec, "Release: in the spec")
    spec = sub_once(r"^%changelog\n", lambda m: m.group(0) + entry, spec,
                    "%changelog in the spec")
    SPEC.write_text(spec)

    METAINFO.write_text(sub_once(r"^  <releases>\n",
                                 lambda m: m.group(0) + metainfo_release(version, date,
                                                                         summary, items),
                                 METAINFO.read_text(), "<releases> in the metainfo"))

    # CI diffs .SRCINFO against its PKGBUILD, so a release without this fails.
    if shutil.which("makepkg"):
        srcinfo = subprocess.run(["makepkg", "--printsrcinfo"], cwd=PKGBUILD.parent,
                                 check=True, capture_output=True, text=True).stdout
        (PKGBUILD.parent / ".SRCINFO").write_text(srcinfo)
    else:
        print("release: makepkg not found; regenerate packaging/aur/lob/.SRCINFO "
              "on Arch before committing", file=sys.stderr)

    subprocess.run([str(ROOT / "packaging/check-version.sh")], check=True)

    print(f"""
Review with 'git diff', then:

    git commit -am "Release {version}"
    git tag -a v{version} -m "Lob {version}"
    git push origin main --tags""")


if __name__ == "__main__":
    main()
