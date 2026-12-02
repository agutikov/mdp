# F-004 — Only single-packet messages

**Where.** `sstate_prepare_msg` returns null above `payload_max_size` (1024);
receive buffers are `MTU_SIZE` = 1984; `MDP_MSG_FLAG_MULTIPART` and
`multipart_msg_block_seq_num` are never read; "map of receiving multipart
messages: not implemented".

**Consequence.** Message sizes in the P3 matrix above ~1 KiB cannot be run.

**Status: confirmed.** Output of `tools/witnesses/F-004/run.sh` (also `expected.txt`):

```
datagram flagged MULTIPART, block 7: confirmed as a complete message: yes
source lines naming the MULTIPART flag: 22: #define MDP_MSG_FLAG_MULTIPART (0x20)
source lines naming the block number: 4 (two declarations, two stores of 0, no reads)
size limit in the only message builder: 576: if (size > sstate.payload_max_size) {
```

Receiving: the flag and block number are never read; a MULTIPART datagram is
one complete message. Sending: the only message builder refuses sizes above
`payload_max_size` (1024). Kind: unfinished feature.
