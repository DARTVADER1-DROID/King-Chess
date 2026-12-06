"""Small JSON Schema validator for the subset used by protocol/messages.schema.json.

Supported keywords: $ref (local), type (string or list), const, enum, properties, required,
additionalProperties:false, items, oneOf, minimum, maximum, minLength, maxLength, pattern.
Kept dependency-free so the protocol checks run anywhere Python runs.
"""
import re


class SchemaError(Exception):
    pass


def _type_ok(value, t):
    if t == "object": return isinstance(value, dict)
    if t == "array": return isinstance(value, list)
    if t == "string": return isinstance(value, str)
    if t == "boolean": return isinstance(value, bool)
    if t == "null": return value is None
    if t == "integer": return isinstance(value, int) and not isinstance(value, bool)
    if t == "number": return isinstance(value, (int, float)) and not isinstance(value, bool)
    raise SchemaError(f"unsupported type {t}")


def validate(value, schema, root, path="$"):
    """Returns a list of error strings (empty when valid)."""
    if "$ref" in schema:
        name = schema["$ref"].split("/")[-1]
        return validate(value, root["$defs"][name], root, path)
    errs = []
    if "oneOf" in schema:
        matches = [i for i, sub in enumerate(schema["oneOf"]) if not validate(value, sub, root, path)]
        if len(matches) != 1:
            errs.append(f"{path}: matches {len(matches)} of {len(schema['oneOf'])} alternatives")
        return errs
    if "const" in schema and value != schema["const"]:
        return [f"{path}: expected {schema['const']!r}"]
    if "enum" in schema and value not in schema["enum"]:
        return [f"{path}: {value!r} not in enum"]
    t = schema.get("type")
    if t is not None:
        types = t if isinstance(t, list) else [t]
        if not any(_type_ok(value, x) for x in types):
            return [f"{path}: expected {t}, got {type(value).__name__}"]
    if isinstance(value, str):
        if "minLength" in schema and len(value) < schema["minLength"]: errs.append(f"{path}: shorter than {schema['minLength']}")
        if "maxLength" in schema and len(value) > schema["maxLength"]: errs.append(f"{path}: longer than {schema['maxLength']}")
        if "pattern" in schema and not re.search(schema["pattern"], value): errs.append(f"{path}: does not match {schema['pattern']}")
    if isinstance(value, (int, float)) and not isinstance(value, bool):
        if "minimum" in schema and value < schema["minimum"]: errs.append(f"{path}: below {schema['minimum']}")
        if "maximum" in schema and value > schema["maximum"]: errs.append(f"{path}: above {schema['maximum']}")
    if isinstance(value, dict):
        props = schema.get("properties", {})
        for r in schema.get("required", []):
            if r not in value: errs.append(f"{path}: missing '{r}'")
        for k, v in value.items():
            if k in props: errs += validate(v, props[k], root, f"{path}.{k}")
            elif schema.get("additionalProperties") is False: errs.append(f"{path}: unexpected property '{k}'")
    if isinstance(value, list) and "items" in schema:
        for i, v in enumerate(value): errs += validate(v, schema["items"], root, f"{path}[{i}]")
    return errs


def message_validator(schema, side):
    """Returns validate(msg) -> list of errors for the 'client' or 'server' message union."""
    prefix = "C:" if side == "client" else "S:"
    by_type = {k[2:]: v for k, v in schema["$defs"].items() if k.startswith(prefix)}

    def check(msg):
        if not isinstance(msg, dict) or "type" not in msg:
            return ["message has no type"]
        sub = by_type.get(msg["type"])
        if sub is None:
            return [f"unknown {side} message type {msg['type']!r}"]
        return validate(msg, sub, schema)

    return check
