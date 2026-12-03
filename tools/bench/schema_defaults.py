"""The empty document of a generated schema: every required field with the zero of its type.

The baselines that are not written against the summary header (iperf, whose output is parsed by tools/bench/iperf.py) build
their summary, statistics and verdict evidence from these, so that they carry every field of docs/peer-summary-schema.json,
docs/stats-schema.json and docs/verdict-schema.json and a schema that grows makes them fail the validator, not silently
lack the field. A value the schema fixes (`const`) is kept.
"""


def resolve(ref, root):
    node = root
    for part in ref.lstrip("#/").split("/"):
        node = node[part]
    return node


def empty(schema, root=None):
    root = root or schema
    if "$ref" in schema:
        return empty(resolve(schema["$ref"], root), root)
    if "const" in schema:
        return schema["const"]
    t = schema.get("type")
    if t == "object":
        props = schema.get("properties", {})
        return {k: empty(props[k], root) for k in schema.get("required", list(props))}
    if t == "array":
        return []
    if t == "integer":
        return 0
    if t == "number":
        return 0.0
    if t == "string":
        return ""
    if t == "boolean":
        return False
    raise ValueError("cannot make an empty value of %r" % (schema,))
