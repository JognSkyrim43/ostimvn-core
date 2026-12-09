#!/usr/bin/env python3
"""Build the Studio's scene asset index, or audit assets in an MO2 profile."""

import argparse
from collections import defaultdict
from contextlib import contextmanager
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
from xml.etree import ElementTree

ROOT = Path(__file__).resolve().parents[1]
OSTIM = Path("SKSE/Plugins/OStim")
ANIMATION = re.compile(r'(\S+)\s+(?:"[^"]+\.hkx"|\S+\.hkx)(?:\s+(.*))?$', re.I)
ADDON_FIELDS = ["WorldModel.Male.File", "WorldModel.Female.File"]


def read_json(file):
    return json.loads(file.read_text(encoding="utf-8-sig"))


def entries(value):
    return value if isinstance(value, list) else [value] if value else []


def ostim_files(roots, category):
    """Loose OStim definitions, highest MO2 priority first."""
    found = {}
    for root in roots:
        for file in sorted((root / OSTIM / category).rglob("*.json")):
            found.setdefault(file.stem.lower(), (root.name, file))
    return found


def event_objects(roots, events):
    found = defaultdict(list)
    seen = set()
    for root in roots:
        for file in (root / "meshes/actors").rglob("*.txt"):
            name = file.name.lower()
            if not (name.endswith("_animlist.txt") or (name.startswith("fnis_") and name.endswith("_list.txt"))):
                continue
            rel = file.relative_to(root).as_posix().lower()
            if rel in seen:
                continue
            seen.add(rel)
            for line in file.read_text(encoding="utf-8-sig", errors="replace").splitlines():
                match = ANIMATION.search(line.split("#", 1)[0].strip())
                if not match or match[1].lower() not in events:
                    continue
                objects = set(re.findall(r"[A-Za-z_][A-Za-z0-9_]*", match[2] or ""))
                found[match[1].lower()].append((root.name, objects))
    return found


def scene_events(scene):
    return {f"{speed['animation']}_{actor.get('animationIndex', slot)}".lower()
            for slot, actor in enumerate(scene.get("actors", []))
            for speed in scene.get("speeds", []) if speed.get("animation")}


def json_objects(scene):
    """Some packs list object editor IDs directly as well as in animation lists."""
    objects = set()
    for entry in [scene, *scene.get("actors", [])]:
        for key, value in entry.items():
            if key.lower() not in {"animobject", "animobjects", "animationobject", "animationobjects", "anio"}:
                continue
            for item in entries(value):
                id_ = item
                if isinstance(item, dict):
                    id_ = item.get("editorId") or item.get("editorID")
                if isinstance(id_, str) and id_:
                    objects.add(id_)
    return objects


@contextmanager
def housecarl(executable, mo2):
    with subprocess.Popen([str(executable)], cwd=executable.parent, stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                          env=dict(os.environ, HouseCarl__Mo2InstanceDir=str(mo2)),
                          encoding="utf-8") as proc:
        serial = 0

        def request(method, params, notify=False):
            nonlocal serial
            serial += 1
            message = {"jsonrpc": "2.0", "method": method, "params": params}
            if not notify:
                message["id"] = serial
            proc.stdin.write(json.dumps(message) + "\n")
            proc.stdin.flush()
            if notify:
                return None
            for line in proc.stdout:
                reply = json.loads(line)
                if reply.get("id") == serial:
                    if "error" in reply:
                        raise ValueError(reply["error"]["message"])
                    return reply["result"]
            raise ValueError("houseCARL stopped responding")

        def call(tool, **arguments):
            result = request("tools/call", {"name": "housecarl_" + tool, "arguments": {
                **arguments, "format": "json", "max_chars": 100000}})
            block = result["content"][0]["text"]
            try:
                data = json.loads(block)
            except ValueError as error:
                raise ValueError(f"houseCARL {tool}: {block[:300]}") from error
            if result.get("isError") or data.get("ok") is False or data.get("truncated"):
                raise ValueError(f"houseCARL {tool}: {data.get('error', 'incomplete response')}")
            return data

        try:
            request("initialize", {"protocolVersion": "2024-11-05", "capabilities": {},
                                   "clientInfo": {"name": "ostimvn-scene-assets", "version": "1"}})
            request("notifications/initialized", {}, notify=True)
            yield call
        finally:
            proc.terminate()


def record_fields(call, fields, **selection):
    offset = 0
    epoch = None
    while True:
        page = call("records", **selection, offset=offset, limit=100,
                    project={"form": "fields", "fields": fields, "depth": 2})
        if epoch and page.get("epoch") != epoch:
            raise ValueError("houseCARL load order changed while paging records")
        epoch = page.get("epoch")
        rows = page.get("matches", page.get("records", []))
        for row in rows:
            row["values"] = {f["path"]: f.get("value") for f in row.pop("fields")}
            yield row
        offset += len(rows)
        if offset >= page.get("total", offset):
            break
        if not rows:
            raise ValueError("houseCARL returned an empty record page")


def data_path(path):
    path = path.replace("\\", "/").lower()
    return path if path.startswith("meshes/") else "meshes/" + path


def resolve_objects(call, names, off_order, plugins):
    names = {name.lower() for name in names}
    by_name = defaultdict(list)
    for source in ["winner", *off_order]:
        if names <= by_name.keys():
            break
        for record in record_fields(call, ["Model.File", "IsDeleted"], types=["ANIO"], source=source):
            name = (record.get("editorid") or "").lower()
            if name not in names or (source != "winner" and name in by_name):
                continue
            plugin = record["formid"].split(":", 1)[1]
            winner = record["winner"]
            model = record["values"].get("Model.File")
            by_name[name].append({
                "id": record["editorid"], "formid": record["formid"], "plugin": plugin,
                "winner": winner, "enabled": plugins.get(plugin.lower(), bool(record["runtime_formid"])),
                "winner_enabled": bool(winner and plugins.get(winner.lower(), bool(record["runtime_formid"]))),
                "deleted": record["values"].get("IsDeleted") == "True",
                "meshes": [data_path(model)] if model else [],
            })
    return by_name


def weight_meshes(model):
    path = data_path(model)
    if re.search(r"_[01]\.nif$", path):
        return [path[:-5] + f"{weight}.nif" for weight in (0, 1)]
    return [path]


def body_assets(call, roots, plugins, definitions, needed):
    profiles = {}
    if "strap-on" in needed:
        for _, file in definitions.values():
            item = read_json(file)
            if item.get("type", "").lower() != "strapon":
                continue
            plugin = item["mod"]
            paths = set()
            labels = []
            if plugins.get(plugin.lower(), False):
                form = f"{int(item['formid'], 16):06X}:{plugin}"
                for armor in record_fields(call, ["Armature[*]"], formids=[form]):
                    armatures = [value for value in armor["values"].values() if value and ":" in value]
                    for addon in record_fields(call, ADDON_FIELDS, formids=armatures) if armatures else []:
                        labels.append(addon["editorid"])
                        model = addon["values"].get("WorldModel.Female.File")
                        if model:
                            paths.update(weight_meshes(model))
            profiles[file.stem.lower()] = {
                "kind": "strap-on", "plugin": plugin, "enabled": plugins.get(plugin.lower(), False),
                "records": labels, "meshes": sorted(paths),
                "fix": "Enable the equip plugin and build the matching Calyps strap-on preset for the installed body, or use a scene that does not need it.",
            }
        if profiles:
            profiles["female-body"] = {
                "kind": "strap-on", "plugin": None, "enabled": True, "records": [],
                "meshes": [f"meshes/actors/character/character assets/femalebody_{weight}.nif" for weight in (0, 1)],
                "fix": "Build the matching female body outputs and check the strap-on preset, or swap the scene.",
            }
    if "schlong" in needed and "thenewgentleman.esp" in plugins:
        plugin = "TheNewGentleman.esp"
        osp = next((r / "CalienteTools/BodySlide/SliderSets/TNG.osp" for r in roots
                    if (r / "CalienteTools/BodySlide/SliderSets/TNG.osp").is_file()), None)
        paths = set()
        labels = []
        if plugins.get(plugin.lower(), False):
            for addon in record_fields(call, ADDON_FIELDS, types=["ARMA"], source=plugin, fields_source="winner",
                                       where=["EditorID startswith TNG_Genital"]):
                model = addon["values"].get("WorldModel.Male.File")
                if model and "_genitals_" in model.lower():
                    paths.update(weight_meshes(model))
                    labels.append(addon["editorid"])
        if osp:
            for slider in ElementTree.parse(osp).getroot().findall("SliderSet"):
                folder, file = slider.findtext("OutputPath"), slider.findtext("OutputFile")
                if folder and file:
                    paths.update(weight_meshes(f"{folder}/{file}_1.nif"))
        paths.update(f"meshes/actors/character/character assets/malebody_{weight}.nif" for weight in (0, 1))
        profiles["tng"] = {
            "kind": "schlong", "plugin": plugin, "enabled": plugins.get(plugin.lower(), False),
            "records": labels, "meshes": sorted(paths), "genitals": any("_genitals_" in p for p in paths),
            "fix": "Enable the configured genital provider and build its matching genital and male body outputs, or swap the scene.",
        }
    return profiles


def penis_slots(scene, actions):
    slots = {i for i, a in enumerate(scene.get("actors", [])) if "penis" in [r.lower() for r in a.get("requirements", [])]}
    for action in scene.get("actions", []):
        definition = actions.get(action.get("type", "").lower(), {})
        for role in ("actor", "target", "performer"):
            index = action.get(role)
            if isinstance(index, int) and "penis" in [r.lower() for r in definition.get(role, {}).get("requirements", [])]:
                slots.add(index)
    return slots


def asset_winners(call, paths, profile):
    assets = {}
    paths = sorted(paths)
    for offset in range(0, len(paths) or 1, 60):
        batch = paths[offset:offset + 60]
        result = call("asset_status", paths=batch or ["meshes"], limit=60)
        if result["profile"] != profile:
            raise ValueError(f"houseCARL is reading {result['profile']!r}; expected {profile!r}")
        if result.get("read_incomplete"):
            raise ValueError("houseCARL reported an incomplete asset read; inspect archive and VFS warnings")
        for row in result["results"]:
            key = row["path"].replace("\\", "/").lower()
            if row.get("absent_may_be_incomplete_read_failure") or row.get("absent_may_be_incomplete_undiscovered_archives"):
                raise ValueError(f"houseCARL could not verify {key} across all archives")
            if key in batch and not row.get("error"):
                assets[key] = {"winner": row["winner"], "providers": row["providers"]}
        if not set(batch) <= assets.keys():
            raise ValueError("houseCARL omitted requested asset rows")
    return assets


INDEX = ROOT / "data/OStimVN/scene-assets.json"   # core data: OStimVN.dll reads it (stage.ps1 installs it)


def profile_roots(config, profile):
    mo2 = Path(os.environ.get("OSV_MO2") or config["mo2"])
    mods = Path(os.environ.get("MO2_MODS") or config.get("mods") or mo2 / "mods")
    profile_dir = mo2 / "profiles" / profile
    modlist = Path(os.environ.get("MO2_MODLIST") or config.get("modlist") or profile_dir / "modlist.txt")
    enabled = [line[1:].strip() for line in modlist.read_text(encoding="utf-8-sig").splitlines()
               if line.startswith("+")]
    game = Path(os.environ.get("OSV_GAME_ROOT") or config.get("gameRoot") or mo2 / "Game Root")
    roots = [root for root in (mo2 / "overwrite", *(mods / name for name in enabled), game / "Data") if root.is_dir()]
    plugins = {line.strip().lstrip("*").lower(): line.startswith("*")
               for line in (profile_dir / "plugins.txt").read_text(encoding="utf-8-sig").splitlines()
               if line.strip() and not line.startswith("#")}
    return mo2, roots, plugins


def strapon_beats(equips):
    if not equips:
        return set()
    # Use the same parser as the Director and Studio for scalar, list and role-map equips.
    script = """const fs = require("node:fs");
const { equipTypes } = require(process.argv[1]);
const equips = JSON.parse(fs.readFileSync(0, "utf8"));
process.stdout.write(JSON.stringify(Object.keys(equips).filter(beat => equipTypes(equips[beat]).includes("strapon"))));"""
    parsed = subprocess.run(["node", "-e", script, str(ROOT / "overlay/js/actions.js")],
                            input=json.dumps(equips), capture_output=True, encoding="utf-8", timeout=30, check=True)
    return set(json.loads(parsed.stdout))


def pack_scene_uses(pack, roots, stories):
    """Join the selected stories' primary scenes, fallbacks and installed sequences to beats."""
    sequences = ostim_files([pack, *roots], "sequences")
    uses = defaultdict(set)
    equips = {}
    for file in sorted(pack.glob("*.json")):
        if file.name in {"pack.json", "quests.json"}:
            continue
        for story, script in read_json(file).items():
            if stories is not None and story not in stories:
                continue
            for beat, data in script.get("beats", {}).items():
                if "equip" in data:
                    equips[f"{story}/{beat}"] = data["equip"]
                ids = [data.get("scene"), *entries(data.get("fallback"))]
                sequence = str(data.get("sequence", "")).lower()
                if sequence in sequences:
                    ids.extend(step.get("id") for step in read_json(sequences[sequence][1]).get("scenes", []))
                for id_ in ids:
                    if isinstance(id_, str) and id_:
                        uses[id_.lower()].add(f"{story}/{beat}")
    return uses, strapon_beats(equips)


def collect(roots, selected=None):
    actions = {}
    for id_, (_, file) in ostim_files(roots, "actions").items():
        action = read_json(file)
        actions[id_] = action
        for alias in action.get("aliases", []):
            actions.setdefault(alias.lower(), action)
    scenes = {id_: (mod, read_json(file)) for id_, (mod, file) in ostim_files(roots, "scenes").items()
              if selected is None or id_ in selected}
    events = {id_: scene_events(scene) for id_, (_, scene) in scenes.items()}
    registrations = event_objects(roots, set().union(*events.values()))
    for id_, (mod, scene) in scenes.items():
        objects = json_objects(scene)
        for event in events[id_]:
            available = registrations.get(event, [])
            local = [props for provider, props in available if provider == mod]
            for props in local or [available[0][1] if available else ()]:
                objects.update(props)
        actors = scene.get("actors", [])
        slots = [actors[i] for i in penis_slots(scene, actions)
                 if 0 <= i < len(actors) and (actors[i].get("type") or "npc").lower() == "npc"]
        male = sum((actor.get("intendedSex") or "").lower() == "male" for actor in slots)
        body = [kind for kind, count in (("schlong", male), ("strap-on", len(slots) - male)) if count]
        yield id_, mod, sorted(objects, key=str.casefold), body, male, scene.get("furniture")


def build_index(call, roots, plugins, profile, labels, audit, uses=None, equips=()):
    scenes = list(collect(roots, uses))
    scene_mods = {mod for _, mod, names, *_ in scenes if names}
    disabled = {}
    for root in roots:
        if root.name not in scene_mods:
            continue
        for file in sorted(root.iterdir()):
            if file.suffix.lower() in {".esp", ".esl", ".esm"} and not plugins.get(file.name.lower(), False):
                disabled.setdefault(file.name.lower(), {"file": file.name, "mod": root.name})
    objects = resolve_objects(call, {name for _, _, names, *_ in scenes for name in names}, disabled.values(), plugins)
    paths = {p for records in objects.values() for record in records for p in record["meshes"]}
    paths.update(record["plugin"].lower() for records in objects.values() for record in records)
    body_beats = defaultdict(set)
    if equips:
        body_beats["strap-on"].update(equips)
    for id_, _, _, body, _, _ in scenes:
        for kind in body:
            body_beats[kind].update(uses.get(id_, ()) if uses is not None else ())
    needed = set(body_beats)
    bodies = body_assets(call, roots, plugins, ostim_files(roots, "equip objects"), needed) if audit else {}
    paths.update(p for body in bodies.values() for p in body["meshes"])
    assets = asset_winners(call, paths, profile)
    findings = set()
    def broken(scene, message, body=""):
        findings.add(("broken", scene, message, body))

    index = {}
    for id_, mod, names, body, male, furniture in scenes:
        props = []
        for name in names:
            records = objects.get(name.lower(), [])
            if not records:
                if audit:
                    broken(id_, f"animation object {name} has no ANIO record. Install its plugin or choose another scene.")
                continue
            if len(records) != 1:
                if audit:
                    findings.add(("verify", id_, f"animation object {name} has competing ANIO records. Verify the EditorID collision.", ""))
                continue
            record = records[0]
            plugin = record["plugin"]
            prop = {"object": record["id"], "plugin": plugin}
            plugin_sources = assets[plugin.lower()]["providers"]
            # Compare with the scene's mod and the winning plugin's mod. An overwrite
            # with the same mesh in either source does not make that overwrite required.
            expected = {mod, plugin_sources[0]["name"] if plugin_sources else None}
            providers = set()
            for mesh in record["meshes"]:
                asset = assets[mesh]
                if not asset["winner"]:
                    if audit:
                        broken(id_, f"missing {mesh} for {name}. Restore the prop mesh or choose another scene.")
                elif not any(source["name"] in expected for source in asset["providers"]):
                    winner = asset["winner"]["name"]
                    if winner in labels or audit:
                        providers.add(labels.get(winner, winner))
            if providers:
                prop["providers"] = sorted(providers)
            if audit and (not record["enabled"] or not record["winner_enabled"] or record["deleted"]):
                broken(id_, f"{name} needs enabled plugin {plugin}. Enable it, add a usable fallback, or choose another scene.")
            if audit and not record["meshes"]:
                broken(id_, f"{name} has no mesh in {plugin}. Restore the prop record or choose another scene.")
            if audit and providers:
                findings.add(("dependency", id_, f"{name} uses an available mesh from {', '.join(sorted(providers))}. Declare the dependency or choose another scene.", ""))
            if plugin.lower() != "skyrim.esm" or providers:
                props.append(prop)
        requirements = {}
        if props:
            requirements["props"] = props
        if body:
            requirements["body"] = body
        if male > 1:
            requirements["maleSlots"] = male
        if furniture:
            requirements["furniture"] = furniture.lower()
        if requirements:
            index[id_] = requirements
    if audit:
        if "strap-on" in needed and not any(body["kind"] == "strap-on" for body in bodies.values()):
            broken("", "No strap-on definitions found. Install the matching body equipment or choose other scenes.", "strap-on")
        for name, body in bodies.items():
            missing = [mesh for mesh in body["meshes"] if not assets[mesh]["winner"]]
            if not body["enabled"] or not body["meshes"] or missing or body.get("genitals") is False:
                details = "missing " + ", ".join(missing) if missing else "plugin disabled or model records unresolved"
                broken("", f"{name}: {details}. {body['fix']}", body["kind"])
    furniture = {id_: parent.lower() for id_, (_, file) in ostim_files(roots, "furniture types").items()
                 if isinstance(parent := read_json(file).get("supertype"), str) and parent}
    report = [{"status": status, "scene": scene, "message": message,
               "beats": sorted(body_beats[body] if body else (uses or {}).get(scene, ()))}
              for status, scene, message, body in sorted(findings)]
    return {"furniture": dict(sorted(furniture.items())), "scenes": dict(sorted(index.items()))}, report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--config", type=Path, default=Path(os.environ.get("OSV_CONFIG") or ROOT / "local.config.json"))
    parser.add_argument("--profile", help="MO2 profile to read (defaults to the configured profile)")
    parser.add_argument("--housecarl", default=os.environ.get("HOUSECARL_MCP") or shutil.which("housecarl-mcp"))
    scope = parser.add_mutually_exclusive_group()
    scope.add_argument("--generate", type=Path, metavar="FILE", help=f"write the offline index, normally {INDEX.relative_to(ROOT)}")
    scope.add_argument("--pack", type=Path, metavar="DIR", help="audit just the scenes used by this story pack and list the affected beats")
    parser.add_argument("--stories-file", type=Path, metavar="FILE", help="with --pack, a JSON array of story IDs to audit")
    parser.add_argument("--json", action="store_true", help="write the live audit as JSON")
    parser.add_argument("--provider", action="append", default=[], metavar="MOD=NAME",
                        help="publish this installed mesh provider under a portable dependency name; repeat for each provider")
    args = parser.parse_args()
    if args.stories_file and not args.pack:
        parser.error("--stories-file requires --pack")
    if args.pack and not (args.pack / "pack.json").is_file():
        parser.error("--pack must name a story pack directory containing pack.json")
    try:
        if not args.housecarl:
            raise ValueError("set HOUSECARL_MCP or pass --housecarl")
        config = read_json(args.config) if args.config.exists() else {}
        profile = args.profile or os.environ.get("OSV_PROFILE") or config.get("profile")
        if not profile:
            raise ValueError("set the MO2 profile in local.config.json or pass --profile")
        labels = dict(label.split("=", 1) for label in args.provider)
        mo2, roots, plugins = profile_roots(config, profile)
        stories = read_json(args.stories_file) if args.stories_file else None
        if args.stories_file and (not isinstance(stories, list) or not all(isinstance(id_, str) for id_ in stories)):
            raise ValueError("--stories-file must contain a JSON array of story IDs")
        uses, equips = pack_scene_uses(args.pack, roots, set(stories) if stories is not None else None) if args.pack else (None, ())
        with housecarl(Path(args.housecarl).resolve(), mo2) as call:
            index, report = build_index(call, roots, plugins, profile, labels, not args.generate, uses, equips)
        if args.generate:
            scenes = ",\n".join(f"    {json.dumps(id_)}: {json.dumps(scene)}"
                                 for id_, scene in index["scenes"].items())
            furniture = json.dumps(index["furniture"])
            args.generate.write_text(f'{{\n  "furniture": {furniture},\n  "scenes": {{\n{scenes}\n  }}\n}}\n',
                                     encoding="utf-8")
        else:
            if args.json:
                print(json.dumps(report, indent=2))
            else:
                for item in report:
                    scene = f"{item['scene']}: " if item["scene"] else ""
                    print(f"{item['status']}: {scene}{item['message']}")
                    for beat in item["beats"]:
                        print(f"  {beat}")
                broken_count = sum(item["status"] == "broken" for item in report)
                print(f"{broken_count} broken asset findings, {len(report) - broken_count} advisory findings.")
        return 0
    except (OSError, ValueError, KeyError, subprocess.SubprocessError, ElementTree.ParseError) as error:
        print(f"Scene asset scan incomplete: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
