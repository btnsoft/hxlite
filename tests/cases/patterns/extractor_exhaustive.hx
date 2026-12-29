class Main {
	static function even(n:Int) return switch n { case _ % 2 == 0 => true: "even"; case _ % 2 == 0 => false: "odd"; }
	static function size(s:String) return switch s { case _.length => 0: "none"; case _.length => 1 | 2: "few"; case _.length => n if (n > 5): "many " + n; case _.length => n: "some " + n; }
	static function main() {
		trace([for (i in 0...4) even(i)]);
		trace([for (s in ["", "a", "bc", "defg", "hijklmn"]) size(s)]);
	}
}
