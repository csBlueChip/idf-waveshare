# r_lib.s - a RAM script (t_ram, -ram r_lib): parsed once, run many times
.CONST GREET "hello"
INSERT r_inc

FN hi $who
	LET $g = GREET				# its .CONST, linked with it
	PRINT "$g $who (ram)"
	LET $d = CALL r_two.dbl 21
	PRINT "r_two.dbl 21 = $d"
	CALL r_card.ping
END

FN oops
	LET $x = 1 / 0
END
