# riddle.s - the sphinx (demo game): the engine runs CALL riddle.ask.
# Shows the game's own script folder, INPUT owned by the script and
# GAME <words> to the engine.

FN ask
	GET $s = GAME GET solved
	IF $s == 1
		PRINT "The sphinx yawns. You have already answered."
		RETURN
	END
	PRINT "The sphinx asks: what has keys but opens no locks?"
	INPUT "answer? " $a 30000
	IF $a ~= "piano"
		GAME SET solved 1
		GET $g = GAME ADD gold 10
		PRINT "Correct. The sphinx gives you 10 gold (you have $g)."
	ELSE
		PRINT "Wrong. The sphinx looks bored."
	END
END
