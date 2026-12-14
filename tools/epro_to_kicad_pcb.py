"""Convert the board of an EasyEDA Pro project (.epro) to a KiCad board file (.kicad_pcb).

Run it with the Python interpreter shipped with KiCad 9 or later, which provides `pcbnew`:

    "C:\\Program Files\\KiCad\\9.0\\bin\\python.exe" tools/epro_to_kicad_pcb.py \\
        "hardware/rev 1.3/ProPrj_FAB-O-MATIC-rev1.3_2024-08-18.epro" "PCB REV1.3" \\
        "hardware/rev 1.3/kicad/FAB-O-MATIC-rev1.3.kicad_pcb"

The second argument is the name of the board inside the project (see "pcbs" in its
project.json). KiCad asks which board to import with a dialog when a project has several,
which a script cannot answer (it crashes), so the other boards are removed from a temporary
copy of the project first.

Only the board is converted: KiCad has no scripting interface to import a schematic.
Use File > Import > Non-KiCad Project > EasyEDA (JLCEDA) Pro Project in KiCad for both.
"""

import json
import os
import sys
import tempfile
import zipfile


def single_board_copy(epro_path: str, board_name: str, out_path: str) -> None:
    """Writes a copy of the project which contains only the board called board_name"""
    with zipfile.ZipFile(epro_path) as src, zipfile.ZipFile(out_path, "w", zipfile.ZIP_DEFLATED) as dst:
        project = json.loads(src.read("project.json").decode("utf-8"))
        boards = project["pcbs"]
        keep = [uuid for uuid, name in boards.items() if name == board_name]
        if len(keep) != 1:
            raise SystemExit(f"Board '{board_name}' not found, the project has: {sorted(boards.values())}")
        removed = {f"PCB/{uuid}.epcb" for uuid in boards if uuid != keep[0]}
        project["pcbs"] = {keep[0]: board_name}
        for item in src.infolist():
            if item.filename == "project.json":
                dst.writestr(item, json.dumps(project, ensure_ascii=False).encode("utf-8"))
            elif item.filename not in removed:
                dst.writestr(item, src.read(item.filename))


def main() -> None:
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    epro_path, board_name, out_path = sys.argv[1:4]

    import pcbnew  # only in KiCad's interpreter
    import wx

    _app = wx.App(False)  # the importer needs a wx application object

    with tempfile.TemporaryDirectory() as tmp:
        single = os.path.join(tmp, "single.epro")
        single_board_copy(epro_path, board_name, single)
        board = pcbnew.PCB_IO_MGR.Load(pcbnew.PCB_IO_MGR.EASYEDAPRO, single)
        print(
            f"{len(board.GetFootprints())} footprints, {len(board.GetTracks())} tracks and vias, "
            f"{board.GetAreaCount()} zones, {board.GetNetCount()} nets",
            flush=True,
        )
        pcbnew.PCB_IO_MGR.Save(pcbnew.PCB_IO_MGR.KICAD_SEXP, out_path, board)
        print(f"Saved {out_path}", flush=True)

    # KiCad 9.0.7 crashes when the interpreter tears the board down at exit: leave before that
    os._exit(0)


if __name__ == "__main__":
    main()
