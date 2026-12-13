#!/bin/sh
# Generates Python bindings (logwatch_pb2.py) from logwatch.proto.
# Run once before first use, and again after every change to logwatch.proto.
# Requires: pip install grpcio-tools   (bundles protoc)

set -eu

cd "$(dirname "$0")"

if ! python3 -c "import grpc_tools.protoc" 2>/dev/null; then
    echo "grpcio-tools is required: pip install grpcio-tools" >&2
    exit 1
fi

python3 -m grpc_tools.protoc -I. --python_out=. logwatch.proto
echo "Generated $(pwd)/logwatch_pb2.py"
