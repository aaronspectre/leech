"""Checks the latency breakdown in the leech's statistics.

stub_sender's clock is an hour ahead, so a mistake in synchronizing shows up
as hours. The stub sends at once and the network is this machine.
"""

import re
import sys

lines = open(sys.argv[1]).read().splitlines()[1:]
if len(lines) < 5:
    sys.exit(f"only {len(lines)} lines of statistics")
for line in lines:
    p50 = {name: float(value) for name, value in re.findall(r"(\w+) (-?[\d.]+)/-?[\d.]+/", line)}
    stages = ["host", "network", "reassembly", "decode", "render"]
    if not all(stage in p50 for stage in [*stages, "total"]):
        sys.exit(f"stages are missing: {line}")
    if not (0 <= p50["host"] < 2 and -1 < p50["network"] < 2 and 0 < p50["total"] < 50):
        sys.exit(f"implausible latency: {line}")
    # Medians do not add up exactly, but nearly.
    if abs(sum(p50[stage] for stage in stages) - p50["total"]) > 1:
        sys.exit(f"the stages do not add up: {line}")
print(f"latency adds up: {lines[-1]}")
