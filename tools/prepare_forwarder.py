"""Build the HOME forwarder from a local Switchbrew nx-hbloader checkout."""

import argparse
import json
import re
import shutil
import struct
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
APP = ROOT / "native/switch"
TITLE = "0100f5370a001000"
TARGET = "sdmc:/switch/switchy-op/switchy-op.nro"


def prepare(loader: Path, stage: Path) -> None:
    version = re.search(r"^APP_VERSION\s*:=\s*(\S+)", (APP / "Makefile").read_text(), re.M)
    if not version:
        raise ValueError("Missing version")
    exefs, control = stage / "exefs", stage / "control"
    for folder in (exefs, control):
        folder.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp) / "loader"
        shutil.copytree(loader / "source", work / "source")
        shutil.copy(loader / "Makefile", work)
        source = work / "source/main.c"
        code = source.read_text()
        default = '#define DEFAULT_NRO "sdmc:/hbmenu.nro"'
        if code.count(default) != 1 or code.count("if (g_nroSize > 0)") != 1:
            raise ValueError("Unexpected nx-hbloader version")
        code = code.replace(default, f'#define DEFAULT_NRO "{TARGET}"')
        # The trampoline re-enters loadNro after the NRO returns. Exit to HOME.
        start = code.index("if (g_nroSize > 0)")
        end = code.index("if (g_nextNroPath[0]", start)
        code = code[:start] + "if (g_nroSize > 0) svcExitProcess();\n    " + code[end:]
        source.write_text(code)
        meta = json.loads((APP / "npdm.json").read_text())
        for field in ("program_id", "program_id_range_min", "program_id_range_max"):
            meta[field] = "0x" + TITLE
        for field in ("system_resource_size", "version", "process_category"):
            meta[field] = hex(meta[field])
        (work / "hbl.json").write_text(json.dumps(meta))
        subprocess.run(["make", "RELEASE=1", "-j4"], cwd=work, check=True)
        if TARGET.encode() not in (work / "hbl.elf").read_bytes():
            raise ValueError("Loader path missing")
        shutil.copy(work / "hbl.nso", exefs / "main")
        shutil.copy(work / "hbl.npdm", exefs / "main.npdm")
    subprocess.run(
        [
            "nacptool",
            "--create",
            "switchy-op",
            "nemakemake",
            version[1],
            str(control / "control.nacp"),
            "--titleid=" + TITLE,
        ],
        check=True,
    )
    shutil.copy(APP / "icon.jpg", control / "icon_AmericanEnglish.dat")
    shutil.copy(loader / "LICENSE.md", stage / "nx-hbloader-LICENSE.md")
    npdm = (exefs / "main.npdm").read_bytes()
    if (exefs / "main").read_bytes()[:4] != b"NSO0" or npdm[:4] != b"META":
        raise ValueError("Invalid loader or metadata")
    if struct.pack("<Q", int(TITLE, 16)) not in npdm:
        raise ValueError("Unexpected title ID")


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("loader", type=Path)
    parser.add_argument("--keyset", type=Path)
    args = parser.parse_args()
    stage = ROOT / "build/forwarder/stage"
    prepare(args.loader, stage)
    if not args.keyset:
        print(f"Prepared {stage}. No installable NSP yet.")
        return
    if not args.keyset.is_file():
        parser.error("Provide a local keyset file")
    output = ROOT / "dist/forwarder"
    output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        subprocess.run(
            [
                "hacbrewpack",
                "--keyset",
                str(args.keyset.resolve()),
                "--exefsdir",
                str(stage / "exefs"),
                "--controldir",
                str(stage / "control"),
                "--noromfs",
                "--nologo",
                "--titleid",
                TITLE,
                "--nspdir",
                tmp,
            ],
            cwd=tmp,
            check=True,
        )
        (nsp,) = Path(tmp).glob("*.nsp")
        if nsp.read_bytes()[:4] != b"PFS0":
            raise ValueError("Invalid NSP")
        print(shutil.copy(nsp, output / f"switchy-op-forwarder-{TITLE}.nsp"))
        shutil.copy(stage / "nx-hbloader-LICENSE.md", output)


if __name__ == "__main__":
    main()
