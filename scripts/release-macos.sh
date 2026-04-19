#!/usr/bin/env bash

set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${ROOT_DIR}/build-release"
STAGING_DIR="${ROOT_DIR}/release-package"
OUTPUT_DIR="${ROOT_DIR}/dist/macos"
CONFIG="Release"
APP_NAME="Reanimata"

IDENTITY="${REANIMATA_CODESIGN_IDENTITY:-${ANIMATA_CODESIGN_IDENTITY:-}}"
NOTARY_PROFILE="${REANIMATA_NOTARY_PROFILE:-${ANIMATA_NOTARY_PROFILE:-}}"
NOTARY_TIMEOUT="${REANIMATA_NOTARY_TIMEOUT:-${ANIMATA_NOTARY_TIMEOUT:-15m}}"
ARCH_LABEL="${REANIMATA_ARCH_LABEL:-${ANIMATA_ARCH_LABEL:-$(uname -m)}}"
ARTIFACT_BASE=""

SKIP_BUILD=0
SKIP_NOTARIZE=0

usage() {
  cat <<'EOF'
Usage: scripts/release-macos.sh [options]

Builds a macOS Release app bundle, packages Homebrew FLTK dependencies,
re-signs the packaged bundle, optionally notarizes it with notarytool, staples
the ticket, and writes a shareable DMG with an Applications symlink.

Options:
  --identity NAME         Codesign identity to use.
                          If omitted, auto-detects a single
                          "Developer ID Application" identity.
  --notary-profile NAME   notarytool keychain profile name.
                          Required unless --skip-notarize is used.
  --build-dir DIR         Xcode/CMake build directory.
                          Default: build-release
  --staging-dir DIR       Temporary packaged app directory.
                          Default: release-package
  --output-dir DIR        Final artifact directory.
                          Default: dist/macos
  --artifact-name NAME    Base artifact name, without .dmg suffix.
                          Default: Reanimata-<gitsha>-macos-<arch>
  --skip-build            Reuse an existing Release build directory.
  --skip-notarize         Produce a signed build without notarization.
  -h, --help              Show this help.

Environment:
  REANIMATA_CODESIGN_IDENTITY
  REANIMATA_NOTARY_PROFILE
  REANIMATA_NOTARY_TIMEOUT
  REANIMATA_ARCH_LABEL

Examples:
  scripts/release-macos.sh \
    --identity "Developer ID Application: Your Name (TEAMID)" \
    --notary-profile reanimata-notary

  scripts/release-macos.sh \
    --identity "Apple Development: Your Name (TEAMID)" \
    --skip-build \
    --skip-notarize
EOF
}

die() {
  echo "error: $*" >&2
  exit 1
}

info() {
  echo "==> $*"
}

require_command() {
  command -v "$1" >/dev/null 2>&1 || die "Missing required command: $1"
}

security_output() {
  security find-identity -v -p codesigning 2>/dev/null || true
}

discover_default_identity() {
  local developer_ids
  developer_ids="$(security_output | sed -n 's/.*"\(Developer ID Application:.*\)"/\1/p')"

  if [[ -z "${developer_ids}" ]]; then
    die "No \"Developer ID Application\" certificate found. Install one in Keychain or pass --identity explicitly."
  fi

  if [[ "$(printf '%s\n' "${developer_ids}" | sed '/^$/d' | wc -l | tr -d ' ')" != "1" ]]; then
    echo "Available Developer ID Application identities:" >&2
    printf '%s\n' "${developer_ids}" >&2
    die "Multiple Developer ID Application certificates found. Pass --identity explicitly."
  fi

  IDENTITY="${developer_ids}"
}

assert_identity_exists() {
  local escaped
  escaped="$(printf '%s\n' "${IDENTITY}" | sed 's/[][(){}.^$*+?|/]/\\&/g')"
  security_output | grep -Eq "\"${escaped}\"$" || die "Codesign identity not found in Keychain: ${IDENTITY}"
}

git_short_sha() {
  git -C "${ROOT_DIR}" rev-parse --short HEAD 2>/dev/null || echo "unknown"
}

is_macho_file() {
  local file_path="$1"
  file -b "${file_path}" | grep -q "Mach-O"
}

sign_path() {
  local path="$1"
  shift
  codesign --force --sign "${IDENTITY}" "$@" "${path}"
}

sign_packaged_app() {
  local app_path="$1"
  local main_exec="${app_path}/Contents/MacOS/${APP_NAME}"
  local timestamp_flag

  if (( SKIP_NOTARIZE )); then
    timestamp_flag="--timestamp=none"
  else
    timestamp_flag="--timestamp"
  fi

  info "Signing nested Mach-O files"
  while IFS= read -r -d '' path; do
    if [[ "${path}" == "${main_exec}" ]]; then
      continue
    fi
    if is_macho_file "${path}"; then
      sign_path "${path}" "${timestamp_flag}"
    fi
  done < <(find "${app_path}/Contents" -type f -print0)

  if [[ -f "${main_exec}" ]]; then
    info "Signing main executable with hardened runtime"
    sign_path "${main_exec}" "${timestamp_flag}" --options runtime
  else
    die "App executable not found at ${main_exec}"
  fi

  info "Signing app bundle with hardened runtime"
  sign_path "${app_path}" "${timestamp_flag}" --options runtime

  info "Verifying code signature"
  codesign --verify --deep --strict --verbose=2 "${app_path}"

  if codesign -d --entitlements :- "${app_path}" 2>&1 | grep -q "get-task-allow"; then
    die "Packaged app still contains get-task-allow entitlement, which blocks notarization."
  fi
}

create_zip() {
  local source_app="$1"
  local zip_path="$2"
  rm -f "${zip_path}"
  ditto -c -k --sequesterRsrc --keepParent "${source_app}" "${zip_path}"
}

create_dmg() {
  local source_app="$1"
  local dmg_path="$2"
  local dmg_root="${TMP_DIR}/dmg-root"

  rm -rf "${dmg_root}"
  mkdir -p "${dmg_root}"
  ditto "${source_app}" "${dmg_root}/${APP_NAME}.app"
  ln -s /Applications "${dmg_root}/Applications"

  rm -f "${dmg_path}"
  hdiutil create \
    -volname "${APP_NAME}" \
    -srcfolder "${dmg_root}" \
    -ov \
    -format UDZO \
    "${dmg_path}"
}

sign_dmg() {
  local dmg_path="$1"
  local timestamp_flag

  if (( SKIP_NOTARIZE )); then
    timestamp_flag="--timestamp=none"
  else
    timestamp_flag="--timestamp"
  fi

  info "Signing DMG"
  sign_path "${dmg_path}" "${timestamp_flag}"
}

submission_id_from_json() {
  local json_path="$1"
  /usr/bin/python3 - "$json_path" <<'PY'
import json
import sys

path = sys.argv[1]
try:
    with open(path, "r", encoding="utf-8") as handle:
        payload = json.load(handle)
except Exception:
    sys.exit(0)

submission_id = payload.get("id") or ""
if submission_id:
    print(submission_id)
PY
}

notarize_artifact() {
  local artifact_path="$1"
  local result_json="$2"
  local log_json="$3"
  local submit_status=0
  local submission_id=""

  [[ -n "${NOTARY_PROFILE}" ]] || die "Missing --notary-profile. Create one with xcrun notarytool store-credentials."

  info "Submitting $(basename "${artifact_path}") for notarization"
  set +e
  xcrun notarytool submit "${artifact_path}" \
    --keychain-profile "${NOTARY_PROFILE}" \
    --wait \
    --timeout "${NOTARY_TIMEOUT}" \
    --output-format json \
    > "${result_json}"
  submit_status=$?
  set -e

  submission_id="$(submission_id_from_json "${result_json}")"
  if [[ -n "${submission_id}" ]]; then
    info "Fetching notarization log (${submission_id})"
    xcrun notarytool log "${submission_id}" \
      --keychain-profile "${NOTARY_PROFILE}" \
      "${log_json}" >/dev/null 2>&1 || true
  fi

  if (( submit_status != 0 )); then
    die "Notarization failed. See ${result_json}${submission_id:+ and ${log_json}}."
  fi
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --identity)
      [[ $# -ge 2 ]] || die "--identity requires a value"
      IDENTITY="$2"
      shift 2
      ;;
    --notary-profile)
      [[ $# -ge 2 ]] || die "--notary-profile requires a value"
      NOTARY_PROFILE="$2"
      shift 2
      ;;
    --build-dir)
      [[ $# -ge 2 ]] || die "--build-dir requires a value"
      BUILD_DIR="$2"
      shift 2
      ;;
    --staging-dir)
      [[ $# -ge 2 ]] || die "--staging-dir requires a value"
      STAGING_DIR="$2"
      shift 2
      ;;
    --output-dir)
      [[ $# -ge 2 ]] || die "--output-dir requires a value"
      OUTPUT_DIR="$2"
      shift 2
      ;;
    --artifact-name)
      [[ $# -ge 2 ]] || die "--artifact-name requires a value"
      ARTIFACT_BASE="$2"
      shift 2
      ;;
    --skip-build)
      SKIP_BUILD=1
      shift
      ;;
    --skip-notarize)
      SKIP_NOTARIZE=1
      shift
      ;;
    -h|--help)
      usage
      exit 0
      ;;
    *)
      die "Unknown option: $1"
      ;;
  esac
done

require_command cmake
require_command codesign
require_command security
require_command ditto
require_command file
require_command hdiutil
require_command xcrun

if (( SKIP_NOTARIZE == 0 )); then
  xcrun -f notarytool >/dev/null 2>&1 || die "xcrun notarytool is unavailable in this Xcode installation."
  xcrun -f stapler >/dev/null 2>&1 || die "xcrun stapler is unavailable in this Xcode installation."
fi

if [[ -z "${IDENTITY}" ]]; then
  discover_default_identity
fi

assert_identity_exists

if (( SKIP_NOTARIZE == 0 )) && [[ "${IDENTITY}" != Developer\ ID\ Application:* ]]; then
  die "Notarization requires a Developer ID Application certificate. Current identity: ${IDENTITY}"
fi

if [[ -z "${ARTIFACT_BASE}" ]]; then
  ARTIFACT_BASE="${APP_NAME}-$(git_short_sha)-macos-${ARCH_LABEL}"
fi

APP_PATH="${STAGING_DIR}/${APP_NAME}.app"
TMP_DIR="$(mktemp -d "${TMPDIR:-/tmp}/reanimata-release.XXXXXX")"
trap 'rm -rf "${TMP_DIR}"' EXIT

APP_RESULT_JSON="${OUTPUT_DIR}/${ARTIFACT_BASE}-app-notary-result.json"
APP_LOG_JSON="${OUTPUT_DIR}/${ARTIFACT_BASE}-app-notary-log.json"
DMG_RESULT_JSON="${OUTPUT_DIR}/${ARTIFACT_BASE}-dmg-notary-result.json"
DMG_LOG_JSON="${OUTPUT_DIR}/${ARTIFACT_BASE}-dmg-notary-log.json"
FINAL_SUFFIX="signed"
if (( SKIP_NOTARIZE == 0 )); then
  FINAL_SUFFIX="notarized"
fi
FINAL_DMG="${OUTPUT_DIR}/${ARTIFACT_BASE}-${FINAL_SUFFIX}.dmg"
SUBMISSION_ZIP="${TMP_DIR}/${ARTIFACT_BASE}-submission.zip"

mkdir -p "${OUTPUT_DIR}"
rm -f "${APP_RESULT_JSON}" "${APP_LOG_JSON}" "${DMG_RESULT_JSON}" "${DMG_LOG_JSON}" "${FINAL_DMG}"

if (( SKIP_BUILD == 0 )); then
  info "Configuring Xcode build directory"
  cmake -S "${ROOT_DIR}" -B "${BUILD_DIR}" -G Xcode

  info "Building ${CONFIG}"
  cmake --build "${BUILD_DIR}" --config "${CONFIG}" --parallel
fi

info "Packaging app bundle"
rm -rf "${STAGING_DIR}"
cmake --install "${BUILD_DIR}" --config "${CONFIG}" --prefix "${STAGING_DIR}"
[[ -d "${APP_PATH}" ]] || die "Packaged app not found at ${APP_PATH}"

sign_packaged_app "${APP_PATH}"

if (( SKIP_NOTARIZE == 0 )); then
  create_zip "${APP_PATH}" "${SUBMISSION_ZIP}"
  notarize_artifact "${SUBMISSION_ZIP}" "${APP_RESULT_JSON}" "${APP_LOG_JSON}"

  info "Stapling notarization ticket"
  xcrun stapler staple -v "${APP_PATH}"
  xcrun stapler validate -v "${APP_PATH}"

  info "Checking Gatekeeper assessment"
  spctl -a -t exec -vv "${APP_PATH}"
fi

info "Creating distributable DMG"
create_dmg "${APP_PATH}" "${FINAL_DMG}"
sign_dmg "${FINAL_DMG}"

if (( SKIP_NOTARIZE == 0 )); then
  notarize_artifact "${FINAL_DMG}" "${DMG_RESULT_JSON}" "${DMG_LOG_JSON}"

  info "Stapling DMG notarization ticket"
  xcrun stapler staple -v "${FINAL_DMG}"
  xcrun stapler validate -v "${FINAL_DMG}"

  info "Checking DMG Gatekeeper assessment"
  spctl -a -t open --context context:primary-signature -vv "${FINAL_DMG}"
fi

info "Done"
echo "App bundle: ${APP_PATH}"
echo "DMG archive: ${FINAL_DMG}"
if (( SKIP_NOTARIZE == 0 )); then
  echo "App notary result: ${APP_RESULT_JSON}"
  echo "App notary log: ${APP_LOG_JSON}"
  echo "DMG notary result: ${DMG_RESULT_JSON}"
  echo "DMG notary log: ${DMG_LOG_JSON}"
fi
