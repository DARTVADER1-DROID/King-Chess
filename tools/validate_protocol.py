#!/usr/bin/env python3
"""Protocol drift checks (run in CI):
  1. every valid fixture validates against the schema, every invalid fixture does not (or is not JSON)
  2. every error code used by the C++ sources is declared in the schema's ErrorCode enum
  3. the committed TypeScript types equal what tools/gen_ts_types.py generates
"""
import json, os, re, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, ".."))
sys.path.insert(0, HERE)
from jsonschema_lite import message_validator  # noqa: E402

schema = json.load(open(os.path.join(ROOT, "protocol", "messages.schema.json")))
check = message_validator(schema, "client")
fails = []

for case in json.load(open(os.path.join(ROOT, "protocol", "fixtures", "valid.json"))):
    errs = check(case["message"])
    if errs: fails.append(f"valid fixture '{case['name']}' rejected by schema: {errs[:2]}")

# Invalid fixtures: the schema must reject everything the C++ parser rejects for payload reasons.
# (Malformed JSON and a few envelope cases are not expressible in the schema and are skipped.)
SKIP = {"not_json", "duplicate_keys", "array_message", "id_not_string", "payload_array",
        "create_untimed_increment"}  # cross-field rule, enforced by the server only
for case in json.load(open(os.path.join(ROOT, "protocol", "fixtures", "invalid.json"))):
    if case["name"] in SKIP or isinstance(case["message"], str): continue
    if not check(case["message"]):
        fails.append(f"invalid fixture '{case['name']}' is accepted by the schema")

# error codes
enum = set(schema["$defs"]["ErrorCode"]["enum"])
pat = re.compile(r'(?:makeError|reject)\(\s*"([A-Z][A-Z_]+)"')
ACCOUNT_ONLY = {"INVALID_USERNAME", "INVALID_EMAIL", "INVALID_PASSWORD", "EMAIL_TAKEN", "USERNAME_TAKEN", "INVALID_CREDENTIALS",
                "UNAUTHENTICATED", "BUSY", "SPAWN_FAILED", "LISTEN_FAILED", "CONFIG_INVALID", "CSRF_INVALID", "ORIGIN_NOT_ALLOWED",
                "UNSUPPORTED_MEDIA_TYPE"}
for sub in ("domain", "application", "infrastructure"):
    base = os.path.join(ROOT, "server", "src", sub)
    for name in os.listdir(base):
        if name.endswith(".cpp") and not name.startswith("account"):
            for code in pat.findall(open(os.path.join(base, name)).read()):
                if code not in enum and code not in ACCOUNT_ONLY:
                    fails.append(f"error code {code} used in {sub}/{name} is missing from the schema")

# generated types are up to date
gen = subprocess.run([sys.executable, os.path.join(HERE, "gen_ts_types.py"), "--stdout"], capture_output=True, text=True)
ts_path = os.path.join(ROOT, "apps", "web", "src", "protocol.generated.ts")
if gen.returncode != 0: fails.append("gen_ts_types.py failed: " + gen.stderr[:200])
elif not os.path.exists(ts_path) or open(ts_path).read() != gen.stdout:
    fails.append("apps/web/src/protocol.generated.ts is stale: run tools/gen_ts_types.py")

if fails:
    print("\n".join("PROTOCOL DRIFT: " + f for f in fails))
    sys.exit(1)
print("protocol checks passed")
