# Q-015 — Diagrams are Graphviz `dot` sources (PlantUML only for sequences)

**Decision.** Structure and architecture diagrams (threads, loops, queues, maps, sockets, state) are written as
Graphviz `dot` files and rendered to SVG; a sequence of packets between peers, where one is needed, is a PlantUML
file rendered to SVG. Source and rendering sit side by side, and the rendering carries the SHA-256 of its source
(an XML comment in the SVG); a generator `--check` fails when a rendering's stamp is not the hash of its
source, and re-renders and compares only when the installed tool version is the one named in the stamp (layout
differs between versions). Formulas stay TeX; no inline diagram blocks and no ASCII art (CLAUDE.md).

**Chosen by the agent at the owner's request** (R-26: "select the suitable tool"); the owner may revise.

**Why** (tried on this host: `dot` 16.1.1 and `plantuml` 1.2026.8 render; `mmdc` and `d2` are not installed):

| Tool | For | Against |
| --- | --- | --- |
| Graphviz `dot` | Automatic layout, clusters for threads and processes, record nodes for queues and maps, edges between named ports, plain-text source that diffs, one small dependency, deterministic per version | Sequence diagrams are not its form; fine placement needs hints |
| PlantUML | Sequence diagrams of packet exchanges, component diagrams; installed | Needs a JVM; component layout of dense thread/queue pictures is hard to steer |
| Mermaid | Renders in Markdown viewers | Needs node and a browser to render to a file here (not installed); the layout cannot be steered; the rendering in a viewer is not a stamped file |
| HTML + CSS | Total control | Hand layout, no source/rendering split, a change of one box moves many; not diffable as a picture |

**Applies to.** `docs/` (diagrams of the current state, implementation perspective) and the plans (proposed
architectures). A diagram of a proposal never goes into `docs/` (docs state the current state).
