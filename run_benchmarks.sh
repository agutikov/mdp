#!/usr/bin/env bash
# The benchmark suite's single start point: ./run_benchmarks.sh {preflight|plan|run|check|report|compare|all} ...  (tools/bench/suite.py --help)
cd "$(dirname "$0")" && exec python3 tools/bench/suite.py "$@"
