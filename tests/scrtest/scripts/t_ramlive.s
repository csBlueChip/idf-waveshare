# t_ramlive.s - RAM scripts changed while a script runs (as gameScript from
# the engine task). Run 1: r_new comes from the card (loaded with this
# script), XRAM r_new parses it into RAM mid-run, XUNRAM r_lib forgets r_lib
# while this run uses it (the run keeps it). Run 2: r_new is linked from RAM,
# r_lib is loaded from the card again.
CALL r_lib.hi you
XRAM r_new
LET $v = CALL r_new.x
PRINT "$v"
XUNRAM r_lib
LET $t = CALL r_lib.twice 4
PRINT "twice 4 = $t (r_lib kept by this run)"
