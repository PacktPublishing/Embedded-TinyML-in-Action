"""Turns a current recording from a real board into the numbers the
Chapter 10 energy model estimates.

The input is a CSV file with a time column in seconds and a current
column in milliamps, as exported by a power analyser or logged from an
INA219. The script integrates the current over time and reports the
charge, the average current, and the battery life it implies.

    python tools/integrate_current.py trace.csv [battery_mAh]
"""

import csv
import sys


def integrate(times, currents):
    """Charge in mA*s by the trapezoidal rule."""
    charge = 0.0
    for i in range(1, len(times)):
        dt = times[i] - times[i - 1]
        charge += 0.5 * (currents[i] + currents[i - 1]) * dt
    return charge


def summarise(times, currents, battery_mah=2000.0):
    duration = times[-1] - times[0]
    charge = integrate(times, currents)
    average = charge / duration
    return {
        "duration_s": duration,
        "charge_mAs": charge,
        "average_mA": average,
        "peak_mA": max(currents),
        "battery_days": battery_mah / average / 24.0,
    }


def read_csv(path):
    times, currents = [], []
    with open(path, newline="") as f:
        for row in csv.DictReader(f):
            times.append(float(row["time_s"]))
            currents.append(float(row["current_mA"]))
    return times, currents


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    battery = float(sys.argv[2]) if len(sys.argv) > 2 else 2000.0
    r = summarise(*read_csv(sys.argv[1]), battery)
    print(f"Duration:        {r['duration_s']:.1f} s")
    print(f"Charge:          {r['charge_mAs']:.1f} mA*s")
    print(f"Average current: {r['average_mA']:.4f} mA")
    print(f"Peak current:    {r['peak_mA']:.1f} mA")
    print(f"Battery life:    {r['battery_days']:.0f} days "
          f"({battery:.0f} mAh)")


if __name__ == "__main__":
    main()
