"""Checks tools/integrate_current.py against a synthetic trace whose
answer is known: the deep-sleep design of the energy model, with a
100 ms boot and the upper datasheet current, sampled every 0.1 ms for
ten 30-second cycles.

    python tests/test_integrate_current.py
"""

import sys
from pathlib import Path

HERE = Path(__file__).parent
sys.path.insert(0, str(HERE.parent / "tools"))
import integrate_current  # noqa: E402

ACTIVE_MA, SLEEP_MA, SENSOR_MA, STANDBY_MA = 68.0, 0.010, 1.5, 0.050
BOOT_S, READ_S, CYCLE_S, STEP_S = 0.100, 0.00645, 30.0, 0.0001


def current_at(t):
    phase = t % CYCLE_S
    if phase < BOOT_S:
        return ACTIVE_MA + STANDBY_MA
    if phase < BOOT_S + READ_S:
        return ACTIVE_MA + SENSOR_MA
    return SLEEP_MA + STANDBY_MA


def main():
    steps = int(10 * CYCLE_S / STEP_S)
    times = [i * STEP_S for i in range(steps + 1)]
    currents = [current_at(t) for t in times]
    r = integrate_current.summarise(times, currents)
    expected = ((ACTIVE_MA + STANDBY_MA) * BOOT_S +
                (ACTIVE_MA + SENSOR_MA) * READ_S +
                (SLEEP_MA + STANDBY_MA) *
                (CYCLE_S - BOOT_S - READ_S)) / CYCLE_S
    error = abs(r["average_mA"] - expected) / expected
    print(f"average {r['average_mA']:.5f} mA, expected "
          f"{expected:.5f} mA, error {100 * error:.3f}%")
    ok = error < 0.001
    print("PASS" if ok else "FAIL")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
