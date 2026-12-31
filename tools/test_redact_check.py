#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""
Self-contained negative & positive regression suite for tools/redact_check.py.
Uses dynamic synthetic strings so this test file itself passes redact_check with 0 findings.
Uses explicit check() instead of assert so `python -O` cannot silently bypass failures.

Usage:
  python tools/test_redact_check.py [--allow-email <project_email>]
"""

import argparse
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

PY = sys.executable
TOOLS_DIR = Path(__file__).resolve().parent
SCANNER = TOOLS_DIR / "redact_check.py"
REPO_ROOT = TOOLS_DIR.parent


def check(cond: bool, msg: str):
    if not cond:
        raise RuntimeError(f"REGRESSION CHECK FAILED: {msg}")


def _mk_email(user: str, domain: str) -> str:
    return user + "@" + domain


def _mk_pat() -> str:
    return "ghp" + "_" + ("A" * 36)


def _mk_aws_key() -> str:
    return "AWS_SECRET" + "_ACCESS_KEY"


def _mk_png_chunk(ctype: bytes, cdata: bytes) -> bytes:
    crc = zlib.crc32(ctype + cdata) & 0xFFFFFFFF
    return struct.pack(">I4s", len(cdata), ctype) + cdata + struct.pack(">I", crc)


def _mk_valid_png(extra_chunks=(), include_idat: bool = True) -> bytes:
    sig = b"\x89PNG\r\n\x1a\n"
    ihdr = _mk_png_chunk(b"IHDR", struct.pack(">IIBBBBB", 1, 1, 8, 2, 0, 0, 0))
    idat = _mk_png_chunk(b"IDAT", zlib.compress(b"\x00\x00\x00\x00")) if include_idat else b""
    iend = _mk_png_chunk(b"IEND", b"")
    return sig + ihdr + b"".join(extra_chunks) + idat + iend


def _mk_valid_jpeg(app1_payload: bytes = b"") -> bytes:
    # Real 1x1 baseline JPEG structure with DQT, SOF0, DHT (DC+AC), SOS, entropy, EOI
    parts = [b"\xff\xd8"]
    if app1_payload:
        parts.append(b"\xff\xe1" + struct.pack(">H", len(app1_payload) + 2) + app1_payload)
    dqt = bytes([0]) + bytes([16] * 64)
    parts.append(b"\xff\xdb" + struct.pack(">H", len(dqt) + 2) + dqt)
    sof0 = bytes([8, 0, 1, 0, 1, 1, 1, 0x11, 0])
    parts.append(b"\xff\xc0" + struct.pack(">H", len(sof0) + 2) + sof0)
    dht_dc = bytes([0x00, 1] + [0] * 15 + [0])
    dht_ac = bytes([0x10, 1] + [0] * 15 + [0])
    parts.append(b"\xff\xc4" + struct.pack(">H", len(dht_dc) + 2) + dht_dc)
    parts.append(b"\xff\xc4" + struct.pack(">H", len(dht_ac) + 2) + dht_ac)
    sos = bytes([1, 1, 0x00, 0x00, 0x3F, 0x00])
    parts.append(b"\xff\xda" + struct.pack(">H", len(sos) + 2) + sos)
    parts.append(b"\x00\xff\x00\x3f")  # valid entropy with byte-stuffed 0xFF 0x00
    parts.append(b"\xff\xd9")
    return b"".join(parts)


def run_scan(args):
    return subprocess.run(
        [PY, "-B", str(SCANNER)] + args,
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
    )


def git(repo: Path, args):
    r = subprocess.run(["git", "-C", str(repo)] + args, capture_output=True, text=True, encoding="utf-8")
    check(r.returncode == 0, f"git {args} failed: {r.stderr}")
    return r


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--allow-email", action="append", default=[], help="Exact project email to allow in T01 repo scan")
    args = ap.parse_args()

    tmp = Path(tempfile.mkdtemp(prefix="commonrpg_redact_test_"))
    try:
        # T01: Clean repository root passes (including this test script itself)
        clean_repo = tmp / "clean_orphan"
        shutil.copytree(REPO_ROOT, clean_repo, ignore=shutil.ignore_patterns(".git", "__pycache__"))
        git(clean_repo, ["init", "-b", "main"])
        git(clean_repo, ["config", "user.name", "CommonRPG"])
        git(clean_repo, ["config", "user.email", _mk_email("12345+commonrpg", "users.noreply.github.com")])
        git(clean_repo, ["add", "."])
        git(clean_repo, ["commit", "-m", "Clean orphan initial commit"])
        t1_args = ["--root", str(clean_repo), "--git-all", "--disallow-uasset"]
        for em in args.allow_email:
            t1_args += ["--allow-email", em]
        r = run_scan(t1_args)
        check(r.returncode == 0 and r.stdout.strip() == "PASS (0 findings)", f"T01: {r.stdout} {r.stderr}")

        # T02: Exact --allow-email & spoof rejection + trailing-dot & CJK-adjacent email
        d2 = tmp / "t02"
        d2.mkdir()
        allow_addr = _mk_email("sec", "commonrpg.org")
        (d2 / "ok.md").write_text(f"Contact {allow_addr} or {_mk_email('git', 'github.com')}\n", encoding="utf-8")
        check(run_scan(["--root", str(d2), "--allow-email", allow_addr]).returncode == 0, "T02a allowed emails failed")
        e_trail = _mk_email("foo", "bar.com")
        e_cjk = _mk_email("bob", "gmail.com")
        (d2 / "bad.md").write_text(f"Mail {e_trail}. 或者张三{e_cjk}。以及{_mk_email('xsec', 'commonrpg.org')}\n", encoding="utf-8")
        r = run_scan(["--root", str(d2), "--allow-email", allow_addr])
        check(r.returncode == 1 and r.stdout.count("[PRIVATE_EMAIL]") == 3, f"T02b: {r.stdout}")
        check(e_trail not in r.stdout and e_cjk not in r.stdout, "T02b echoed email")

        # T03: Separate JSON-body single-line + multi-line AWS secret, filename secret zero-echo, bearer, empty-payload JWT
        d3_body = tmp / "t03_body"
        d3_body.mkdir()
        aws_k = _mk_aws_key()
        aws_v = "A" * 40
        (d3_body / "single.json").write_text('{"' + aws_k + '":"' + aws_v + '"}\n', encoding="utf-8")
        (d3_body / "multi.json").write_text('{\r\n  "' + aws_k + '":\r\n  "' + aws_v + '"\r\n}\r\n', encoding="utf-8")
        (d3_body / "tokens.txt").write_text(
            "bearer " + ("b" * 24) + "\n" + "eyJ" + "hbGciOiJIUzI1NiJ9.e30.1234567890\n",
            encoding="utf-8",
        )
        r = run_scan(["--root", str(d3_body)])
        check(r.returncode == 1 and r.stdout.count("[SECRET_AWS_SECRET]") == 2, f"T03 body: {r.stdout}")
        check("[SECRET_BEARER]" in r.stdout and "[SECRET_JWT]" in r.stdout, f"T03 tokens: {r.stdout}")
        check(("A" * 16) not in r.stdout and ("b" * 12) not in r.stdout, "T03 leaked secret")

        d3_name = tmp / "t03_name"
        d3_name.mkdir()
        (d3_name / f"{aws_k}={aws_v}.json").write_text("{}\n", encoding="utf-8")
        r = run_scan(["--root", str(d3_name)])
        check(r.returncode == 1 and "[SECRET_AWS_SECRET]" in r.stdout and ("A" * 16) not in r.stdout, f"T03 name: {r.stdout}")

        # T04: JPEG empty SOI+EOI, empty SOF+SOS polyglot, valid JPEG with raw-hidden secret, valid clean JPEG pass
        d4 = tmp / "t04"
        d4.mkdir()
        json_sec = ('{"' + aws_k + '":"' + aws_v + '"}').encode("ascii")
        (d4 / "empty_tail.jpg").write_bytes(b"\xff\xd8\xff\xd9" + f"{aws_k}={aws_v}".encode("ascii"))
        (d4 / "sos_fake.jpg").write_bytes(b"\xff\xd8\xff\xda" + _mk_email("alice", "example.com").encode("ascii"))
        (d4 / "polyglot.jpg").write_bytes(bytes.fromhex("FFD8FFC00002FFDA000600000000") + json_sec + b"\xff\xd9")
        (d4 / "valid_tail.jpg").write_bytes(_mk_valid_jpeg() + _mk_pat().encode("ascii"))
        r = run_scan(["--root", str(d4)])
        check(r.returncode == 1 and r.stdout.count("[INVALID_IMAGE]") == 4, f"T04a: {r.stdout}")
        check(r.stdout.count("[SECRET_AWS_SECRET]") >= 2 and "[PRIVATE_EMAIL]" in r.stdout and "[SECRET_GITHUB_PAT]" in r.stdout, f"T04b: {r.stdout}")

        d4_ok = tmp / "t04_ok"
        d4_ok.mkdir()
        (d4_ok / "good.jpg").write_bytes(_mk_valid_jpeg())
        (d4_ok / "good.png").write_bytes(_mk_valid_png())
        r = run_scan(["--root", str(d4_ok)])
        check(r.returncode == 0, f"T04c valid JPEG/PNG failed: {r.stdout}")

        # T05: PNG missing IDAT, bad CRC, trailing after IEND, eXIf CJK UTF-16LE, compressed iTXt, zlib bomb, empty WebP
        d5 = tmp / "t05"
        d5.mkdir()
        (d5 / "no_idat.png").write_bytes(_mk_valid_png(include_idat=False))
        (d5 / "tail.png").write_bytes(_mk_valid_png() + _mk_email("tail", "corp.io").encode("ascii"))
        bad_crc = bytearray(_mk_valid_png())
        bad_crc[-1] ^= 0xFF
        (d5 / "badcrc.png").write_bytes(bytes(bad_crc))
        xp = b"X" + (("测" * 80) + _mk_email("exif", "mail.com")).encode("utf-16-le")
        itxt = b"Note\x00\x01\x00\x00\x00" + zlib.compress(_mk_email("itxt", "mail.com").encode("ascii"))
        (d5 / "meta.png").write_bytes(_mk_valid_png([_mk_png_chunk(b"eXIf", b"MM\x00*" + xp), _mk_png_chunk(b"iTXt", itxt)]))
        bomb = b"Bomb\x00\x01\x00\x00\x00" + zlib.compress(b"0" * (12 * 1024 * 1024))
        (d5 / "bomb.png").write_bytes(_mk_valid_png([_mk_png_chunk(b"iTXt", bomb)]))
        (d5 / "empty.webp").write_bytes(b"RIFF" + struct.pack("<I", 4) + b"WEBP")
        r = run_scan(["--root", str(d5)])
        check(r.returncode == 1 and r.stdout.count("[INVALID_IMAGE]") == 4, f"T05: {r.stdout}")
        check(r.stdout.count("[PRIVATE_EMAIL]") >= 3 and "[PNG_ITXT_SIZE_LIMIT]" in r.stdout, f"T05b: {r.stdout}")

        # T06: Mixed BOM UTF-16 + appended ASCII secret, plus 256x CJK BOM-less UTF-16LE/BE
        d6 = tmp / "t06"
        d6.mkdir()
        pat = _mk_pat()
        (d6 / "mixed.log").write_bytes(b"\xff\xfe" + "hello".encode("utf-16-le") + b"\n" + pat.encode("ascii"))
        (d6 / "cjk_le.txt").write_bytes((("测" * 256) + pat).encode("utf-16-le"))
        (d6 / "cjk_be.txt").write_bytes((("测" * 256) + pat).encode("utf-16-be"))
        r = run_scan(["--root", str(d6)])
        check(r.returncode == 1 and r.stdout.count("[SECRET_GITHUB_PAT]") >= 3, f"T06: {r.stdout}")

        # T07: Git history (%B commit body + annotated tag + git 120000 symlink + deleted Chinese .uasset)
        g_repo = tmp / "git_hist"
        g_repo.mkdir()
        git(g_repo, ["init", "-b", "main"])
        git(g_repo, ["config", "user.name", "Bot"])
        git(g_repo, ["config", "user.email", _mk_email("1+bot", "users.noreply.github.com")])
        (g_repo / "角色").mkdir()
        (g_repo / "角色" / "模型.uasset").write_bytes(b"\x00\x01uasset")
        blob_oid = subprocess.run(
            ["git", "-C", str(g_repo), "hash-object", "-w", "--stdin"],
            input="../outside.txt",
            capture_output=True,
            text=True,
            check=True,
        ).stdout.strip()
        git(g_repo, ["update-index", "--add", "--cacheinfo", "120000", blob_oid, "sneaky_link"])
        git(g_repo, ["add", "角色"])
        body_em = _mk_email("body", "priv.org")
        tag_em = _mk_email("tag", "priv.org")
        git(g_repo, ["commit", "-m", "clean title", "-m", f"Co-authored-by: Dev <{body_em}>"])
        git(g_repo, ["tag", "-a", "v0.0.1", "-m", f"Signed by {tag_em}"])
        git(g_repo, ["rm", "-rf", "角色", "sneaky_link"])
        (g_repo / "README.md").write_text("Clean\n", encoding="utf-8")
        git(g_repo, ["add", "README.md"])
        git(g_repo, ["commit", "-m", "cleanup"])
        r = run_scan(["--root", str(g_repo), "--git-all", "--disallow-uasset"])
        check(r.returncode == 1, f"T07: {r.stdout}")
        for tag in ("[DISALLOWED_UASSET]", "[SYMLINK_DISALLOWED]", "git:log-meta", "git:tags-meta"):
            check(tag in r.stdout, f"T07 missing {tag}: {r.stdout}")
        check(body_em not in r.stdout and tag_em not in r.stdout, "T07 echoed email")

        # T08: SafeArgumentParser zero-echo on invalid CLI flags
        bad_cli = _mk_email("cli", "leak.com")
        r = run_scan(["--bad-flag", bad_cli])
        check(r.returncode == 2 and bad_cli not in r.stderr and bad_cli not in r.stdout, f"T08: {r.stderr}")

        print("ALL 8 REGRESSION GROUPS PASSED (0 leaks, 0 false positives)")
        return 0
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
