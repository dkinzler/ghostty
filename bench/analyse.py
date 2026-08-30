#!/usr/bin/env python3

import numpy as np
import os
import sys

def main():
    args = sys.argv[1:]
    
    inputs = []
    for filename in args:
        label = os.path.splitext(filename)[0]
        measurements = read_measurements(filename)
        inputs.append((label, measurements))

    for i in range(1, len(inputs)):
        a = inputs[i-1]
        b = inputs[i]
        validate_measurements(a, b)
        compute_stats(a, b)

    if len(inputs) > 2:
        a = inputs[0]
        b = inputs[len(inputs)-1]
        validate_measurements(a, b)
        compute_stats(a, b)
    

def read_measurements(filename):
    measurements = []

    with open(filename) as f:
        for line in f:
            # measurements have format "index char timestamp_ns"
            _, char, timestamp = line.split()
            measurements.append((char, int(timestamp)))

    return measurements

def validate_measurements(a, b):
    # both sequences of measurements should have the same length,
    # the chars should match up and the timestamps in a should be
    # smaller than the ones in b
    measurements_a = a[1]
    measurements_b = b[1]

    if len(measurements_a) != len(measurements_b):
        print(f"measurement lengths don't match for {a[0]}, {b[0]}");
        exit()

    for i in range(len(measurements_a)):
        # if measurements_a[i][0] != measurements_b[i][0]:
        #     print(f"measurements {a[0]}, {b[0]} don't match at index {i} {measurements_a[i][0]} != {measurements_b[i][0]}")

        if measurements_a[i][1] > measurements_b[i][1]:
            print(f"measurements {a[0]}, {b[0]} not ordered correctly at index {i}, timestamps {measurements_a[i][1]} > {measurements_b[i][1]}")


def compute_stats(a, b):
    label_a = a[0]
    label_b = b[0]
    measurements_a = a[1]
    measurements_b = b[1]
    n = len(measurements_a)

    delays_ns = np.array([
        measurements_b[i][1] -
        measurements_a[i][1]
        for i in range(n)
    ])

    # Convert to milliseconds for display.
    delays_ms = delays_ns / 1_000_000

    print(f"{label_a} -> {label_b}")
    print(f"Samples: {len(delays_ms)}")
    print(f"Min:     {np.min(delays_ms):.3f} ms")
    print(f"Median:  {np.median(delays_ms):.3f} ms")
    print(f"Average: {np.mean(delays_ms):.3f} ms")
    print(f"P90:     {np.percentile(delays_ms, 90):.3f} ms")
    print(f"P95:     {np.percentile(delays_ms, 95):.3f} ms")
    print(f"P99:     {np.percentile(delays_ms, 99):.3f} ms")
    print(f"Max:     {np.max(delays_ms):.3f} ms")
    print()


if __name__ == "__main__":
    main()
