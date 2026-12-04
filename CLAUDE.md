@AGENTS.md

## Claude-specific notes

- The Bash tool runs **zsh**: unquoted `$VAR` lists don't word-split, `--include=*.c` globs fail unless
  quoted, and long heredoc-heavy one-liners can hit parse errors. Put multi-step shell work in a
  bash script under the scratchpad and run it with `bash`.
- `grep` here may be aliased to `ugrep`; use `/usr/bin/grep` when regex behavior matters.
- Long builds (`scripts/build.sh`, syncs) go in background Bash tasks; you are notified on exit.
- Before ending a work session: commit in the working trees, run `scripts/export-patches.sh`, commit
  here, and push (`origin` = GitHub, private).
