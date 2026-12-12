"""Published JSON contracts: every example validates against its schema, the
schemas reject unknown fields where the implementation does, and the mock
control center's models accept the watch->control-center examples."""
from __future__ import annotations

import json
from pathlib import Path

import pytest
from jsonschema import Draft202012Validator, FormatChecker

from elma_control_center.models import BatchEnvelope, DeviceHeartbeat, HarvestRecord

ROOT = Path(__file__).resolve().parents[2]
SCHEMAS = ROOT / "contracts" / "schemas"
EXAMPLES = ROOT / "contracts" / "examples"


def load_schema(name: str) -> Draft202012Validator:
    schema = json.loads((SCHEMAS / f"{name}.schema.json").read_text(encoding="utf-8"))
    Draft202012Validator.check_schema(schema)
    return Draft202012Validator(schema, format_checker=FormatChecker())


def schema_for(example: Path) -> str:
    name = example.stem
    return "harvest-event.response" if name == "harvest-event.duplicate.response" else name


EXAMPLE_FILES = sorted(EXAMPLES.glob("*.json"))


def test_every_schema_has_an_example():
    schemas = {p.name.removesuffix(".schema.json") for p in SCHEMAS.glob("*.schema.json")}
    covered = {schema_for(p) for p in EXAMPLE_FILES}
    assert schemas == covered


@pytest.mark.parametrize("example", EXAMPLE_FILES, ids=lambda p: p.stem)
def test_example_matches_schema(example: Path):
    v = load_schema(schema_for(example))
    errors = sorted(v.iter_errors(json.loads(example.read_text(encoding="utf-8"))), key=str)
    assert not errors, [e.message for e in errors]


@pytest.mark.parametrize("name", ["detection.request", "harvest-event.request", "camera-heartbeat.request",
                                  "harvest-batch.request"])
def test_unknown_top_level_fields_rejected(name):
    data = json.loads((EXAMPLES / f"{name}.json").read_text(encoding="utf-8"))
    data["unexpected"] = 1
    assert not load_schema(name).is_valid(data)


def test_detection_attributes_are_extensible_but_typed():
    v = load_schema("detection.request")
    data = json.loads((EXAMPLES / "detection.request.json").read_text(encoding="utf-8"))
    data["attributes"]["colour_index"] = 0.4
    assert v.is_valid(data)
    data["attributes"]["ripeness_score"] = "ripe"
    assert not v.is_valid(data)


def test_timestamps_need_a_time_zone():
    v = load_schema("harvest-event.request")
    data = json.loads((EXAMPLES / "harvest-event.request.json").read_text(encoding="utf-8"))
    data["occurred_at"] = "2026-12-12T09:42:13.240"
    assert not v.is_valid(data)


def test_control_center_models_accept_examples():
    batch = json.loads((EXAMPLES / "harvest-batch.request.json").read_text(encoding="utf-8"))
    env = BatchEnvelope.model_validate(batch)
    for r in env.records:
        HarvestRecord.model_validate(r)
    DeviceHeartbeat.model_validate(json.loads((EXAMPLES / "device-heartbeat.request.json").read_text(encoding="utf-8")))
