#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
r"""
CommonRPG Assisted Privacy, Secret & Release-Hygiene Scanner (Zero External Dependencies)

Usage:
  python tools/redact_check.py --root <dir_or_file> [--git-all] [--disallow-uasset]
                               [--extra-forbidden <word>] [--allow-email <exact_addr>]

Note: Automated scanning is an auxiliary guard and does NOT replace whitelist export
and independent human sampling before publishing.
"""

import argparse
import hashlib
import os
import re
import struct
import subprocess
import sys
import zlib
from pathlib import Path
from typing import Optional

MAX_TEXT_BYTES = 20 * 1024 * 1024    # 20 MiB fail-closed cap
MAX_IMG_BYTES = 40 * 1024 * 1024     # 40 MiB fail-closed cap
MAX_BLOB_BYTES = 40 * 1024 * 1024    # 40 MiB pre-read Git blob cap
MAX_DECOMP_BYTES = 10 * 1024 * 1024  # 10 MiB fail-closed zlib decompression cap
GIT_TIMEOUT_SEC = 120                # Prevent hang on huge/corrupt repos

KNOWN_TEXT_EXTS = {
    ".md", ".txt", ".json", ".toml", ".yaml", ".yml", ".ini", ".cfg",
    ".h", ".hpp", ".c", ".cpp", ".cs", ".py", ".ps1", ".cmd", ".bat", ".sh",
    ".js", ".mjs", ".ts", ".uplugin", ".uproject", ".csv", ".log", ".xml",
}
KNOWN_TEXT_NAMES = {"license", "notice", ".gitignore", "makefile", "dockerfile", "readme"}
IMG_EXTS = {".png", ".jpg", ".jpeg", ".webp"}
UNAPPROVED_BIN_EXTS = {
    ".uasset", ".umap", ".pak", ".ucas", ".utoc", ".exe", ".dll", ".pdb",
    ".lib", ".obj", ".so", ".dylib", ".dmp", ".pfx", ".p12", ".key", ".pem",
    ".zip", ".7z", ".rar", ".tar", ".gz", ".fbx", ".glb", ".gltf", ".blend",
}

# Dynamic assembly prevents self-matching in clean initial Git diff
_W_USERS = "Us" + "ers"
_W_GDEV = "Game" + "Dev"
_W_FAB = "Content[/\\\\]+Third" + "Party[/\\\\]+Fab"
_W_MH = "Meta" + "Human"

PATTERNS = [
    ("LOCAL_USER_PATH_WIN", re.compile(rf"[A-Za-z]:[/\\]+{_W_USERS}[/\\]+[^/\\\s\"'`<>]+", re.IGNORECASE)),
    ("LOCAL_USER_PATH_POSIX", re.compile(rf"(?:/{_W_USERS}/|/ho" + r"me/)[A-Za-z0-9._-]+")),
    ("LOCAL_DEV_DRIVE", re.compile(rf"[A-Za-z]:[/\\]+{_W_GDEV}(?:[/\\]|$)", re.IGNORECASE)),
    ("UNC_NETWORK_PATH", re.compile(r"\\\\[A-Za-z0-9._-]{2,}\\[^\s\"'`<>]+")),
    ("SECRET_OPENAI_KEY", re.compile(r"(?<![A-Za-z0-9_-])sk-(?:proj-|svcacct-)?[A-Za-z0-9_-]{20,}(?![A-Za-z0-9_-])")),
    ("SECRET_GITHUB_PAT", re.compile(r"(?<![A-Za-z0-9_])(?:ghp|gho|ghu|ghs|ghr)_[A-Za-z0-9]{20,}(?![A-Za-z0-9_])")),
    ("SECRET_GITHUB_FINE_PAT", re.compile(r"(?<![A-Za-z0-9_])github_pat_[A-Za-z0-9_]{20,}(?![A-Za-z0-9_])")),
    ("SECRET_AWS_KEY", re.compile(r"(?<![A-Za-z0-9])(?:AKIA|ASIA)[0-9A-Z]{16}(?![A-Za-z0-9])")),
    (
        "SECRET_AWS_SECRET",
        re.compile(
            r"(?i)(?<![A-Za-z0-9_])aws_secret(?:_access)?_key[\"']?\s*[:=]\s*[\"']?[A-Za-z0-9/+=]{40}[\"']?(?![A-Za-z0-9/+=])"
        ),
    ),
    ("SECRET_GOOGLE_API", re.compile(r"(?<![A-Za-z0-9_-])AIza[0-9A-Za-z_-]{35}(?![A-Za-z0-9_-])")),
    (
        "SECRET_JWT",
        re.compile(r"(?<![A-Za-z0-9_-])eyJ[A-Za-z0-9_-]{4,}\.(?:eyJ[A-Za-z0-9_-]*|e30)\.[A-Za-z0-9_-]{8,}(?![A-Za-z0-9_-])"),
    ),
    ("SECRET_BEARER", re.compile(r"(?i)(?<![A-Za-z])Bearer\s+[A-Za-z0-9._~+/=-]{20,}")),
    ("SECRET_PRIVATE_KEY", re.compile(r"-----BEGIN (?:RSA |EC |DSA |OPENSSH |ENCRYPTED )?PRIVATE KEY-----")),
    ("RESTRICTED_STORE_PATH", re.compile(_W_FAB, re.IGNORECASE)),
    ("RESTRICTED_MH_REF", re.compile(rf"(?<![A-Za-z0-9_]){_W_MH}(?![A-Za-z0-9_])", re.IGNORECASE)),
]

# ASCII-bounded email regex that also catches CJK-adjacent addresses and trailing English periods
EMAIL_RX = re.compile(
    r"(?<![A-Za-z0-9._%+-])[A-Za-z0-9._%+-]+@[A-Za-z0-9-]+(?:\.[A-Za-z0-9-]+)*\.[A-Za-z]{2,}(?![A-Za-z0-9-])"
)
DEFAULT_ALLOWED_EXACT_EMAILS = {
    "git@github.com",
}
DEFAULT_ALLOWED_NOREPLY_SUFFIX = "@users.noreply.github.com"

FORBIDDEN_FILENAMES = {
    "auth.json",
    ".credentials.yaml",
    ".env",
    ".netrc",
    "id_rsa",
    "id_ed25519",
}

JPEG_SOF_MARKERS = {
    0xC0, 0xC1, 0xC2, 0xC3, 0xC5, 0xC6, 0xC7,
    0xC9, 0xCA, 0xCB, 0xCD, 0xCE, 0xCF,
}


class SafeArgumentParser(argparse.ArgumentParser):
    """Suppress raw CLI argument values on parser error so invalid flags never echo secrets/emails."""

    def error(self, message: str):
        print("ERROR: invalid CLI arguments (details suppressed for safety)", file=sys.stderr)
        sys.exit(2)


def mask_val(val: str) -> str:
    return f"***REDACTED(len={len(val)})***"


def anon_label(raw_label: str, prefix: str = "item") -> str:
    """Always anonymize file paths/names by default so sensitive filenames can never echo to output."""
    digest = hashlib.sha256(raw_label.encode("utf-8", errors="replace")).hexdigest()[:12]
    return f"<{prefix}#{digest}>"


def is_forbidden_filename(name: str) -> bool:
    low = name.lower()
    if low in FORBIDDEN_FILENAMES:
        return True
    if low.startswith(".env.") or low.endswith(".env"):
        return True
    return False


def decode_candidate_texts(raw: bytes, extra_forbidden: list):
    """
    Yield (encoding_tag, text) pairs across UTF-8 and even/odd UTF-16LE/BE offsets.
    Never returns early on UTF-16 BOM so mixed-encoding logs (BOM + appended UTF-8/ASCII) are also scanned.
    """
    if not raw:
        return
    if raw.startswith(b"\xef\xbb\xbf"):
        yield ("utf8-bom", raw.decode("utf-8-sig", errors="replace"))
    else:
        yield ("utf8", raw.decode("utf-8", errors="replace"))

    has_u16_bom = raw.startswith((b"\xff\xfe", b"\xfe\xff"))
    need_utf16 = has_u16_bom or (b"\x00" in raw) or any(ord(c) > 127 for w in extra_forbidden for c in w)
    if need_utf16 and len(raw) >= 4:
        even_len = (len(raw) // 2) * 2
        yield ("utf16le", raw[:even_len].decode("utf-16-le", errors="ignore"))
        yield ("utf16be", raw[:even_len].decode("utf-16-be", errors="ignore"))
        if len(raw) >= 5:
            odd_len = ((len(raw) - 1) // 2) * 2
            yield ("utf16le-odd", raw[1:1 + odd_len].decode("utf-16-le", errors="ignore"))
            yield ("utf16be-odd", raw[1:1 + odd_len].decode("utf-16-be", errors="ignore"))


def is_probably_binary(raw: bytes) -> bool:
    sample = raw[:4096]
    if not sample:
        return False
    if sample.startswith((b"\xff\xfe", b"\xfe\xff")):
        return False
    even_z = sample[0::2].count(0)
    odd_z = sample[1::2].count(0)
    half = max(1, len(sample) // 2)
    if (odd_z > half * 0.35 and odd_z > even_z * 3) or (even_z > half * 0.35 and even_z > odd_z * 3):
        return False
    return b"\x00" in sample


def scan_text(
    label: str,
    text: str,
    findings: list,
    allowed_emails: set,
    extra_forbidden: list,
    patterns_only: bool = False,
):
    # Full-text pattern scan so multi-line secrets (e.g. JSON key:\r\n"value") are never split apart
    for kind, rx in PATTERNS:
        for m in rx.finditer(text):
            val = m.group(0)
            if "<" in val and ">" in val:
                continue
            lineno = text.count("\n", 0, m.start()) + 1
            findings.append(f"[{kind}] {label}:{lineno} -> {mask_val(val)}")
    if patterns_only:
        return
    for lineno, line in enumerate(text.splitlines(), 1):
        for m in EMAIL_RX.finditer(line):
            em = m.group(0)
            low = em.lower()
            if low in allowed_emails or low.endswith(DEFAULT_ALLOWED_NOREPLY_SUFFIX):
                continue
            findings.append(f"[PRIVATE_EMAIL] {label}:{lineno} -> {mask_val(em)}")
        low_line = line.lower()
        for word in extra_forbidden:
            if word and word in low_line:
                findings.append(f"[EXTRA_FORBIDDEN] {label}:{lineno} -> {mask_val(word)}")


def scan_bytes_all_encodings(
    label: str,
    raw: bytes,
    findings: list,
    allowed_emails: set,
    extra_forbidden: list,
    patterns_only: bool = False,
):
    before = len(findings)
    seen_local = set()
    for enc_tag, text in decode_candidate_texts(raw, extra_forbidden):
        local = []
        tag_lbl = label if enc_tag in ("utf8", "utf8-bom") else f"{label}#{enc_tag}"
        scan_text(tag_lbl, text, local, allowed_emails, extra_forbidden, patterns_only=patterns_only)
        for item in local:
            if item not in seen_local:
                seen_local.add(item)
                findings.append(item)
    return len(findings) > before


def safe_zlib_decompress(data: bytes, max_bytes: int = MAX_DECOMP_BYTES) -> Optional[bytes]:
    dobj = zlib.decompressobj()
    out = dobj.decompress(data, max_bytes + 1)
    if len(out) > max_bytes or dobj.unconsumed_tail:
        return None
    tail = dobj.flush(max_bytes + 1 - len(out))
    if len(out) + len(tail) > max_bytes:
        return None
    return out + tail


def scan_jpeg_structure(raw: bytes, label: str, findings: list, allowed_emails: set, extra_forbidden: list) -> bool:
    """Strictly walk JPEG markers & entropy streams; require SOF + SOS + EOI at exact EOF."""
    if len(raw) < 4 or not raw.startswith(b"\xff\xd8"):
        return False
    pos = 2
    saw_sof = False
    saw_sos = False
    saw_eoi = False
    n = len(raw)

    while pos + 2 <= n:
        if raw[pos] != 0xFF:
            return False
        while pos + 1 < n and raw[pos + 1] == 0xFF:
            pos += 1
        if pos + 2 > n:
            return False
        marker = raw[pos + 1]
        pos += 2

        if marker == 0xD9:  # EOI
            saw_eoi = True
            break
        if marker in (0xD8, 0x01) or (0xD0 <= marker <= 0xD7):
            continue
        if pos + 2 > n:
            return False
        seg_len = struct.unpack(">H", raw[pos:pos + 2])[0]
        if seg_len < 2 or pos + seg_len > n:
            return False
        seg = raw[pos + 2:pos + seg_len]
        pos += seg_len

        if marker in JPEG_SOF_MARKERS:
            # Valid SOF payload: precision(1) + height(2) + width(2) + num_comp(1) + 3*num_comp
            if len(seg) < 6:
                return False
            num_comp = seg[5]
            if num_comp < 1 or len(seg) != 6 + 3 * num_comp:
                return False
            saw_sof = True
        elif marker in (0xE1, 0xE2, 0xED, 0xFE):
            scan_bytes_all_encodings(f"{label}#JPEG:0x{marker:02X}", seg, findings, allowed_emails, extra_forbidden)
        elif marker == 0xDA:  # SOS: must follow SOF and have valid component header
            if not saw_sof or len(seg) < 6:
                return False
            ns = seg[0]
            if ns < 1 or len(seg) != 1 + 2 * ns + 3:
                return False
            saw_sos = True
            while pos < n:
                idx = raw.find(b"\xff", pos)
                if idx == -1:
                    return False
                p = idx + 1
                while p < n and raw[p] == 0xFF:
                    p += 1
                if p >= n:
                    return False
                m = raw[p]
                if m == 0x00 or (0xD0 <= m <= 0xD7):
                    pos = p + 1
                    continue
                if m == 0xD9:  # EOI reached cleanly
                    saw_eoi = True
                    pos = p + 1
                    break
                # Another marker (e.g. progressive scan / trailing APP / COM): hand back to outer loop
                pos = p - 1
                break
            if saw_eoi:
                break

    return saw_sof and saw_sos and saw_eoi and pos == n


def scan_image_bytes(raw: bytes, ext: str, label: str, findings: list, allowed_emails: set, extra_forbidden: list):
    if len(raw) > MAX_IMG_BYTES:
        findings.append(f"[OVERSIZED_IMAGE] {label} -> size={len(raw)}")
        return

    valid_struct = False
    if ext == ".png":
        if raw.startswith(b"\x89PNG\r\n\x1a\n"):
            pos = 8
            saw_ihdr = False
            saw_idat = False
            saw_iend = False
            crc_ok = True
            while pos + 12 <= len(raw):
                length, ctype = struct.unpack(">I4s", raw[pos:pos + 8])
                if pos + 12 + length > len(raw):
                    crc_ok = False
                    break
                cdata = raw[pos + 8:pos + 8 + length]
                expected_crc = struct.unpack(">I", raw[pos + 8 + length:pos + 12 + length])[0]
                if (zlib.crc32(ctype + cdata) & 0xFFFFFFFF) != expected_crc:
                    crc_ok = False
                    break
                pos += 12 + length
                if not saw_ihdr:
                    if ctype != b"IHDR" or length != 13:
                        crc_ok = False
                        break
                    saw_ihdr = True
                    continue
                if ctype == b"IDAT" and length > 0:
                    saw_idat = True
                if ctype == b"IEND":
                    saw_iend = (length == 0)
                    break
                if ctype == b"tEXt":
                    scan_bytes_all_encodings(f"{label}#PNG:tEXt", cdata, findings, allowed_emails, extra_forbidden)
                elif ctype == b"eXIf":
                    scan_bytes_all_encodings(f"{label}#PNG:eXIf", cdata, findings, allowed_emails, extra_forbidden)
                elif ctype == b"zTXt":
                    sep = cdata.find(b"\x00")
                    if sep != -1 and sep + 2 <= len(cdata):
                        try:
                            unz = safe_zlib_decompress(cdata[sep + 2:])
                        except Exception:
                            findings.append(f"[PNG_ZTXT_DECODE_ERR] {label}")
                            continue
                        if unz is None:
                            findings.append(f"[PNG_ZTXT_SIZE_LIMIT] {label}")
                        else:
                            scan_bytes_all_encodings(f"{label}#PNG:zTXt", unz, findings, allowed_emails, extra_forbidden)
                elif ctype == b"iTXt":
                    sep = cdata.find(b"\x00")
                    if sep != -1 and sep + 3 <= len(cdata):
                        comp_flag = cdata[sep + 1]
                        rest = cdata[sep + 3:]
                        p1 = rest.find(b"\x00")
                        p2 = rest.find(b"\x00", p1 + 1) if p1 != -1 else -1
                        payload = rest[p2 + 1:] if p2 != -1 else rest
                        if comp_flag == 1:
                            try:
                                payload = safe_zlib_decompress(payload)
                            except Exception:
                                findings.append(f"[PNG_ITXT_DECODE_ERR] {label}")
                                continue
                            if payload is None:
                                findings.append(f"[PNG_ITXT_SIZE_LIMIT] {label}")
                                continue
                        scan_bytes_all_encodings(f"{label}#PNG:iTXt", payload, findings, allowed_emails, extra_forbidden)
            valid_struct = crc_ok and saw_ihdr and saw_idat and saw_iend and pos == len(raw)
    elif ext in (".jpg", ".jpeg"):
        valid_struct = scan_jpeg_structure(raw, label, findings, allowed_emails, extra_forbidden)
    elif ext == ".webp":
        if len(raw) >= 12 and raw[:4] == b"RIFF" and raw[8:12] == b"WEBP":
            riff_size = struct.unpack("<I", raw[4:8])[0]
            if riff_size >= 4 and 8 + riff_size == len(raw):
                pos = 12
                end = 8 + riff_size
                ok_chunks = True
                saw_img_chunk = False
                while pos + 8 <= end:
                    fourcc = raw[pos:pos + 4]
                    clen = struct.unpack("<I", raw[pos + 4:pos + 8])[0]
                    if pos + 8 + clen > end:
                        ok_chunks = False
                        break
                    cdata = raw[pos + 8:pos + 8 + clen]
                    if fourcc in (b"VP8 ", b"VP8L") and clen > 0:
                        saw_img_chunk = True
                    if fourcc in (b"EXIF", b"XMP "):
                        tag = fourcc.decode("ascii", errors="ignore").strip()
                        scan_bytes_all_encodings(f"{label}#WEBP:{tag}", cdata, findings, allowed_emails, extra_forbidden)
                    pos += 8 + clen + (clen & 1)
                valid_struct = ok_chunks and saw_img_chunk and pos == end

    # Always scan raw image bytes for high-entropy secrets/paths (blocks polyglot hiding in DQT/DHT/IDAT/entropy)
    if len(raw) <= MAX_TEXT_BYTES:
        scan_bytes_all_encodings(
            f"{label}#RAW",
            raw,
            findings,
            allowed_emails,
            extra_forbidden,
            patterns_only=valid_struct,
        )
    if not valid_struct:
        findings.append(f"[INVALID_IMAGE] {label}")


def scan_blob_entry(
    raw_rel: str,
    raw_bytes: bytes,
    findings: list,
    disallow_uasset: bool,
    allowed_emails: set,
    extra_forbidden: list,
    prefix: str = "worktree",
):
    slbl = anon_label(raw_rel, prefix=prefix)
    # Always scan the path/filename itself for embedded emails/secrets/paths/forbidden strings
    scan_text(f"{slbl}#PATH", raw_rel, findings, allowed_emails, extra_forbidden)

    p = Path(raw_rel)
    if is_forbidden_filename(p.name):
        findings.append(f"[FORBIDDEN_FILE] {slbl}")
        return
    ext = p.suffix.lower()
    if disallow_uasset and ext in (".uasset", ".umap"):
        findings.append(f"[DISALLOWED_UASSET] {slbl}")
        return
    if ext in UNAPPROVED_BIN_EXTS and not (ext in (".uasset", ".umap") and not disallow_uasset):
        findings.append(f"[UNAPPROVED_BINARY] {slbl}")
        return
    if ext in IMG_EXTS:
        scan_image_bytes(raw_bytes, ext, slbl, findings, allowed_emails, extra_forbidden)
        return
    if len(raw_bytes) > MAX_TEXT_BYTES:
        findings.append(f"[OVERSIZED_FILE] {slbl} -> size={len(raw_bytes)}")
        return
    # Scan all encodings first, and fail-closed on unknown binary files
    scan_bytes_all_encodings(slbl, raw_bytes, findings, allowed_emails, extra_forbidden)
    is_known_text = ext in KNOWN_TEXT_EXTS or p.name.lower() in KNOWN_TEXT_NAMES
    if not is_known_text and is_probably_binary(raw_bytes):
        findings.append(f"[UNKNOWN_BINARY_FILE] {slbl}")


def read_bounded_file(path: Path, max_bytes: int) -> Optional[bytes]:
    size = path.stat().st_size
    if size > max_bytes:
        return None
    with path.open("rb") as fh:
        data = fh.read(max_bytes + 1)
    if len(data) > max_bytes:
        return None
    return data


def record_symlink(path: Path, slbl: str, findings: list, allowed_emails: set, extra_forbidden: list):
    findings.append(f"[SYMLINK_DISALLOWED] {slbl}")
    try:
        scan_text(f"{slbl}#SYMLINK", os.readlink(path), findings, allowed_emails, extra_forbidden)
    except Exception:
        pass


def scan_worktree(root: Path, findings: list, disallow_uasset: bool, allowed_emails: set, extra_forbidden: list):
    cap = max(MAX_TEXT_BYTES, MAX_IMG_BYTES)
    if root.is_symlink():
        record_symlink(root, anon_label(root.name, prefix="root"), findings, allowed_emails, extra_forbidden)
        return

    if root.is_file():
        slbl = anon_label(root.name, prefix="target")
        try:
            raw = read_bounded_file(root, cap)
        except Exception as e:
            findings.append(f"[READ_ERROR] {slbl} -> {type(e).__name__}")
            return
        if raw is None:
            findings.append(f"[OVERSIZED_FILE] {slbl}")
            return
        scan_blob_entry(root.name, raw, findings, disallow_uasset, allowed_emails, extra_forbidden, prefix="target")
        return

    base = root.resolve()

    def on_walk_err(err):
        findings.append(f"[WALK_ERROR] <DIR_ACCESS_DENIED> -> {type(err).__name__}")

    for dirpath, dirnames, filenames in os.walk(str(base), onerror=on_walk_err):
        keep_dirs = []
        for d in sorted(dirnames):
            if d == ".git":
                continue
            full_d = Path(dirpath) / d
            if full_d.is_symlink():
                try:
                    rel_d = str(full_d.relative_to(base)).replace("\\", "/")
                except Exception:
                    rel_d = d
                record_symlink(full_d, anon_label(rel_d, prefix="dirlink"), findings, allowed_emails, extra_forbidden)
                continue
            keep_dirs.append(d)
        dirnames[:] = keep_dirs

        for fn in sorted(filenames):
            full = Path(dirpath) / fn
            try:
                rel = str(full.relative_to(base)).replace("\\", "/")
            except Exception:
                rel = fn
            slbl = anon_label(rel, prefix="worktree")
            if full.is_symlink():
                record_symlink(full, slbl, findings, allowed_emails, extra_forbidden)
                continue
            try:
                raw = read_bounded_file(full, cap)
            except Exception as e:
                findings.append(f"[READ_ERROR] {slbl} -> {type(e).__name__}")
                continue
            if raw is None:
                findings.append(f"[OVERSIZED_FILE] {slbl}")
                continue
            scan_blob_entry(rel, raw, findings, disallow_uasset, allowed_emails, extra_forbidden, prefix="worktree")


def run_git_fail_closed(repo: Path, git_args: list, findings: list, label: str) -> Optional[bytes]:
    try:
        proc = subprocess.run(
            ["git", "-c", "core.quotePath=false", "-C", str(repo)] + git_args,
            capture_output=True,
            check=False,
            timeout=GIT_TIMEOUT_SEC,
        )
    except subprocess.TimeoutExpired:
        findings.append(f"[GIT_CMD_TIMEOUT] {label}")
        return None
    if proc.returncode != 0:
        findings.append(f"[GIT_CMD_FAILED] {label} exit={proc.returncode}")
        return None
    return proc.stdout


def scan_git_history(repo: Path, findings: list, disallow_uasset: bool, allowed_emails: set, extra_forbidden: list):
    if not (repo / ".git").exists():
        findings.append("[GIT_MISSING] --git-all requested without .git directory")
        return

    # 1. Full commit authors, committers, emails, subjects, AND full multi-line bodies (%B) across ALL refs
    meta_raw = run_git_fail_closed(
        repo,
        ["log", "--all", "--format=COMMIT:%H%nAN:%an%nAE:%ae%nCN:%cn%nCE:%ce%nBODY:%B%n---END---"],
        findings,
        "git:log-meta",
    )
    if meta_raw is not None:
        scan_bytes_all_encodings("git:log-meta", meta_raw, findings, allowed_emails, extra_forbidden)

    # 2. Annotated tag metadata (tagger name/email + full tag message)
    tags_raw = run_git_fail_closed(
        repo,
        ["for-each-ref", "--format=TAG:%(refname)%0aTN:%(taggername)%0aTE:%(taggeremail)%0aMSG:%(contents)%0a---END---", "refs/tags"],
        findings,
        "git:tags-meta",
    )
    if tags_raw is not None and tags_raw.strip():
        scan_bytes_all_encodings("git:tags-meta", tags_raw, findings, allowed_emails, extra_forbidden)

    # 3. Traverse EVERY commit tree and inspect EVERY unique (mode, blob_oid, path) with pre-read size check
    commits_raw = run_git_fail_closed(repo, ["rev-list", "--all"], findings, "git:rev-list")
    if commits_raw is None:
        return
    seen_triples = set()
    for cid in commits_raw.decode("utf-8", errors="replace").splitlines():
        cid = cid.strip()
        if not cid:
            continue
        tree_raw = run_git_fail_closed(repo, ["ls-tree", "-r", "-z", cid], findings, f"git:ls-tree:{cid[:8]}")
        if tree_raw is None:
            continue
        for entry in tree_raw.split(b"\x00"):
            if not entry or b"\t" not in entry:
                continue
            head_part, path_part = entry.split(b"\t", 1)
            meta_tokens = head_part.decode("ascii", errors="replace").split()
            if len(meta_tokens) < 3 or meta_tokens[1] != "blob":
                continue
            mode = meta_tokens[0]
            oid = meta_tokens[2]
            rel_path = path_part.decode("utf-8", errors="replace")
            triple = (mode, oid, rel_path)
            if triple in seen_triples:
                continue
            seen_triples.add(triple)

            if mode == "120000":
                findings.append(f"[SYMLINK_DISALLOWED] {anon_label(rel_path, prefix=f'git:{oid[:10]}')}")

            size_raw = run_git_fail_closed(repo, ["cat-file", "-s", oid], findings, f"git:cat-size:{oid[:10]}")
            if size_raw is None:
                continue
            try:
                blob_size = int(size_raw.decode("ascii", errors="strict").strip())
            except ValueError:
                findings.append(f"[GIT_SIZE_PARSE_ERR] git:{oid[:10]}")
                continue
            if blob_size > MAX_BLOB_BYTES:
                findings.append(f"[OVERSIZED_GIT_BLOB] {anon_label(rel_path, prefix=f'git:{oid[:10]}')} -> size={blob_size}")
                continue

            blob_bytes = run_git_fail_closed(repo, ["cat-file", "blob", oid], findings, f"git:cat-file:{oid[:10]}")
            if blob_bytes is None:
                continue
            scan_blob_entry(
                rel_path,
                blob_bytes,
                findings,
                disallow_uasset,
                allowed_emails,
                extra_forbidden,
                prefix=f"git:{oid[:10]}",
            )


def run_main() -> int:
    ap = SafeArgumentParser(description="CommonRPG assisted privacy & release-hygiene scanner")
    ap.add_argument("--root", required=True, help="File or directory to scan")
    ap.add_argument("--git-all", action="store_true", help="Fail-closed scan of all Git commits, tags & historical blobs")
    ap.add_argument("--disallow-uasset", action="store_true", help="Reject any .uasset/.umap in worktree or Git history")
    ap.add_argument("--extra-forbidden", action="append", default=[], help="Extra case-insensitive forbidden string (e.g. username/hostname)")
    ap.add_argument("--allow-email", action="append", default=[], help="Exact email address to allow")
    args = ap.parse_args()

    root = Path(args.root)
    if not root.exists() and not root.is_symlink():
        print("ERROR: target path does not exist", file=sys.stderr)
        return 2

    allowed_emails = set(DEFAULT_ALLOWED_EXACT_EMAILS) | {e.strip().lower() for e in args.allow_email if e.strip()}
    extra_forbidden = [w.lower() for w in args.extra_forbidden if w.strip()]

    findings = []
    scan_worktree(root, findings, args.disallow_uasset, allowed_emails, extra_forbidden)
    if args.git_all:
        scan_git_history(root, findings, args.disallow_uasset, allowed_emails, extra_forbidden)

    if findings:
        print(f"FAIL ({len(findings)} findings):")
        for f in findings[:100]:
            print("  " + f)
        if len(findings) > 100:
            print(f"  ... and {len(findings) - 100} more")
        return 1

    print("PASS (0 findings)")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(run_main())
    except Exception as exc:
        print(f"ERROR: scanner aborted fail-closed ({type(exc).__name__})", file=sys.stderr)
        sys.exit(2)
