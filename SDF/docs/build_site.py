"""Build the SDF docs site from docs/SDF-TOML-Reference.md and optionally publish it.

docs/SDF-TOML-Reference.md stays the single source. This script splits it at its numbered
"## N. Title" sections into one page each, builds with MkDocs Material, and with --publish
uploads the result to https://addi-bot.ca/SDF/.

Usage (from the SDF folder):
    python docs/build_site.py              # build into build/docs-site
    python docs/build_site.py --publish    # build, then upload over SSH

Needs mkdocs-material in build/docs-venv (created on first run).
"""
from __future__ import annotations

import argparse
import re
import shutil
import subprocess
import sys
import venv
from pathlib import Path

SDF_ROOT = Path(__file__).resolve().parent.parent
SOURCE = SDF_ROOT / "docs" / "SDF-TOML-Reference.md"
PAGES_DIR = SDF_ROOT / "build" / "docs-src"
SITE_DIR = SDF_ROOT / "build" / "docs-site"
VENV_DIR = SDF_ROOT / "build" / "docs-venv"

SSH_HOST = "addi-server"                  # ~/.ssh/config alias for the addi-bot.ca web server
REMOTE_DIR = "/home/server/website/SDF"   # DocumentRoot + /SDF
WEB_OWNER = "www-data:www-data"

SECTION = re.compile(r"^## (\d+)\. (.+)$", re.M)


def slugify(title: str) -> str:
    title = re.sub(r"`|\(.*?\)", "", title)
    return re.sub(r"[^a-z0-9]+", "-", title.lower()).strip("-")


def demote(body: str) -> str:
    """Shift headings up one level so each page's sections start at ##."""
    return re.sub(r"^#(#+) ", lambda m: m.group(1) + " ", body, flags=re.M)


def split_pages(text: str) -> list[tuple[str, str, str]]:
    """Return (filename, nav title, markdown) for each page. Section 0 becomes the home page."""
    matches = list(SECTION.finditer(text))
    if not matches:
        raise SystemExit(f"No '## N. Title' sections found in {SOURCE}")
    intro = text[: matches[0].start()].rstrip().rstrip("-").rstrip()
    pages: list[tuple[str, str, str]] = []
    for i, m in enumerate(matches):
        number, title = m.group(1), m.group(2).strip()
        end = matches[i + 1].start() if i + 1 < len(matches) else len(text)
        body = text[m.end() : end].strip().rstrip("-").rstrip()
        if number == "0":
            home = intro.replace("# SDF TOML Reference (derived from source)", "# SDF Reference", 1)
            pages.append(("index.md", "Home", f"{home}\n\n## {title}\n\n{body}\n"))
        else:
            pages.append((f"{int(number):02d}-{slugify(title)}.md", title, f"# {title}\n\n{demote(body)}\n"))
    return pages


def ensure_venv() -> Path:
    python = VENV_DIR / ("Scripts/python.exe" if sys.platform == "win32" else "bin/python")
    if not python.exists():
        venv.create(VENV_DIR, with_pip=True)
        subprocess.run([str(python), "-m", "pip", "install", "-q", "mkdocs-material"], check=True)
    return python


def build() -> None:
    pages = split_pages(SOURCE.read_text(encoding="utf-8"))
    if PAGES_DIR.exists():
        shutil.rmtree(PAGES_DIR)
    PAGES_DIR.mkdir(parents=True)
    for name, _, markdown in pages:
        (PAGES_DIR / name).write_text(markdown, encoding="utf-8")

    nav = "\n".join(f"  - {title!r}: {name}" for name, title, _ in pages)
    config = (SDF_ROOT / "mkdocs.yml").read_text(encoding="utf-8") + f"\nnav:\n{nav}\n"
    generated_config = SDF_ROOT / "build" / "mkdocs.generated.yml"
    # MkDocs resolves docs_dir/site_dir relative to the config file, which now lives in build/.
    config = config.replace("docs_dir: build/docs-src", "docs_dir: docs-src").replace(
        "site_dir: build/docs-site", "site_dir: docs-site"
    )
    generated_config.write_text(config, encoding="utf-8")

    python = ensure_venv()
    subprocess.run([str(python), "-m", "mkdocs", "build", "--strict", "--clean", "-f", str(generated_config)], check=True)
    print(f"Built {len(pages)} pages into {SITE_DIR}")


def publish() -> None:
    staging = f"{REMOTE_DIR}.uploading"
    subprocess.run(["ssh", "-o", "BatchMode=yes", SSH_HOST, f"rm -rf '{staging}' && mkdir -p '{staging}'"], check=True)
    subprocess.run(["scp", "-q", "-r", "-o", "BatchMode=yes", f"{SITE_DIR.as_posix()}/.", f"{SSH_HOST}:{staging}/"], check=True)
    # Swap in place so visitors never see a half-uploaded site.
    swap = (
        f"chown -R {WEB_OWNER} '{staging}' && find '{staging}' -type d -exec chmod 755 {{}} + "
        f"&& find '{staging}' -type f -exec chmod 644 {{}} + "
        f"&& rm -rf '{REMOTE_DIR}.old' && {{ [ ! -e '{REMOTE_DIR}' ] || mv '{REMOTE_DIR}' '{REMOTE_DIR}.old'; }} "
        f"&& mv '{staging}' '{REMOTE_DIR}' && rm -rf '{REMOTE_DIR}.old'"
    )
    subprocess.run(["ssh", "-o", "BatchMode=yes", SSH_HOST, swap], check=True)
    print(f"Published to https://addi-bot.ca/SDF/ ({SSH_HOST}:{REMOTE_DIR})")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--publish", action="store_true", help="upload the built site to addi-bot.ca/SDF")
    args = parser.parse_args()
    build()
    if args.publish:
        publish()
    return 0


if __name__ == "__main__":
    sys.exit(main())
