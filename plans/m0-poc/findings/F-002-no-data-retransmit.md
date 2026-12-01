# F-002 — Data is never retransmitted

**Where.** `mdp_transmission` and `mdp_peer::transmissions`
(`src/mdp/mdp.cc:77-88,126`) are declared and never used; the sender does not
keep sent messages; `peer_consume_confirmations` has "TODO: confirm message
delivery (delete transmission)". Only confirmations are retransmitted
(`mdp_confirmation`, exponential back-off).

**Consequence.** A lost data packet is lost. Measured rates of the original
are packet rates, not reliable goodput (R-8, Q-003).

**Witness to build.** Loopback with a 10 % drop filter: count ids generated vs
ids confirmed vs ids received.
