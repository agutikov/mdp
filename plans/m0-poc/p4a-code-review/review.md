# P4a-S3: review of `include/` and `src/`

The items S4 acts on. Sources: reading of every file below, and S2's tool output ([tool-output.md](tool-output.md), saved
lists in [tool-output/](tool-output/); `include/` and `src/` have not changed since). Line numbers are those of the sources
S3 read. Wrong answers are filed in the [findings register](../findings/README.md) with witnesses; nothing under `include/` or
`src/` was changed by S3. The last column of each item table is what [S4](s4-refactor.md) did with the item.

## Files read

* `include/mdp/`: `buffer.h`, `config.h`, `context.h`, `filter.h`, `histogram.h`, `messages.h`, `stats.h`, `meson.build`.
* `src/mdp/`: `blocks.h`, `config.cc`, `context.cc`, `filter.cc`, `instance.h`, `meson.build`, `messaging.cc`, `mtu.cc`, `mtu.h`,
  `mutation.h`, `peer.cc`, `peer.h`, `protocol.h`, `receiver.cc`, `receiver.h`, `receiver_window.cc`, `receiver_window.h`,
  `sender.cc`, `sender.h`, `sender_window.cc`, `sender_window.h`, `stat_counters.h`, `stats.cc`, `timing.cc`, `timing.h`,
  `wire.cc`, `wire.h`.
* `src/peer/`: `cpu.cc`, `cpu.h`, `main.cc`, `meson.build`, `mutation.h`, `options.cc`, `options.h`, `payload.cc`, `payload.h`,
  `runner.cc`, `runner.h`, `sampler.cc`, `sampler.h`, `series.cc`, `series.h`, `state_printer.h`, `summary.cc`, `summary.h`,
  `verdicts.cc`, `verdicts.h`, `verifier.cc`, `verifier.h`.
* Beside them: `meson.build`, `meson_options.txt`, `examples/`.

## How to read an item

* **Class**: `mechanical` (no observable effect), `API` (a file of `include/` changes; ledger first), `behaviour` (parked, not
  done in S4), `wrong` (a defect: register row and witness, own fix commit).
* **(S6)** after the change: it may change the generated machine code on a hot path; S4 lists it for the neutrality takes of S6.
* **API** items are of two kinds ([O-133](../../owner-ledger.md)): *text* (comments, `NOLINT` and `unused-symbol-ok` marks,
  expressions inside inline bodies, parameter names; no declaration changes; the default is to do them) and *declaration* (the
  default is to leave the declaration and suppress the finding where it happens, which is itself a *text* change).
* "all places" means every line of the check in `tool-output/tidy.txt` (or the file named) that no other item takes.
* A suppression is written `// NOLINT(<check>): <reason>` (`NOLINTBEGIN`/`END` for a block) or
  `// cppcheck-suppress <id> ; <reason>`.

## Wrong answers

Filed first, each in its own commit; none is fixed here ([O-131](../../owner-ledger.md)). The fix of each moves its register row
to `findings/regressions.md` and its witness into `tests/`.

| Id | Place | Rule or check | What is wrong; proposed change | Class | S4 |
| --- | --- | --- | --- | --- | --- |
| CR-1 | `src/mdp/receiver.cc:52`, `:66`, `:113`, `:172` | CP.22 (unknown code under a lock) | [F-061](../findings/F-061-on-error-under-peer-mutex.md): `on_error` runs under the peer's mutex. `message_accepted()` reports the overflow to its callers, which call `inst.fail()` after the lock is released. | wrong | done: fixed (F-061) |
| CR-2 | `src/mdp/messaging.cc:69`, `:85`; `src/mdp/peer.cc:129` | CP.2 (check, then act without the lock) | [F-062](../findings/F-062-send-accepted-for-evicted-peer.md): `enqueue()` takes no notice of `evicted`. Give `enqueue_result` an `evicted` value that `queue_one` answers as `unknown_peer`; `connect()` (`messaging.cc:172`) and `blacklist()` (`:194`) set their flag under `mtx` and take a new record when the old one is evicted. | wrong | done: fixed (F-062) |
| CR-3 | `src/mdp/messaging.cc:192` | I.5 (precondition unchecked) | [F-063](../findings/F-063-blacklist-non-ipv4-stops-instance.md): refuse a non-IPv4 address as `connect()` does (`std::invalid_argument`); say so in `context.h` (text). | wrong | done: fixed (F-063; O-136) |
| CR-4 | `src/mdp/context.cc:401`, `:420` | E.6, C.41 (a failed operation leaves a broken object) | [F-064](../findings/F-064-start-after-failed-start.md): a failed `start()` leaves the context stopped (`stopped = true`), so that the next one throws `std::logic_error`. | wrong | done: fixed (F-064; O-137) |
| CR-5 | `src/mdp/peer.cc:37`; `src/mdp/config.cc:205` | ES.100 (loop counter cannot pass its bound) | [F-065](../findings/F-065-retry-limit-maximum-never-ends.md): the sum stops growing once it saturates: count the terms above `backoff_cap_exponent` as one multiplication, in 64 bits, with a ceiling that fits `steady_clock::duration`. Same value for every limit that ends today. | wrong | done: fixed (F-065) |
| CR-6 | `src/mdp/receiver_window.cc:260` | ES.103 (unsigned overflow) | [F-066](../findings/F-066-delivered-repeats-maximum-is-zero.md): `r.sends > params_.max_retries`; `rec::sends` must not wrap before the limit (64 bits, or stop counting at the limit). | wrong | done: fixed (F-066); the repeats done are compared with the limit without the addition that wrapped |
| CR-7 | `src/mdp/config.cc:88`; `src/mdp/context.cc:36`; `src/mdp/sender_window.cc:234` | ES.103, I.5 | [F-067](../findings/F-067-long-duration-wraps.md): `validated()` and `parse_duration` refuse a duration above a documented ceiling that cannot overflow nanosecond time points even when multiplied by the largest back-off. | wrong | done otherwise: fixed (F-067); a duration of a century or more means never and is held there with a warning, nothing is refused (O-138) |
| CR-8 | `src/peer/runner.cc:1283` to `:1294` | E.2, ES.40 (stream state ignored) | [F-068](../findings/F-068-peer-output-files-silently-lost.md): open the three files before the run as `--csv` is (`:1181`), check each stream after writing and closing, name the file on standard error, exit 2. | wrong | done otherwise: fixed (F-068); the files are not opened before the run, which would empty an earlier result when a run fails: each is checked after it is written and closed |

## Dead code and unused symbols

| Id | Place | Rule or check | What is wrong; proposed change | Class | S4 |
| --- | --- | --- | --- | --- | --- |
| CR-9 | `src/mdp/protocol.h`; `peer.h:11`, `sender.h:7`, `receiver.h:7`, `:20`; `receiver.cc:485` | unused-symbol (`CONFIRMATION_BATCH_SIZE`), SF.10; R-26(a), O-106 | Delete the file. `receiver_state::slots` becomes the constant itself (`static constexpr int slots = 1024;`, comment: datagram slots per `recvmmsg()` call); `receiver.cc:485` uses `slots`; drop the three includes. No other file names `protocol.h`. | mechanical | done |
| CR-10 | `src/mdp/wire.h:45` | unused-symbol | Delete `flag_cancelled`. | mechanical | done |
| CR-11 | `src/mdp/peer.h:130`, `peer.cc:290` | unused-symbol | Delete `mdp_peer::announce_watermark`. | mechanical | done |
| CR-12 | `src/mdp/receiver_window.h:72` | unused-symbol | Delete `reassembly_budget::max_bytes()` and `max_messages()`. | mechanical | done |
| CR-13 | `src/mdp/receiver_window.h:201`, `receiver_window.cc:287` | unused-symbol | Delete `receiver_window::next_due`. | mechanical | done |
| CR-14 | `src/peer/verifier.h:54`, `:88`; `verifier.cc:130` | unused-symbol | Delete `stream_state::complete()` (not `verifier::complete`, which is used) and `verifier::sources_seen()`; drop includes that only it used. | mechanical | done |
| CR-15 | `src/peer/verdicts.h:145` | unused-symbol (false) | Mark: `// unused-symbol-ok: written into the verdict document by Glaze reflection`. | mechanical | done |
| CR-16 | `include/mdp/messages.h:103`, `stats.h:366` (tests only change) | unused-symbol (`to_string(message_status)`, `to_string(record_kind)`) | Public functions nothing calls: keep them ([O-132](../../owner-ledger.md)) and add a test in `tests/test_api.cc` that calls each for every enumerator. | mechanical | done: kept, a test calls both for every enumerator |
| CR-17 | `include/mdp/config.h:248`, `:251` | unused-symbol (reserved keys) | Keys accepted, stored and read by nothing. Text: `// unused-symbol-ok: reserved key (MDP_CONFIG_KEYS), accepted and stored` on both fields. Removing them is a declaration change, left ([O-132](../../owner-ledger.md)). | API | done: marked |
| CR-18 | `src/mdp/sender.cc:502` | ES (dead store) | `msg_flags = 0; msg_len = 0` on a `batch` copy that is rebuilt every round and never read again: delete. (S6) | mechanical | done; for S6 |
| CR-19 | `src/mdp/sender.h:38`; `sender.cc:439` to `:506` | ES.5 (smallest scope) | `sender_state::msg_sent` lives inside one call of `sender_send_messages`: a local. (S6) | mechanical | done; for S6 |
| CR-20 | `src/mdp/sender.cc:479`, `:484`, `:491`, `:498` | ES (test that cannot fail) | `tag.peer` is never null (`:346` dereferences it unconditionally): drop the four tests, `tx_tag::peer` documented as never null. (S6) | mechanical | done; for S6 |
| CR-21 | `src/mdp/messaging.cc:225`; `context.cc:577` | P.9 (work done twice) | `get_all_peers()` walks `peer_by_id_`, already in id order: delete both sorts, say the order at `get_all_peers` (`peer.h:225`). A test that compares ids in order pins it. | mechanical | done |
| CR-22 | `src/mdp/receiver_window.cc:242`; `config.cc:177`; `wire.cc:191` to `:196` | ES (redundant alias, unreachable return, wrapper that adds nothing) | Use `max_words`; delete the `return` after the `[[noreturn]]` call; call `choose_update()` and move the comment of `update_best` to it. | mechanical | done |
| CR-23 | after CR-9 to CR-17 | unused-symbol | Run `tools/review.py unused` again (removals can free more), then make `tools/check_unused_symbols.py` a step of `./run_tests.sh` and of `tools/review.py --gate`. | mechanical | done |

## Constants

Magic numbers (`cppcoreguidelines-avoid-magic-numbers`, 344). Values stay; a name or a suppression with the reason. S5 turns
the tunable ones into keys, so S4 only names them in one place.

| Id | Place | Rule or check | What is wrong; proposed change | Class | S4 |
| --- | --- | --- | --- | --- | --- |
| CR-24 | `src/mdp/wire.cc`, `wire.h` (all places) | ES.45, magic numbers (94) | Name `word_bytes = 8` and the header offsets (flags and id 0, size 8, block 12, checksum 16, checksummed prefix 16), `id_bits = 56`, `bits_per_byte`; the CRC-32C tables, polynomial and slicing steps (`wire.cc:71` to `:119`) in one `NOLINTBEGIN` block "CRC-32C slicing by eight". `parse_entry_word`, `for_each_entry`, `encode_*` use the names. | mechanical | done |
| CR-25 | `src/mdp/blocks.h:49` to `:57`; `filter.cc:124`; `receiver.cc:418`; `sender.cc:356`; `receiver_window.cc:273` | ES.45 | `bits_per_byte` and `wire::word_bytes`. | mechanical | done |
| CR-26 | `src/mdp/sender.cc:172`, `:234`, `:276`, `:434`, `:518`; `sender.h:36` | ES.45 | Named constants beside `sender_state`, each with its comment: closing datagrams per peer and round (4), entry datagrams per peer and round (32), data datagrams per peer and round (32, O-029; two constants, S5 may separate them), idle sleep (1 ms), eviction check period (100 ms), datagram slots (1024, `static constexpr size_t`). | mechanical | done |
| CR-27 | `src/mdp/receiver.cc:84`, `:232`, `:425`; `peer.h:145`, `:166`; `context.cc:78`, `:122`, `:161`; `receiver_window.cc:12`; `receiver_window.h:92` | ES.45, `bugprone-implicit-widening-of-multiplication-result` (`receiver_window.h:92`) | Name: the warning repeat factor (16), `max_held` as a member of `receiver_state`, the socket buffer clamp (`1u << 30`), the receive timeout of a filtered socket (1 ms), `1u << backoff_cap_exponent` for the 64 of the reassembly warning (same text), the private budget (64 MiB, 1024 messages); `max_message_size = max_message_size_for(block_size_small)`. | mechanical | done |
| CR-28 | `src/mdp/context.cc:138` | ES.45 | "20 header, 28 IPv4 and UDP" written by hand: build it from `datagram_header_size` and `ip_udp_header_size`; the text stays byte for byte. | mechanical | done |
| CR-29 | `src/mdp/sender_window.h:79` to `:81`; `receiver_window.h:88` to `:93` | ES.45; S5 "default written once" | The defaults of the window `params` repeat configuration defaults that `peer.cc:11` to `:31` always override (tests use them): one `NOLINTBEGIN` block each, comment "defaults of a window built without a configuration". S5 decides whether they go. | mechanical | done |
| CR-30 | `src/mdp/config.cc:49`, `:74` to `:111`, `:128`, `:140` | ES.45 | `std::numeric_limits<uint16_t>::max()` for the port and CPU bounds, `ms_per_s`; the radix 10 and the suffix shifts suppressed in place. | mechanical | done |
| CR-31 | `src/peer/payload.cc`, `payload.h`; `verifier.cc:9` to `:13` | ES.45, magic numbers | Name the payload field offsets and sizes in `payload.h` and use them in `write` and `check` (`payload.cc:131` to `:187`); the splitmix64 constants and the CRC polynomial suppressed in place with their source. | mechanical | done |
| CR-32 | `src/peer/runner.cc`, `options.cc`, `options.h`, `cpu.cc`, `sampler.cc`, `state_printer.h`, `summary.cc`, `verdicts.cc` (all places) | ES.45, magic numbers | Times as `std::chrono` constants or named `ns_per_s`/`ns_per_ms`/`bytes_per_mib` in one small header of `src/peer/`; the `/proc` field numbers (`cpu.cc:72`, `:74`) and the percentile ranks named; option defaults in `options.h` suppressed ("default of the flag, shown by --help"). Printed text unchanged. | mechanical | done |
| CR-33 | `include/mdp/config.h:158`, `:248` to `:279`; `filter.h:63`, `:89`; `histogram.h:49` to `:60` | ES.45, `bugprone-implicit-widening-of-multiplication-result` (`config.h:278`, `:279`, `histogram.h:41`), `bugprone-misplaced-widening-cast` (`histogram.h:49`), `readability-use-std-min-max` (`histogram.h:72`) | Text: configuration and filter defaults in a `NOLINTBEGIN` block (they are the documented defaults); `size_t{ 16 } * 1024 * 1024`; `histogram.h` written with `sub_bucket_bits` and unsigned operands, cast before the product, `std::max`. Same values; `tests/metrics/test_histogram_reference.cc` and the peer's units pin them. | API | done |

## Modules of the library

| Id | Place | Rule or check | What is wrong; proposed change | Class | S4 |
| --- | --- | --- | --- | --- | --- |
| CR-34 | `include/mdp/buffer.h:29`, `:35` | R.11 (naked `new`), `modernize-use-ranges`, `readability-implicit-bool-conversion` | Text: `std::make_unique_for_overwrite<std::byte[]>(size)` for a positive size, `std::ranges::copy`; `avoid-c-arrays` at `:78` suppressed (an owned array of bytes of run-time size). (S6) | API | done; for S6 |
| CR-35 | `src/mdp/wire.h:228` to `:273` | F.19, `cppcoreguidelines-missing-std-forward` | `F&&` and `Blocks&&` are called many times and rightly not forwarded: suppress in place with that reason. | mechanical | done |
| CR-36 | `src/mdp/wire.h:244` | ES.12, `-Wshadow`, cppcheck `shadowMember`, `init-variables` | Local `why` hides `parsed::why`: rename `entry_why`, initialise to `none`. | mechanical | done |
| CR-37 | `src/mdp/wire.h:297` to `:304` | SF.20, C.1 | `mdp_iovecs` is a global type only the sender uses: move it with its `static_assert` to `sender.h` inside `namespace mdp` (CR-45); drop `<sys/uio.h>` from `wire.h`. | mechanical | done |
| CR-38 | `src/mdp/wire.h:286` to `:292`, `:18` | NL.3 (comment out of date) | The comment of `parse()` knows no closing notice flag, "three entry types" and "the confirmation type only": state the two service types and the four entry types as the code checks them. | mechanical | done |
| CR-39 | `src/mdp/wire.cc:306` to `:411` | F.2, F.3, `readability-function-cognitive-complexity`, ES.3 | `parse()` split into `parse_data`, `parse_closing`, `parse_confirmation` (file-local); the incarnation test written twice (`:360`, `:391`) becomes `valid_incarnation()`. (S6) | mechanical | done; for S6 |
| CR-40 | `src/mdp/wire.cc:104`, `:121` to `:157`, `:181` to `:186` | ES.20, `init-variables`, `readability-use-concise-preprocessor-directives`, `macro-usage` | Initialise the `memcpy` targets; `#ifdef`; the two feature macros suppressed ("selects the compiled implementation"). `wire.cc:19`, `:28` cppcheck `useStlAlgorithm` suppressed (byte loops on the data path). | mechanical | done |
| CR-41 | `src/mdp/config.cc:154` to `:183`, `:200` to `:239` | ES.30, ES.31, `macro-usage` | The `*_KEY` macros become `constexpr` function templates over a member pointer taking the key's name; macros that must stay for the stringised name are suppressed with that reason. The two identical 32-bit count lambdas (`:205` to `:222`) become one helper, which removes `-Wshadow` at `:207`, `:216`. | mechanical | done |
| CR-42 | `src/mdp/config.cc:185`, `:255`, `:272` to `:342` | I.13, SF, `avoid-c-arrays`, array decay, pointer arithmetic (turned off, read in S3) | `keys()` returns `std::span<const key_entry>` over a `std::array`; the three loops are range loops; `find_if` and `contains` at `:286`; `parse_endpoint` (`:131`) braced return. | mechanical | done |
| CR-43 | `src/mdp/timing.h:41`, `:49` to `:65`; `timing.cc:11` to `:57`; `timing.h:20` | I.13, ES.45, `avoid-c-arrays`, ES.3 | `std::array` for both histogram arrays; an `enum class recovery_kind : size_t` instead of the indices 0 to 4; the two copies of the latency fill in `timing.cc` become one function. `ref-data-members` (`timing.h:84`, `:85`; `stats.cc:65`) suppressed: the owner outlives the object. | mechanical | done |
| CR-44 | `src/mdp/sender_window.h:52`; `receiver_window.h:83`; `sender.h:33`; `receiver.h:17`; `mtu.cc:18` | C.21, C.67, `special-member-functions` | Delete the missing copy and move members (`recovery_observer`, `receiver_window`, `sender_state`, `fd_guard`) and both for `receiver_state`, whose `mmsghdr`s point into its own vectors. | mechanical | done |
| CR-45 | `src/mdp/stat_counters.h:12` to `:50`; `peer.h`, `sender.h`, `receiver.h` | SF.20, SF.7 (`using` in a header) | Library types and functions in the global namespace (`atomic_counters`, `add`, `count_tx`, `count_rx`, `mdp_peer`, `peer_table`, `tx_tag`, `sender_state`, `receiver_state`, the two thread loops): into `namespace mdp`, the two `using` declarations go. `mdp_peer` keeps its name (`context::peer` is a member function). `tools/architecture_inventory.txt` and the diagrams follow (`tools/gen_diagrams.py`). | mechanical | done |
| CR-46 | `src/mdp/stat_counters.h:14`, `:21`, `:30`, `:37` | `bugprone-macro-parentheses` | The argument is a declarator: suppress in place. | mechanical | done |
| CR-47 | `src/mdp/mtu.cc:40` to `:68` | R.1, R.12, `owning`, `reinterpret-cast`, `vararg`, array decay, `include-cleaner` (`:3`) | `getifaddrs` list held by a `unique_ptr` with `freeifaddrs`; `reinterpret_cast` to `sockaddr_in` (`:49`), `ioctl` and `ifr_name` (`:64`, `:65`) suppressed with the kernel interface as reason; drop `<cerrno>`. | mechanical | done |
| CR-48 | `src/mdp/filter.cc:13`, `:60` to `:66`, `:148` | `random-generator-seed`, ES.45, NL, anonymous namespace | The seed warning suppressed ("seeded from the configuration, `:33`"); `note_drop` and the other `time_since_epoch().count()` stamps (`peer.cc:51`, `:330`; `receiver.cc:46`; `messaging.cc:126`) use `to_ns()` or `duration_cast`, which does not assume the clock's period; file-local helpers at `:148` into the anonymous namespace. `filter.cc:71` complexity: split the script step from the random step. | mechanical | done |
| CR-49 | `src/mdp/receiver.cc:417` to `:423`; `sender.cc:356` to `:359` | ES.3 (duplication) | One `flip_bit(std::span<const std::byte>, int64_t) -> buffer` for both directions of the filter's corruption. | mechanical | done |
| CR-50 | `src/mdp/sender_window.h:86` to `:117`; `sender_window.cc:28` | C.48, ES.20, `pro-type-member-init`, cppcheck `uninitMemberVarNoCtor`, `constParameterReference` | Default member initialisers for `transmission::id`, `attempt`, `event::kind`, `id`; `end_tracking(const entry&, ...)`. | mechanical | done |
| CR-51 | `src/mdp/receiver_window.h:104` to `:141`; `peer.h:74` to `:105`; `instance.h:36`, `:38`; `messaging.cc:269` to `:276` | ES.20, cppcheck `uninitMemberVarNoCtor` | Default member initialisers for the listed fields (`block_in`, `entry_out`, `queued_message`, `tx_item`, `rx_entry`, `taken_message`). | mechanical | done |
| CR-52 | `src/mdp/receiver_window.h:89`; `peer.cc:25`; `receiver_window.cc:260` | NL.5 (name says another thing) | `receiver_window::params::max_retries` is the number of repeats of a delivered entry: rename `delivered_repeats`. | mechanical | done |
| CR-53 | `src/mdp/receiver_window.h:138`; `receiver_window.cc:275`; `sender.cc:117`, `:244` | R.20, F.16 | `entry_out::bits` is a `shared_ptr<const buffer>` with one owner: `std::optional<buffer>`, and the entry vector moved into `sstate_prepare_confirmations` instead of copied. (S6) | mechanical | done; for S6 |
| CR-54 | `src/mdp/receiver_window.cc:150`, `:165`; `sender_window.cc:65`; `sender.cc:288`, `:293`, `:394`, `:395` | SL.con, ES.42 (pointer arithmetic, read in S3: `pro-bounds-pointer-arithmetic` is off) | `std::ranges::fill` for `memset` and `std::fill`; `subspan` and `std::ranges::copy` where a span exists. The other findings of the turned-off check are datagram and slot code, or `payload.cc` (CR-31), and stay. (S6) | mechanical | done; for S6 |
| CR-55 | `src/mdp/peer.cc:45` to `:50`, `:149`, `:276`, `:304` | ES.12, F.18, `-Wshadow`, `shadowMember`, `modernize-pass-by-value` | Constructor and member function parameters named like members (`id`, `addr`, ...) renamed (`peer_id`, `message`); `addr` taken by value and moved. | mechanical | done |
| CR-56 | `src/mdp/peer.cc:112`, `:195`, `:205` | ES.3 | Three loops that end queued messages become one member `end_queued(status, event_kind, events, pred)`. (S6) | mechanical | done; for S6 |
| CR-57 | `src/mdp/peer.h:225` to `:247`; `peer.cc:369`, `:374`, `:419` | Con.2, cppcheck `constParameterReference` | `get_all_peers`, `get_peer_by_id`, `get_peer_by_addr`, `size` are `const`, `peer_mutex_` is `mutable`; the transform's lambda takes `const auto&`. | mechanical | done |
| CR-58 | `src/mdp/peer.h:183`, `:232` | F.20, F.21 (out parameters) | `get_or_create_peer` and `on_closing_notice` return a struct with the flag instead of `bool* created` and `bool& first`. | mechanical | done |
| CR-59 | `src/mdp/peer.h:65` to `:67`, `:125` to `:127`; `sender.cc:434`; `instance.h:132`, `:145` | NL.2, NL.3, NL.16 | `delivery_queue_length` is also decremented under the peer's mutex and without a lock (`messaging.cc:314`, `context.cc:469`): say what is true. Reunite the two comments at `peer.h:125` with their functions. Replace "TODO: Look for a better way :)" with what the sleep is and costs. Put `rx_full_warned` beside `rx_queue` and `local` beside `sock`. | mechanical | done |
| CR-60 | `src/mdp/context.cc:346` to `:351` | CP.42, NL.1 | Two empty lock scopes without a word: comment (they order the store of `stop_flag` against a waiter between its test and its wait). | mechanical | done |
| CR-61 | `src/mdp/sender.h:36` to `:104`; `sender.cc:28`, `:32`, `:43`, `:171`, `:270`, `:341`, `:401`, `:445`; `receiver.h:43` to `:49`; `receiver.cc:465`, `:501`; `context.cc:393` | ES.100, ES.102, `-Wconversion`, `-Wsign-conversion`, `narrowing`, `integer-sign-comparison`, `prefer-member-initializer`, `init-variables` | Slot counts, indexes and payload sizes of the sender and receiver state become `size_t` (`int` only at the system calls, with an explicit cast); `msg_confirms_capacity` initialised in the initialiser list; `std::cmp_greater` where signs meet; `CPU_SET` with an explicit `static_cast<size_t>`. Every remaining place of the two flags in these files. (S6) | mechanical | done; for S6 |
| CR-62 | `src/mdp/sender.cc:42`, `:400`; `receiver.cc:389` | ES.48, ES.49, `-Wold-style-cast`, `modernize-avoid-c-style-cast`, cppcheck `cstyleCast` | `const_cast<void*>(static_cast<const void*>(addr.data()))` (the kernel does not write a destination address); `std::to_underlying(p.cls)`. | mechanical | done |
| CR-63 | `src/mdp/sender.cc:21` to `:75`, `:26`, `:83` | I.23, F.16, cppcheck `passedByValue` | `sstate_prepare_msg` takes the header fields as a `wire::header` and the tag; where the signature keeps `tx_tag` by value (a small trivially copyable struct), suppress `passedByValue` in place. (S6) | mechanical | done; for S6 |
| CR-64 | `src/mdp/sender.cc:19` to `:90`, `:98` to `:535`; `receiver.cc:15` to `:482`; `context.cc:382`; `sampler.cc:26`; `options.cc:312` to `:362`; `runner.cc:1337` | SF.22, `misc-use-anonymous-namespace`, `misc-use-internal-linkage` | `static` and unmarked file-local functions into an anonymous namespace (all places of both checks). | mechanical | done |
| CR-65 | `src/mdp/sender.cc:448`, `:467`; `receiver.cc:496` | CP.2, E (thread-safe error text) | `std::generic_category().message(err)` for `strerror` (same text with glibc). | mechanical | done |
| CR-66 | `src/mdp/receiver.cc:463`, `:485` | ES.74, ES.47, `use-nullptr`, `container-data-pointer` | `for (int i = ...)`; `messages.data()`, `nullptr`. | mechanical | done |
| CR-67 | `src/mdp/context.cc:36`, `:83` | F.18, `unnecessary-value-param`, cppcheck `passedByValue` | `validated(config c)` takes by value and the constructor moves into it. | mechanical | done |
| CR-68 | `src/mdp/context.cc:249`, `:434`, `:519` | Con.2, ES.1, E | `time_outcome` suppressed for `make-member-function-const` (it records into the instance through pointers); `quiescent` loop may stay with `use-anyofallof` suppressed (it holds a lock per element) ; `(void)in.sock.close(ec)` with the comment that nothing can be done with the error at stop. | mechanical | done; `quiescent` is also `const` |
| CR-69 | `src/mdp/context.cc:269`; `messaging.cc:182` | ES.12, `-Wshadow`, `shadowMember`, `inconsistent-declaration-parameter-name` | Parameter `events` renamed in `publish_events`; the definition of `disconnect` uses the header's parameter name `peer`. | mechanical | done |
| CR-70 | `src/mdp/stats.cc:16`, `:106`, `:124` | `faster-string-find`, `prefer-single-char-overloads`, cognitive complexity | `find(',')` and `+= ','`; the complexity of the macro expansion suppressed in place. | mechanical | done |

## Public headers

| Id | Place | Rule or check | What is wrong; proposed change | Class | S4 |
| --- | --- | --- | --- | --- | --- |
| CR-71 | `include/mdp/config.h:311` to `:316` | NL.3 | Text: `on_peer_restarted` is "called from a library thread", but `reset_peer()` calls it on the caller's thread (`messaging.cc:208`): say both. | API | done |
| CR-72 | `include/mdp/stats.h:124`, `:200` | NL.3 | Text: `malformed_confirmation_size` is "not a multiple of 8 or below 8" (a confirmation needs 16, a closing notice 8; also above `block_size`); `ccmid` is "highest message id ... that the peer confirmed" but is the watermark, which also passes ids given up or refused. Correct both descriptions and re-run every generator of `tools/generators.list` (`docs/stats-schema.json` and `docs/run-record.md` carry the texts). | API | done |
| CR-73 | `include/mdp/config.h:111` | ES.12, `-Wshadow` | Text: constructor parameters of `mtu_error` renamed (`path_mtu`, `datagram`). `easily-swappable` there goes with CR-91. | API | done |
| CR-74 | `include/mdp/buffer.h:57` to `:65`; `config.h:326` to `:341`; `context.h`, `filter.h:113` to `:116`; `histogram.h:78` to `:126` (29 places) | F, `modernize-use-nodiscard` | Declaration: `[[nodiscard]]` on queries. Left; suppressed in place per class with the reason "the declaration is part of the interface as published". | API | done: suppressed where declared, the declaration is left (O-133) |
| CR-75 | `include/mdp/config.h:43`, `:99`, `:181`; `filter.h:24`; `messages.h:30`, `:69`, `:90`, `:112`; `stats.h:356` | Enum.7, `performance-enum-size` | Declaration: an underlying type changes size and ABI. Left; suppressed in place ("the type of the enum is part of the interface"). | API | done: suppressed where declared, the declaration is left (O-133) |
| CR-76 | `include/mdp/buffer.h:23`; `context.h:163`; `stats.h:391`; `config.h:54` | C.21, `special-member-functions`, cppcheck `uninitMemberVarNoCtor` | Declaration: `~buffer() = default`, deleted moves of `context` and `stats_csv_writer` (neither is movable now), `error_code code{}`. Left; suppressed in place with what the class does today. | API | done: suppressed where declared, the declaration is left (O-133) |
| CR-77 | `include/mdp/stats.h:92` to `:332`; `config.h:208` | ES.31, Enum.1, `macro-usage`, `macro-to-enum` | Text: the X-macro tables and the schema version are the single definition the generators parse: one `NOLINTBEGIN` block per header with that reason. | API | done |
| CR-78 | `include/mdp/buffer.h`, `config.h`, `context.h`, `histogram.h` (all other places of any tidy check or cppcheck id) | `implicit-bool`, `signed-bitwise`, `use-auto`, `uppercase-literal-suffix`, `math-parentheses` | Text: fix inside the inline bodies as in `src/` (CR-92 to CR-96). | API | done |

## `mdp_peer`

| Id | Place | Rule or check | What is wrong; proposed change | Class | S4 |
| --- | --- | --- | --- | --- | --- |
| CR-79 | `src/peer/summary.h`, `state_printer.h`, `summary.cc` | SF.20 | `summary`, `source_row`, their functions and `state_printer` are global: into `namespace peer`. `tools/bench/` and the generators that parse `summary.h` follow (`tools/gen_peer_schema.py --check`, `tools/gen_run_schema.py --check`). | mechanical | done |
| CR-80 | `src/peer/summary.h:120` to `:124`; `verdicts.h:113` to `:117`; `:26`; `summary.h:13` | ES.3, `macro-usage`, `macro-to-enum`, `redundant-member-init` | The four `MDP_FIELD_*` macros defined once in a header both include; table macros and version macros suppressed (generators parse them). The `{}` of the generated members stays (it zeroes the numbers): suppress `redundant-member-init` there. | mechanical | done |
| CR-81 | `src/peer/verdicts.h:88` | NL.3 | Comment says a sample "every 256 messages"; `sampler.h:26` takes 1024: correct. | mechanical | done |
| CR-82 | `src/peer/runner.cc:50` to `:55`, `:896` to `:899`; `summary.cc:16`; `verdicts.cc:25`, `:335`, `:343` | SL.io, `vararg`, `cert-err33-c`, `avoid-c-arrays`, array decay | `snprintf` into `char[]` becomes `std::format` with identical output (`{:016x}`, `{:g}`, the same precisions); a unit test compares the strings for a table of values first. | mechanical | done |
| CR-83 | `src/peer/runner.cc:1192` to `:1368`; `main.cc:13`, `:18`; `state_printer.h:20` to `:44` | `use-std-print`, `vararg`, `cert-err33-c`, `narrowing`, `-Wconversion` | `std::print`/`println` to the same `FILE*` with identical bytes (compare the output of a run's summary before and after); `uint64_t` to `double` made explicit in `state_printer`. | mechanical | done otherwise: `std::format` and `fputs` (`src/peer/say.h`), identical bytes; `std::print` is not used, it throws on a failed write, which these calls let go |
| CR-84 | `src/peer/runner.cc:43` to `:48`, `:447`, `:1168`, `:1169`, `:1199`, `:1326` | E, `cert-err33-c`, `named-parameter` | `(void)` with a reason where the result of `signal` and `fflush` is ignored on purpose; `on_signal(int /*signal*/)`. The signal flag stays (turned-off global check). | mechanical | done |
| CR-85 | `src/peer/runner.cc:1254`, `:1272` | ES, `unchecked-optional-access` | `if (const auto e = ctx_->last_error())` around the `fail` call. | mechanical | done |
| CR-86 | `src/peer/runner.cc:728`; `:1361` to `:1369` | I.2, R, ES.3 | The `static thread_local` scratch buffer becomes a member (only the receive thread calls `flush_jobs`); the two identical `catch` blocks of `run()` become one for `std::exception`. | mechanical | done |
| CR-87 | `src/peer/cpu.cc:49` to `:89` | R.1, ES.25, `constVariablePointer`, array decay | `DIR*` in a `unique_ptr` with `closedir`; `const dirent*`; the name through `std::string_view`. | mechanical | done |
| CR-88 | `src/peer/sampler.cc:3` to `:24`, `:38` | R.1, SL, `owning-memory`, `unchecked-string-to-number`, `deprecated-headers`, `vararg`, `cert-err33-c` | `/proc/self/statm` read with `std::ifstream`; `<ctime>`. | mechanical | done |
| CR-89 | `src/peer/verdicts.cc:194`, `:206`, `:231`, `:280` to `:343`, `:412` | ES.71, `loop-convert`, `use-emplace`, `inefficient-vector-operation`, cppcheck `duplicateAssignExpression`, `useStlAlgorithm` | Range loop; `std::ranges::minmax` over the progress at `:231`; `emplace_back`; `reserve` before the loop at `:412` or `std::ranges::transform`. | mechanical | done |
| CR-90 | `src/peer/options.cc:34`, `:270` to `:276`, `:294`, `:625`; `main.cc:9`; `verifier.h:28` to `:32` | ES, `simplify-boolean`, `redundant-nested-if`, `starts-ends-with`, `misc-no-recursion`, cppcheck `variableScope`, C.86 | The inner `rfind` test repeats the outer one: one condition with `starts_with`; `starts_with` at `options.cc:625`; the recursion of one level suppressed with its bound; `help` declared inside the `try`; `operator<=>` defaulted for `stream_key` (same order). | mechanical | done |

## Checks across the tree

| Id | Place | Rule or check | What is wrong; proposed change | Class | S4 |
| --- | --- | --- | --- | --- | --- |
| CR-91 | `.clang-tidy`; places `config.h:111`, `messaging.cc:334`, `peer.cc:78`, `:129`, `:149`, `receiver_window.h:43`, `sender.cc:21`, `sender_window.cc:124`, `timing.h:73`, `sampler.cc:31`, `verifier.cc:7` | `bugprone-easily-swappable-parameters` (11) | Disable the check with a comment: the signatures carry wire words (ids, incarnations, sizes) of one type; strong types would be a design change of its own ([O-135](../../owner-ledger.md)). | mechanical | done: the check is disabled |
| CR-92 | `wire.cc`, `wire.h`, `payload.cc`, `verifier.cc`, `config.cc`, `receiver.cc`, `blocks.h`, `sender.cc`, `context.cc`, `receiver_window.cc` | ES.101, `bugprone-signed-bitwise` (74) | Unsigned operands, shift counts and loop indexes. All places. (S6) | mechanical | done; for S6 |
| CR-93 | all units | `readability-uppercase-literal-suffix` (33), `readability-math-missing-parentheses` (25), `readability-isolate-declaration` (18), `readability-trailing-comma` (10), `readability-redundant-parentheses`, `readability-redundant-nested-if` | Mechanical rewrites (`clang-tidy --fix` per check, one commit each, `clang-format` after). | mechanical | done |
| CR-94 | all units | `readability-implicit-bool-conversion` (59), `modernize-use-auto` (9), `modernize-use-integer-sign-comparison`, `modernize-use-ranges` (11), `readability-container-contains` (12), `readability-avoid-nested-conditional-operator` (9) | Explicit comparisons, `auto` after a cast, `std::cmp_*`, range algorithms, `contains`; nested conditionals become a function with a `switch` (`pattern_name` and the like). (S6) for places in `src/mdp/`. | mechanical | done; for S6 (the places in `src/mdp/`) |
| CR-95 | all units | Con.1, Con.4, `misc-const-correctness` (297) | `const` on every variable not changed (`--fix`, then read the diff for pointers and moved-from objects: a `const` local that is moved from would copy). (S6) | mechanical | done; the check leaves lock guards out (`misc-const-correctness.AllowedTypes`); for S6 |
| CR-96 | `src/peer/summary.h`, `verdicts.h:125`, `peer.h:120`, `sender.h:71`, `sender_window.h:113`, `:114`, `:238` | `readability-redundant-member-init` (25) | Remove `{}` where the type zeroes itself and no aggregate initialisation then warns (`-Wmissing-field-initializers` is an error in the gate); otherwise suppress in place. | mechanical | done; the two stamps of `sender_window::event` keep `{}`, marked |
| CR-97 | `src/` (all places) | CP.20, `modernize-use-scoped-lock` (71) | `std::scoped_lock` for `lock_guard`; `unique_lock` stays where a condition variable needs it. (S6) | mechanical | done; for S6 |
| CR-98 | `src/` (46 places) | ES.23, `modernize-use-designated-initializers` | Designated initialisers (`--fix`, read each). | mechanical | done |
| CR-99 | `src/` headers (40 places: `receiver_window.h`, `sender_window.h`, `wire.h`, `options.h`, `sampler.h`, `verifier.h`, `stat_counters.h`, `timing.h`) | `modernize-use-nodiscard` | Add `[[nodiscard]]` to the internal queries. | mechanical | done |
| CR-100 | `src/` enums (13 places: `wire.h`, `peer.h`, `receiver_window.h`, `sender_window.h`, `timing.h`, `options.h`, `payload.h`, `verifier.h`) | Enum.7, `performance-enum-size` | `: uint8_t` (`: size_t` of `latency_kind` indexes an array: keep and suppress). Structure layouts change. (S6) | mechanical | done; `payload::kind` keeps four bytes too (a field of the test payload); for S6 |
| CR-101 | `src/mdp/wire.cc:306`, `sender.cc:428`, `filter.cc:71`, `stats.cc:16`; `src/peer/runner.cc:232`, `:601`, `:861`, `:1165`, `verdicts.cc:169`, `verifier.cc:16`, `summary.cc:84`, `:93` | F.3, `readability-function-cognitive-complexity` (12) | Split by phase (`parse`: CR-39; the filter: CR-48; `sender_send_messages`: the counting loop becomes `count_sent`, (S6); runner `setup`, `generate`, the summary builder and `run`; the memory verdict; the verifier's `check`); `stats.cc:16` and `summary.cc` are macro expansions: suppress in place. Output of `mdp_peer` unchanged (`verdict_fixtures`, peer tests). | mechanical | done; `count_sent` for S6 |
| CR-102 | `.clang-tidy`, then all units | SF.10, SF.11, `misc-include-cleaner` (475) | (1) In `.clang-tidy`, `misc-include-cleaner.IgnoreHeaders: 'bits/.*;asm-generic/.*;asm/.*;linux/sockios\.h;glaze/.*;asio/.*;spdlog/.*'` with the comment: implementation headers of the system, and the third-party libraries are included by their public umbrella headers ([O-135](../../owner-ledger.md)). With it S3 counted 418 missing and 11 unused. (2) Add the direct includes (a project symbol gets its project header). (3) Remove the unused ones: `config.cc` `<algorithm>`, `context.cc` `<unistd.h>`, `mtu.cc` `<cerrno>`, `sender.cc` `<array>`, `stats.cc` `<cstdio>`, `cpu.cc` `<cstdio>`, `main.cc` `<stdexcept>`, `options.cc` `<map>`; `mutation.h` in `context.cc`, `receiver.cc`, `payload.cc` is used by the mutation build only: suppress. (4) By reading, check the third-party includes the ignore hides (`stats.cc:5`, `summary.cc:3`, `verdicts.cc:3`, `runner.cc:16`). | mechanical | done; `sampler.cc` takes `<time.h>` for the POSIX clocks, marked |
| CR-103 | `tools/review.py` | cppcheck `unusedFunction` (28) | Drop `unusedFunction` from `--enable` with a comment: `tools/check_unused_symbols.py` answers the question, tells overloads apart and sees `tests/` and `tools/` ([O-135](../../owner-ledger.md)). | mechanical | done |
| CR-104 | `tools/review.py` | cppcheck `shadowFunction` (23) | `--suppress=shadowFunction` with a comment: parameters and locals named `peer` or `peers` after the member function `context::peer` are the domain's word; variables hiding variables are held by `-Wshadow` ([O-135](../../owner-ledger.md)). | mechanical | done |
| CR-105 | `messaging.cc:250`, `:261`, `:346`; `config.cc:286`; `options.cc:208`, `:227`, `:239`; `runner.cc:607` to `:608`, `:712`; `peer.cc:216`; `sender.cc:177`, `:543`, `:544`; `context.cc:455` | cppcheck `useStlAlgorithm`, `constVariableReference`; ES.1 | `const auto&` where listed; a standard algorithm where it is shorter (`messaging.cc`, `config.cc`, `options.cc`, `sender.cc:177`); suppress in place where the loop is clearer or on the data path (`peer.cc:216`, `sender.cc:544`, `runner.cc:608`). | mechanical | done |
| CR-106 | `meson.build:46` to `:50`; `tools/review.toml` | gate | When the lists are empty: the four flags move to `src_warnings_clean`; `-Wnull-dereference` stays out of the g++ gate build with its present comment (Asio, O-128), and `open` of `tools/review.toml` is empty for both tools. | mechanical | done |

## Documents and examples

| Id | Place | Rule or check | What is wrong; proposed change | Class | S4 |
| --- | --- | --- | --- | --- | --- |
| CR-107 | `docs/api.md:52` | claim not true (`src/mdp/peer.cc:25`, `receiver_window.cc:260`) | The delivered confirmation is said to repeat "up to `retransmission_retry_limit` times"; it is `delivered_repeats` (`docs/protocol.md:186` has it right; witness F-066 reads the count). Correct the key; a test pins the count for a value that differs from the retry limit. | mechanical | done |
| CR-108 | `examples/echo_client.cc:1` to `:4` | NL.3 | "Data is not reliable yet": it is; rewrite the header comment. | mechanical | done |

## Behaviour: parked

Not done in S4. Ledger [O-134](../../owner-ledger.md); default: leave.

| Id | Place | Rule or check | What could change; what would be proposed | Class | S4 |
| --- | --- | --- | --- | --- | --- |
| CR-109 | `src/mdp/context.cc:122` | E.2 | `setsockopt(SO_RCVTIMEO)` is not checked; with a filter a failure would leave held datagrams waiting for traffic. Throwing changes when construction fails. | behaviour | parked: behaviour, [O-134](../../owner-ledger.md) |
| CR-110 | `src/mdp/context.cc:26` | I.5 | `resolve()` returns the first answer, which may be IPv6 although everything refuses it. Asking for IPv4 changes what a name resolves to. | behaviour | parked: behaviour, [O-134](../../owner-ledger.md) |
| CR-111 | `src/mdp/context.cc:410` | NL (log) | `start()` logs `cfg.listen` (port 0 when the system chose) instead of the bound address. | behaviour | parked: behaviour, [O-134](../../owner-ledger.md) |
| CR-112 | `src/mdp/sender.cc:312`; `receiver.cc:425` | P.8 | Datagrams a filter holds are capped at 100 000 on the way in and unbounded on the way out. Test hook only. | behaviour | parked: behaviour, [O-134](../../owner-ledger.md) |
| CR-113 | `src/mdp/receiver.cc:491` | E, ES | `recvmmsg()` returning 0 is judged by an `errno` of an earlier call. | behaviour | parked: behaviour, [O-134](../../owner-ledger.md) |
| CR-114 | `src/mdp/config.cc:158`, `:239` | I.5 | Keys of kind `count` parsed with `SIZE_KEY` accept `K`, `M`, `G`; refusing them would refuse configurations accepted today. | behaviour | parked: behaviour, [O-134](../../owner-ledger.md) |
| CR-115 | `src/mdp/context.cc:211`, `:234` | CP.43 | Log lines are written while `event_mutex` and `rx_mutex` are held (once per instance each). | behaviour | parked: behaviour, [O-134](../../owner-ledger.md) |
| CR-116 | `include/mdp/histogram.h:116` to `:136` | CP.100, CP.111 | The promise "the maximum is never below a sample the snapshot counted" rests on relaxed atomics: C++ does not guarantee it (x86 does). A release/acquire pair on the buckets, or a weaker promise. Not shown by a witness. | behaviour | parked: behaviour, [O-134](../../owner-ledger.md) |
| CR-117 | `src/peer/runner.cc:456` to `:461`, `:645` to `:655` | CP.42 | `inflight_` is changed and notified without `inflight_m_`; a wake-up can be lost and the 1 ms `wait_for` covers it. Locking changes the generator's pace. | behaviour | parked: behaviour, [O-134](../../owner-ledger.md) |
| CR-118 | `src/mdp/receiver.cc:505`; `sender.cc:568`; `include/mdp/config.h:296` to `:321` | E.12, E.16 (exceptions at a thread boundary) | Neither thread loop catches: an exception from a configuration callback, the packet filter, `mtu_source` or an allocation ends the process (`std::terminate`), and no header says so. `config.h` forbids `stop()` in `on_error` only; from the other callbacks it would join the calling thread. Catching and failing the instance changes what a failure does; a sentence in `config.h` would state the present contract. | behaviour | parked: behaviour, [O-134](../../owner-ledger.md) |

## Open questions (suspected from reading, not shown, not filed)

* The lookup-then-pin gap of `connect()` and `blacklist()` against eviction (in CR-2's fix; no witness of its own).
* The other durations of CR-7 wrap the same way (read; the witness shows `delivery_timeout`).
* CR-116 (weak memory only) and CR-113 (`recvmmsg()` returning 0 outside `stop()` was not provoked).
* `stop()` or the destructor called from `on_peer_evicted` or `on_peer_restarted` (CR-118): read, not run.
* `tools/witnesses/F-006/two_instances.cc` does not parse, so the unused-symbol check counts its words as uses; whether that
  hides an unused symbol was not established.

## The points the brief names

| Point | What the reading found |
| --- | --- |
| `protocol.h` and its two constants | CR-9 |
| Unused or misplaced constants | CR-10, CR-26, CR-27 |
| `shared_ptr` where less does | Peer records (table, filter-held datagrams, delivery queue: an evicted record outlives the table), payloads (one copy in several peers' queues), the reassembly budget (table and windows) and the filter's state (copies of the function) have several owners. `entry_out::bits` has one: CR-53. |
| Raw `new`, `delete`, `malloc` | `buffer.h:29` (CR-34); the other `new` is inside the `leak_buffer` mutation. No `malloc`. `getifaddrs`, `opendir`, `fopen` without an owning type: CR-47, CR-87, CR-88. |
| C arrays and C casts | CR-34, CR-42, CR-43, CR-82; CR-62 |
| `memcpy` of non-trivial types | None: every `memcpy` moves bytes, an integer read from bytes, an interface name or a socket address. Where a span exists: CR-54. |
| Signed and unsigned | CR-61, CR-92 |
| Lock scopes and order | The order of `peer.h` (a peer's mutex, then `rx_mutex` or `event_mutex`) is kept. Broken promise about callbacks: CR-1. Check and act in two scopes: CR-2. A long loop under the table's mutex: CR-5. Logging under a lock: CR-115. |
| Atomic memory orders | Reasoned: stop and closing flags release and acquire, counters relaxed; the one ordering claim that relaxed operations do not carry: CR-116. |
| Condition-variable predicates | Every wait has one except `runner.cc:648` (CR-117). |
| Exceptions at the thread boundary | CR-118 |
| Two threads and a plain field | None found by reading; `delivery_queue_length` is atomic and its comment is wrong (CR-59). TSan is a gate step; this stage ran no sweep. |
| Destructor order and joins | `~context()` calls `stop()`, which joins both threads before the state goes. A failed `start()`: CR-4. `stop()` from a callback: CR-118. |

## Coverage of the open lists

So that S4 can empty `tools/review.toml`, `src_warnings_open` and the unused-symbol output. Items named for a check take every
place of it between them.

| Check, id or flag | Items |
| --- | --- |
| `bugprone-easily-swappable-parameters` | CR-91 |
| `bugprone-implicit-widening-of-multiplication-result`, `bugprone-misplaced-widening-cast`, `readability-use-std-min-max` | CR-27, CR-33 |
| `bugprone-macro-parentheses` | CR-46 |
| `bugprone-narrowing-conversions` | CR-61, CR-83 |
| `bugprone-random-generator-seed` | CR-48; `runner.cc:100` (the member `answer_rng_`, seeded from `--seed` at `:324`): suppress with that reason |
| `bugprone-signed-bitwise` | CR-92, CR-33, CR-78 |
| `bugprone-unchecked-optional-access` | CR-85 |
| `bugprone-unchecked-string-to-number-conversion`, `cppcoreguidelines-owning-memory`, `modernize-deprecated-headers` | CR-88 |
| `bugprone-unused-return-value` | CR-68 |
| `cert-err33-c`, `cppcoreguidelines-pro-type-vararg`, `modernize-use-std-print` | CR-82, CR-83, CR-84, CR-88, CR-47 |
| `cppcoreguidelines-avoid-const-or-ref-data-members` | CR-43 |
| `cppcoreguidelines-avoid-magic-numbers` | CR-24 to CR-33 |
| `cppcoreguidelines-init-variables` | CR-36, CR-40, CR-61, CR-66; `config.cc:93`, `sender.cc:205`, `:216`, `:281`, `runner.cc:832`, `:1238`: initialise at the declaration |
| `cppcoreguidelines-macro-usage`, `modernize-macro-to-enum` | CR-40, CR-41, CR-77, CR-80 |
| `cppcoreguidelines-missing-std-forward` | CR-35 |
| `cppcoreguidelines-prefer-member-initializer` | CR-61 |
| `cppcoreguidelines-pro-bounds-array-to-pointer-decay` | CR-42, CR-47, CR-82, CR-87; `payload.cc:91` to `:119`: `std::span` over the buffers (with CR-31) |
| `cppcoreguidelines-pro-type-member-init` | CR-50; `sender.cc:204`: `confirmation_head head{}` |
| `cppcoreguidelines-pro-type-reinterpret-cast` | CR-47 |
| `cppcoreguidelines-special-member-functions` | CR-44, CR-76 |
| `misc-const-correctness` | CR-95 |
| `misc-include-cleaner` | CR-102 |
| `misc-no-recursion` | CR-90 |
| `misc-use-anonymous-namespace`, `misc-use-internal-linkage` | CR-64, CR-48 |
| `modernize-avoid-c-arrays` | CR-34, CR-42, CR-43, CR-82; `payload.cc`, `options.cc`, `options.h`, `state_printer.h`: `std::array`, suppressed for `argv` |
| `modernize-avoid-c-style-cast` | CR-62 |
| `modernize-loop-convert`, `modernize-use-emplace`, `performance-inefficient-vector-operation` | CR-89 |
| `modernize-pass-by-value` | CR-55 |
| `modernize-return-braced-init-list` | CR-42 |
| `modernize-use-auto`, `modernize-use-integer-sign-comparison`, `modernize-use-ranges`, `readability-container-contains`, `readability-avoid-nested-conditional-operator`, `readability-implicit-bool-conversion` | CR-94, CR-61, CR-34, CR-78 |
| `modernize-use-designated-initializers` | CR-98 |
| `modernize-use-nodiscard` | CR-74, CR-99 |
| `modernize-use-nullptr`, `readability-container-data-pointer` | CR-66 |
| `modernize-use-scoped-lock` | CR-97 |
| `modernize-use-starts-ends-with`, `readability-simplify-boolean-expr`, `readability-redundant-nested-if` | CR-90; `runner.cc:708`: simplify |
| `performance-enum-size` | CR-75, CR-100 |
| `performance-faster-string-find`, `performance-prefer-single-char-overloads` | CR-70 |
| `performance-unnecessary-value-param` | CR-67 |
| `readability-function-cognitive-complexity` | CR-101, CR-39, CR-48, CR-70 |
| `readability-inconsistent-declaration-parameter-name` | CR-69 |
| `readability-isolate-declaration`, `readability-math-missing-parentheses`, `readability-trailing-comma`, `readability-uppercase-literal-suffix`, `readability-redundant-parentheses` | CR-93, CR-78 |
| `readability-make-member-function-const`, `readability-use-anyofallof` | CR-68 |
| `readability-named-parameter` | CR-84 |
| `readability-redundant-member-init` | CR-80, CR-96 |
| `readability-use-concise-preprocessor-directives` | CR-40 |
| cppcheck `constParameterReference`, `constVariablePointer` | CR-50, CR-57, CR-87 |
| cppcheck `constVariableReference`, `useStlAlgorithm` | CR-105, CR-40, CR-42, CR-89 |
| cppcheck `cstyleCast` | CR-62 |
| cppcheck `duplicateAssignExpression` | CR-89 |
| cppcheck `passedByValue` | CR-63, CR-67 |
| cppcheck `shadowFunction`, `shadowMember` | CR-104; CR-36, CR-55, CR-69 |
| cppcheck `uninitMemberVarNoCtor` | CR-50, CR-51, CR-76 |
| cppcheck `unusedFunction` | CR-103 |
| cppcheck `variableScope` | CR-90 |
| `-Wshadow` | CR-36, CR-41, CR-55, CR-69, CR-73 |
| `-Wconversion`, `-Wsign-conversion` | CR-61, CR-83; `cpu.cc:24`, `payload.cc:27`: explicit casts |
| `-Wold-style-cast` | CR-62 |
| unused-symbol check | CR-9 to CR-17, CR-23 |

## Counts

Items by class and by the rule named first in the item (Core Guidelines group, or what else the item names). The
findings of the tools by check are in [tool-output.md](tool-output.md).

| Rule group | mechanical | API | behaviour | wrong | all |
| --- | --- | --- | --- | --- | --- |
| ES | 30 | 3 | 0 | 3 | 36 |
| named by a tool check or warning flag | 13 | 1 | 0 | 0 | 14 |
| unused-symbol check | 9 | 1 | 0 | 0 | 10 |
| NL | 6 | 2 | 1 | 0 | 9 |
| CP | 3 | 0 | 3 | 2 | 8 |
| I | 4 | 0 | 2 | 1 | 7 |
| E | 1 | 0 | 3 | 2 | 6 |
| F | 5 | 1 | 0 | 0 | 6 |
| R | 4 | 1 | 0 | 0 | 5 |
| SF | 5 | 0 | 0 | 0 | 5 |
| C | 2 | 1 | 0 | 0 | 3 |
| Con | 3 | 0 | 0 | 0 | 3 |
| Enum | 1 | 1 | 0 | 0 | 2 |
| P | 1 | 0 | 1 | 0 | 2 |
| SL | 2 | 0 | 0 | 0 | 2 |
| **all** | 89 | 11 | 10 | 8 | 118 |

## For S4

* Order: dead code (CR-9 to CR-23), then constants, then namespaces and names (CR-45, CR-79: they move many lines, take them
  before the per-line checks), then ownership and special members, casts and conversions, includes (CR-102 near the end, after
  code has moved), the `--fix` checks (CR-93 to CR-98), the lists (CR-103, CR-104, CR-106), the header items last.
* Line numbers drift with the first commits: the saved tool output names places, `tools/review.py` re-takes them.
* A suppression in `include/` or `src/` carries a reason in release voice: no ledger, plan or stage id.
* Wrong answers (CR-1 to CR-8) are never inside a refactor commit. CR-2, CR-5 and CR-6 touch lines that CR-56, CR-52 and
  CR-61 also touch: fix first.

## For S5

* Sizes and bounds met in the reading, beyond S5's list: closing datagrams per peer and round (4), entry and data datagrams per
  peer and round (32 each, two uses), the eviction check period (100 ms), the idle sleeps (1 ms sender, 1 ms receive timeout
  with a filter), `backoff_cap_exponent`, the socket buffer clamp (`1 << 30`), the warning repeat factor (16), the stop
  sequence's 1 ms poll (`context.cc:503`).
* The "4096-byte floor in `context.cc`" of S5's list is inside the `leak_buffer` mutation (`context.cc:223`), compiled in the
  mutation build only: not a tunable.
* CR-26 and CR-27 give each tunable one named place for S5 to turn into a key.

## Outcome of S4

108 items are done (the eight wrong answers as fix commits of their own, three of the items otherwise than proposed: CR-7,
CR-8, CR-83), none is rejected, 10 are parked (CR-109 to CR-118, behaviour, [O-134](../../owner-ledger.md)). No check of
`tools/review.py` is listed as open in `tools/review.toml`; the warning flags are in `src_warnings_clean` of `meson.build`
(`-Wnull-dereference` with g++ excepted, [O-128](../../owner-ledger.md)).

## For S6: what may differ in the machine code

One commit per kind. A later commit may touch the same lines (CR-95 does across `src/`), so reverting an earlier one may
need resolving by hand.

| Items | Commit | What may differ |
| --- | --- | --- |
| CR-18, CR-19, CR-20 | `25ae600` | send loop: dead stores and tests of a pointer that is never null gone, `msg_sent` a local |
| CR-39 | `9a01e3b` | the datagram parser is three functions |
| CR-53 | `e03bfa8` | a blocks entry's bitmap is an `optional<buffer>` that is moved, not a `shared_ptr` that is copied |
| CR-54 | `4143f18` | range algorithms over spans for fills and copies of the windows and the sender |
| CR-56 | `104b19f` | one member template ends queued messages |
| CR-61, CR-62 | `b35fa73` | counts and indexes of the sender and receiver state are `size_t` |
| CR-63 | `17a9055` | a datagram slot is prepared from a `wire::header` |
| CR-34 | `4467ae8` | `buffer` allocates with `make_unique_for_overwrite` and copies with `ranges::copy` |
| CR-92 | `e6210b8` | unsigned operands, shift counts and loop indexes of bit operations (the test payload's CRC among them) |
| CR-94 | `3440fa7`, `ff81f6f`, `756513d`, `5ec4861` | `contains`, explicit comparisons, range algorithms, `handle_for_peer` with a `switch` |
| CR-100 | `41fb702` | internal enumerations take one byte: structure layouts |
| CR-97 | `4b9b3c3` | `scoped_lock` for `lock_guard` |
| CR-101 | `432581e` | the datagrams the kernel took are counted by a function of their own |
| CR-95 | `456a9c8` | `const` on what does not change; the filter's hook captures its state directly |

Not tagged by S3, on or near a hot path all the same: the fixes F-061 (`e03a0b4`, the overflow is reported after the
peer's lock), F-062 (`027afdc`, `enqueue()` looks whether the record is evicted) and F-066 (`d1e2bb0`, the repeat test of
the receiver window); CR-64 (`61bdf5c`, file-local functions have internal linkage, which may change inlining).

The measuring program changed too: `mdp_peer` writes and checks its payload (CR-31, CR-92), tracks sequences (CR-101) and
runs its generator in functions by phase (CR-101), formats with `std::format` (CR-82, CR-83). A difference between the two
builds of S6 may come from either side.

### S5 (configurable sizes)

The default configuration gives every one of these bounds the value it had; what differs is where the code reads it
from ([sizes.md](sizes.md)). One commit per kind; where they share lines (`config.h`, `context.cc`), revert the later
one first.

| Kind | Commit | What may differ |
| --- | --- | --- |
| receive slots read from the instance | `55b975e` | `recvmmsg` is given a member, the slot arrays are sized by one |
| send slots read from the sender state | `f4586c6` | the tests for a full round compare with a member; `batch` and `batch_tags` are reserved in the constructor |
| per-peer datagram bounds read from the configuration | `22128be` | the three loops of a round compare with members of `config` |
| held-datagram cap read from the configuration | `d5b0741` | the packet filter's path only |
| back-off doublings a parameter of the windows | `776c254` | `backoff()` takes the cap as an argument, a load and a variable shift where there was a constant, in the retransmission and confirmation schedules (`receiver_window::poll`, `sender_window::poll` and `take`) |

`27407f7` (the parameters of a window built without a configuration) changes no code an instance runs.
