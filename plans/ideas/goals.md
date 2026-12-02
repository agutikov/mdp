# MDP protocol goals (owner, 2026-12-03)

Kept verbatim, as written by the owner in session. Analysis and planned work:
[../protocol-goals.md](../protocol-goals.md). Cleaned-up wording for readers:
the root `README.md`, section "Goals".

```
MDP protocol goals, prioritized

1. Maximal througput with independent parallell small messages delivery. Reliable.
    Example application - random 4k network disk io.

2. Network degradation tolerance, lost packets means decreased throughput, not stopped communication.
    Retry only lost packets. Let received packets be delivered.

3. Acceptable bytes/s throughput.
    Not main goal, TCP can do better in ideal conditions.

4. Acceptable max message size. For applications use cases.
    4MiB for home/office networks (MTU 1500), 64-256MiB for server networks (MTU 9000)

5. Application send/receive ready-to-use messages, not byte streams.

6. Expected application - clusters: software defined storage, databases, distributed data-intensive applications.
```

The owner's answer to the analysis, same session:

> In general - plan all proposed changes and additions. "delivered confirmations become optional" - I don't understand, explain in more detatils; Yes, 4 KiB request/response become the primary workload; Can write goals with analysis into root readme
