#!/usr/bin/env bash
#
# Mirror the canonical beebium-gui Scoop manifest (the Windows application)
# into the bucket, pinning it to a published release's two client .zip assets.
#
# Usage:
#   packaging/scoop/sync-gui-bucket.sh <version> [bucket-checkout-dirpath]
#
# It downloads Beebium-<version>-windows-{x64,arm64}.zip for v<version>,
# computes each sha256, and writes the pinned manifest into the bucket's
# bucket/ directory (or to stdout without one). The release must be published:
# a draft's assets 404.
#
# A release without the client's .zips (one cut before the Windows client
# shipped) is a clean no-op, as sync-gui-cask.sh is for one without DMGs, so
# the sync workflow is safe for every release.
set -euo pipefail

here_dirpath="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
manifest_filepath="${here_dirpath}/beebium-gui.json"

version="${1:-}"
bucket_dirpath="${2:-}"
if [[ -z "${version}" ]]; then
  echo "usage: $0 <version> [bucket-checkout-dirpath]" >&2
  exit 2
fi

base_url="https://github.com/rob-smallshire/beebium/releases/download/v${version}"
tmp_dirpath="$(mktemp -d -t beebium-gui.XXXXXX)"
trap 'rm -rf "${tmp_dirpath}"' EXIT

# Only a 404 is an absent asset; any other failure fails the sync.
fetch_sha256() {
  local url="$1" zip_filepath="${tmp_dirpath}/client.zip" status
  status="$(curl -sSL --retry 3 -o "${zip_filepath}" -w '%{http_code}' "${url}")"
  case "${status}" in
    200) shasum -a 256 "${zip_filepath}" | awk '{print $1}' ;;
    404) echo "" ;;
    *) echo "fetching ${url} gave HTTP ${status}" >&2; return 1 ;;
  esac
}

x64_url="${base_url}/Beebium-${version}-windows-x64.zip"
arm64_url="${base_url}/Beebium-${version}-windows-arm64.zip"
x64_sha256="$(fetch_sha256 "${x64_url}")"
arm64_sha256="$(fetch_sha256 "${arm64_url}")"
if [[ -z "${x64_sha256}" && -z "${arm64_sha256}" ]]; then
  echo "v${version} has no Windows client .zips; nothing to sync" >&2
  exit 0
fi
if [[ -z "${x64_sha256}" || -z "${arm64_sha256}" ]]; then
  echo "v${version} has a Windows client .zip for one architecture only" >&2
  exit 1
fi
echo "x64 sha256 = ${x64_sha256}, arm64 sha256 = ${arm64_sha256}" >&2

# The autoupdate block keeps its literal $version template, as Scoop expands it.
pinned="$(
  jq --arg v "${version}" \
     --arg x64_url "${x64_url}" --arg x64_hash "${x64_sha256}" \
     --arg arm64_url "${arm64_url}" --arg arm64_hash "${arm64_sha256}" '
    .version = $v
    | .architecture["64bit"] = {url: $x64_url, hash: $x64_hash}
    | .architecture["arm64"] = {url: $arm64_url, hash: $arm64_hash}
  ' "${manifest_filepath}"
)"

if [[ -z "${bucket_dirpath}" ]]; then
  echo "${pinned}"
  exit 0
fi
mkdir -p "${bucket_dirpath}/bucket"
dest_filepath="${bucket_dirpath}/bucket/beebium-gui.json"
echo "${pinned}" > "${dest_filepath}"
echo "Wrote ${dest_filepath}"
