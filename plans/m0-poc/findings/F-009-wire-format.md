# F-009 — Wire format

**Where.** `mdp_msg_header` is packed, 20 bytes, host byte order; `crc32` is set
to a constant (`0xCCCCCCCC`) and never checked; no version or magic; message id
space is 54 bits (`MDP_MSG_ID_MAX`) with no wrap handling; `set_flags` ORs and
cannot clear bits.

**Consequence.** Not portable across endianness, no corruption detection
(integrity tests in P2 must carry their own check), no protocol versioning.
Wire changes are limited by Q-001.
