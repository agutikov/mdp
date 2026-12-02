# F-002 — Data is never retransmitted

**Where.** `mdp_transmission` and `mdp_peer::transmissions`
(`src/mdp/mdp.cc:77-88,126`) are declared and never used; the sender does not
keep sent messages; `peer_consume_confirmations` has "TODO: confirm message
delivery (delete transmission)". Only confirmations are retransmitted
(`mdp_confirmation`, exponential back-off).

**Consequence.** A lost data packet is lost. Measured rates of the original
are packet rates, not reliable goodput (R-8, Q-003).

**Witness.** `tools/witnesses/F-002/run.sh`: sender, 10 % seeded drop in the
shim (`tools/udp_shim.py --drop-fwd 0.1 --seed 7`), receiver; the shim's trace
lists every data id and every confirmation entry.

**Status: confirmed.** Output of `tools/witnesses/F-002/run.sh` (also `expected.txt`):

```
data packets dropped by the shim: some
data ids the sender sent more than once (retransmissions): 0
dropped ids that were forwarded later: 0
dropped ids that the receiver confirmed: 0
dropped ids still unconfirmed when the run ended: all
source references to the transmissions map or struct (declarations only): 3
```

One observed run (numbers vary, they go to stderr): the shim saw 575790 data
ids, dropped 57337 (10 %), none of the ids was sent twice and none of the
dropped ones reappeared. The sender's `transmissions` map exists in three source
lines and is never filled. Kind: unfinished feature.

**Disposition: done in P1-S6.** Data is kept until confirmed and retransmitted with exponential back-off up to `retransmission_retry_limit`, then reported as `timeout` (outcome unknown).
