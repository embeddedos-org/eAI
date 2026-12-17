#!/usr/bin/env python3
import os
import sys
import subprocess

def main():
    print("=== Running all production-ready tests via pytest ===")
    # Run pytest from this interpreter (no reliance on a "pytest" executable on
    # PATH) and from the repository root, so the relative test paths resolve
    # whatever the caller's working directory is.
    repo_root = os.path.dirname(os.path.abspath(__file__))
    result = subprocess.run(
        [sys.executable, "-m", "pytest", "tests/unit", "tests/functional",
         "tests/performance", "tests/simulation", "-v"],
        cwd=repo_root)
    sys.exit(result.returncode)

if __name__ == "__main__":
    main()
