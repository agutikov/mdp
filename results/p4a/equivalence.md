# Equivalence of two builds

* ref: commit 5ad1091fd181949ea313d01b187d5c60195a03c4
* new: commit 8f5e0745f9154e15814f23f6b54eb1ca8e83e628

## wire: tools/invariance/run.py's scenario, 2000 messages of 1 KiB, 2 run(s) of each build and mode

| mode | build | run | sent | received | lost | highest id | flags X / Y | sha256 of the received set | holds |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| alone | ref | 1 | 2000 | 2000 | 0 | 2000 | 0x0,0x81 / 0x81 | f4303f284344d436 | yes |
| alone | new | 1 | 2000 | 2000 | 0 | 2000 | 0x0,0x81 / 0x81 | f4303f284344d436 | yes |
| idle second instance | ref | 1 | 2000 | 2000 | 0 | 2000 | 0x0,0x81 / 0x81 | f4303f284344d436 | yes |
| idle second instance | new | 1 | 2000 | 2000 | 0 | 2000 | 0x0,0x81 / 0x81 | f4303f284344d436 | yes |
| no retransmission | ref | 1 | 2000 | 2000 | 0 | 2000 | 0x0,0x81 / 0x81 | f4303f284344d436 | yes |
| no retransmission | new | 1 | 2000 | 2000 | 0 | 2000 | 0x0,0x81 / 0x81 | f4303f284344d436 | yes |
| alone | new | 2 | 2000 | 2000 | 0 | 2000 | 0x0,0x81 / 0x81 | f4303f284344d436 | yes |
| alone | ref | 2 | 2000 | 2000 | 0 | 2000 | 0x0,0x81 / 0x81 | f4303f284344d436 | yes |
| idle second instance | new | 2 | 2000 | 2000 | 0 | 2000 | 0x0,0x81 / 0x81 | f4303f284344d436 | yes |
| idle second instance | ref | 2 | 2000 | 2000 | 0 | 2000 | 0x0,0x81 / 0x81 | f4303f284344d436 | yes |
| no retransmission | new | 2 | 2000 | 2000 | 0 | 2000 | 0x0,0x81 / 0x81 | f4303f284344d436 | yes |
| no retransmission | ref | 2 | 2000 | 2000 | 0 | 2000 | 0x0,0x81 / 0x81 | f4303f284344d436 | yes |

## peer: mdp_peer pairs, default configuration; pairing = build of the senders > build of the receivers

| scenario | pairing | exit statuses | sent | confirmed | verified | refused | delivered digests (receivers) | verdicts failed | pair eligible | equal to ref>ref | filters dropped / duplicated / delayed / corrupted | datagrams and blocks sent again |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| uni 1:1, sizes 64 B to 4 KiB | ref>ref | 0 0 | 20000 | 20000 | 20000 | 0 | 9f19e668f171d7fa | none | yes | yes | 0 / 0 / 0 / 0 | 0 |
| uni 1:1, sizes 64 B to 4 KiB | new>new | 0 0 | 20000 | 20000 | 20000 | 0 | 9f19e668f171d7fa | none | yes | yes | 0 / 0 / 0 / 0 | 0 |
| uni 1:1, sizes 64 B to 4 KiB | ref>new | 0 0 | 20000 | 20000 | 20000 | 0 | 9f19e668f171d7fa | none | yes | yes | 0 / 0 / 0 / 0 | 0 |
| uni 1:1, sizes 64 B to 4 KiB | new>ref | 0 0 | 20000 | 20000 | 20000 | 0 | 9f19e668f171d7fa | none | yes | yes | 0 / 0 / 0 / 0 | 0 |
| uni 1:1, 64 B | ref>ref | 0 0 | 50000 | 50000 | 50000 | 0 | ac81c300228da2d8 | none | yes | yes | 0 / 0 / 0 / 0 | 0 |
| uni 1:1, 64 B | new>new | 0 0 | 50000 | 50000 | 50000 | 0 | ac81c300228da2d8 | none | yes | yes | 0 / 0 / 0 / 0 | 0 |
| uni 1:1, 64 B | ref>new | 0 0 | 50000 | 50000 | 50000 | 0 | ac81c300228da2d8 | none | yes | yes | 0 / 0 / 0 / 0 | 0 |
| uni 1:1, 64 B | new>ref | 0 0 | 50000 | 50000 | 50000 | 0 | ac81c300228da2d8 | none | yes | yes | 0 / 0 / 0 / 0 | 0 |
| uni 1:1, 64 KiB to 1 MiB | ref>ref | 0 0 | 200 | 200 | 200 | 0 | 2f3a5b247f7cdf89 | none | yes | yes | 0 / 0 / 0 / 0 | 0 |
| uni 1:1, 64 KiB to 1 MiB | new>new | 0 0 | 200 | 200 | 200 | 0 | 2f3a5b247f7cdf89 | none | yes | yes | 0 / 0 / 0 / 0 | 0 |
| uni 1:1, 64 KiB to 1 MiB | ref>new | 0 0 | 200 | 200 | 200 | 0 | 2f3a5b247f7cdf89 | none | yes | yes | 0 / 0 / 0 / 0 | 0 |
| uni 1:1, 64 KiB to 1 MiB | new>ref | 0 0 | 200 | 200 | 200 | 0 | 2f3a5b247f7cdf89 | none | yes | yes | 0 / 0 / 0 / 0 | 0 |
| uni 1:1, 8 KiB blocks, 1 KiB to 1 MiB | ref>ref | 0 0 | 300 | 300 | 300 | 0 | f6031b298dd886e3 | none | yes | yes | 0 / 0 / 0 / 0 | 0 |
| uni 1:1, 8 KiB blocks, 1 KiB to 1 MiB | new>new | 0 0 | 300 | 300 | 300 | 0 | f6031b298dd886e3 | none | yes | yes | 0 / 0 / 0 / 0 | 0 |
| uni 1:1, 8 KiB blocks, 1 KiB to 1 MiB | ref>new | 0 0 | 300 | 300 | 300 | 0 | f6031b298dd886e3 | none | yes | yes | 0 / 0 / 0 / 0 | 0 |
| uni 1:1, 8 KiB blocks, 1 KiB to 1 MiB | new>ref | 0 0 | 300 | 300 | 300 | 0 | f6031b298dd886e3 | none | yes | yes | 0 / 0 / 0 / 0 | 0 |
| reqresp 1:1, 4 KiB, 4 KiB blocks, 64 open | ref>ref | 0 0 | 20000 | 20000 | 40000 | 0 | 1cd494fcd5c7682e 7fe4ba8c68c4c6f0 | none | yes | yes | 0 / 0 / 0 / 0 | 0 |
| reqresp 1:1, 4 KiB, 4 KiB blocks, 64 open | new>new | 0 0 | 20000 | 20000 | 40000 | 0 | 1cd494fcd5c7682e 7fe4ba8c68c4c6f0 | none | yes | yes | 0 / 0 / 0 / 0 | 0 |
| reqresp 1:1, 4 KiB, 4 KiB blocks, 64 open | ref>new | 0 0 | 20000 | 20000 | 40000 | 0 | 1cd494fcd5c7682e 7fe4ba8c68c4c6f0 | none | yes | yes | 0 / 0 / 0 / 0 | 0 |
| reqresp 1:1, 4 KiB, 4 KiB blocks, 64 open | new>ref | 0 0 | 20000 | 20000 | 40000 | 0 | 1cd494fcd5c7682e 7fe4ba8c68c4c6f0 | none | yes | yes | 0 / 0 / 0 / 0 | 0 |
| reqresp 1:1, 4 KiB, 1 KiB blocks, 64 open | ref>ref | 0 0 | 20000 | 20000 | 40000 | 0 | 1cd494fcd5c7682e 7fe4ba8c68c4c6f0 | none | yes | yes | 0 / 0 / 0 / 0 | 0 |
| reqresp 1:1, 4 KiB, 1 KiB blocks, 64 open | new>new | 0 0 | 20000 | 20000 | 40000 | 0 | 1cd494fcd5c7682e 7fe4ba8c68c4c6f0 | none | yes | yes | 0 / 0 / 0 / 0 | 0 |
| reqresp 1:1, 4 KiB, 1 KiB blocks, 64 open | ref>new | 0 0 | 20000 | 20000 | 40000 | 0 | 1cd494fcd5c7682e 7fe4ba8c68c4c6f0 | none | yes | yes | 0 / 0 / 0 / 0 | 0 |
| reqresp 1:1, 4 KiB, 1 KiB blocks, 64 open | new>ref | 0 0 | 20000 | 20000 | 40000 | 0 | 1cd494fcd5c7682e 7fe4ba8c68c4c6f0 | none | yes | yes | 0 / 0 / 0 / 0 | 0 |
| bi 1:1, 64 B to 3000 B | ref>ref | 0 0 | 10000 | 10000 | 10000 | 0 | 40e88a2aaff2593d c5e55479031a6b45 | none | yes | yes | 0 / 0 / 0 / 0 | 0 |
| bi 1:1, 64 B to 3000 B | new>new | 0 0 | 10000 | 10000 | 10000 | 0 | 40e88a2aaff2593d c5e55479031a6b45 | none | yes | yes | 0 / 0 / 0 / 0 | 0 |
| bi 1:1, 64 B to 3000 B | ref>new | 0 0 | 10000 | 10000 | 10000 | 0 | 40e88a2aaff2593d c5e55479031a6b45 | none | yes | yes | 0 / 0 / 0 / 0 | 0 |
| bi 1:1, 64 B to 3000 B | new>ref | 0 0 | 10000 | 10000 | 10000 | 0 | 40e88a2aaff2593d c5e55479031a6b45 | none | yes | yes | 0 / 0 / 0 / 0 | 0 |
| 4:1 | ref>ref | 0 0 0 0 0 | 12000 | 12000 | 12000 | 0 | 030ce2cf15e8bee5 | none | yes | yes | 0 / 0 / 0 / 0 | 12983 |
| 4:1 | new>new | 0 0 0 0 0 | 12000 | 12000 | 12000 | 0 | 030ce2cf15e8bee5 | none | yes | yes | 0 / 0 / 0 / 0 | 17224 |
| 4:1 | ref>new | 0 0 0 0 0 | 12000 | 12000 | 12000 | 0 | 030ce2cf15e8bee5 | none | yes | yes | 0 / 0 / 0 / 0 | 21853 |
| 4:1 | new>ref | 0 0 0 0 0 | 12000 | 12000 | 12000 | 0 | 030ce2cf15e8bee5 | none | yes | yes | 0 / 0 / 0 / 0 | 12235 |
| 1:4, weights 1 1 2 4 | ref>ref | 0 0 0 0 0 | 8000 | 8000 | 8000 | 0 | 4c2825ad001326e7 d53e6f72dc226b01 448c5e30739db317 390536590ee1696c | none | yes | yes | 0 / 0 / 0 / 0 | 0 |
| 1:4, weights 1 1 2 4 | new>new | 0 0 0 0 0 | 8000 | 8000 | 8000 | 0 | 4c2825ad001326e7 d53e6f72dc226b01 448c5e30739db317 390536590ee1696c | none | yes | yes | 0 / 0 / 0 / 0 | 0 |
| 1:4, weights 1 1 2 4 | ref>new | 0 0 0 0 0 | 8000 | 8000 | 8000 | 0 | 4c2825ad001326e7 d53e6f72dc226b01 448c5e30739db317 390536590ee1696c | none | yes | yes | 0 / 0 / 0 / 0 | 0 |
| 1:4, weights 1 1 2 4 | new>ref | 0 0 0 0 0 | 8000 | 8000 | 8000 | 0 | 4c2825ad001326e7 d53e6f72dc226b01 448c5e30739db317 390536590ee1696c | none | yes | yes | 0 / 0 / 0 / 0 | 0 |
| 2:2 | ref>ref | 0 0 0 0 | 8000 | 8000 | 8000 | 0 | 8fe0da1589bfab9c d7b9180dc346930f | none | yes | yes | 0 / 0 / 0 / 0 | 0 |
| 2:2 | new>new | 0 0 0 0 | 8000 | 8000 | 8000 | 0 | 8fe0da1589bfab9c d7b9180dc346930f | none | yes | yes | 0 / 0 / 0 / 0 | 0 |
| 2:2 | ref>new | 0 0 0 0 | 8000 | 8000 | 8000 | 0 | 8fe0da1589bfab9c d7b9180dc346930f | none | yes | yes | 0 / 0 / 0 / 0 | 0 |
| 2:2 | new>ref | 0 0 0 0 | 8000 | 8000 | 8000 | 0 | 8fe0da1589bfab9c d7b9180dc346930f | none | yes | yes | 0 / 0 / 0 / 0 | 0 |
| faults: drop 10 %, seed 3 | ref>ref | 0 0 | 1000 | 1000 | 1000 | 0 | e51f98c01c821114 | none | yes | yes | 293 / 0 / 0 / 0 | 1066 |
| faults: drop 10 %, seed 3 | new>new | 0 0 | 1000 | 1000 | 1000 | 0 | e51f98c01c821114 | none | yes | yes | 298 / 0 / 0 / 0 | 1251 |
| faults: drop 10 %, seed 3 | ref>new | 0 0 | 1000 | 1000 | 1000 | 0 | e51f98c01c821114 | none | yes | yes | 270 / 0 / 0 / 0 | 700 |
| faults: drop 10 %, seed 3 | new>ref | 0 0 | 1000 | 1000 | 1000 | 0 | e51f98c01c821114 | none | yes | yes | 250 / 0 / 0 / 0 | 374 |
| faults: duplicate 20 %, seed 3 | ref>ref | 0 0 | 1000 | 1000 | 1000 | 0 | e51f98c01c821114 | none | yes | yes | 0 / 444 / 444 / 0 | 0 |
| faults: duplicate 20 %, seed 3 | new>new | 0 0 | 1000 | 1000 | 1000 | 0 | e51f98c01c821114 | none | yes | yes | 0 / 448 / 448 / 0 | 0 |
| faults: duplicate 20 %, seed 3 | ref>new | 0 0 | 1000 | 1000 | 1000 | 0 | e51f98c01c821114 | none | yes | yes | 0 / 454 / 454 / 0 | 0 |
| faults: duplicate 20 %, seed 3 | new>ref | 0 0 | 1000 | 1000 | 1000 | 0 | e51f98c01c821114 | none | yes | yes | 0 / 445 / 445 / 0 | 0 |
| faults: reorder 20 %, seed 3 | ref>ref | 0 0 | 1000 | 1000 | 1000 | 0 | e51f98c01c821114 | none | yes | yes | 0 / 0 / 440 / 0 | 0 |
| faults: reorder 20 %, seed 3 | new>new | 0 0 | 1000 | 1000 | 1000 | 0 | e51f98c01c821114 | none | yes | yes | 0 / 0 / 440 / 0 | 0 |
| faults: reorder 20 %, seed 3 | ref>new | 0 0 | 1000 | 1000 | 1000 | 0 | e51f98c01c821114 | none | yes | yes | 0 / 0 / 439 / 0 | 0 |
| faults: reorder 20 %, seed 3 | new>ref | 0 0 | 1000 | 1000 | 1000 | 0 | e51f98c01c821114 | none | yes | yes | 0 / 0 / 436 / 0 | 0 |
| faults: drop 5 %, duplicate and reorder 10 %, seed 3 | ref>ref | 0 0 | 1000 | 1000 | 1000 | 0 | e51f98c01c821114 | none | yes | yes | 107 / 218 / 460 / 0 | 313 |
| faults: drop 5 %, duplicate and reorder 10 %, seed 3 | new>new | 0 0 | 1000 | 1000 | 1000 | 0 | e51f98c01c821114 | none | yes | yes | 106 / 214 / 453 / 0 | 254 |
| faults: drop 5 %, duplicate and reorder 10 %, seed 3 | ref>new | 0 0 | 1000 | 1000 | 1000 | 0 | e51f98c01c821114 | none | yes | yes | 116 / 230 / 483 / 0 | 513 |
| faults: drop 5 %, duplicate and reorder 10 %, seed 3 | new>ref | 0 0 | 1000 | 1000 | 1000 | 0 | e51f98c01c821114 | none | yes | yes | 116 / 230 / 483 / 0 | 498 |
| faults: corrupt 10 % with crc32c, seed 3 | ref>ref | 0 0 | 1000 | 1000 | 1000 | 0 | e51f98c01c821114 | none | yes | yes | 0 / 0 / 124 / 124 | 912 |
| faults: corrupt 10 % with crc32c, seed 3 | new>new | 0 0 | 1000 | 1000 | 1000 | 0 | e51f98c01c821114 | none | yes | yes | 0 / 0 / 117 / 117 | 630 |
| faults: corrupt 10 % with crc32c, seed 3 | ref>new | 0 0 | 1000 | 1000 | 1000 | 0 | e51f98c01c821114 | none | yes | yes | 0 / 0 / 117 / 117 | 423 |
| faults: corrupt 10 % with crc32c, seed 3 | new>ref | 0 0 | 1000 | 1000 | 1000 | 0 | e51f98c01c821114 | none | yes | yes | 0 / 0 / 124 / 124 | 851 |

## verdict

equivalent: 12 wire runs and 60 peer runs (15 scenarios x 4 pairings) held every condition and equal the reference
