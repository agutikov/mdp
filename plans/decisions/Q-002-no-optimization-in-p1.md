# Q-002 — No performance optimization in P1

**Decision.** P1 is refactoring, instrumentation and completing missing
functionality. A change whose purpose is speed is rejected in P1; if one is
noticed it is filed as an open question for P5. Data structures are replaced
only when needed for correctness or encapsulation, and the plain standard
container is used (`std::map`, `std::list`, simple mutexes).

**Why.** R-2. A baseline taken after P1 must be attributable to the protocol,
not to incidental tuning.
