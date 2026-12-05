#!/usr/bin/env bash
# git_update.sh — shortcut for add + commit + push
#
# Usage:
#   ./git_update.sh <path1> [path2 ...] -- <commit_message> <remote_url> <branch>
#
# Example:
#   ./git_update.sh . src/ -- "fix bug" git@github.com:user/repo.git main
#
# Arguments:
#   paths           one or more paths (files or directories) to stage
#   commit_message  a single commit message (quote it if it has spaces)
#   remote_url      the remote URL to push to
#   branch          the branch name to push

set -e  # abort on first error

# ---------- parse arguments ----------
# The "--" separator splits paths (before it) from the fixed three
# arguments (after it). This lets us accept any number of paths while
# keeping exactly one message, one URL, and one branch.

ARGS=("$@")
SEP=-1

# find the position of the "--" separator
for i in "${!ARGS[@]}"; do
    if [ "${ARGS[$i]}" = "--" ]; then
        SEP=$i
        break
    fi
done

if [ "$SEP" -eq -1 ]; then
    echo "Error: missing '--' separator." >&2
    echo "Usage: $0 <path1> [path2 ...] -- <commit_message> <remote_url> <branch>" >&2
    exit 1
fi

# split into paths (before --) and fixed args (after --)
PATHS=("${ARGS[@]:0:$SEP}")
REST=("${ARGS[@]:$((SEP + 1))}")

if [ "${#PATHS[@]}" -lt 1 ]; then
    echo "Error: at least one path is required before '--'." >&2
    exit 1
fi

if [ "${#REST[@]}" -ne 3 ]; then
    echo "Error: exactly three arguments must follow '--': message, url, branch." >&2
    echo "Usage: $0 <path1> [path2 ...] -- <commit_message> <remote_url> <branch>" >&2
    exit 1
fi

MSG="${REST[0]}"
URL="${REST[1]}"
BRANCH="${REST[2]}"

# ---------- sanity check ----------
# make sure we are inside a git working tree before doing anything
if ! git rev-parse --is-inside-work-tree >/dev/null 2>&1; then
    echo "Error: current directory is not a git repository." >&2
    exit 1
fi

# ---------- stage ----------
echo "» staging: ${PATHS[*]}"
git add -- "${PATHS[@]}"

# ---------- commit ----------
# skip the commit gracefully if there is nothing staged
if git diff --cached --quiet; then
    echo "» nothing to commit, skipping commit step."
else
    echo "» committing: $MSG"
    git commit -m "$MSG"
fi

# ---------- push ----------
echo "» pushing to $URL (branch: $BRANCH)"
git push "$URL" "$BRANCH"

echo "✓ done."

# git add paths
# git commit -m 'str'
# git push url branch