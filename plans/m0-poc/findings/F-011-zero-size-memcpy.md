# F-011 — A zero-size data message calls memcpy with a null pointer

**Where.** `peer_copy_rcvd_data` (`mdp.cc:370-372` in the original): a
`std::vector<uint8_t>` of `msg_size_bytes` elements is created and
`memcpy(v.data(), ptr, v.size())` follows. For a message with
`msg_size_bytes == 0` the vector is empty, `data()` may be `nullptr`, and
`memcpy(nullptr, ptr, 0)` is undefined behaviour (the argument is declared
non-null). Found by the P1-S3 agent under UBSan in the refactored library; the
code is unchanged from the original. Related to
[F-005](F-005-unchecked-lengths.md) (sizes from the wire are not validated).

**Witness.** `tools/witnesses/F-011/run.sh`: one zero-size data datagram to an
UndefinedBehaviorSanitizer build of the original
(`tools/witnesses/build_original_ubsan.sh`, third build dir under
`build/original/`, git-ignored).

**Status: confirmed (wrong answer: undefined behaviour reachable by any sender
of a valid, empty datagram).** Output (also `expected.txt`):

```
UBSan: null pointer passed as argument 1, which is declared to never be null
reported in: peer_copy_rcvd_data
zero-size datagram confirmed: yes
```

In practice the call does nothing, and the message is confirmed; the report is
about the language contract and about builds with UBSan or `-fsanitize-trap`.
Fix belongs to the reliability stage (step 6.0, together with the length
checks of F-005). Kind: bug.

**Disposition: fixed in P1-S6.** A zero-size data message is not part of the protocol: `send()` rejects it and a received one is dropped as malformed (`malformed_empty_message`). Moved to [regressions.md](regressions.md).
