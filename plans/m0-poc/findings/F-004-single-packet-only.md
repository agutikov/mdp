# F-004 — Only single-packet messages

**Where.** `sstate_prepare_msg` returns null above `payload_max_size` (1024);
receive buffers are `MTU_SIZE` = 1984; `MDP_MSG_FLAG_MULTIPART` and
`multipart_msg_block_seq_num` are never read; "map of receiving multipart
messages: not implemented".

**Consequence.** Message sizes in the P3 matrix above ~1 KiB cannot be run.
