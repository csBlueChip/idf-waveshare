# riddle.s - the sphinx (demo game): the engine runs CALL riddle.ask.
# Shows the game's own script folder, INPUT owned by the script, GAME
# <words> to the engine, and a result: RETURN 1 / 0 / "done" arrives as
# <<SCRIPT riddle.ask END|1>> (the engine records the solve from it).

FN ask
	GET $s = GAME GET solved
	IF $s == 1
		PRINT "The sphinx yawns. You have already answered."
		RETURN "done"
	END
	PRINT "The sphinx asks: what has keys but opens no locks?"
	INPUT "answer? " $a 30000
	IF $a ~= "piano"
		GET $g = GAME ADD gold 10
		PRINT "Correct. The sphinx gives you 10 gold (you have $g)."
		RETURN 1
	END
	PRINT "Wrong. The sphinx looks bored."
	RETURN 0
END
