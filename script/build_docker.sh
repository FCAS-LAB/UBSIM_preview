#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TAG="ubsim-preview:dev"

usage() {
    cat <<'EOF'
Usage: ./script/build_docker.sh [--tag IMAGE_TAG]

Builds the UBSIM_Preview development image. The image installs the build
dependencies and compiles the UBSIM core library. External simulators are
built separately with script/build_sims.sh.
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --tag)
            [[ $# -ge 2 ]] || { echo "--tag requires a value" >&2; exit 2; }
            TAG="$2"
            shift 2
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            echo "Unknown option: $1" >&2
            usage >&2
            exit 2
            ;;
    esac
done

docker build \
    --tag "$TAG" \
    --build-arg HTTP_PROXY="${HTTP_PROXY:-}" \
    --build-arg HTTPS_PROXY="${HTTPS_PROXY:-}" \
    --file "$ROOT_DIR/script/build_docker/Dockerfile" \
    "$ROOT_DIR"

echo "Built $TAG"
