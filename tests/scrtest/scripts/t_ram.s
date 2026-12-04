# t_ram.s - RAM scripts: r_lib / r_two parsed once (-ram), linked every run;
# r_card (card) and this file are loaded per run.
CALL r_lib.hi you
LET $t = CALL r_lib.twice 5
PRINT "twice 5 = $t"
