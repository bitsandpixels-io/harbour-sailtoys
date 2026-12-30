#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
export PYTHONDONTWRITEBYTECODE=1

CONFIG_FILE="${ROOT_DIR}/tests/ui/headless.env"
DO_BUILD=0
DO_SETUP=0
CLI_INSTALL=""
CLI_BACKEND=""
CLI_STOP_VM=""
UNITTEST_ARGS=()

usage() {
    cat <<'EOF'
Usage: scripts/sfdk-test-ui-headless.sh [options] [--] [unittest args...]

Run the Sailfish OS emulator E2E UI test suite in standalone headless mode
without altering the standard GUI emulator workflow (scripts/sfdk-test-ui.sh).

Options:
  --config <path>          Path to headless env config (default: tests/ui/headless.env)
  --backend <vbox|xvfb|auto>
                           Headless VM backend (default from headless.env: vbox)
  --build                  Build i486 harbour-sailtoys RPM before testing
  --install                Reinstall local i486 RPM before testing (SAILTOYS_INSTALL=1)
  --setup                  Force reinstall/restart of sfdk-ui-inputd on emulator
  --stop-vm                Always stop emulator VM when tests finish
  --keep-vm                Keep emulator VM running when tests finish
  -h, --help               Show this help message
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --config)
            CONFIG_FILE="${2:?--config requires a path}"
            shift 2
            ;;
        --backend)
            CLI_BACKEND="${2:?--backend requires vbox|xvfb|auto}"
            shift 2
            ;;
        --build)
            DO_BUILD=1
            shift
            ;;
        --install)
            CLI_INSTALL="1"
            shift
            ;;
        --setup)
            DO_SETUP=1
            shift
            ;;
        --stop-vm)
            CLI_STOP_VM="1"
            shift
            ;;
        --keep-vm)
            CLI_STOP_VM="0"
            shift
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        --)
            shift
            UNITTEST_ARGS+=("$@")
            break
            ;;
        *)
            UNITTEST_ARGS+=("$1")
            shift
            ;;
    esac
done

if [[ ! -f "${CONFIG_FILE}" ]]; then
    echo "Error: headless config not found: ${CONFIG_FILE}" >&2
    exit 1
fi

# shellcheck disable=SC1090
source "${CONFIG_FILE}"

[[ -n "${CLI_BACKEND}" ]] && export SFDK_UI_HEADLESS_BACKEND="${CLI_BACKEND}"
if [[ -n "${CLI_INSTALL}" ]]; then
    export SAILTOYS_INSTALL="${CLI_INSTALL}"
    export SNAPSHARE_INSTALL="${CLI_INSTALL}"
fi
[[ -n "${CLI_STOP_VM}" ]] && export SFDK_UI_STOP_VM="${CLI_STOP_VM}"

if [[ "${SFDK_UI_HEADLESS_BACKEND}" == "auto" ]]; then
    if command -v VBoxManage >/dev/null 2>&1; then
        SFDK_UI_HEADLESS_BACKEND="vbox"
    elif command -v xvfb-run >/dev/null 2>&1; then
        SFDK_UI_HEADLESS_BACKEND="xvfb"
    else
        echo "Error: neither VBoxManage nor xvfb-run found in PATH" >&2
        exit 1
    fi
fi

for cmd in python3 ssh scp VBoxManage; do
    if ! command -v "${cmd}" >/dev/null 2>&1; then
        echo "Error: required command '${cmd}' not found in PATH" >&2
        exit 1
    fi
done

SFDK_BIN_PATH="${SFDK_BIN:-$(command -v sfdk || echo "$HOME/Applications/SailfishOS/bin/sfdk")}"
if [[ ! -x "${SFDK_BIN_PATH}" ]]; then
    echo "Error: sfdk binary not found/executable: ${SFDK_BIN_PATH}" >&2
    exit 1
fi

if [[ "${SFDK_UI_HEADLESS_BACKEND}" == "xvfb" ]]; then
    if ! command -v xvfb-run >/dev/null 2>&1; then
        echo "Error: --backend xvfb requires 'xvfb-run' in PATH" >&2
        exit 1
    fi
    export SFDK_UI_HEADLESS="0"
elif [[ "${SFDK_UI_HEADLESS_BACKEND}" != "vbox" ]]; then
    echo "Error: unsupported SFDK_UI_HEADLESS_BACKEND='${SFDK_UI_HEADLESS_BACKEND}' (expected vbox|xvfb|auto)" >&2
    exit 1
fi

if [[ "${DO_BUILD}" == "1" ]]; then
    bdir="${ROOT_DIR}/build/i486"
    rm -rf "${bdir}"
    mkdir -p "${bdir}"
    (
        cd "${bdir}"
        "${SFDK_BIN_PATH}" -c target=SailfishOS-5.1.0.11-i486 -c no-fix-version build "${ROOT_DIR}"
    )
    export SAILTOYS_INSTALL=1
    export SNAPSHARE_INSTALL=1
fi

run_suite() {
    SFDK_UI_WAS_RUNNING=0
    if "${SFDK_BIN_PATH}" emulator status 2>/dev/null | grep -q "running: yes"; then
        SFDK_UI_WAS_RUNNING=1
    fi

    cleanup() {
        local should_stop=0
        case "${SFDK_UI_STOP_VM}" in
            1|true|yes|on)
                should_stop=1
                ;;
            auto)
                [[ "${SFDK_UI_WAS_RUNNING:-0}" == "0" ]] && should_stop=1
                ;;
        esac
        if [[ "${should_stop}" == "1" ]]; then
            "${ROOT_DIR}/scripts/sfdk-ui.sh" stop-vm || true
        fi
    }
    trap cleanup EXIT

    "${ROOT_DIR}/scripts/sfdk-ui.sh" start-vm

    if [[ "${DO_SETUP}" == "1" ]]; then
        "${ROOT_DIR}/scripts/sfdk-ui.sh" setup
    fi

    python3 -B -m unittest discover -s "${ROOT_DIR}/tests/ui" -p "test_*.py" -v \
        ${UNITTEST_ARGS[@]+"${UNITTEST_ARGS[@]}"}
}

if [[ "${SFDK_UI_HEADLESS_BACKEND}" == "xvfb" ]]; then
    export ROOT_DIR DO_SETUP SFDK_BIN_PATH
    export -f run_suite
    xvfb-run -a bash -euo pipefail -c '
        UNITTEST_ARGS=("$@")
        run_suite
    ' _ ${UNITTEST_ARGS[@]+"${UNITTEST_ARGS[@]}"}
else
    run_suite
fi
