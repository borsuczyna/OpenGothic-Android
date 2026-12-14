#!/usr/bin/env bash
# Aktualizuje repo Gothic (galaz Gothic) oraz submoduly:
#   g3 -> dev
#   Nb -> touch-ui
# a potem uruchamia build w Termux.
set -euo pipefail

REPO_DIR="$HOME/Gothic"
MAIN_BRANCH="Gothic"
G3_BRANCH="dev"
NB_BRANCH="touch-ui"

log()  { printf '\033[1;32m==>\033[0m %s\n' "$*"; }
warn() { printf '\033[1;33m[!]\033[0m %s\n' "$*" >&2; }

# Ustala galaz dla submodulu po nazwie, sciezce lub URL.
branch_for() {
  local name="${1,,}" path="${2,,}" url="${3,,}"
  case "$name|$path|$url" in
    *gothic-3*|g3\|*|*\|g3\|*|*/g3\|*) echo "$G3_BRANCH" ;;
    *opengothic*|nb\|*|*\|nb\|*|*/nb\|*) echo "$NB_BRANCH" ;;
    *) git config -f .gitmodules --get "submodule.$1.branch" 2>/dev/null || true ;;
  esac
}

cd "$REPO_DIR"

# 1. Glowne repo na galezi Gothic
log "Repo glowne -> $MAIN_BRANCH"
git fetch origin
git checkout "$MAIN_BRANCH"
git pull --ff-only origin "$MAIN_BRANCH"

git submodule sync --recursive

# 2. Tylko submoduly najwyzszego poziomu (z .gitmodules) - bez zagniezdzonych sciezek
while read -r key path; do
  name="${key#submodule.}"
  name="${name%.path}"
  url="$(git config -f .gitmodules --get "submodule.$name.url" || true)"
  branch="$(branch_for "$name" "$path" "$url")"

  log "Submodul $name ($path) -> ${branch:-zapisany commit}"
  git submodule update --init -- "$path"

  if [ -n "$branch" ]; then
    if git -C "$path" fetch origin "$branch"; then
      git -C "$path" checkout -B "$branch" "origin/$branch"
      git -C "$path" reset --hard "origin/$branch"
    else
      warn "Brak galezi origin/$branch w $path - zostaje zapisany commit"
    fi
  fi

  # Zagniezdzone submoduly (np. ZenKit) aktualizowane wewnatrz danego submodulu
  git -C "$path" submodule sync --recursive
  git -C "$path" submodule update --init --recursive
done < <(git config -f .gitmodules --get-regexp '^submodule\..*\.path$')

# 3. Build
log "Build"
if [ -f scripts/build-termux.sh ]; then
  : # bash scripts/build-termux.sh
else
  warn "Nie znaleziono scripts/build-termux.sh"
  exit 1
fi
