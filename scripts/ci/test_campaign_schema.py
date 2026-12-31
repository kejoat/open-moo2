#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""The schema for authors of campaigns (docs/design/campaign-format/campaign.schema.json) says what the game does.

An editor with the schema helps while somebody writes, so it must not mark what the game plays (#1746). A small checker for
the parts of JSON Schema the file uses holds every sample against it, and every name the reader of the game takes must
stand in it. Standard library only.
"""
import json
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
GUIDES = ("campaign-start-guide.md", "campaign-start-guide.de.md")  # for authors, in both languages
FORMAT = ROOT / "docs" / "design" / "campaign-format"
SCHEMA = json.loads((FORMAT / "campaign.schema.json").read_text(encoding="utf-8"))

KNOWN = {"$schema", "$ref", "$defs", "title", "description", "default", "type", "const", "enum", "pattern", "minLength",
         "maxLength", "minimum", "maximum", "minItems", "maxItems", "uniqueItems", "items", "required", "properties",
         "additionalProperties", "propertyNames", "allOf", "oneOf", "anyOf", "not", "if", "then", "else"}
TYPES = {"object": dict, "array": list, "string": str, "boolean": bool}


def is_type(value, name):
    if name == "integer":
        return isinstance(value, int) and not isinstance(value, bool)
    return isinstance(value, TYPES[name])


def faults(value, schema, at="$"):
    """What is wrong with the value, one sentence each."""
    unknown = set(schema) - KNOWN
    if unknown:
        raise ValueError(f"{at}: this checker does not know {sorted(unknown)}")
    out = []
    if "$ref" in schema:
        out += faults(value, SCHEMA["$defs"][schema["$ref"].removeprefix("#/$defs/")], at)
    if "type" in schema and not is_type(value, schema["type"]):
        return out + [f"{at}: no {schema['type']}"]
    if "const" in schema and value != schema["const"]:
        out.append(f"{at}: not {schema['const']!r}")
    if "enum" in schema and value not in schema["enum"]:
        out.append(f"{at}: {value!r} is none of the words")
    if isinstance(value, str):
        if "pattern" in schema and not re.search(schema["pattern"], value):
            out.append(f"{at}: {value!r} does not fit {schema['pattern']}")
        if len(value) > schema.get("maxLength", len(value)) or len(value) < schema.get("minLength", 0):
            out.append(f"{at}: length {len(value)}")
    if isinstance(value, int) and not isinstance(value, bool):
        if not schema.get("minimum", value) <= value <= schema.get("maximum", value):
            out.append(f"{at}: {value} is out of range")
    if isinstance(value, list):
        if not schema.get("minItems", 0) <= len(value) <= schema.get("maxItems", len(value)):
            out.append(f"{at}: {len(value)} entries")
        for i, item in enumerate(value):
            out += faults(item, schema.get("items", {}), f"{at}[{i}]")
    if isinstance(value, dict):
        names = schema.get("properties", {})
        out += [f"{at}: needs {n}" for n in schema.get("required", []) if n not in value]
        for name, item in value.items():
            out += faults(name, schema.get("propertyNames", {}), at)
            if name in names:
                out += faults(item, names[name], f"{at}.{name}")
            elif schema.get("additionalProperties", True) is False:
                out.append(f"{at}: does not know {name}")
    for word in ("oneOf", "anyOf"):
        if word in schema:
            ways = [faults(value, way, at) for way in schema[word]]
            good = sum(not way for way in ways)
            if good == 0 or (word == "oneOf" and good > 1):
                out.append(f"{at}: fits {good} of {len(ways)} forms; the nearest: {min(ways, key=len)[:3]}")
    for part in schema.get("allOf", []):
        out += faults(value, part, at)
    if "if" in schema:
        out += faults(value, schema.get("else" if faults(value, schema["if"], at) else "then", {}), at)
    if "not" in schema and not faults(value, schema["not"], at):
        out.append(f"{at}: has what it must not have")
    return out


class CampaignSchema(unittest.TestCase):
    def test_every_sample_fits(self):
        samples = sorted(FORMAT.glob("*/campaign.json")) + [ROOT / "data" / "campaigns" / "tutorial" / "campaign.json"]
        self.assertGreater(len(samples), 5)
        for sample in samples:
            with self.subTest(sample.parent.name):
                self.assertEqual(faults(json.loads(sample.read_text(encoding="utf-8")), SCHEMA), [])

    def test_a_link_to_the_schema_is_allowed(self):
        campaign = json.loads((FORMAT / "one-map" / "campaign.json").read_text(encoding="utf-8"))
        self.assertEqual(faults({"$schema": "campaign.schema.json", **campaign}, SCHEMA), [])

    def test_slips_are_marked(self):
        campaign = json.loads((FORMAT / "one-map" / "campaign.json").read_text(encoding="utf-8"))
        for change in ({"colour": 1}, {"start": "First!"}, {"nodes": []}, {"format_version": 1.0}):
            with self.subTest(str(change)):
                self.assertNotEqual(faults({**campaign, **change}, SCHEMA), [])

    def test_a_changed_planet_needs_what_the_game_asks_for(self):
        whole = {"do": "change_planet", "place": "gate", "orbit": 1, "climate": 8, "minerals": 3}
        self.assertEqual(faults(whole, SCHEMA["$defs"]["effect"]), [])
        for name in ("place", "orbit", "climate", "minerals"):
            with self.subTest(name):
                part = {k: v for k, v in whole.items() if k != name}
                self.assertEqual(faults(part, SCHEMA["$defs"]["effect"]), [f"$: needs {name}"])
        self.assertEqual(faults({"do": "create_colony", "who": "player", "place": "gate"}, SCHEMA["$defs"]["effect"]), [])

    def test_a_leader_of_the_story_is_written_as_the_game_reads_it(self):
        effect = SCHEMA["$defs"]["effect"]
        gift = {"do": "give_leader", "who": "player", "number": 0}
        self.assertEqual(faults(gift, effect), [])
        self.assertNotEqual(faults({**gift, "number": 67}, effect), [])
        self.assertNotEqual(faults({**gift, "amount": 1}, effect), [])
        self.assertNotEqual(faults({"do": "give_leader", "number": 5}, effect), [])
        for word in ("allow", "forbid"):
            self.assertEqual(faults({"do": word, "kind": "leader", "number": [0, 12]}, effect), [])
            self.assertEqual(faults({"do": word, "kind": "leader", "number": 12}, effect), [])
            self.assertNotEqual(faults({"do": word, "kind": "leader", "number": 67}, effect), [])
            self.assertNotEqual(faults({"do": word, "kind": "leader", "who": "player", "number": 1}, effect), [])
            self.assertNotEqual(faults({"do": word, "kind": "technology", "number": [0]}, effect), [])

    def test_ships_that_come_along_need_a_reserve_for_a_minimum(self):
        bring = SCHEMA["$defs"]["bring"]
        for right in ({}, {"choose": 3, "max_hull": 2, "group": "veterans"}, {"at_least": 0},
                      {"at_least": 2, "reserve": "escort"}, {"at_least": {"easy": 0, "normal": 0, "hard": 0}}):
            with self.subTest(str(right)):
                self.assertEqual(faults({"ships": right, "designs": True}, bring), [])
        for wrong in ({"at_least": 2}, {"choose": 2001}, {"max_hull": 6}, {"at_least": {"easy": 1, "normal": 0, "hard": 0}}):
            with self.subTest(str(wrong)):
                self.assertNotEqual(faults({"ships": wrong}, bring), [])

    def test_a_map_has_two_empires_unless_others_are_added(self):
        campaign = json.loads((FORMAT / "one-map" / "campaign.json").read_text(encoding="utf-8"))
        node = next(n for n in campaign["nodes"] if n["kind"] == "map")
        node["empires"] = [e for e in node["empires"] if e["control"] == "human"]
        node.pop("others", None)
        self.assertNotEqual(faults(campaign, SCHEMA), [])
        node["others"] = 4
        self.assertEqual(faults(campaign, SCHEMA), [])

    def test_the_guide_lists_every_condition(self):
        reader = (ROOT / "src" / "campaign" / "src" / "reader.cpp").read_text(encoding="utf-8")
        table = reader[reader.index("constexpr std::array kConditions{"):reader.index("// Known to the format")]
        for name in GUIDES:
            with self.subTest(name):
                guide = (ROOT / "docs" / name).read_text(encoding="utf-8")
                missing = [n for n in re.findall(r'\.name = "([a-z_]+)"', table) if f"`{n}`" not in guide]
                self.assertEqual(missing, [])

    def test_the_guides_in_both_languages_have_the_same_parts(self):
        # The examples are equal word for word; so are the kinds of lines: headings, rows of tables, points of lists.
        shapes = []
        for name in GUIDES:
            parts = (ROOT / "docs" / name).read_text(encoding="utf-8").split("```")
            marks = re.findall(r"^(#+ (?:\d+\.)?|\| |- |\d+\. )", "".join(parts[0::2]), re.M)
            shapes.append((parts[1::2], marks))
        self.assertGreater(len(shapes[0][0]), 5)
        self.assertEqual(shapes[0], shapes[1])

    def test_the_schema_knows_every_name_the_game_reads(self):
        names = set()

        def collect(part):
            if isinstance(part, dict):
                names.update(part.get("properties", {}) if isinstance(part.get("properties"), dict) else {})
                for item in part.values():
                    collect(item)
            elif isinstance(part, list):
                for item in part:
                    collect(item)

        collect(SCHEMA)
        reader = (ROOT / "src" / "campaign" / "src" / "reader.cpp").read_text(encoding="utf-8")
        lists = re.findall(r"\bonly\(\*?\w+, \w+,\s*\{([^}]*)\}\)", reader)
        self.assertGreater(len(lists), 30)
        read = set(re.findall(r'"([^"]+)"', ",".join(lists)))
        self.assertGreater(len(read), 60)
        # "home" is refused with a sentence of its own; the ends of a guide's step are free in the schema.
        guide = {"screen", "instead"}
        self.assertEqual(read - names - guide - {"home"}, set())

    def test_the_schema_knows_every_condition_of_the_game(self):
        reader = (ROOT / "src" / "campaign" / "src" / "reader.cpp").read_text(encoding="utf-8")
        table = reader[reader.index("constexpr std::array kConditions{"):reader.index("// Known to the format")]
        read = set(re.findall(r'\.name = "([a-z_]+)"', table))
        self.assertGreater(len(read), 40)
        known = set(SCHEMA["$defs"]["simpleCondition"]["properties"]["is"]["enum"])
        self.assertEqual(read - known, set())


if __name__ == "__main__":
    unittest.main()
