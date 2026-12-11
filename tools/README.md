# Tools

Generators of the generated pages and checks of the sources and pages. `meson test` runs each of the scripts with
`--check` (see [../tests/meson.build](../tests/meson.build)); without it a generator rewrites its page.

| File | What it is |
| --- | --- |
| `gen_config_docs.py` | writes `docs/config-keys.md` from `MDP_CONFIG_KEYS` in `include/mdp/config.h` |
| `gen_stats_schema.py` | writes `docs/stats-schema.json` from the field lists in `include/mdp/stats.h` |
| `gen_diagrams.py` | renders the `dot` and PlantUML sources under `docs/` to stamped SVG, writes `docs/architecture/inventory.md`, and checks the architecture pages against the sources |
| `architecture_inventory.txt` | the threads, loops, queues, maps and locks of `src/mdp/` and the picture that shows each; read by `gen_diagrams.py` |
| `check_options_page.py` | fails when the table of `docs/options.md` does not match the configuration keys and build options |
| `check_payload_copies.py` | fails when `src/mdp/` copies payload bytes other than through `copy_payload()`, which counts them |
