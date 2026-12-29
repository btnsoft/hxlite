class Main {
	static function main()
		for (s in ["1.2.3", "192.168.0.1", "1-1", "1.5abc", "1e5.5", " 12", "-3.", ".5", "+2", "1e", "1e+", "--1", "", "e5", "7 8", "\t\n9.25x"])
			trace(s + " " + Std.parseFloat(s));
}
