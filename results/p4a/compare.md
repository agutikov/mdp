# Comparison of two result sets

A: `results/p4a/reference`, label: results folder: orientation only, profile=performance, governor=powersave
B: `results/p4a/final`, label: results folder: orientation only, profile=performance, governor=powersave

Ratio = B's median over A's, per point, against the noise bound of the point's class (the larger of the two sets' bounds). Outside the bound: |ratio - 1| above it.

29 common points: 29 compared, 29 inside the bound, 0 outside; 0 only in A, 0 only in B, 0 with no median on a side, 0 not compared because their states differ.

| sweep | compared | outside |
| --- | --- | --- |
| msgsize_bulk | 1 | 0 |
| msgsize_iops | 2 | 0 |
| reqresp_outstanding_mtu1500 | 13 | 0 |
| reqresp_outstanding_mtu9000 | 13 | 0 |

## Every compared point

| point | A | B | ratio | bound | inside |
| --- | --- | --- | --- | --- | --- |
| msgsize_bulk/unoptimized/1MiB | 0.763532 | 0.769509 | 1.008 | 5 % | yes |
| msgsize_iops/unoptimized/1KiB | 343397 | 340466 | 0.991 | 9 % | yes |
| msgsize_iops/unoptimized/64B | 427567 | 416707 | 0.975 | 6 % | yes |
| reqresp_outstanding_mtu1500/unoptimized/1 | 704.88 | 702.488 | 0.997 | 6 % | yes |
| reqresp_outstanding_mtu1500/unoptimized/1024 | 96602.9 | 94611 | 0.979 | 6 % | yes |
| reqresp_outstanding_mtu1500/unoptimized/128 | 65729.8 | 64617.4 | 0.983 | 6 % | yes |
| reqresp_outstanding_mtu1500/unoptimized/16 | 8820.04 | 8808.49 | 0.999 | 6 % | yes |
| reqresp_outstanding_mtu1500/unoptimized/2 | 1351.45 | 1350.55 | 0.999 | 6 % | yes |
| reqresp_outstanding_mtu1500/unoptimized/2048 | 90912.6 | 90225.5 | 0.992 | 6 % | yes |
| reqresp_outstanding_mtu1500/unoptimized/256 | 77460.3 | 77374.7 | 0.999 | 6 % | yes |
| reqresp_outstanding_mtu1500/unoptimized/32 | 16420.4 | 16352.6 | 0.996 | 6 % | yes |
| reqresp_outstanding_mtu1500/unoptimized/4 | 2572.5 | 2543.62 | 0.989 | 6 % | yes |
| reqresp_outstanding_mtu1500/unoptimized/4096 | 69731.5 | 69103 | 0.991 | 6 % | yes |
| reqresp_outstanding_mtu1500/unoptimized/512 | 92314.8 | 91814.6 | 0.995 | 6 % | yes |
| reqresp_outstanding_mtu1500/unoptimized/64 | 30821.1 | 31155.8 | 1.011 | 6 % | yes |
| reqresp_outstanding_mtu1500/unoptimized/8 | 4693.87 | 4698.59 | 1.001 | 6 % | yes |
| reqresp_outstanding_mtu9000/unoptimized/1 | 743.437 | 743.247 | 1.000 | 6 % | yes |
| reqresp_outstanding_mtu9000/unoptimized/1024 | 142688 | 142913 | 1.002 | 6 % | yes |
| reqresp_outstanding_mtu9000/unoptimized/128 | 55044.1 | 55216.4 | 1.003 | 6 % | yes |
| reqresp_outstanding_mtu9000/unoptimized/16 | 8716.36 | 8655.47 | 0.993 | 6 % | yes |
| reqresp_outstanding_mtu9000/unoptimized/2 | 1408.41 | 1409.02 | 1.000 | 6 % | yes |
| reqresp_outstanding_mtu9000/unoptimized/2048 | 143077 | 142405 | 0.995 | 6 % | yes |
| reqresp_outstanding_mtu9000/unoptimized/256 | 94446.1 | 94487.5 | 1.000 | 6 % | yes |
| reqresp_outstanding_mtu9000/unoptimized/32 | 15906 | 15883.3 | 0.999 | 6 % | yes |
| reqresp_outstanding_mtu9000/unoptimized/4 | 2658.24 | 2649.19 | 0.997 | 6 % | yes |
| reqresp_outstanding_mtu9000/unoptimized/4096 | 141768 | 141781 | 1.000 | 6 % | yes |
| reqresp_outstanding_mtu9000/unoptimized/512 | 129177 | 128949 | 0.998 | 6 % | yes |
| reqresp_outstanding_mtu9000/unoptimized/64 | 28810.3 | 28570.7 | 0.992 | 6 % | yes |
| reqresp_outstanding_mtu9000/unoptimized/8 | 4875.64 | 4785.95 | 0.982 | 6 % | yes |
