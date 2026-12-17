"""Convert an EasyEDA Pro project (.epro) to a KiCad 10 project: schematic and board.

KiCad can only import the schematic of a foreign project from its project manager, so the
conversion takes three steps, the second one by hand:

1. Write a copy of the project which contains a single board. KiCad asks which board to
   import when there are several, and the front panel is of no use here.

       python tools/epro_to_kicad.py single-board \\
           "hardware/rev 1.3/ProPrj_FAB-O-MATIC-rev1.3_2024-08-18.epro" "PCB REV1.3" \\
           <work dir>/FAB-O-MATIC-rev1.3.epro

2. In KiCad: File > Import Non-KiCad Project > EasyEDA (JLCEDA) Pro Project, choose that
   copy and an empty folder. Save in the schematic editor and in the board editor, then
   close KiCad: the next step rewrites the files of the project.

3. Repair what the import loses, with the Python interpreter shipped with KiCad:

       "C:\\Program Files\\KiCad\\10.0\\bin\\python.exe" tools/epro_to_kicad.py fixup \\
           <work dir>/FAB-O-MATIC-rev1.3.epro <the folder of step 2> fabomatic-rev1.3

   The last argument is the name given to the symbol and footprint libraries of the project.
   The command ends with a comparison of the nets of the schematic with those of the board,
   pin by pin: "nets identical" is the result to expect.

What the fix-up repairs (each from the .epro or from the imported board, nothing is invented):

Schematic
- symbols placed 1/1000 inch away from their wires, which EasyEDA accepts and KiCad does not:
  everything is put back on the 0.254 mm grid of EasyEDA and the bridging stubs are removed
- pins which end in the middle of a wire are joined to it (the wire is split, with a junction).
  This holds for kicad-cli only: when the schematic editor opens the project, its cleanup
  deletes such a junction wherever the two halves of the wire run straight on through the pin,
  joins them again, and the pin drops off its net ("Update PCB" then moves the pad to a net of
  its own). Put each of those parts on a short stub wire by hand, so that three wires meet at
  the junction (done for rev 1.3: C6, R1, R14, TP1, TP2, TP4, the VBUS symbol). Check with an
  open-and-save in KiCad, then `kicad-cli sch export netlist`: the nets must not change.
- components without a reference (looked up in the .epro), power symbols (#PWRnn) and frames
- the names of the power symbols, which the import hides, shown where EasyEDA has them
- empty Value fields, footprints (the one on the board), manufacturer and supplier part numbers
- the "exclude from BOM" flag of test pads; power symbols and frames kept out of BOM and board
- pin types "input" and "unspecified", which the EasyEDA libraries use for everything including
  resistors, become "passive"; power pins are kept
- the symbol library is rebuilt from the symbols in use (the import also writes every old
  version of them) and the libraries are renamed
- the empty drawing sheet the project refers to is created, the frame being part of the import

Board
- footprints linked to their symbol, with value, fields and SMD / through-hole attribute
- pads which share a number share a net (ground pads of the module, shell of the USB connector)
- polygon pads rotated once only, on the board and in the library: EasyEDA stores the polygon
  already rotated and the import rotates it again (the solder jumpers)
- nets named as in the schematic
- cut-outs: EasyEDA draws them as filled shapes on its multi-layer, the import turns them into
  zones on the edge layer. They become board outlines again (mounting holes, slot of the relay)
- KiCad layer names instead of the EasyEDA ones (the edge layer was called "Multi-Layer")
- zones filled again
"""

import collections
import copy
import json
import os
import re
import subprocess
import sys
import uuid
import zipfile

GRID_MM = 0.254  # 1 EasyEDA schematic unit (10 mil)
MIL_MM = 0.0254  # EasyEDA board unit
EASYEDA_MULTI_LAYER = 12
EMPTY_DRAWING_SHEET = (
    '(kicad_wks (version 20231118) (generator "pl_editor") (generator_version "10.0")\n'
    "  (setup (textsize 1.5 1.5) (linewidth 0.15) (textlinewidth 0.15)\n"
    "    (left_margin 10) (right_margin 10) (top_margin 10) (bottom_margin 10))\n"
    ")\n"
)


# ---------------------------------------------------------------------------------------
# EasyEDA Pro project
# ---------------------------------------------------------------------------------------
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


def _records(archive: zipfile.ZipFile, name: str) -> list:
    """An EasyEDA Pro document is one JSON array per line"""
    return [json.loads(line) for line in archive.read(name).decode("utf-8").splitlines() if line.strip()]


class Epro:
    """The parts of the EasyEDA project the fix-up needs"""

    def __init__(self, path: str):
        with zipfile.ZipFile(path) as archive:
            project = json.loads(archive.read("project.json").decode("utf-8"))
            if len(project["pcbs"]) != 1:
                raise SystemExit("The project must have a single board: see the single-board command")
            footprints = {uuid: fp["title"] for uuid, fp in project["footprints"].items()}

            # Components by designator. An attribute of the placed component wins over the
            # same attribute of its device, and "={Value}" refers to another attribute.
            self.parts = {}
            self.name_labels = collections.defaultdict(list)  # sheet name -> shown names of symbols
            for sch_uuid, sch in project["schematics"].items():
                for sheet in sch["sheets"]:
                    records = _records(archive, f"SHEET/{sch_uuid}/{sheet['id']}.esch")
                    attrs = collections.defaultdict(dict)
                    position = {rec[1]: (rec[3], rec[4]) for rec in records if rec[0] == "COMPONENT"}
                    for rec in records:
                        if rec[0] == "ATTR":
                            attrs[rec[2]][rec[3]] = rec[4]
                            # key, value, key shown, value shown, x, y
                            if rec[3] == "Name" and rec[6] == 1 and rec[2] in position and rec[7] is not None:
                                self.name_labels[sheet["name"]].append((*position[rec[2]], rec[7], rec[8]))
                    for rec in records:
                        if rec[0] != "COMPONENT":
                            continue
                        own = attrs[rec[1]]
                        device = project["devices"].get(own.get("Device", ""), {}).get("attributes", {})

                        def get(key, own=own, device=device):
                            value = own.get(key)
                            if value in (None, ""):
                                value = device.get(key)
                            return "" if value in (None, "null") else str(value)

                        designator = get("Designator")
                        if not designator or designator.endswith("?"):
                            continue
                        name = get("Name")
                        reference = re.fullmatch(r"=\{(.+)\}", name)
                        self.parts[designator] = {
                            "symbol": rec[2].rsplit(".", 1)[0],
                            "value": get(reference.group(1)) if reference else name,
                            "footprint": footprints.get(get("Footprint"), ""),
                            "in_bom": get("Add into BOM") != "no",
                            "fields": {
                                key: get(key)
                                for key in ("Manufacturer", "Manufacturer Part", "Supplier", "Supplier Part")
                                if get(key)
                            },
                        }

            # Cut-outs of the board. The file also holds the footprints which were modified
            # on the board, each one as a document of its own.
            self.cutouts = []
            (pcb_uuid,) = project["pcbs"]
            in_board = False
            for rec in _records(archive, f"PCB/{pcb_uuid}.epcb"):
                if rec[0] == "DOCTYPE":
                    in_board = rec[1] == "PCB"
                if in_board and rec[0] == "FILL" and rec[4] == EASYEDA_MULTI_LAYER:
                    self.cutouts.extend(rec[7])


# ---------------------------------------------------------------------------------------
# KiCad s-expressions
# ---------------------------------------------------------------------------------------
class Quoted(str):
    """A string which is quoted in the file. It holds the text between the quotes as it is
    written there, escapes included."""


_TOKEN = re.compile(r'\(|\)|"(?:[^"\\]|\\.)*"|[^\s()"]+')


def quoted(text: str) -> Quoted:
    return Quoted(text.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n"))


def plain(token: str) -> str:
    """The text of a token, without the escapes of a quoted one"""
    if isinstance(token, Quoted):
        return re.sub(r"\\(.)", lambda m: "\n" if m.group(1) == "n" else m.group(1), token)
    return token


def parse(text: str) -> list:
    stack = [[]]
    for match in _TOKEN.finditer(text):
        token = match.group(0)
        if token == "(":
            stack.append([])
        elif token == ")":
            done = stack.pop()
            stack[-1].append(done)
        elif token[0] == '"':
            stack[-1].append(Quoted(token[1:-1]))
        else:
            stack[-1].append(token)
    return stack[0][0]


def dump(node: list, depth: int = 0) -> str:
    """KiCad reads any layout. The files are saved again by KiCad afterwards, which gives
    them their usual one."""
    indent = "\t" * depth
    atoms = [f'"{item}"' if isinstance(item, Quoted) else item for item in node if not isinstance(item, list)]
    children = [item for item in node if isinstance(item, list)]
    if not children:
        return f"{indent}({' '.join(atoms)})"
    lines = [f"{indent}({' '.join(atoms)}"]
    lines += [dump(child, depth + 1) for child in children]
    lines.append(f"{indent})")
    return "\n".join(lines)


def find(node: list, name: str) -> list:
    return [child for child in node if isinstance(child, list) and child and child[0] == name]


def first(node: list, name: str):
    found = find(node, name)
    return found[0] if found else None


def read_sexpr(path: str) -> list:
    with open(path, encoding="utf-8") as file:
        return parse(file.read())


def write_text(path: str, text: str) -> None:
    with open(path, "w", encoding="utf-8", newline="\n") as file:
        file.write(text)


# ---------------------------------------------------------------------------------------
# Schematic
# ---------------------------------------------------------------------------------------
def snap(value: str) -> str:
    snapped = round(float(value) / GRID_MM) * GRID_MM
    return f"{snapped:.4f}".rstrip("0").rstrip(".")


def snap_point(node: list) -> tuple:
    """Puts the x and y of an (at x y ...) or (xy x y) node on the grid, returns the move"""
    x, y = snap(node[1]), snap(node[2])
    move = (float(x) - float(node[1]), float(y) - float(node[2]))
    node[1], node[2] = x, y
    return move


def set_property(symbol: list, name: str, value: str) -> None:
    """Sets a field of a symbol, added hidden when it is missing"""
    for prop in find(symbol, "property"):
        if plain(prop[1]) == name:
            prop[2] = quoted(value)
            return
    new = copy.deepcopy(next(p for p in find(symbol, "property") if plain(p[1]) == "Datasheet"))
    new[1], new[2] = quoted(name), quoted(value)
    if not first(new, "hide"):
        new.insert(4, ["hide", "yes"])
    symbol.insert(symbol.index(find(symbol, "property")[-1]) + 1, new)


def get_property(symbol: list, name: str) -> str:
    return next((plain(p[2]) for p in find(symbol, "property") if plain(p[1]) == name), "")


class Schematic:
    """Fixes the sheets of the imported project and collects what the board needs"""

    def __init__(self, folder: str, epro: Epro, library: str, footprints: dict):
        self.folder = folder
        self.epro = epro
        self.library = library
        self.footprints = footprints  # reference -> name of the footprint on the board
        self.lib_symbols = {}  # name -> definition, for the library file
        self.symbols = {}  # reference -> what the footprint of the board gets
        self.counters = collections.Counter()
        self.report = collections.Counter()

        table = read_sexpr(os.path.join(folder, "sym-lib-table"))
        (lib,) = find(table, "lib")
        self.old_library = plain(first(lib, "name")[1])
        self.old_library_file = plain(first(lib, "uri")[1]).replace("${KIPRJMOD}/", "")

        self.root_file = next(f for f in os.listdir(folder) if f.endswith(".kicad_pro"))[:-10] + ".kicad_sch"
        root = read_sexpr(os.path.join(folder, self.root_file))
        self.sheets = {}  # file -> (uuid, name)
        for sheet in find(root, "sheet"):
            self.sheets[get_property(sheet, "Sheetfile")] = (
                plain(first(sheet, "uuid")[1]),
                get_property(sheet, "Sheetname"),
            )
        used = {
            get_property(symbol, "Reference")
            for file in self.sheets
            for symbol in find(read_sexpr(os.path.join(folder, file)), "symbol")
        }
        self.unplaced = {ref: part for ref, part in epro.parts.items() if ref not in used}

    def fix(self) -> None:
        for file in self.sheets:
            self.fix_sheet(file)
        self.write_library()
        write_text(os.path.join(self.folder, "empty.kicad_wks"), EMPTY_DRAWING_SHEET)

    def fix_sheet(self, file: str) -> None:
        path = os.path.join(self.folder, file)
        sheet_uuid, sheet_name = self.sheets[file]
        with open(path, encoding="utf-8") as source:
            root = parse(source.read().replace(f'"{self.old_library}:', f'"{self.library}:'))

        power, pinless = set(), set()
        for definition in find(first(root, "lib_symbols"), "symbol"):
            name = plain(definition[1]).split(":", 1)[1]
            pins = [pin for unit in find(definition, "symbol") for pin in find(unit, "pin")]
            if first(definition, "power"):
                power.add(name)
            else:
                for pin in pins:
                    if pin[1] in ("input", "unspecified"):
                        pin[1] = "passive"
                        self.report["pin types set to passive"] += 1
            if not pins:
                pinless.add(name)
            known = self.lib_symbols.setdefault(name, definition)
            if dump(known) != dump(definition):
                raise SystemExit(f"Symbol {name} differs between sheets")

        for symbol in find(root, "symbol"):
            name = plain(first(symbol, "lib_id")[1]).split(":", 1)[1]
            reference = get_property(symbol, "Reference")
            virtual = name in power or name in pinless
            if name in power:
                self.counters["#PWR"] += 1
                reference = f"#PWR{self.counters['#PWR']:02d}"
            elif name in pinless:
                self.counters["#SHEET"] += 1
                reference = f"#SHEET{self.counters['#SHEET']}"
            elif reference not in self.epro.parts:
                # the import lost the reference: it is the only component of the EasyEDA
                # project drawn with this symbol which is not in the KiCad schematic yet
                candidates = [ref for ref, part in self.unplaced.items() if part["symbol"] == name]
                if len(candidates) != 1:
                    raise SystemExit(f"No single reference for the symbol {name} at {first(symbol, 'at')[1:3]}")
                reference = candidates[0]
                del self.unplaced[reference]
                self.report[f"reference restored: {reference}"] += 1

            set_property(symbol, "Reference", reference)
            for project in find(first(symbol, "instances"), "project"):
                for instance in find(project, "path"):
                    first(instance, "reference")[1] = quoted(reference)

            if virtual:
                first(symbol, "in_bom")[1] = "no"
                first(symbol, "on_board")[1] = "no"
                set_property(symbol, "Footprint", "")
            else:
                part = self.epro.parts[reference]
                if not get_property(symbol, "Value"):
                    self.report["empty values filled"] += 1
                set_property(symbol, "Value", part["value"])
                if get_property(symbol, "Footprint").endswith(":"):
                    self.report["empty footprints filled"] += 1
                set_property(symbol, "Footprint", f"{self.library}:{self.footprints[reference]}")
                for key, value in part["fields"].items():
                    set_property(symbol, key, value)
                first(symbol, "in_bom")[1] = "yes" if part["in_bom"] else "no"
                self.symbols[reference] = {
                    "path": f"/{sheet_uuid}/{plain(first(symbol, 'uuid')[1])}",
                    "sheet_name": f"/{sheet_name}/",
                    "sheet_file": file,
                    "in_bom": part["in_bom"],
                    "fields": {
                        plain(p[1]): plain(p[2])
                        for p in find(symbol, "property")
                        if plain(p[1]) not in ("Reference", "Footprint")
                    },
                }

            # back on the grid, with its fields
            dx, dy = snap_point(first(symbol, "at"))
            if dx or dy:
                self.report["symbols moved to the grid"] += 1
                for prop in find(symbol, "property"):
                    at = first(prop, "at")
                    at[1], at[2] = f"{float(at[1]) + dx:.4f}", f"{float(at[2]) + dy:.4f}"

        self.show_power_names(root, sheet_name, power)

        for kind in ("junction", "no_connect", "label", "global_label"):
            for item in find(root, kind):
                snap_point(first(item, "at"))
        for wire in find(root, "wire"):
            points = find(first(wire, "pts"), "xy")
            for point in points:
                snap_point(point)
            if points[0][1:3] == points[1][1:3]:
                root.remove(wire)
                self.report["stub wires removed"] += 1

        write_text(path, dump(root) + "\n")

    def show_power_names(self, root: list, sheet_name: str, power: set) -> None:
        """EasyEDA shows the name of a power symbol where the drawing has room for it. The
        import hides it, which leaves the 3V3, 5V and VBUS symbols looking the same."""
        symbols = [s for s in find(root, "symbol") if plain(first(s, "lib_id")[1]).split(":", 1)[1] in power]
        labels = self.epro.name_labels[sheet_name]
        if not symbols or not labels:
            return
        # EasyEDA has y upwards, from an origin which depends on the sheet: the right one puts
        # the most symbols of the import on a symbol of the EasyEDA sheet
        places = {(round(float(first(s, "at")[1]) / GRID_MM), round(float(first(s, "at")[2]) / GRID_MM)) for s in symbols}
        origins = collections.Counter(y + ky for x, y, _nx, _ny in labels for kx, ky in places if kx == round(x))
        origin = origins.most_common(1)[0][0]
        where = {(round(x), round(origin - y)): (nx, origin - ny) for x, y, nx, ny in labels}
        for symbol in symbols:
            at = first(symbol, "at")
            label = where.get((round(float(at[1]) / GRID_MM), round(float(at[2]) / GRID_MM)))
            value = next(p for p in find(symbol, "property") if plain(p[1]) == "Value")
            if label and first(value, "hide"):
                value.remove(first(value, "hide"))
                first(value, "at")[1:3] = [f"{label[0] * GRID_MM:.4f}", f"{label[1] * GRID_MM:.4f}"]
                self.report["names of power symbols shown"] += 1

    def join_pins_on_wires(self, kicad_cli: str) -> None:
        """A pin which ends in the middle of a wire is connected in EasyEDA. KiCad wants the
        wire to end there: it is split, with a junction. The pins come from KiCad's ERC."""
        report = os.path.join(self.folder, "erc.json")
        subprocess.run(
            [kicad_cli, "sch", "erc", "--format", "json", "--units", "mm", "--severity-all", "-o", report,
             os.path.join(self.folder, self.root_file)],
            check=False,
            capture_output=True,
        )
        with open(report, encoding="utf-8") as file:
            erc = json.load(file)
        os.remove(report)
        file_of = {f"/{name}/": file for file, (_uuid, name) in self.sheets.items()}
        for sheet in erc["sheets"]:
            pins = [
                (item["pos"]["x"], item["pos"]["y"])
                for violation in sheet["violations"]
                if violation["type"] == "pin_not_connected"
                for item in violation["items"]
            ]
            if not pins:
                continue
            path = os.path.join(self.folder, file_of[sheet["path"]])
            root = read_sexpr(path)
            for x, y in pins:
                for wire in find(root, "wire"):
                    (x1, y1), (x2, y2) = [(float(p[1]), float(p[2])) for p in find(first(wire, "pts"), "xy")]
                    # the report gives positions in 1/100 of the unit it announces
                    for px, py in ((x, y), (x * 100, y * 100)):
                        inside = min(x1, x2) - 1e-4 <= px <= max(x1, x2) + 1e-4 and min(y1, y2) - 1e-4 <= py <= max(y1, y2) + 1e-4
                        on_line = abs((x2 - x1) * (py - y1) - (y2 - y1) * (px - x1)) < 1e-4
                        at_end = min(abs(px - x1) + abs(py - y1), abs(px - x2) + abs(py - y2)) < 1e-4
                        if inside and on_line and not at_end:
                            here = [snap(str(px)), snap(str(py))]
                            second = copy.deepcopy(wire)
                            find(first(wire, "pts"), "xy")[1][1:3] = here
                            find(first(second, "pts"), "xy")[0][1:3] = here
                            first(second, "uuid")[1] = Quoted(str(uuid.uuid4()))
                            root.insert(root.index(wire) + 1, second)
                            root.append(["junction", ["at"] + here, ["diameter", "0"], ["color", "0", "0", "0", "0"],
                                         ["uuid", Quoted(str(uuid.uuid4()))]])
                            self.report["pins joined to the wire they end on"] += 1
                            break
                    else:
                        continue
                    break
            write_text(path, dump(root) + "\n")

    def write_library(self) -> None:
        old = os.path.join(self.folder, self.old_library_file)
        header = [item for item in read_sexpr(old) if not (isinstance(item, list) and item[0] == "symbol")]
        for name in sorted(self.lib_symbols):
            definition = copy.deepcopy(self.lib_symbols[name])
            definition[1] = Quoted(definition[1].split(":", 1)[1])
            header.append(definition)
        os.remove(old)
        write_text(os.path.join(self.folder, f"{self.library}.kicad_sym"), dump(header) + "\n")
        write_text(
            os.path.join(self.folder, "sym-lib-table"),
            "(sym_lib_table\n\t(version 7)\n"
            f'\t(lib (name "{self.library}") (type "KiCad") (uri "${{KIPRJMOD}}/{self.library}.kicad_sym") (options "") (descr "Symbols of the EasyEDA project"))\n)\n',
        )
        self.report[f"library symbols kept: {len(self.lib_symbols)}"] += 1


# ---------------------------------------------------------------------------------------
# Board
# ---------------------------------------------------------------------------------------
def rename_footprint_library(folder: str, library: str) -> str:
    """Renames the footprint library of the import, returns the path of the board"""
    table = read_sexpr(os.path.join(folder, "fp-lib-table"))
    (lib,) = find(table, "lib")
    old = plain(first(lib, "name")[1])
    old_folder = plain(first(lib, "uri")[1]).replace("${KIPRJMOD}/", "")
    board_path = os.path.join(folder, next(f for f in os.listdir(folder) if f.endswith(".kicad_pcb")))
    if old != library:
        os.rename(os.path.join(folder, old_folder), os.path.join(folder, f"{library}.pretty"))
        with open(board_path, encoding="utf-8") as file:
            text = file.read()
        write_text(board_path, text.replace(f'"{old}:', f'"{library}:'))
        write_text(
            os.path.join(folder, "fp-lib-table"),
            "(fp_lib_table\n\t(version 7)\n"
            f'\t(lib (name "{library}") (type "KiCad") (uri "${{KIPRJMOD}}/{library}.pretty") (options "") (descr "Footprints of the EasyEDA project"))\n)\n',
        )
    return board_path


def schematic_nets(kicad_cli: str, root_file: str) -> dict:
    """Net name -> set of (reference, pin), from the netlist KiCad makes of the schematic"""
    netlist = root_file[:-10] + ".net"
    subprocess.run([kicad_cli, "sch", "export", "netlist", "-o", netlist, root_file], check=True, capture_output=True)
    root = read_sexpr(netlist)
    os.remove(netlist)
    nets = collections.defaultdict(set)
    for net in find(first(root, "nets"), "net"):
        for node in find(net, "node"):
            nets[plain(first(net, "name")[1])].add((plain(first(node, "ref")[1]), plain(first(node, "pin")[1])))
    return nets


def board_nets(board) -> tuple:
    """(net name -> set of (reference, pad), all the numbered pads)"""
    nets, pads = collections.defaultdict(set), set()
    for footprint in board.GetFootprints():
        for pad in footprint.Pads():
            if pad.GetNumber():
                pads.add((footprint.GetReference(), pad.GetNumber()))
                if pad.GetNetname():
                    nets[pad.GetNetname()].add((footprint.GetReference(), pad.GetNumber()))
    return nets, pads


def compare_nets(from_schematic: dict, board) -> int:
    """Prints the nets which do not hold the same pins on both sides, returns their number"""
    from_board, pads = board_nets(board)
    net_of = {pin: name for name, pins in from_schematic.items() for pin in pins}
    differences = 0
    for name, pins in sorted(from_board.items()):
        names = collections.Counter(net_of.get(pin, "<none>") for pin in pins)
        (best, _count), *others = names.most_common()
        if others or best == "<none>" or from_schematic[best] & pads != pins or best != name:
            differences += 1
            print(f"  board net {name} {sorted(pins)}:")
            for other in names:
                print(f"    schematic net {other} {sorted(from_schematic.get(other, set()) & pads)}")
    for pin in sorted(pads - {p for pins in from_board.values() for p in pins}):
        name = net_of.get(pin)
        if name and len(from_schematic[name] & pads) > 1:
            differences += 1
            print(f"  pad {pin} has no net on the board, the schematic has it on {name}")
    return differences


def unrotate_custom_pads(footprint, report) -> None:
    """Give the polygon pads of a footprint the orientation of the footprint itself.

    EasyEDA stores the polygon of such a pad already rotated, in footprint coordinates; the
    import keeps the polygon and applies the rotation of the pad a second time (the solder
    jumpers of rev 1.3 came out with their pads turned round).
    """
    import pcbnew  # only in KiCad's interpreter

    for pad in footprint.Pads():
        if pad.GetShape() == pcbnew.PAD_SHAPE_CUSTOM and pad.GetOrientation() != footprint.GetOrientation():
            pad.SetOrientation(footprint.GetOrientation())  # absolute: no rotation of its own
            report["polygon pads rotated back"] += 1


def fix_board(board_path: str, schematic: Schematic, kicad_cli: str) -> int:
    import pcbnew  # only in KiCad's interpreter

    board = pcbnew.LoadBoard(board_path)
    report = schematic.report

    for footprint in board.GetFootprints():
        symbol = schematic.symbols[footprint.GetReference()]
        footprint.SetPath(pcbnew.KIID_PATH(symbol["path"]))
        footprint.SetSheetname(symbol["sheet_name"])
        footprint.SetSheetfile(symbol["sheet_file"])
        for name, value in symbol["fields"].items():
            if name == "Value":
                footprint.SetValue(value)
            else:
                footprint.SetField(name, value)
                footprint.GetField(name).SetVisible(False)
        through_hole = any(pad.GetAttribute() == pcbnew.PAD_ATTRIB_PTH for pad in footprint.Pads())
        attributes = pcbnew.FP_THROUGH_HOLE if through_hole else pcbnew.FP_SMD
        if not symbol["in_bom"]:
            attributes |= pcbnew.FP_EXCLUDE_FROM_BOM
        footprint.SetAttributes(attributes)

        # pads with the same number are the same pin
        by_number = collections.defaultdict(list)
        for pad in footprint.Pads():
            if pad.GetNumber():
                by_number[pad.GetNumber()].append(pad)
        for pads in by_number.values():
            codes = {pad.GetNetCode() for pad in pads if pad.GetNetname()}
            if len(codes) == 1:
                for pad in pads:
                    if not pad.GetNetname():
                        pad.SetNetCode(next(iter(codes)))
                        report["pads given the net of their pin"] += 1

        unrotate_custom_pads(footprint, report)

    # cut-outs
    edge = pcbnew.Edge_Cuts
    for zone in list(board.Zones()):
        if zone.GetFirstLayer() == edge:
            board.Remove(zone)
    origin = board.GetDesignSettings().GetAuxOrigin()  # where the import puts the EasyEDA origin

    def point(x, y):
        return pcbnew.VECTOR2I(origin.x + pcbnew.FromMM(x * MIL_MM), origin.y - pcbnew.FromMM(y * MIL_MM))

    width = next(d.GetWidth() for d in board.GetDrawings() if d.GetLayer() == edge)
    for shape in schematic.epro.cutouts:
        cutout = pcbnew.PCB_SHAPE(board)
        if shape[0] == "CIRCLE":
            cutout.SetShape(pcbnew.SHAPE_T_CIRCLE)
            cutout.SetCenter(point(shape[1], shape[2]))
            cutout.SetEnd(point(shape[1] + shape[3], shape[2]))
        elif shape[2] == "L" and all(isinstance(v, (int, float)) for v in shape[3:]):
            numbers = shape[:2] + shape[3:]
            cutout.SetShape(pcbnew.SHAPE_T_POLY)
            cutout.SetPolyPoints([point(x, y) for x, y in zip(numbers[0::2], numbers[1::2])])
        else:
            raise SystemExit(f"Cut-out shape not handled: {shape[:4]}")
        cutout.SetLayer(edge)
        cutout.SetWidth(width)
        cutout.SetFilled(False)
        board.Add(cutout)
        report["cut-outs restored"] += 1

    for layer in board.GetEnabledLayers().Seq():
        board.SetLayerName(layer, pcbnew.BOARD.GetStandardLayerName(layer))

    # net names of the schematic
    from_schematic = schematic_nets(kicad_cli, os.path.join(schematic.folder, schematic.root_file))
    from_board, pads = board_nets(board)
    name_on_board = {pin: name for name, pins in from_board.items() for pin in pins}
    for name, pins in from_schematic.items():
        current = {name_on_board.get(pin) for pin in pins & pads}
        if len(current) == 1 and None not in current:
            (old,) = current
            if old != name and from_board[old] == pins & pads:
                board.FindNet(old).SetNetname(name)
                report["nets renamed as in the schematic"] += 1
        elif current == {None}:
            # a pin left open has a net of its own in KiCad
            net = pcbnew.NETINFO_ITEM(board, name)
            board.Add(net)
            for footprint in board.GetFootprints():
                for pad in footprint.Pads():
                    if (footprint.GetReference(), pad.GetNumber()) in pins:
                        pad.SetNet(net)
            report["nets of open pins added"] += 1

    # the footprints of the library get the attribute of those of the board
    library = os.path.join(schematic.folder, f"{schematic.library}.pretty")
    for file in sorted(os.listdir(library)):
        footprint = pcbnew.FootprintLoad(library, file[: -len(".kicad_mod")])
        through_hole = any(pad.GetAttribute() == pcbnew.PAD_ATTRIB_PTH for pad in footprint.Pads())
        footprint.SetAttributes(pcbnew.FP_THROUGH_HOLE if through_hole else pcbnew.FP_SMD)
        unrotate_custom_pads(footprint, collections.Counter())  # counted on the board already
        pcbnew.FootprintSave(library, footprint)

    board.BuildConnectivity()
    pcbnew.ZONE_FILLER(board).Fill(board.Zones())
    board.Save(board_path)

    print(
        f"{len(board.GetFootprints())} footprints, {len(board.GetTracks())} tracks and vias, "
        f"{len(board.Zones())} zones, {board.GetNetCount() - 1} nets"
    )
    return compare_nets(from_schematic, board)


def fixup(epro_path: str, folder: str, library: str) -> None:
    import pcbnew  # only in KiCad's interpreter

    kicad_cli = os.path.join(os.path.dirname(sys.executable), "kicad-cli")
    epro = Epro(epro_path)

    board_path = rename_footprint_library(folder, library)
    board = pcbnew.LoadBoard(board_path)
    footprints = {fp.GetReference(): fp.GetFPID().GetUniStringLibItemName() for fp in board.GetFootprints()}
    del board

    schematic = Schematic(folder, epro, library, footprints)
    schematic.fix()
    # saved again by KiCad: its own layout, and the proof that it reads what was written
    root = os.path.join(folder, schematic.root_file)
    subprocess.run([kicad_cli, "sch", "upgrade", "--force", root], check=True, capture_output=True)
    schematic.join_pins_on_wires(kicad_cli)
    subprocess.run([kicad_cli, "sch", "upgrade", "--force", root], check=True, capture_output=True)
    subprocess.run(
        [kicad_cli, "sym", "upgrade", "--force", os.path.join(folder, f"{library}.kicad_sym")],
        check=True,
        capture_output=True,
    )

    differences = fix_board(board_path, schematic, kicad_cli)

    for line, count in sorted(schematic.report.items()):
        print(f"  {line}" if ":" in line else f"  {count} {line}")
    print("Schematic and board:", "nets identical" if not differences else f"{differences} nets differ")
    sys.stdout.flush()
    # KiCad's interpreter can crash when it tears a board down at exit: leave before that
    os._exit(1 if differences else 0)


def main() -> None:
    command = sys.argv[1] if len(sys.argv) > 1 else ""
    if command == "single-board" and len(sys.argv) == 5:
        single_board_copy(*sys.argv[2:5])
    elif command == "fixup" and len(sys.argv) == 5:
        fixup(*sys.argv[2:5])
    else:
        raise SystemExit(__doc__)


if __name__ == "__main__":
    main()
