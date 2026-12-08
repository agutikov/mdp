# Architecture of the implementation

How one `mdp::context` is built: its engine thread, the queues and maps between them, the locks, and the way a
datagram and a message travel. For the implementation reader; what the protocol does is in
[../protocol.md](../protocol.md), what a caller sees is in [../api.md](../api.md).

| Page | Picture | Answers |
| --- | --- | --- |
| [threads.md](threads.md) | [threads.svg](threads.svg), [locks.svg](locks.svg) | Which threads exist, what the engine loop does and waits on, what it shares with the application, which mutex guards what and in which order they nest |
| [datapath.md](datapath.md) | [datapath.svg](datapath.svg) | Where a datagram goes from the socket to the application and back, and every copy of the payload on the way |
| [state.md](state.md) | [state.svg](state.svg), [instance.svg](instance.svg) | What is kept per peer (windows, deadline sets, counters) and per context (queues, slot arrays, timing storage), and who moves it |
| [sequence.md](sequence.md) | [sequence.svg](sequence.svg) | One message from application A to application B with its two confirmations, as calls and hand-overs between the application and the engine |
| [inventory.md](inventory.md) | | The checklist: every thread, loop, socket, queue, map, mutex and condition variable of `src/mdp/` and the picture that shows it (*generated*) |

The pictures are Graphviz `dot` files (the sequence is a PlantUML file) with the rendering next to each source; a
rendering carries the SHA-256 of its source. `tools/gen_diagrams.py` renders them and `tools/gen_diagrams.py --check`
fails when a rendering is stale, when a name in a page's "Where in the code" list no longer exists, and when
`src/mdp/` declares a thread, mutex, condition variable, socket, queue or map that the inventory does not list.
The inventory source is `tools/architecture_inventory.txt`.

What the pictures leave out: the wire format (`src/mdp/wire.h`, [../protocol.md](../protocol.md)), the statistics
counters ([../statistics.md](../statistics.md)) and the configuration keys ([../config-keys.md](../config-keys.md)).
