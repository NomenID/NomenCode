# SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only

import json
import sys

req = json.load(sys.stdin)
value = ""
if req.get("args"):
    value = req["args"][0]
print(json.dumps({"text": value.upper()}))
