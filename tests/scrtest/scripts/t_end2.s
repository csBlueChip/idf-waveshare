# t_end2.s - EXIT inside a function: <<SCRIPT t_end2 END|no key here>> (always END)
FN f
	EXIT "no key here"
END
CALL f
PRINT "never"
