#!/usr/bin/env python3
"""Add admins and key users (Fab Staff) from a backend user list to the RFID whitelist.

The input is the user table copied from the backend "Users" page into a text file
(columns: # / Nome / Cognome / Ruoli / Tessera UUID / Email / Stato, separated by
tabs or by two or more spaces). Only active users with a whitelisted role are taken.

The whitelist in conf/secrets.hpp is updated in place: cards already present are
kept (and updated if their level or name changed), new cards are appended, and LEN
is adjusted. Use --replace to drop the existing entries instead.

Usage:
    python tools/update_whitelist.py users.txt
    python tools/update_whitelist.py users.txt --dry-run
    python tools/update_whitelist.py users.txt --replace
    python tools/update_whitelist.py users.txt --role "Fab Users=NormalUser"
"""

import argparse
import re
import shutil
import sys
import unicodedata
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_SECRETS = REPO_ROOT / "conf" / "secrets.hpp"

# Backend role name (lower case) -> FabUser::UserLevel
DEFAULT_ROLES = {"admins": "FabAdmin", "fab staff": "FabStaff"}
VALID_LEVELS = ("NormalUser", "FabStaff", "FabAdmin")
ACTIVE_STATES = ("attivo", "active")
MAX_ENTRIES = 255  # LEN is a uint8_t

WHITELIST_RE = re.compile(r"(inline\s+constexpr\s+WhiteList\s+whitelist\s*\{)(.*?)(\}\s*;)", re.DOTALL)
ENTRY_RE = re.compile(r'std::make_tuple\(\s*0x([0-9A-Fa-f]+)\s*,\s*FabUser::UserLevel::(\w+)\s*,\s*"((?:[^"\\]|\\.)*)"\s*\)')
LEN_RE = re.compile(r"(inline\s+constexpr\s+uint8_t\s+LEN\s*=\s*)\d+U?(\s*;)")
UID_RE = re.compile(r"^[0-9A-Fa-f]{1,16}$")


def clean_name(first: str, last: str) -> str:
    """Builds an ASCII display name safe to put in a C++ string literal."""
    parts = [p.strip() for p in (first, last) if p.strip() not in ("", "-")]
    name = unicodedata.normalize("NFKD", " ".join(parts)).encode("ascii", "ignore").decode()
    return re.sub(r'[\\"]', "", name)


def parse_users(path: Path, roles: dict) -> list:
    """Returns [(uid, level, name)] for the active users having a whitelisted role."""
    users = []
    for line_no, line in enumerate(path.read_text(encoding="utf-8-sig").splitlines(), 1):
        fields = [f.strip() for f in re.split(r"\t|\s{2,}", line.strip())]
        if len(fields) < 7 or not re.match(r"^#?\d+$", fields[0]):
            continue  # header or unrelated line
        _, first, last, role, uid, _email, state = fields[:7]
        level = roles.get(role.lower())
        if level is None or state.lower() not in ACTIVE_STATES:
            continue
        if not UID_RE.match(uid) or int(uid, 16) == 0:
            print(f"warning: line {line_no}: invalid card UID '{uid}', skipped", file=sys.stderr)
            continue
        users.append((int(uid, 16), level, clean_name(first, last)))
    return users


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("users_file", type=Path, help="text file with the backend user table")
    parser.add_argument("--secrets", type=Path, default=DEFAULT_SECRETS, help="secrets.hpp to update (default: conf/secrets.hpp)")
    parser.add_argument("--role", action="append", default=[], metavar="ROLE=LEVEL",
                        help="extra backend role to import, e.g. \"Fab Users=NormalUser\" (repeatable)")
    parser.add_argument("--replace", action="store_true", help="drop the existing whitelist entries instead of merging")
    parser.add_argument("--dry-run", action="store_true", help="show the result without writing the file")
    args = parser.parse_args()

    roles = dict(DEFAULT_ROLES)
    for mapping in args.role:
        role, sep, level = mapping.partition("=")
        if not sep or level.strip() not in VALID_LEVELS:
            parser.error(f"invalid --role '{mapping}', level must be one of {', '.join(VALID_LEVELS)}")
        roles[role.strip().lower()] = level.strip()

    if not args.secrets.exists():
        example = args.secrets.with_name(args.secrets.name + ".example")
        if not example.exists():
            parser.error(f"{args.secrets} not found")
        shutil.copyfile(example, args.secrets)
        print(f"created {args.secrets} from {example.name}")

    with open(args.secrets, encoding="utf-8", newline="") as f:
        content = f.read()
    block = WHITELIST_RE.search(content)
    if not block or not LEN_RE.search(content):
        print(f"error: whitelist or LEN not found in {args.secrets}", file=sys.stderr)
        return 1

    # uid -> (level, name), insertion order is the order in the file
    entries = {}
    if not args.replace:
        for uid, level, name in ENTRY_RE.findall(block.group(2)):
            entries[int(uid, 16)] = (level, name)

    added = updated = 0
    for uid, level, name in parse_users(args.users_file, roles):
        if uid not in entries:
            added += 1
        elif entries[uid] != (level, name):
            updated += 1
        entries[uid] = (level, name)

    if not entries:
        print("error: resulting whitelist is empty, nothing written", file=sys.stderr)
        return 1
    if len(entries) > MAX_ENTRIES:
        print(f"error: {len(entries)} entries, maximum is {MAX_ENTRIES}", file=sys.stderr)
        return 1

    newline = "\r\n" if "\r\n" in content else "\n"
    rows = [f'      std::make_tuple(0x{uid:08X}, FabUser::UserLevel::{level}, "{name}")'
            for uid, (level, name) in entries.items()]
    body = newline + ("," + newline).join(rows)
    content = WHITELIST_RE.sub(lambda m: m.group(1) + body + "};", content, count=1)
    content = LEN_RE.sub(lambda m: f"{m.group(1)}{len(entries)}U{m.group(2)}", content, count=1)

    print(f"{added} added, {updated} updated, {len(entries)} cards in whitelist")
    if args.dry_run:
        print("\n".join(rows))
        return 0

    with open(args.secrets, "w", encoding="utf-8", newline="") as f:
        f.write(content)
    print(f"written {args.secrets}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
