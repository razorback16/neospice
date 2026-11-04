#!/bin/sh
# Run one script in a pinned, throwaway Python environment (no project build).
exec uv run --no-project --with 'matplotlib==3.9.2' --with 'numpy==2.1.1' python "$@"
