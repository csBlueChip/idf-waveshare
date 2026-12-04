# t_end3.s - a CALL run (-fn ask): its function is main - RETURN 1 gives
# <<SCRIPT t_end3.ask END|1>>
FN ask
	LET $r = CALL inner
	RETURN $r
END
FN inner
	RETURN 1
END
