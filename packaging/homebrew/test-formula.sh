#!/usr/bin/env bash
#
# Build, install, test and audit the beebium-server Homebrew formula against the
# current working tree (not a published release). Used both for local validation
# and by the macOS packaging CI, so the two run identical steps.
#
# It packages the working tree into a GitHub-style source tarball, pins a
# throwaway copy of the canonical formula at that tarball, installs it into a
# local tap with --build-from-source, then runs `brew test` and
# `brew audit --strict`, and finally runs every server through the throwaway
# keg's own bin/ symlinks (never whatever `beebium-model-b` resolves to on PATH).
#
# The throwaway formula uses the real `beebium-server` token and is uninstalled
# on exit, so the script refuses to run when a beebium-server keg is already
# installed from any tap. Set BEEBIUM_FORMULA_TEST_REPLACE=1 to have it
# uninstall the existing keg(s) first instead.
#
# With --audit-only it stops after `brew audit --strict`: no install, no test,
# no keg checks, so it takes a minute rather than a from-source build, and runs
# whatever is installed. CI runs it on every push so that an audit failure
# shows on master, not first at a tag's release run.
#
# Usage: packaging/homebrew/test-formula.sh [--audit-only]
set -euo pipefail

audit_only=0
case "${1:-}" in
  "") ;;
  --audit-only) audit_only=1 ;;
  *) echo "usage: $0 [--audit-only]" >&2; exit 2 ;;
esac

here_dirpath="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo_dirpath="$(cd "${here_dirpath}/../.." && pwd)"
formula_filepath="${here_dirpath}/beebium-server.rb"

version="$(grep -E '^current_version' "${repo_dirpath}/.bumpversion.toml" \
  | head -1 | sed -E 's/.*"([^"]+)".*/\1/')"
echo "Validating beebium-server formula for version ${version}"

# Refuse to replace an existing install unless explicitly asked. An audit
# installs nothing, so it leaves any install alone.
if [ "${audit_only}" = "0" ] \
   && existing="$(brew list --formula --versions beebium-server 2>/dev/null)" \
   && [ -n "${existing}" ]; then
  if [ "${BEEBIUM_FORMULA_TEST_REPLACE:-}" != "1" ]; then
    echo "beebium-server is already installed (${existing}):" >&2
    for keg_dirpath in "$(brew --cellar beebium-server)"/*; do
      echo "  ${keg_dirpath}" >&2
    done
    echo "This script installs and then uninstalls the beebium-server formula," >&2
    echo "which would remove that install. Uninstall it yourself, or rerun with" >&2
    echo "BEEBIUM_FORMULA_TEST_REPLACE=1 to let this script replace it." >&2
    exit 1
  fi
  echo "BEEBIUM_FORMULA_TEST_REPLACE=1: uninstalling beebium-server (${existing})"
  brew uninstall --force beebium-server
fi

work_dirpath="$(mktemp -d -t beebium-formula.XXXXXX)"
trap 'rm -rf "${work_dirpath}"' EXIT

# GitHub-style source tarball of the working tree (tracked files, including any
# uncommitted edits via `git stash create`), rooted at beebium-<version>/.
tree_ish="$(cd "${repo_dirpath}" && git stash create || true)"
tree_ish="${tree_ish:-HEAD}"
tarball_filepath="${work_dirpath}/beebium-${version}.tar.gz"
git -C "${repo_dirpath}" archive --format=tar.gz \
  --prefix="beebium-${version}/" -o "${tarball_filepath}" "${tree_ish}"
sha256="$(shasum -a 256 "${tarball_filepath}" | awk '{print $1}')"

# Pin a throwaway formula at the local tarball.
tap_repo_dirpath="$(brew --repository)/Library/Taps/beebium/homebrew-formula-test"
mkdir -p "${tap_repo_dirpath}/Formula"
sed \
  -e "s|^  url .*|  url \"file://${tarball_filepath}\"|" \
  -e "s|^  sha256 .*|  sha256 \"${sha256}\"|" \
  "${formula_filepath}" > "${tap_repo_dirpath}/Formula/beebium-server.rb"

# Since 2026-10-27 Homebrew refuses to load a formula from an untrusted
# non-official tap, so trust the throwaway tap before anything loads from it
# (guarded: older Homebrew has no `brew trust`). The entry lives in the user's
# ~/.homebrew/trust.json, not in the tap, so cleanup removes it again.
if brew trust --help >/dev/null 2>&1; then
  brew trust beebium/formula-test
fi

installed_by_script=0
cleanup() {
  if [ "${installed_by_script}" = "1" ]; then
    brew uninstall --force beebium-server >/dev/null 2>&1 || true
  fi
  brew untrust --tap beebium/formula-test >/dev/null 2>&1 || true
  brew untap beebium/formula-test >/dev/null 2>&1 || true
  rm -rf "${work_dirpath}"
}
trap cleanup EXIT

# CI runner images ship a stale Homebrew formula index. Without this, `brew
# install` pours dependency bottles from the stale index, then `brew test`'s
# developer-mode JSON-API refresh decides those just-installed deps are no longer
# the "latest" and aborts with "missing test dependencies: protobuf grpc". Align
# the index up front so install and test agree. Skipped locally (a dev Mac's
# index is already current, and `brew update` there is slow and noisy).
if [ "${CI:-}" = "true" ]; then
  echo "::group::brew update"
  brew update
  echo "::endgroup::"

  # The macOS arm64 runner image leaves <prefix>/bin/openssl pointing into
  # openssl@1.1 without Homebrew holding a linked-keg record for it, so
  # `brew unlink openssl@1.1` is a no-op ("0 symlinks removed"). When the
  # formula install then upgrades its openssl@3 dependency, brew cannot link
  # it over that orphaned symlink and exits 1 even though beebium-server
  # itself installs. So bring openssl@3 up to date and link it first, with
  # --overwrite scoped to that one formula; the dry run logs exactly which
  # files are replaced. beebium-server's own install below stays WITHOUT
  # --overwrite: a link conflict of its own files is what the bin-symlink
  # checks exist to catch. CI only: a developer's Homebrew is never modified.
  # An audit installs nothing, so it needs none of this.
  openssl_linkpath="$(brew --prefix)/bin/openssl"
  if [ "${audit_only}" = "0" ] && [ -L "${openssl_linkpath}" ] \
     && [[ "$(readlink "${openssl_linkpath}")" == *openssl@1.1* ]]; then
    echo "::group::link openssl@3 over the orphaned openssl@1.1 symlink"
    echo "${openssl_linkpath} -> $(readlink "${openssl_linkpath}")"
    brew link --overwrite --dry-run openssl@3 || true
    if ! brew list --formula openssl@3 >/dev/null 2>&1 \
       || brew outdated --formula --quiet | grep -qx 'openssl@3'; then
      # A failure here that is only the link step is settled by the link
      # below, which itself fails if no openssl@3 keg was installed.
      brew install --overwrite openssl@3 \
        || echo "brew install openssl@3 reported a failure; linking it explicitly"
    fi
    # The image is inconsistent the other way too: Homebrew may already
    # record openssl@3 as linked, which makes `brew link` a no-op ("Already
    # linked"). Unlinking first resets that record so the link really runs.
    brew unlink openssl@3 || true
    brew link --overwrite openssl@3
    if [[ "$(readlink "${openssl_linkpath}")" == *openssl@1.1* ]]; then
      # Last resort: remove the orphaned openssl@1.1 symlinks that stand where
      # openssl@3 links -- each prefix path the openssl@3 keg links, or a
      # directory above it, that is a symlink into openssl@1.1 -- then link
      # again. Nothing else in the prefix is touched.
      echo "bin/openssl still points into openssl@1.1; removing the conflicting symlinks"
      brew_prefix_dirpath="$(brew --prefix)"
      keg_dirpath="$(cd "$(brew --prefix openssl@3)" && pwd -P)"
      while IFS= read -r relpath; do
        candidate_relpath="${relpath}"
        while [ "${candidate_relpath}" != "." ]; do
          candidate_path="${brew_prefix_dirpath}/${candidate_relpath}"
          if [ -L "${candidate_path}" ] \
             && [[ "$(readlink "${candidate_path}")" == *openssl@1.1* ]]; then
            echo "  removing ${candidate_path} -> $(readlink "${candidate_path}")"
            rm "${candidate_path}"
          fi
          candidate_relpath="$(dirname "${candidate_relpath}")"
        done
      done < <(cd "${keg_dirpath}" \
               && find bin sbin include lib share etc \( -type f -o -type l \) 2>/dev/null)
      brew unlink openssl@3 || true
      brew link --overwrite openssl@3
    fi
    if [[ "$(readlink "${openssl_linkpath}")" == *openssl@1.1* ]]; then
      echo "${openssl_linkpath} still points into openssl@1.1 after linking openssl@3" >&2
      exit 1
    fi
    echo "${openssl_linkpath} -> $(readlink "${openssl_linkpath}")"
    echo "::endgroup::"
  fi
fi

if [ "${audit_only}" = "1" ]; then
  echo "::group::brew audit --strict"
  brew audit --strict beebium/formula-test/beebium-server
  echo "::endgroup::"
  echo "Formula audit PASSED."
  exit 0
fi

echo "::group::brew install --build-from-source"
installed_by_script=1
brew install --build-from-source beebium/formula-test/beebium-server
echo "::endgroup::"

echo "::group::brew test"
brew test beebium/formula-test/beebium-server
echo "::endgroup::"

echo "::group::brew audit --strict"
brew audit --strict beebium/formula-test/beebium-server
echo "::endgroup::"

# Every server variant must be exposed through the keg's bin symlinks (what
# brew links onto PATH), and discovery must resolve plugins out of the
# installed libexec tree. The checks call the keg's own bin/ paths so they
# test this install, not whatever `beebium-model-b` resolves to on PATH.
echo "::group::bin symlink + discovery check"
keg_bin_dirpath="$(brew --prefix beebium/formula-test/beebium-server)/bin"

# Every plugin's library must sit beside its manifest in the installed tree;
# list-extensions reads only the manifests, so it cannot catch one that is not.
bash "${repo_dirpath}/scripts/check-extension-libraries.sh" \
    "$(brew --prefix beebium/formula-test/beebium-server)/libexec"
server_count=0
for server_filepath in "${keg_bin_dirpath}"/beebium-model-* "${keg_bin_dirpath}"/beebium-master-*; do
  [ -L "${server_filepath}" ] || {
    echo "NOT A SYMLINK: ${server_filepath}" >&2
    exit 1
  }
  server_ext_out="$("${server_filepath}" list-extensions)"
  echo "${server_ext_out}" | grep -q "/libexec/bin/extensions" || {
    echo "PLUGINS NOT RESOLVED from the keg: ${server_filepath}" >&2
    exit 1
  }
  echo "  $(basename "${server_filepath}"): extensions resolved from the keg"
  server_count=$((server_count + 1))
done
[ "${server_count}" -gt 0 ] || {
  echo "NO beebium-model-* or beebium-master-* symlinks in ${keg_bin_dirpath}" >&2
  exit 1
}
echo "${server_count} servers exposed in ${keg_bin_dirpath}"

ext_out="$("${keg_bin_dirpath}/beebium-model-b" list-extensions)"
for cli in host-serial aun scsi-hdd ip232-serial rfc2217-client-serial \
           rfc2217-server-serial rpc-serial loopback-serial piconet \
           acorn-scsi acorn-rtc amx-mouse marconi-rb2-trackerball file-printer job-file-printer tcp-printer \
           host-parallel-printer hybrid-music-5000; do
  echo "${ext_out}" | grep -q "^${cli}	" || {
    echo "MISSING extension: ${cli}" >&2
    exit 1
  }
done
echo "all expected extensions discovered"

# ROMs and presets are found relative to the binary's real
# location too; both checks fail if the symlink is not resolved first.
# TSV rows start with the preset id and a tab.
preset_out="$("${keg_bin_dirpath}/beebium-model-b" --format tsv list-presets)"
for preset in model-b model-b-disc; do
  printf '%s\n' "${preset_out}" | grep -q "^${preset}$(printf '\t')" || {
    echo "MISSING preset: ${preset}" >&2
    exit 1
  }
done
echo "built-in presets discovered"

# Blank disc templates are found the same way, from share/beebium/blank-discs.
blank_disc_out="$("${keg_bin_dirpath}/beebium-model-b" --format tsv list-blank-discs)"
printf '%s\n' "${blank_disc_out}" | grep -q "^Acorn DFS 80T SS 200K$(printf '\t')" || {
  echo "MISSING blank disc template: Acorn DFS 80T SS 200K" >&2
  exit 1
}
echo "blank disc templates discovered"

blank_hard_disc_out="$("${keg_bin_dirpath}/beebium-model-b" --format tsv list-blank-hard-discs)"
printf '%s\n' "${blank_hard_disc_out}" | grep -q "^Acorn ADFS 10 MB$(printf '\t')" || {
  echo "MISSING blank hard disc template: Acorn ADFS 10 MB" >&2
  exit 1
}
echo "blank hard disc templates discovered"

shot_filepath="${work_dirpath}/shot.png"
"${keg_bin_dirpath}/beebium-model-b" capture-screenshot --output "${shot_filepath}" --duration 0.5
[ -s "${shot_filepath}" ] || {
  echo "MISSING screenshot: ROM discovery through the bin symlink failed" >&2
  exit 1
}
echo "ROMs discovered (screenshot captured)"
echo "::endgroup::"

echo "Formula validation PASSED."
