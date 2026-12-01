# **MDP — Message Delivery Protocol**

## **1. Концепция проекта**

MDP — самостоятельный высокопроизводительный транспортный протокол доставки сообщений поверх UDP, ориентированный на коммуникацию между компонентами распределенных систем.

В отличие от TCP, фундаментальной единицей передачи является отдельное сообщение, а не непрерывный поток байтов. Каждое сообщение имеет независимый жизненный цикл, состояние доставки, механизм подтверждения и таймаут.

Проект должен быть независим от Ceph, Seastar и конкретного механизма сетевого I/O. Интеграция с Ceph рассматривается как один из вариантов практического применения и валидации протокола, но не как его основная цель.

## **2. Цели проекта (Goals)**

| ID  | Цель                           | Описание                                                                                 |
| --- | ------------------------------ | ---------------------------------------------------------------------------------------- |
| G1  | Message-oriented transport     | Сообщение как фундаментальная единица транспорта                                         |
| G2  | Reliable delivery              | Надежная доставка поверх ненадежного пакетного транспорта                                |
| G3  | Independent message lifecycle  | Независимое управление состоянием каждого сообщения                                      |
| G4  | Explicit delivery semantics    | Разделение получения пакетов, доставки сообщений и подтверждения доставки                |
| G5  | Low latency                    | Минимизация latency, включая tail latency                                                |
| G6  | High throughput                | Максимизация PPS, messages/sec и bandwidth                                               |
| G7  | CPU efficiency                 | Минимизация CPU cycles на пакет и сообщение                                              |
| G8  | Zero-copy architecture         | Минимизация копирования и аллокаций на всем datapath                                     |
| G9  | Multicore scalability          | Масштабирование по CPU cores без глобальной синхронизации                                |
| G10 | Transport backend independence | Независимость протокола от реализации сетевого I/O                                       |
| G11 | Bounded resource consumption   | Контролируемое потребление памяти и CPU                                                  |
| G12 | Experimental platform          | Платформа для исследования современных транспортных алгоритмов и networking technologies |

## **3. Архитектурные принципы**

- **Message-oriented:** сохранение границ сообщений.
- **Peer-to-peer:** симметричная модель коммуникации.
- **Unordered by default:** отсутствие обязательной глобальной последовательности доставки.
- **Independent reliability:** потеря одного сообщения не блокирует доставку остальных.
- **Batch-oriented:** пакетная обработка на всех уровнях datapath.
- **Asynchronous:** отсутствие обязательного блокирующего ожидания.
- **Shared-nothing:** локализация состояния и ресурсов по execution shards.
- **Zero-copy first:** передача владения буферами вместо копирования содержимого.
- **Explicit resource ownership:** определенный жизненный цикл каждого буфера, сообщения и подтверждения.
- **Policy-based:** конфигурируемые reliability, ordering, priority и timeout semantics.
- **Mechanism separation:** отделение логики протокола от execution model и network I/O.

## **4. Архитектура проекта**

**Application API**

Messages · Peers · Events · Completions

MDP Protocol Engine

Peer management

Message lifecycle

Fragmentation / reassembly

ACK / ACK-of-ACK

Retransmission

Deduplication

Flow control

Congestion control

Ordering

Message scheduling

**Buffer & Resource Management**

Memory pools · Refcounting · Ownership · Buffer chains

**Batch-oriented Network I/O Interface**

POSIX mmsg

io_uring

AF_XDP

DPDK

Seastar

Simulation

Testing & Verification

Benchmarking & Profiling

## **5. Задачи проекта (Work Packages)**

### **WP1. Protocol Design and Specification**

Формализация существующей концепции MDP в виде полноценной спецификации, независимой от реализации.

| ID   | Задача                                                         |
| ---- | -------------------------------------------------------------- |
| 1.1  | Определить transport semantics и delivery guarantees           |
| 1.2  | Спроектировать wire format                                     |
| 1.3  | Определить message ID и packet ID spaces                       |
| 1.4  | Формализовать sender и receiver state machines                 |
| 1.5  | Определить peer/session identity                               |
| 1.6  | Спроектировать session establishment и termination             |
| 1.7  | Определить fragmentation и reassembly                          |
| 1.8  | Формализовать ACK и ACK-of-ACK                                 |
| 1.9  | Определить ordering guarantees                                 |
| 1.10 | Определить cancellation и expiration semantics                 |
| 1.11 | Спроектировать protocol versioning                             |
| 1.12 | Определить MTU discovery и negotiation                         |
| 1.13 | Определить требования к integrity, authentication и encryption |

**Результат:** MDP Protocol Specification v1.

### **WP2. Reliability and Message Lifecycle**

Разработка корректного алгоритма надежной доставки — центральной части MDP.

Концептуальный жизненный цикл сообщения. В реализации sender и receiver должны иметь отдельные state machines.

| ID   | Задача                                     |
| ---- | ------------------------------------------ |
| 2.1  | Reliable single-packet messages            |
| 2.2  | Reliable multi-packet messages             |
| 2.3  | Selective packet retransmission            |
| 2.4  | Adaptive retransmission timeout            |
| 2.5  | Duplicate suppression                      |
| 2.6  | Out-of-order packet processing             |
| 2.7  | Batched acknowledgements                   |
| 2.8  | Bitmap/range-based acknowledgements        |
| 2.9  | Correct cumulative ACK-of-ACK watermark    |
| 2.10 | ACK state garbage collection               |
| 2.11 | Application-level delivery confirmation    |
| 2.12 | Message cancellation and expiration        |
| 2.13 | Peer failure detection                     |
| 2.14 | Session restart and stale packet rejection |
| 2.15 | Optional ordered delivery                  |

**Результат:** корректная реализация протокола при packet loss, duplication, reordering и peer failures.

### **WP3. Flow Control, Congestion Control and Scheduling**

Управление ресурсами отправителя, получателя и сети.

| ID   | Задача                                      |
| ---- | ------------------------------------------- |
| 3.1  | Receiver-side flow control                  |
| 3.2  | Sender-side backpressure                    |
| 3.3  | Per-peer resource limits                    |
| 3.4  | Global resource limits                      |
| 3.5  | Congestion detection                        |
| 3.6  | Adaptive transmission rate                  |
| 3.7  | Packet pacing                               |
| 3.8  | Message prioritization                      |
| 3.9  | Fair scheduling between peers               |
| 3.10 | Fair scheduling between messages            |
| 3.11 | Prioritization of control packets and ACKs  |
| 3.12 | Prevention of retransmission storms         |
| 3.13 | Prevention of resource starvation           |
| 3.14 | Deadline-aware message scheduling           |
| 3.15 | Receiver-driven transmission — experimental |

Последняя задача представляет отдельное исследовательское направление, аналогичное некоторым идеям Homa.

**Результат:** стабильная работа под нагрузкой и при перегрузке сети без неконтролируемого роста очередей.

### **WP4. Memory Management and Zero-Copy Datapath**

Разработка эффективной модели владения памятью.

| ID   | Задача                                        |
| ---- | --------------------------------------------- |
| 4.1  | Reference-counted packet buffers              |
| 4.2  | Scatter/gather buffer sequences               |
| 4.3  | Preallocated memory pools                     |
| 4.4  | Slab-based allocation                         |
| 4.5  | Zero-copy fragmentation                       |
| 4.6  | Zero-copy reassembly                          |
| 4.7  | Zero-copy application delivery                |
| 4.8  | Buffer sharing between multiple transmissions |
| 4.9  | TX buffer lifetime management                 |
| 4.10 | RX buffer ownership transfer                  |
| 4.11 | DMA-compatible memory pools                   |
| 4.12 | NUMA-aware allocation                         |
| 4.13 | Elimination of unnecessary atomic operations  |
| 4.14 | Memory usage accounting                       |

Целевой жизненный цикл буфера

Application buffer

MDP message descriptor

Packet descriptors / iovec

Network I/O backend

Transmission completion

Buffer release / reuse

Передача дескрипторов и владения памятью вместо копирования payload. Фактический kernel/NIC zero-copy зависит от backend.

**Результат:** отсутствие обязательного копирования payload внутри MDP и минимальное количество динамических аллокаций на fast path.

### **WP5. Network I/O Backends**

Реализация взаимозаменяемых механизмов сетевого ввода-вывода.

| Backend            | Задачи                                                |
| ------------------ | ----------------------------------------------------- |
| POSIX baseline     | `sendmsg`, `recvmsg`                                  |
| POSIX batching     | `sendmmsg`, `recvmmsg`                                |
| POSIX optimized    | UDP GSO/GRO, busy polling                             |
| POSIX TX zero-copy | `SO_ZEROCOPY`, `MSG_ZEROCOPY`                         |
| io_uring           | Asynchronous submission/completion                    |
| io_uring optimized | Multishot receive, buffer rings, `SENDMSG_ZC`, SQPOLL |
| AF_XDP             | UMEM, RX/TX rings, selective kernel bypass            |
| DPDK               | Poll mode drivers, burst operations, DMA buffers      |
| Seastar POSIX      | Integration with Seastar reactor                      |
| Seastar Native     | Userspace networking stack                            |
| Simulation         | Virtual network, deterministic execution              |
| In-process         | Измерение overhead самого protocol engine             |

Все backends должны реализовывать согласованную модель:

- Batch submission.
- Batch reception.
- TX completion.
- Buffer allocation и ownership.
- Backpressure.
- Backend capabilities discovery.

**Результат:** возможность экспериментально сравнивать networking technologies без изменения логики протокола.

### **WP6. Execution Model and Multicore Scalability**

| ID   | Задача                                             |
| ---- | -------------------------------------------------- |
| 6.1  | Single-threaded reference implementation           |
| 6.2  | Separate TX/RX threads                             |
| 6.3  | Event-driven execution                             |
| 6.4  | Polling-based execution                            |
| 6.5  | Thread-per-core model                              |
| 6.6  | Peer state sharding                                |
| 6.7  | Per-core memory pools                              |
| 6.8  | Per-core timers and retransmission queues          |
| 6.9  | Lock-free inter-core communication where justified |
| 6.10 | CPU affinity and NUMA locality                     |
| 6.11 | RSS / NIC queue affinity                           |
| 6.12 | Cross-shard message dispatch                       |
| 6.13 | Load balancing between execution shards            |
| 6.14 | Adaptive polling                                   |

**Результат:** масштабирование MDP по CPU cores и NIC queues с минимальной межъядерной синхронизацией.

### **WP7. Public API and Library**

Создание самостоятельной C++ библиотеки, пригодной для интеграции в произвольные приложения.

Основные абстракции:

```
mdp::context
mdp::endpoint
mdp::peer
mdp::message
mdp::buffer
mdp::completion
mdp::configuration
mdp::statistics
```

| ID   | Задача                         |
| ---- | ------------------------------ |
| 7.1  | Single-message send            |
| 7.2  | Batch send                     |
| 7.3  | Multi-peer send                |
| 7.4  | Shared payload multi-peer send |
| 7.5  | Batch receive                  |
| 7.6  | Message state queries          |
| 7.7  | Asynchronous completions       |
| 7.8  | Per-message delivery policies  |
| 7.9  | Peer discovery and management  |
| 7.10 | Runtime configuration          |
| 7.11 | Statistics and diagnostics     |
| 7.12 | Graceful shutdown              |
| 7.13 | Thread-safe API where required |
| 7.14 | C++ documentation and examples |
| 7.15 | Build, packaging and CI        |

**Результат:** standalone MDP library с документированным публичным API.

### **WP8. Correctness, Testing and Formal Verification**

Для транспортного протокола это самостоятельное и критически важное направление.

| Категория                | Задачи                                                        |
| ------------------------ | ------------------------------------------------------------- |
| Unit testing             | Wire format, state machines, ACK processing                   |
| Integration testing      | Коммуникация реальных peers                                   |
| Deterministic simulation | Управляемая виртуальная сеть                                  |
| Property-based testing   | Проверка инвариантов на случайных последовательностях событий |
| Fault injection          | Loss, duplication, corruption, reordering                     |
| Fuzzing                  | Packet parsing, malformed headers                             |
| Stress testing           | Queue saturation, memory exhaustion                           |
| Concurrency testing      | Data races, ownership violations                              |
| Lifecycle testing        | Reconnect, restart, cancellation                              |
| Formal verification      | TLA+, PlusCal или другой model checker                        |
| Compatibility testing    | Разные версии протокола и I/O backends                        |

Основные свойства, подлежащие проверке:

| Свойство         | Значение                                                                            |
| ---------------- | ----------------------------------------------------------------------------------- |
| Safety           | Недопустимое состояние никогда не достигается                                       |
| Liveness         | Передача завершается при заданных предположениях о сети                             |
| Integrity        | Сообщение не доставляется с необнаруженными повреждениями в рамках модели integrity |
| Deduplication    | Сообщение не доставляется повторно в рамках определенной сессии                     |
| Boundedness      | Объем protocol state ограничен                                                      |
| Eventual cleanup | Завершенные передачи освобождают ресурсы                                            |
| No deadlock      | Отсутствие взаимной блокировки protocol state machines                              |
| No starvation    | Сообщения не вытесняются бесконечно при соответствующей scheduling policy           |

Особенно интересно формально исследовать собственно алгоритм ACK-of-ACK и watermark-based garbage collection.

**Результат:** воспроизводимая проверка заявленных гарантий протокола.

### **WP9. Benchmarking and Performance Engineering**

Создание самостоятельного benchmark framework, измеряющего raw networking, overhead MDP и end-to-end application performance.

| Benchmark                 | Назначение                               |
| ------------------------- | ---------------------------------------- |
| Raw packet throughput     | Предел network backend                   |
| Protocol engine benchmark | Overhead MDP без реальной сети           |
| Unidirectional streaming  | Максимальный throughput                  |
| Bidirectional streaming   | Симметричная нагрузка                    |
| Request-response          | RPC latency и operations/sec             |
| Many-to-one               | Fan-in scalability                       |
| One-to-many               | Fan-out scalability                      |
| Many-to-many              | Distributed workloads                    |
| Mixed message sizes       | Конкуренция коротких и длинных сообщений |
| Packet loss benchmark     | Reliability overhead                     |
| Congestion benchmark      | Поведение при перегрузке                 |
| Multicore benchmark       | Масштабирование                          |
| Long-running benchmark    | Стабильность и resource leaks            |

Основные параметры:

| Параметр             | Значения                   |
| -------------------- | -------------------------- |
| Message size         | 64 B — 64 MiB              |
| Packet size          | Minimum packet — jumbo MTU |
| Peers                | 1 — 1 000+                 |
| Outstanding messages | 1 — 100 000+               |
| CPU cores            | 1 — N                      |
| Network bandwidth    | Loopback, 1/10/25/100+ GbE |
| Packet loss          | 0–10%                      |
| Network latency      | Localhost — WAN            |
| Traffic pattern      | Constant, bursty, mixed    |

Основные метрики:

| Категория         | Метрики                                          |
| ----------------- | ------------------------------------------------ |
| Throughput        | PPS, messages/sec, payload GiB/sec               |
| Latency           | p50, p95, p99, p99.9, maximum                    |
| CPU efficiency    | Cycles/packet, cycles/message, messages/sec/core |
| Memory efficiency | Allocations/message, copied bytes/message        |
| Reliability       | Retransmission rate, duplicate rate              |
| Protocol overhead | Header bytes, ACK bytes, control traffic         |
| Resource usage    | Resident memory, outstanding state               |
| Scalability       | Speedup, parallel efficiency                     |
| Stability         | Performance variation, resource growth           |

**Результат:** reproducible benchmark suite и performance regression tracking.

### **WP10. Comparative Research**

Исследование MDP относительно существующих транспортных протоколов и алгоритмов.

| Протокол   | Предмет сравнения                                |
| ---------- | ------------------------------------------------ |
| TCP        | Byte-stream transport, CPU efficiency            |
| Framed TCP | Эквивалентная message-oriented коммуникация      |
| UDP        | Минимальный transport overhead без reliability   |
| SCTP       | Reliable unordered messages                      |
| PR-SCTP    | Partial reliability, cancellation                |
| QUIC       | Modern reliable UDP, ACK management              |
| UDT        | ACK-of-ACK algorithms                            |
| Homa       | Datacenter messaging, receiver-driven scheduling |
| Aeron      | High-throughput messaging                        |
| ENet / KCP | Lightweight reliable UDP                         |
| Ceph msgr2 | Distributed storage messaging                    |
| RDMA       | Hardware-assisted transport                      |

**Результат:** сравнительный технический отчет с объективной оценкой сильных и слабых сторон MDP.

### **WP11. Security and Production Hardening**

| ID    | Задача                                            |
| ----- | ------------------------------------------------- |
| 11.1  | Packet length and format validation               |
| 11.2  | Protocol integrity checks                         |
| 11.3  | Peer authentication                               |
| 11.4  | Session authentication                            |
| 11.5  | Replay protection                                 |
| 11.6  | Optional authenticated encryption                 |
| 11.7  | Spoofed packet rejection                          |
| 11.8  | Resource exhaustion protection                    |
| 11.9  | Connection establishment amplification protection |
| 11.10 | Untrusted peer isolation                          |
| 11.11 | Operational monitoring                            |
| 11.12 | Protocol interoperability                         |

Security должна учитываться уже при проектировании wire format, даже если полноценная реализация появится позднее.

## **6. Основные исследовательские гипотезы**

Именно эта часть отличает MDP как исследовательский проект от очередной реализации reliable UDP.

| ID  | Гипотеза                                                                                                                            |
| --- | ----------------------------------------------------------------------------------------------------------------------------------- |
| H1  | Независимый message-oriented transport эффективнее byte-stream transport для определенных классов distributed workloads             |
| H2  | Кумулятивный ACK-of-ACK позволяет эффективно освобождать protocol state при меньшем объеме служебного трафика                       |
| H3  | Разделение packet reception и application delivery позволяет точнее управлять retransmission и ресурсами                            |
| H4  | Отсутствие межсообщенческого HOL blocking улучшает tail latency                                                                     |
| H5  | Batch-oriented protocol engine снижает CPU cycles/message                                                                           |
| H6  | Zero-copy fragmentation и reassembly уменьшают memory bandwidth consumption                                                         |
| H7  | Shared-nothing architecture обеспечивает близкое к линейному масштабирование до насыщения общих ресурсов                            |
| H8  | Оптимизированный kernel-based networking способен приблизиться к kernel-bypass implementations при некоторых workloads              |
| H9  | Message-aware scheduling эффективнее packet-oriented scheduling для конкурирующих коротких и длинных сообщений                      |
| H10 | Специализированный datacenter transport способен уменьшить дублирование механизмов reliability между application и transport layers |

Каждая гипотеза должна проверяться отдельно. MDP не обязан превосходить существующие протоколы по всем метрикам.

## **7. Roadmap**

### **MDP development roadmap**

0 / 38 задач

**v0.0**

**Existing prototype**

UDP, mmsg, basic messages, batched ACK, experimental watermark

Audit existing implementation

Document existing protocol

Identify correctness issues

**v0.1**

**Reference protocol**

Корректная минимальная реализация

Protocol specification

State machines

Single-packet reliability

ACK-of-ACK

Deterministic simulator

**v0.2**

**Complete message transport**

Полный жизненный цикл сообщения

Fragmentation and reassembly

Cancellation and timeout

Session management

Flow and congestion control

Public API

**v0.3**

**High-performance datapath**

Оптимизация CPU и памяти

Buffer ownership

Memory pools

Batch processing

Zero-copy internal datapath

GSO/GRO

**v0.4**

**Alternative I/O backends**

Независимые networking implementations

io_uring

TX zero-copy

AF_XDP

DPDK

Backend benchmarks

**v0.5**

**Multicore architecture**

Масштабирование и scheduling

Thread-per-core

Peer sharding

NUMA awareness

Message priorities

Multicore benchmarks

**v0.6**

**Comparative research**

Исследование транспортных алгоритмов

TCP and SCTP comparison

QUIC comparison

Homa and Aeron comparison

Performance regression framework

Technical report

**v1.0**

**Standalone transport library**

Стабильная библиотека

Stable API and wire format

Security hardening

Compatibility testing

Documentation

Release packaging

## **8. Потенциальные области применения**

| Область               | Применение MDP                             |
| --------------------- | ------------------------------------------ |
| Distributed storage   | Inter-node messaging, replication          |
| Distributed databases | Replication, distributed transactions      |
| RPC frameworks        | Independent request-response operations    |
| HPC                   | Inter-process and inter-node communication |
| HFT                   | Low-latency messaging                      |
| Message brokers       | Reliable message delivery                  |
| Distributed computing | Task and result exchange                   |
| AI infrastructure     | Inter-node data exchange                   |
| Game servers          | Reliable and partially reliable messaging  |
| Telemetry             | High-throughput event delivery             |
| Ceph                  | Experimental alternative Messenger         |

Ни одна конкретная интеграция не должна определять архитектуру ядра MDP.

## **9. Структура репозитория**

Предлагаемая структура:

```
mdp/
├── include/mdp/          # Public API
├── src/
│   ├── protocol/         # Protocol state machines
│   ├── wire/             # Wire format and parsing
│   ├── peer/             # Peer and session management
│   ├── message/          # Message lifecycle
│   ├── reliability/      # ACK, retransmission, dedup
│   ├── congestion/       # Congestion and flow control
│   ├── scheduler/        # Message scheduling
│   ├── memory/           # Buffers and allocators
│   ├── runtime/          # Execution models
│   └── backend/
│       ├── posix/
│       ├── uring/
│       ├── xdp/
│       ├── dpdk/
│       ├── seastar/
│       └── simulation/
├── tests/
│   ├── unit/
│   ├── integration/
│   ├── simulation/
│   ├── property/
│   ├── fuzz/
│   └── stress/
├── verification/         # Formal models
├── benchmarks/
├── experiments/
├── examples/
├── tools/
├── docs/
│   ├── specification/
│   ├── architecture/
│   ├── research/
│   └── benchmark-results/
└── meson.build
```

## **10. Критерии успеха проекта**

Разделил бы их на три категории.

**Engineering success:** реализован корректный, самостоятельный, надежный транспортный протокол с документированным API, предсказуемым потреблением ресурсов и несколькими network I/O backends.

**Performance success:** продемонстрировано измеримое преимущество над существующими транспортами хотя бы на отдельных классах workloads при эквивалентных delivery guarantees.

**Research success:** получены воспроизводимые результаты исследования ACK algorithms, message-oriented reliability, zero-copy datapath, message scheduling и современных networking backends — независимо от того, окажется ли MDP быстрее конкурентов.

## **11. Приоритет ближайших задач**

На данном этапе, исходя из существующего состояния [репозитория MDP](https://github.com/agutikov/mdp?utm_source=chatgpt.com), я бы сфокусировался на пяти задачах:

1. **Protocol specification** — формальное описание алгоритма и гарантий MDP.
2. **Deterministic simulation** — возможность проверять алгоритм без реальной сети.
3. **Correctness** — завершение реализации reliability, retransmission и ACK-of-ACK.
4. **Benchmark baseline** — фиксация производительности существующего `sendmmsg/recvmmsg` backend.
5. **Buffer architecture** — реализация ownership-based datapath без внутренних копирований payload.

После этого можно параллельно развивать protocol algorithms, альтернативные network backends и performance optimizations.

Предложенные roadmap, версии и структура репозитория являются проектными решениями, а не описанием уже реализованного функционала. В частности, unordered delivery по умолчанию, deadline-aware scheduling, формальная верификация и набор execution backends — предлагаемые направления развития.

**Ключевая идея:** MDP должен быть не просто новым транспортным протоколом, а самостоятельной исследовательской и инженерной платформой для изучения пределов производительности надежной доставки сообщений. Ceph — один из способов подтвердить его практическую ценность.