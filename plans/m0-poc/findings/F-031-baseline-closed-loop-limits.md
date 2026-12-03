# F-031 — the raw UDP baseline loses requests above 512 open (and at 64 KiB); the framed TCP baseline fails `bounded_memory` at 4096 open

**Kind:** limitation of the baselines (measurement; the library is not involved). **Status:** confirmed
(`tools/witnesses/F-031`), open: found by P4-S3 (`reqresp_outstanding_mtu1500`, `reqresp_outstanding_mtu9000`, `reqresp_size`).

The request/response sweeps at their own spec (5 repeats of 10 s, 4 CPUs). `udp_mmsg` has no retransmission and no flow control:
with 1024 requests open (and above) the kernel's receive buffer drops datagrams and the closed loop loses requests, so its
verdicts `unique_delivery` and `loss_accounting` fail (and `eventual_completion`, `bounded_memory`): at 1024 open 4 of 5 repeats in each
form (the fifth did not end), at 2048 open 5 of 5 in the 1500 form; at 4096 open in both forms and at 2048 open in the 9000 form the
responder does not finish
(it waits for the end of the stream the lost datagrams carried) and the runner ends the run after its grace (`timeout after 70 s`),
15 of 15 repeats. The size sweep shows the same with 64 KiB requests and 64 open (64 datagrams each way a request, 4096 in
flight): 5 of 5 repeats time out. The framed TCP baseline at 4096 open holds every data verdict, but the responder's resident
memory is above the allowance of `bounded_memory` (*21.87 MiB above the bound 21.09 MiB*, 5 of 5 in both forms).

```
$ tools/witnesses/F-031/run.sh
reqresp_outstanding_mtu1500 tcp_framed.outstanding=4096: complete; failed verdicts: bounded_memory
reqresp_outstanding_mtu1500 udp_mmsg.outstanding=1024: complete; failed verdicts: bounded_memory, eventual_completion, loss_accounting, unique_delivery
reqresp_size udp_mmsg.size=65536: failed (timeout after 70 s); failed verdicts: eventual_completion, loss_accounting, unique_delivery
```

**Consequence for P4.** The baseline rows of the primary workload end at 512 open for `udp_mmsg` (MTU 1500 form: 512; MTU 9000
form: 512) and at 2048 open for `tcp_framed`; the points above are listed in `results/<sweep>.md` ("runs not in the numbers") and
carry no number. The size sweep has no `udp_mmsg` row at 64 KiB. Where the library is compared to them above those points the
comparison is to the last point that has a number. Not a requirement for the baselines (R-9): a paced raw sender would run there.
