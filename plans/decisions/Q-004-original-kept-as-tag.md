# Q-004 — The original implementation is kept only as a git tag

**Decision.** P1-S0 creates the local tag `mdp-original` on the last commit that
changes code (`6e0204d`, "clang format") and a script to build it into
`build/original/` (git-ignored). Baselines in P4 use that build. No
compatibility shims or old spellings in the new code.

**Why.** R-11 (`CLAUDE.md`): no backward compatibility until the owner asks; R-1 needs an
"original" comparison point. The owner pushes the tag.
