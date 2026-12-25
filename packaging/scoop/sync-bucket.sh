#!/usr/bin/env bash
#
# Mirror the canonical beebium-server Scoop manifest into the bucket, pinning it
# to a published release's Windows .zip assets.
#
# Usage:
#   packaging/scoop/sync-bucket.sh <version> [bucket-checkout-dirpath]
#
# Example:
#   packaging/scoop/sync-bucket.sh 0.1.0 ~/Code/scoop-beebium
#
# It downloads the released .zips for v<version>, computes their sha256s, writes the
# manifest with the real url + hash into the bucket's bucket/ directory, and
# leaves it staged for the maintainer to commit and push.
#
# NOTE: unlike the Homebrew tap (which builds from the source archive, available
# for any tag), the Scoop manifest points at the .zip RELEASE ASSET, so the
# GitHub Release for v<version> must be PUBLISHED first -- otherwise the download
# URL 404s.
set -euo pipefail

here_dirpath="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
manifest_filepath="${here_dirpath}/beebium-server.json"

version="${1:-}"
bucket_dirpath="${2:-}"
if [[ -z "${version}" ]]; then
  echo "usage: $0 <version> [bucket-checkout-dirpath]" >&2
  exit 2
fi

base_url="https://github.com/rob-smallshire/beebium/releases/download/v${version}"
tmp_dirpath="$(mktemp -d -t beebium-server.XXXXXX)"
trap 'rm -rf "${tmp_dirpath}"' EXIT

# Only a 404 is an absent asset; any other failure fails the sync.
fetch_sha256() {
  local url="$1" zip_filepath="${tmp_dirpath}/server.zip" status
  status="$(curl -sSL --retry 3 -o "${zip_filepath}" -w '%{http_code}' "${url}")"
  case "${status}" in
    200) shasum -a 256 "${zip_filepath}" | awk '{print $1}' ;;
    404) echo "" ;;
    *) echo "fetching ${url} gave HTTP ${status}" >&2; return 1 ;;
  esac
}

x64_url="${base_url}/beebium-server-${version}-windows-x64.zip"
arm64_url="${base_url}/beebium-server-${version}-windows-arm64.zip"
x64_sha256="$(fetch_sha256 "${x64_url}")"
arm64_sha256="$(fetch_sha256 "${arm64_url}")"
if [[ -z "${x64_sha256}" ]]; then
  echo "v${version} has no Windows x64 server .zip" >&2
  exit 1
fi
echo "x64 sha256 = ${x64_sha256}, arm64 sha256 = ${arm64_sha256:-none}" >&2

# Releases up to v0.28.1 have no arm64 .zip: Scoop then installs the x64 one on
# Arm64, provided the manifest does not name the other. The autoupdate block
# keeps its literal $version template, as Scoop expands it.
pinned="$(
  jq --arg v "${version}" \
     --arg x64_url "${x64_url}" --arg x64_hash "${x64_sha256}" \
     --arg arm64_url "${arm64_url}" --arg arm64_hash "${arm64_sha256}" '
    .version = $v
    | .architecture["64bit"] = {url: $x64_url, hash: $x64_hash}
    | if $arm64_hash == "" then del(.architecture.arm64, .autoupdate.architecture.arm64)
      else .architecture.arm64 = {url: $arm64_url, hash: $arm64_hash} end
  ' "${manifest_filepath}"
)"

if [[ -z "${bucket_dirpath}" ]]; then
  echo "----- pinned manifest (no bucket dir given; printing to stdout) -----"
  echo "${pinned}"
  exit 0
fi

dest_dirpath="${bucket_dirpath}/bucket"
mkdir -p "${dest_dirpath}"
dest_filepath="${dest_dirpath}/beebium-server.json"
echo "${pinned}" > "${dest_filepath}"
echo "Wrote ${dest_filepath}"
echo "Review, then commit and push the bucket manually."
